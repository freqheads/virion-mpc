#include "virion/ti2_classic_cycle.hpp"
#include "allocation_probe.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <utility>

namespace {
void check(bool value, const char* message) {
    if (!value) { std::cerr << message << '\n'; std::exit(1); }
}
bool same(const virion::ti2::ClassicSource1CycleAdvance& a,
          const virion::ti2::ClassicSource1CycleAdvance& b) {
    return a.schedulerDeltaWord == b.schedulerDeltaWord &&
           a.sourceUpdatesPerCycle == b.sourceUpdatesPerCycle &&
           a.cyclesPerOutputSample == b.cyclesPerOutputSample;
}
// Authored integers only. No firmware, captured tables or source vectors.
void discreteCycles() {
    using namespace virion::ti2;
    constexpr int64_t half = int64_t{1} << 23, unit = int64_t{1} << 24;
    const auto profile = classicSource1Coupled48kProfile();
    for (const auto shape : {int32_t{2}, int32_t{0x234567}, int32_t{0x600000}, int32_t{0x7fffff}}) {
        for (const auto increment : {int32_t{32}, int32_t{1000}, int32_t{65535}, int32_t{65536}, int32_t{0x7fffff}}) {
            ClassicSource1CycleAdvance result;
            check(classicSource1CycleFromCoefficients(profile, shape, increment, result), "authored positive domain");
            int64_t coordinate = profile.waveformResetWord;
            uint32_t events = 0;
            do {
                coordinate += 2 * int64_t(increment);
                if (coordinate >= half) coordinate = profile.waveformResetWord;
                ++events;
                check(events <= 300000, "bounded authored orbit");
            } while (coordinate != profile.waveformResetWord);
            check(events == result.sourceUpdatesPerCycle, "independent discrete reset orbit equals closed cycle length");
            constexpr int64_t iterations = 200003;
            int64_t residual = 12345, count = 0;
            // Use the original full product and word transfer at every step,
            // rather than substituting the helper's scheduler delta.
            for (int64_t i = 0; i < iterations; ++i) {
                int64_t accumulator = residual * unit + 2 * int64_t(profile.schedulerGainWord) * shape;
                if (accumulator >= half * unit) { accumulator += int64_t(profile.schedulerWrapWord) * unit; ++count; }
                residual = accumulator >> 24;
            }
            const int64_t expectedCount = (12345 + iterations * result.schedulerDeltaWord) / half;
            check(count == expectedCount, "full-product scheduler equals integer event count");
            const double finiteAdvance = 2.0 * double(count) / (double(iterations) * events);
            check(std::abs(finiteAdvance - result.cyclesPerOutputSample) <= 2.0 / (double(iterations) * events),
                  "finite counts bound the unfitted mean normalized advance");
        }
    }
    ClassicSource1CycleAdvance below, edge;
    check(classicSource1CycleFromCoefficients(profile, 0x600000, 65519, below) &&
          classicSource1CycleFromCoefficients(profile, 0x600000, 65520, edge) &&
          below.sourceUpdatesPerCycle == 129 && edge.sourceUpdatesPerCycle == 128,
          "ceil boundary distinguishes adjacent authored increments");
    const auto naive = [&](int32_t increment) {
        return 2.0 * double(edge.schedulerDeltaWord) / half * (2.0 * increment / unit);
    };
    check(below.cyclesPerOutputSample != naive(65519), "reset cycle rejects continuous modulo phase slope");
    check(std::abs(below.cyclesPerOutputSample / naive(65519) -
                   edge.cyclesPerOutputSample / naive(65520)) > 1e-4,
          "distinct reset periods cannot be replaced by one global correction factor");
}
void rejectedDomains() {
    using namespace virion::ti2;
    const ClassicSource1CycleAdvance sentinel{123, 456, 7.5};
    for (int32_t shape : {std::numeric_limits<int32_t>::min(), -1, 0, 1, 0x800000,
                          std::numeric_limits<int32_t>::max()}) {
        auto result = sentinel;
        check(!classicSource1CycleFromCoefficients(classicSource1Coupled48kProfile(), shape, 1000, result) && same(result, sentinel),
              "invalid scheduler operand preserves output");
    }
    for (int32_t increment : {std::numeric_limits<int32_t>::min(), -1, 0, 0x800000,
                              std::numeric_limits<int32_t>::max()}) {
        auto result = sentinel;
        check(!classicSource1CycleFromCoefficients(classicSource1Coupled48kProfile(), 0x600000, increment, result) && same(result, sentinel),
              "invalid waveform operand preserves output");
    }
    for (unsigned variant = 0; variant < 7; ++variant) {
        auto p = classicSource1Coupled48kProfile();
        if (variant == 0) p = {};
        if (variant == 1) p.sampleRate = 44100;
        if (variant == 2) p.innerSteps = 1;
        if (variant == 3) --p.schedulerGainWord;
        if (variant == 4) ++p.schedulerWrapWord;
        if (variant == 5) --p.waveformResetWord;
        if (variant == 6) ++p.rateCorrectionWord;
        auto result = sentinel;
        check(!classicSource1CycleFromCoefficients(p, 0x600000, 1000, result) && same(result, sentinel),
              "unproved renderer or coefficient profile rejected");
    }
}
void storedWordWrapper() {
    using namespace virion::ti2;
    OscillatorTables t;t.hasClassicPitch = true;
    // Authored constant table isolates wrapper units and rounding without
    // carrying any private resource content into a committed fixture.
    t.classicPitchPowers.fill(0x400000);
    t.classicPitchShape.fill(0x200000);
    ClassicSource1CycleAdvance wrapped, direct;
    check(classicSource1CycleFromCoefficients(classicSource1Coupled48kProfile(), 0x200000, 0x100000, direct), "authored direct coefficients");
    for (int32_t stored : {0xc000, 0xc001, 0x362d0, 0x70000, 0xd0000}) {
        check(classicSource1CycleFromStoredPitch(t, classicSource1Coupled48kProfile(), stored, wrapped) && same(wrapped, direct),
              "stored SOURCE word uses the existing pitch lookup and explicit rate profile");
    }
    const ClassicSource1CycleAdvance sentinel{123,456,7.5};
    for (int32_t stored : {std::numeric_limits<int32_t>::min(), -0x800000, 0, 0xbfff, 0x7fffff,
                           std::numeric_limits<int32_t>::max()}) {
        wrapped = sentinel;
        check(!classicSource1CycleFromStoredPitch(t, classicSource1Coupled48kProfile(), stored, wrapped) && same(wrapped, sentinel),
              "unsupported stored pitch leaves output intact without throwing");
    }
    for (unsigned variant = 0; variant < 4; ++variant) {
        auto bad = t;
        if (variant == 0) bad.hasClassicPitch = false;
        if (variant == 1) bad.classicPitchPowers.fill(0);
        if (variant == 2) bad.classicPitchShape.fill(0);
        if (variant == 3) bad.classicPitchShape.fill(0x800000);
        wrapped = sentinel;
        check(!classicSource1CycleFromStoredPitch(bad, classicSource1Coupled48kProfile(), 0x362d0, wrapped) && same(wrapped, sentinel),
              "malformed consumed table operand rejected");
    }
}
} // namespace
int main() {
    static_assert(noexcept(virion::ti2::classicSource1CycleFromCoefficients({},0,0,
        std::declval<virion::ti2::ClassicSource1CycleAdvance&>())));
    const auto before = allocation_probe::allocations;
    allocation_probe::trackAllocations = true;
    discreteCycles();rejectedDomains();storedWordWrapper();
    allocation_probe::trackAllocations = false;
    check(allocation_probe::allocations == before, "cycle helpers allocate nothing on valid or rejected paths");
    std::cout << "PASS: explicit SOURCE1 reset-cycle mean and guarded stored-word wrapper\n";
}
