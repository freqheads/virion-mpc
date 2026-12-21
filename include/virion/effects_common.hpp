#pragma once
#include "dsp.hpp"
#include <dsp_lab/runtime_delay.hpp>
namespace virion {
struct Stereo { double left = 0.0, right = 0.0; };
// Double, linear interpolation, read-before-write, 1e-20 denormal cutoff.
// Capacity and delay modulation remain owned by each Virion effect.
using DelayLine = dsp_lab::runtime::DelayLine<double>;
} // namespace virion
