#pragma once
#include "Visuals.hpp"

namespace virion_visual {
namespace filter_plot {
using filter_detail::Complex;

// One offline-sampled quarter cycle supplies both components of the
// frequency basis. Cubic interpolation keeps the very low cutoff region
// accurate without a large cutoff × resonance × routing atlas.
inline constexpr auto quarterSine=[] {
    std::array<double,2049> values{};
    for(size_t i=0;i<values.size();++i) {
        const double x=(virion::pi*.5)*double(i)/(values.size()-1);
        double term=x,sum=x;
        for(int k=1;k<=11;++k) {
            term*=-x*x/(2*k*(2*k+1));
            sum+=term;
        }
        values[i]=sum;
    }
    values.back()=1;
    return values;
}();

inline Complex halfDelay(double normalizedFrequency) {
    constexpr int end=int(quarterSine.size())-1;
    const double coordinate=std::clamp(normalizedFrequency*2,0.,1.)*end;
    const auto sine=[](double position) {
        constexpr int end=int(quarterSine.size())-1;
        const int i=std::min(int(position),end-1);
        const double t=position-i;
        const double y0=quarterSine[size_t(i)],y1=quarterSine[size_t(i+1)];
        const double m0=.5*(y1-(i?quarterSine[size_t(i-1)]:-y1));
        const double m1=.5*((i+1==end?y0:quarterSine[size_t(i+2)])-y0);
        return y0+t*(m0+t*((3*(y1-y0)-2*m0-m1)+t*(2*(y0-y1)+m0+m1)));
    };
    return {sine(end-coordinate),-sine(coordinate)};
}

struct Basis {
    Complex half,delay,delaySquared;
    double warped=0;
};
inline Basis basisAt(double hz,double rate) {
    const auto half=halfDelay(hz/rate);
    const auto delay=half*half;
    return {half,delay,delay*delay,-half.imag()/half.real()};
}

class Axis {
public:
    void updateRate(double rate) {
        if(rate==rate_)return;
        rate_=rate;
        for(size_t point=0;point<bins_.size();++point)
            bins_[point]=at(double(point)/filterPoints);
    }
    const Basis& atBin(int point) const {return bins_[size_t(point)];}
    Basis at(double position) const {return basisAt(filterResponseFrequencyAt(position,rate_),rate_);}
private:
    std::array<Basis,filterPoints+1> bins_{};
    double rate_=0;
};

// Combine the sampled frequency basis with the actual settled filter
// coefficients. No voice impulse, trigonometric sweep or linear solve runs
// for a Cutoff/Res/drive edit. The basis is shared across both display filters.
class Response {
public:
    Response(const virion::Filter& filter,virion::FilterMode mode,double cutoff,double resonance,
             double rate,bool cascade,bool recovered)
        : mode_(mode),cascade_(cascade),recovered_(recovered) {
        if(recovered_ && virion::analogFilterMode(mode_)) {
            const auto& c=filter.analogCoefficients();
            constexpr double unit=8388608.;
            retain_=c.retain/unit;
            input_=c.input/unit;
            const double g=c.g/unit,shaper=c.drive/128.;
            const double coupling=(c.coupling/unit)*shaper;
            feedback_=(c.feedback/unit)*coupling*g*g;
            poles_=unsigned(mode)-unsigned(virion::FilterMode::analog1)+1;
            switch(poles_) {
                case 1:input_*=shaper*(c.onePoleGain/unit);break;
                case 2:input_*=coupling;break;
                case 3:input_*=coupling*g;break;
                case 4:input_*=coupling*g*g;break;
            }
        } else if(recovered_) {
            recovered_=filter.recoveredCoefficients(clean_);
        }
        if(!recovered_) {
            const auto half=halfDelay(std::clamp(cutoff,20.,rate*.45)/rate);
            inverseWarp_=half.real()/-half.imag();
            inverseQ_=1/std::clamp(resonance,.5,10.);
        }
    }
    double operator()(const Basis& basis) const {
        using virion::FilterMode;
        if(mode_==FilterMode::bypass)return 1;
        if(virion::analogFilterMode(mode_))return recovered_?ladder(basis):0;
        if(recovered_) {
            Complex result=1;
            for(unsigned i=0;i<10;i+=5) {
                const auto numerator=double(clean_[i])+double(clean_[i+1])*basis.delay+
                    double(clean_[i+2])*basis.delaySquared;
                const auto denominator=4194304.-double(clean_[i+3])*basis.delay-
                    double(clean_[i+4])*basis.delaySquared;
                if(denominator==Complex{})return numerator==Complex{}?0:filter_detail::responseLimit;
                result*=numerator/denominator;
            }
            return filter_detail::finiteMagnitude(result);
        }
        const double r=basis.warped*inverseWarp_;
        const double square=r*r,real=1-square,imaginary=inverseQ_*r;
        double gain=1;
        if(mode_==FilterMode::highpass12 || mode_==FilterMode::highpass24)gain=square;
        else if(mode_==FilterMode::bandpass)gain=imaginary;
        else if(mode_==FilterMode::notch)gain=real;
        const double power=gain*gain/(real*real+imaginary*imaginary);
        return cascade_ || mode_==FilterMode::lowpass24 || mode_==FilterMode::highpass24?power:std::sqrt(power);
    }
private:
    double ladder(const Basis& basis) const {
        // Each sequential substep has transfer K(1-rz)^(4-p) /
        // ((1-rz)^4 + fz), where z is the substep delay and p the tap.
        // Split its even and odd impulse samples using H(w) and H(-w).
        // The odd phase receives the midpoint of current and previous input.
        const auto substep=[&](Complex w) {
            const auto a=1.-retain_*w;
            const auto square=a*a;
            const auto denominator=square*square+feedback_*w;
            if(std::abs(denominator)<1e-24)return Complex(input_==0?0:filter_detail::responseLimit);
            switch(poles_) {
                case 1:return input_*square*a/denominator;
                case 2:return input_*square/denominator;
                case 3:return input_*a/denominator;
                default:return input_/denominator;
            }
        };
        const auto positive=substep(basis.half),negative=substep(-basis.half);
        // (1+w²)/(2w) is Re(w) on the unit circle.
        const double midpoint=basis.half.real();
        return filter_detail::finiteMagnitude(.5*((1+midpoint)*positive+(1-midpoint)*negative));
    }
    virion::FilterMode mode_;
    bool cascade_,recovered_;
    std::array<int32_t,10> clean_{};
    unsigned poles_=0;
    double retain_=0,input_=0,feedback_=0,inverseWarp_=0,inverseQ_=0;
};

} // namespace filter_plot
} // namespace virion_visual
