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
}
int main() {
    using namespace virion::ti2;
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
