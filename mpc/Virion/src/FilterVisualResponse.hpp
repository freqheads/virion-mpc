#pragma once
#include "../../../include/virion/dsp.hpp"
#include <complex>

namespace virion_visual {
namespace filter_detail {
using Complex=std::complex<double>;
constexpr double responseLimit=1e12;
inline double finiteMagnitude(Complex value) {
    const double magnitude=std::abs(value);
    return std::isfinite(magnitude)?std::min(magnitude,responseLimit):responseLimit;
}
inline double cleanResponse(const std::array<int32_t,10>& c,Complex delay) {
    const auto squared=delay*delay;
    Complex result=1;
    for(unsigned section=0;section<2;++section) {
        const unsigned offset=5*section;
        const auto numerator=double(c[offset])+double(c[offset+1])*delay+double(c[offset+2])*squared;
        const auto denominator=4194304.0-double(c[offset+3])*delay-double(c[offset+4])*squared;
        if(std::abs(denominator)==0)return std::abs(numerator)==0?0:responseLimit;
        result*=numerator/denominator;
    }
    return finiteMagnitude(result);
}
// Linearize the existing ladder's shaper at zero, ignoring word rounding,
// saturation and voice dither. The two substeps and midpoint input remain part
// of this response; it is not a finite-level distortion measurement.
inline double analogResponse(const virion::ti2::AnalogCoefficients& c,unsigned poles,Complex delay) {
    constexpr double unit=8388608.0;
    const double retain=c.retain/unit,input=c.input/unit,feedback=c.feedback/unit;
    const double coupling=c.coupling/unit,g=c.g/unit,shaper=c.drive/128.0;
    std::array<std::array<double,4>,4> advance{};
    std::array<double,4> inject{};
    advance[0]={retain,0,0,-feedback};inject[0]=input;
    for(unsigned row=1;row<4;++row) {
        const double previous=row==1?coupling*shaper:g;
        for(unsigned column=0;column<4;++column)advance[row][column]=previous*advance[row-1][column];
        advance[row][row]+=retain;inject[row]=previous*inject[row-1];
    }
    // After two substeps: s[n]=A²s[n-1]+B*x[n]+
    // A*B*(x[n]+x[n-1])/2. Solve directly on the unit circle.
    std::array<std::array<Complex,4>,4> system{};
    std::array<Complex,4> right{};
    for(unsigned row=0;row<4;++row) {
        double advancedInput=0;
        for(unsigned inner=0;inner<4;++inner)advancedInput+=advance[row][inner]*inject[inner];
        right[row]=inject[row]+.5*(1.0+delay)*advancedInput;
        for(unsigned column=0;column<4;++column) {
            double twice=0;
            for(unsigned inner=0;inner<4;++inner)twice+=advance[row][inner]*advance[inner][column];
            system[row][column]=(row==column?1.0:0.0)-delay*twice;
        }
    }
    for(unsigned column=0;column<4;++column) {
        unsigned pivot=column;
        for(unsigned row=column+1;row<4;++row)if(std::abs(system[row][column])>std::abs(system[pivot][column]))pivot=row;
        if(std::abs(system[pivot][column])<1e-24)return input==0?0:responseLimit;
        if(pivot!=column){std::swap(system[pivot],system[column]);std::swap(right[pivot],right[column]);}
        for(unsigned row=column+1;row<4;++row) {
            const auto amount=system[row][column]/system[column][column];
            for(unsigned entry=column+1;entry<4;++entry)system[row][entry]-=amount*system[column][entry];
            right[row]-=amount*right[column];
        }
    }
    std::array<Complex,4> state{};
    for(int row=3;row>=0;--row) {
        auto value=right[size_t(row)];
        for(unsigned column=unsigned(row)+1;column<4;++column)value-=system[size_t(row)][column]*state[column];
        state[size_t(row)]=value/system[size_t(row)][size_t(row)];
    }
    return finiteMagnitude(poles==1?state[0]*shaper*(c.onePoleGain/unit):state[poles-1]);
}
} // namespace filter_detail

// A configured native filter's coefficient response, excluding per-sample
// word rounding/saturation. Clean Q22 sections use their exact transfer;
// analog modes show the nominal small-signal ladder, without voice dither.
// Generic SVF callers continue to use response() and its Hz/Q controls.
inline double configuredResponse(const virion::Filter& filter,virion::FilterMode mode,double frequency,double rate) {
    if(mode==virion::FilterMode::bypass)return 1;
    if(!std::isfinite(rate)||rate<=0||!std::isfinite(frequency)||frequency<0||frequency>rate*.5)return 0;
    const auto delay=std::polar(1.0,-2*virion::pi*frequency/rate);
    if(virion::analogFilterMode(mode))return filter_detail::analogResponse(filter.analogCoefficients(),unsigned(mode)-unsigned(virion::FilterMode::analog1)+1,delay);
    std::array<int32_t,10> coefficients{};
    return filter.recoveredCoefficients(coefficients)?filter_detail::cleanResponse(coefficients,delay):0;
}
} // namespace virion_visual
