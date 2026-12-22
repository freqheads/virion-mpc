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
struct AnalogResponseSetup {
    std::array<std::array<double,4>,4> advanceTwice{};
    std::array<double,4> inject{},advancedInput{};
    double shaper=0,onePoleGain=0;
};
inline AnalogResponseSetup prepareAnalogResponse(const virion::ti2::AnalogCoefficients& c) {
    constexpr double unit=8388608.0;
    const double retain=c.retain/unit,feedback=c.feedback/unit;
    const double coupling=c.coupling/unit,g=c.g/unit;
    AnalogResponseSetup setup;
    setup.shaper=c.drive/128.0;
    setup.onePoleGain=c.onePoleGain/unit;
    std::array<std::array<double,4>,4> advance{};
    advance[0]={retain,0,0,-feedback};setup.inject[0]=c.input/unit;
    for(unsigned row=1;row<4;++row) {
        const double previous=row==1?coupling*setup.shaper:g;
        for(unsigned column=0;column<4;++column)advance[row][column]=previous*advance[row-1][column];
        advance[row][row]+=retain;setup.inject[row]=previous*setup.inject[row-1];
    }
    for(unsigned row=0;row<4;++row) {
        double advancedInput=0;
        for(unsigned inner=0;inner<4;++inner)advancedInput+=advance[row][inner]*setup.inject[inner];
        setup.advancedInput[row]=advancedInput;
        for(unsigned column=0;column<4;++column) {
            double twice=0;
            for(unsigned inner=0;inner<4;++inner)twice+=advance[row][inner]*advance[inner][column];
            setup.advanceTwice[row][column]=twice;
        }
    }
    return setup;
}
inline double analogResponse(const AnalogResponseSetup& setup,unsigned poles,Complex delay) {
    // After two substeps: s[n]=A²s[n-1]+B*x[n]+
    // A*B*(x[n]+x[n-1])/2. Solve directly on the unit circle.
    std::array<std::array<Complex,4>,4> system{};
    std::array<Complex,4> right{};
    for(unsigned row=0;row<4;++row) {
        right[row]=setup.inject[row]+.5*(1.0+delay)*setup.advancedInput[row];
        for(unsigned column=0;column<4;++column)
            system[row][column]=(row==column?1.0:0.0)-delay*setup.advanceTwice[row][column];
    }
    for(unsigned column=0;column<4;++column) {
        unsigned pivot=column;
        for(unsigned row=column+1;row<4;++row)if(std::abs(system[row][column])>std::abs(system[pivot][column]))pivot=row;
        if(std::abs(system[pivot][column])<1e-24)return setup.inject[0]==0?0:responseLimit;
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
    return finiteMagnitude(poles==1?state[0]*setup.shaper*setup.onePoleGain:state[poles-1]);
}
} // namespace filter_detail

// A configured native filter's coefficient response, excluding per-sample
// word rounding/saturation. Clean Q22 sections use their exact transfer;
// analog modes show the nominal small-signal ladder, without voice dither.
// Generic SVF callers continue to use response() and its Hz/Q controls.
// Snapshot the coefficients once, then evaluate each frequency independently.
class ConfiguredFilterResponse {
public:
    ConfiguredFilterResponse(const virion::Filter& filter,virion::FilterMode mode,double rate)
        : mode_(mode),rate_(rate) {
        if(virion::analogFilterMode(mode))analog_=filter_detail::prepareAnalogResponse(filter.analogCoefficients());
        else if(mode!=virion::FilterMode::bypass)recovered_=filter.recoveredCoefficients(coefficients_);
    }
    double operator()(double frequency) const {
        if(mode_==virion::FilterMode::bypass)return 1;
        if(!std::isfinite(rate_)||rate_<=0||!std::isfinite(frequency)||frequency<0||frequency>rate_*.5)return 0;
        const auto delay=std::polar(1.0,-2*virion::pi*frequency/rate_);
        if(virion::analogFilterMode(mode_))
            return filter_detail::analogResponse(analog_,unsigned(mode_)-unsigned(virion::FilterMode::analog1)+1,delay);
        return recovered_?filter_detail::cleanResponse(coefficients_,delay):0;
    }
private:
    virion::FilterMode mode_;
    double rate_;
    filter_detail::AnalogResponseSetup analog_{};
    std::array<int32_t,10> coefficients_{};
    bool recovered_=false;
};

inline double configuredResponse(const virion::Filter& filter,virion::FilterMode mode,double frequency,double rate) {
    return ConfiguredFilterResponse(filter,mode,rate)(frequency);
}
} // namespace virion_visual
