#include "virion/ti2_classic_pitch.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>
namespace {
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
virion::ti2::OscillatorTables authored() {
    virion::ti2::OscillatorTables t;
    t.hasRawPitch = t.hasClassicPitch = true;
    t.noteScaleExtended.fill(0x400000);
    for (unsigned i = 0; i < 12; ++i) t.classicCoarseTune[i] = int32_t(i * 65536);
    return t;
}
void highFineIntervalChecks() {
    using namespace virion::ti2;
    // Authored algebra fixture, not firmware evidence: a constant 0x1000 note
    // multiplier and linear curve produce exactly fineRaw*16 SOURCE units.
    // Hence the recovered interval is fineRaw/256 semitones. The caller's
    // native cents instead encode fineRaw/127 semitones and must be removed.
    auto table = authored();
    table.noteScaleExtended.fill(0x1000);
    for (unsigned i = 0; i < table.fineDetuneCurve.size(); ++i)
        table.fineDetuneCurve[i] = int32_t(i * 0x80000u);
    RawPitchInputs input;
    input.allocationWord = 0;
    HighFineGuards guards;
    double ratio = 7;
    check(classicHighFinePitchRatio(table, input, guards, ratio) && ratio == 1,
          "fine zero preserves an exact identity interval");
    for (unsigned fine = 97; fine <= 127; ++fine) {
        guards.fineRaw = fine;
        guards.nativeDetune = 100.0 * fine / 127.0;
        const auto expected = std::exp2((double(fine) / 256.0 - double(fine) / 127.0) / 12.0);
        check(classicHighFinePitchRatio(table, input, guards, ratio) &&
                  std::abs(ratio - expected) < 1e-14,
              "high-fine ratio converts SOURCE units and replaces native cents");
        const auto audible = 440.0 * std::exp2(guards.nativeDetune / 1200.0) * ratio;
        check(std::abs(1200.0 * std::log2(audible / 440.0) - 100.0 * fine / 256.0) < 1e-10,
              "generic DDS fine followed by the ratio retains only the recovered interval");
    }
    const auto validInput = input;
    const auto reference = ratio;
    auto irrelevant = table;
    irrelevant.advancedPitchOffset = std::numeric_limits<int32_t>::min();
    check(classicHighFinePitchRatio(irrelevant, input, guards, ratio) && ratio == reference,
          "classic fine interval does not depend on the advanced pitch converter");
    input.coarse[0] = 16;
    input.keyfollow[0] = 127;
    check(classicHighFinePitchRatio(table, input, guards, ratio) && ratio == reference,
          "source1 local controls cannot change the source2 fine interval");
    input = validInput;
    for (unsigned detune : {0u, 48u, 127u}) {
        input.unisonDetune = detune;
        check(classicHighFinePitchRatio(table, input, guards, ratio) && ratio == reference,
              "retained unison detune is inactive for one lane and zero signed index");
    }
    input = validInput;
    const auto rejected = [&](const OscillatorTables& t, const RawPitchInputs& in,
                              const HighFineGuards& g) {
        double unchanged = 7.5;
        check(!classicHighFinePitchRatio(t, in, g, unchanged) && unchanged == 7.5,
              "unsupported high-fine domain preserves caller output");
    };
    for (unsigned fine : {1u, 32u, 95u, 96u}) {
        auto g = guards; g.fineRaw = fine; g.nativeDetune = 100.0 * fine / 127.0;
        rejected(table, input, g);
    }
    for (unsigned variant = 0; variant < 8; ++variant) {
        auto g = guards;
        if (variant == 0) g.rate = 44100;
        if (variant == 1) g.lanes = 2;
        if (variant == 2) g.fineRaw = 128;
        if (variant == 3) g.fmRaw = 1;
        if (variant == 4) g.syncRaw = 1;
        if (variant == 5) g.nativeDetune += .001;
        if (variant == 6) g.nativeDetune = std::numeric_limits<double>::quiet_NaN();
        if (variant == 7) g.nativeDetune = std::numeric_limits<double>::infinity();
        rejected(table, input, g);
    }
    for (unsigned variant = 0; variant < 10; ++variant) {
        auto in = input;
        if (variant == 0) in.unisonIndex = 1;
        if (variant == 1) in.unisonIndex = -1;
        if (variant == 2) in.commonOffset = 1e-12;
        if (variant == 3) in.sourceOffset[0] = 1e-12;
        if (variant == 4) in.sourceOffset[1] = -1e-12;
        if (variant == 5) in.coarse[0] = 128;
        if (variant == 6) in.keyfollow[1] = 128;
        if (variant == 7) in.unisonDetune = 128;
        if (variant == 8) in.allocationWord = 0x800000;
        if (variant == 9) in.note = 128;
        rejected(table, in, guards);
    }
    for (unsigned variant = 0; variant < 6; ++variant) {
        auto t = table;
        if (variant == 0) t.hasRawPitch = false;
        if (variant == 1) t.hasClassicPitch = false;
        if (variant == 2) t.noteScaleExtended[0] = 0;
        if (variant == 3) t.classicCoarseTune[0] = 1;
        if (variant == 4) t.fineDetuneCurve[7] = -1;
        if (variant == 5) t.fineDetuneCurve[8] = 0x800000;
        rejected(t, input, guards);
    }
    // Both sides of the interval require a fully saturated attenuation word.
    RawPitchFrame base, high;
    input.coarse[1] = 92;
    input.transposeWord = 65536;
    check(prepareRawPitch(table, input, base) && prepareHighFine(table, input, guards, high) &&
              base.attenuation[1] == 0x7fffff && high.attenuation[1] != 0x7fffff,
          "authored boundary isolates unsaturated high-fine attenuation");
    rejected(table, input, guards);
    input = validInput; input.note = 127;
    check(prepareRawPitch(table, input, base) && base.attenuation[1] != 0x7fffff,
          "authored upper note reaches unsaturated base attenuation");
    rejected(table, input, guards);
}
}
int main() {
    using namespace virion::ti2;
    highFineIntervalChecks();
    auto t = authored();
    ClassicBasePitchInputs input;
    double ratio = 0;
    for (unsigned source = 0; source < 2; ++source) {
        input = {};
        for (unsigned note = 0; note < 128; ++note) {
            input.note = note;
            check(classicBasePitchRatio(t, input, source, ratio) && ratio == 1,
                  "authored equal-tempered frontend has identity correction across MIDI bounds");
        }
        input = {};
        for (unsigned coarse = 0; coarse < 128; ++coarse) {
            input.coarse = coarse;
            const auto expected = std::exp2((int(std::clamp(coarse, 16u, 112u)) - int(coarse)) / 12.0);
            check(classicBasePitchRatio(t, input, source, ratio) && ratio == expected,
                  "raw coarse endpoint clamp corrects legacy unclamped base");
        }
    }
    input = {}; input.coarse = 65;
    t.classicCoarseTune[1] += 32;
    check(classicBasePitchRatio(t, input, 0, ratio) && ratio > 1,
          "authored local table perturbation must affect source pitch");
    const auto before = ratio;
    t.advancedPitchOffset = std::numeric_limits<int32_t>::min();
    t.fineDetuneCurve.fill(std::numeric_limits<int32_t>::min());
    check(classicBasePitchRatio(t, input, 0, ratio) && ratio == before,
          "unconsumed fine and advanced converter fields cannot gate selected source");
    // Caller applies correction multiplicatively: arbitrary existing continuous
    // offset ratios survive across zero and the historical fine=0 boundary.
    for (double cents : {-0.001, 0.0, 0.001, 37.5, 100.0}) {
        const auto base = 440.0 * ratio;
        const auto shifted = (440.0 * std::exp2(cents / 1200.0)) * ratio;
        check(std::abs(1200 * std::log2(shifted / base) - cents) < 1e-10,
              "multiplication preserves existing continuous fine and offset units");
    }
    const auto rejected = [&](const OscillatorTables& table, ClassicBasePitchInputs value, unsigned source) {
        double unchanged = 7;
        check(!classicBasePitchRatio(table, value, source, unchanged) && unchanged == 7,
              "invalid request must preserve output");
    };
    for (unsigned member = 0; member < 4; ++member) {
        auto bad = input;
        if (member == 0) bad.note = 128;
        if (member == 1) bad.coarse = 128;
        if (member == 2) bad.keyfollow = 128;
        if (member == 3) bad.transpose = 128;
        rejected(t, bad, 0);
    }
    rejected(t, input, 2);
    for (auto word : {std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()}) {
        auto bad = input; bad.allocationWord = word; rejected(t, bad, 0);
        auto table = t; table.classicProfile[1] = word; rejected(table, input, 0);
        table = t; table.noteScaleExtended[0] = word; rejected(table, input, 0);
        table = t; table.classicCoarseTune[1] = word; rejected(table, input, 0);
    }
    auto unsupported = t; unsupported.classicProfile[1] = 0x7fffff;
    input = {}; input.note = 127; input.transpose = 127;
    rejected(unsupported, input, 0);
    // Extreme supported words exercise intermediates under sanitizers.
    t = authored(); t.classicProfile[2] = 0x7fffff;
    for (auto allocation : {-0x800000, 0, 0x7fffff}) {
        input = {}; input.allocationWord = allocation;
        check(classicBasePitchRatio(t, input, 0, ratio) && std::isfinite(ratio) && ratio > 0,
              "supported extreme drift remains finite and positive");
    }
    std::cout << "classic source-local base pitch checks passed\n";
}
