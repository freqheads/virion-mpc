#pragma once
#include "dsp.hpp"
#include <dsp_lab/runtime_delay.hpp>
namespace virion {
struct Stereo { double left = 0.0, right = 0.0; };
// Double, linear interpolation, read-before-write, 1e-20 denormal cutoff.
// Capacity and delay modulation remain owned by each Virion effect.
using DelayLine = dsp_lab::runtime::DelayLine<double,double,dsp_lab::runtime::DelayReset::logical>;

enum class EffectModule : unsigned {
    character, equalizer, distortion, filterBank, chorus, phaser, delay, reverb, atomizer, count
};
// Instrumentation is compiled only into focused wet-work contract tests.
struct EffectWork {
#ifdef VIRION_EFFECTS_TEST_COUNTERS
    std::array<std::uint64_t,static_cast<unsigned>(EffectModule::count)> wetWork{};
    void recordWetWork(EffectModule module) { ++wetWork[static_cast<unsigned>(module)]; }
#else
    void recordWetWork(EffectModule) {}
#endif
};
} // namespace virion
