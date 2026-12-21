#pragma once
#include <algorithm>
#include <cmath>
namespace virion {
// Native presets retain TI's 0..127 coordinate, whose pure saw point is 64.
inline double classicShapeSample(double shape, double spectral, double saw, double pulse) noexcept {
    const double raw=std::clamp(shape,0.0,1.0)*127;
    if(raw==0)return spectral;
    if(std::abs(raw-64)<1e-5)return saw;
    if(raw==127)return pulse;
    return raw<=64?spectral+(raw/64)*(saw-spectral):saw+((raw-64)/63)*(pulse-saw);
}
}
