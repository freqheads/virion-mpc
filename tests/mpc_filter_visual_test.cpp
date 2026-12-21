#include "../include/virion/engine.hpp"
#include "../mpc/Virion/src/Visuals.hpp"
#include <iostream>
#include <fstream>
#include <memory>
#include <cstdlib>

namespace {
void check(bool value,const char* text){if(!value){std::cerr<<"FAIL: "<<text<<'\n';std::exit(1);}}
double idealImpulse(const std::array<int32_t,10>& c,double frequency,double rate,unsigned frames=262144) {
    std::array<double,2> input{},first{},output{};
    const auto rotation=std::polar(1.0,-2*virion::pi*frequency/rate);
    std::complex<double> phase=1,sum=0;
    for(unsigned n=0;n<frames;++n) {
        const double x=n==0?1:0;
        const double middle=(c[0]*x+c[1]*input[0]+c[2]*input[1]+c[3]*first[0]+c[4]*first[1])/4194304.0;
        const double y=(c[5]*middle+c[6]*first[0]+c[7]*first[1]+c[8]*output[0]+c[9]*output[1])/4194304.0;
        input={x,input[0]};first={middle,first[0]};output={y,output[0]};
        sum+=y*phase;phase*=rotation;
    }
    return std::abs(sum);
}
double nativeImpulse(virion::Filter filter,virion::FilterMode mode,double frequency,double rate,double amplitude,unsigned frames=32768) {
    const auto rotation=std::polar(1.0,-2*virion::pi*frequency/rate);
    std::complex<double> phase=1,sum=0;
    for(unsigned n=0;n<frames;++n){sum+=filter.process(n==0?amplitude:0,mode)*phase/amplitude;phase*=rotation;}
    return std::abs(sum);
}
std::array<int32_t,10> resonantLowpass(double frequency,double q,double rate) {
    const double angle=2*virion::pi*frequency/rate,alpha=std::sin(angle)/(2*q),scale=4194304.0/(1+alpha);
    return {int32_t(std::llround((1-std::cos(angle))*.5*scale)),int32_t(std::llround((1-std::cos(angle))*scale)),int32_t(std::llround((1-std::cos(angle))*.5*scale)),
        int32_t(std::llround(2*std::cos(angle)*scale)),int32_t(std::llround(-(1-alpha)*scale)),4194304,0,0,0,0};
}
double analogLinearImpulse(const virion::ti2::AnalogCoefficients& c,unsigned poles,double frequency,double rate) {
    // Independent time recurrence of the existing shaper's zero-level slope.
    // No matrix or frequency-domain algebra from the display is reused.
    std::array<double,5> state{};
    const auto step=[&](double x) {
        state[1]=(c.input*x-c.feedback*state[4]+c.retain*state[1])/8388608.0;
        const double shaped=state[1]*(c.drive/128.0);
        state[2]=(c.retain*state[2]+c.coupling*shaped)/8388608.0;
        state[3]=(c.retain*state[3]+c.g*state[2])/8388608.0;
        state[4]=(c.retain*state[4]+c.g*state[3])/8388608.0;
        return poles==1?shaped*(c.onePoleGain/8388608.0):state[poles];
    };
    const auto rotation=std::polar(1.0,-2*virion::pi*frequency/rate);
    std::complex<double> phase=1,sum=0;
    for(unsigned n=0;n<65536;++n) {
        const double x=n==0?1:0;
        step((x+state[0])*.5);const double y=step(x);state[0]=x;
        sum+=y*phase;phase*=rotation;
    }
    return std::abs(sum);
}
void configuredResponses(const virion::ti2::FilterTables* tables=nullptr) {
    using namespace virion;
    for(const double rate:{44100.,48000.}) {
        const auto coefficients=resonantLowpass(20,10,rate);
        Filter filter;filter.configureTI2(coefficients);
        for(const double frequency:{20.,20.4,27.,80.,1000.}) {
            const double expected=idealImpulse(coefficients,frequency,rate);
            const double shown=virion_visual::configuredResponse(filter,FilterMode::lowpass12,frequency,rate);
            check(std::abs(shown-expected)<2e-7*std::max(1.0,expected),"direct native clean response matches independent long time recurrence at low cutoff/high Q");
        }
        const double position=20*32768/rate;const unsigned bin=unsigned(position);const double fraction=position-bin;
        const auto complexAt=[&](double frequency) {
            const auto z=std::polar(1.0,-2*pi*frequency/rate);
            return (double(coefficients[0])+double(coefficients[1])*z+double(coefficients[2])*z*z)/
                (4194304.0-double(coefficients[3])*z-double(coefficients[4])*z*z);
        };
        const double chord=std::abs(complexAt(bin*rate/32768)*(1-fraction)+complexAt((bin+1)*rate/32768)*fraction);
        check(20*std::log10(virion_visual::configuredResponse(filter,FilterMode::lowpass12,20,rate)/chord)>1,"native peak display does not inherit the old FFT-bin chord attenuation");
        auto untouched=filter;
        for(unsigned n=0;n<256;++n) {
            (void)virion_visual::configuredResponse(filter,FilterMode::lowpass12,20+n,rate);
            check(filter.process(n==0?.25:0,FilterMode::lowpass12)==untouched.process(n==0?.25:0,FilterMode::lowpass12),"clean response analysis never advances native audio state");
        }
        check(virion_visual::configuredResponse(filter,FilterMode::bypass,1000,rate)==1,"configured bypass response is exactly unity");
        check(virion_visual::configuredResponse(filter,FilterMode::lowpass12,rate,rate)==0,"native response does not extrapolate above Nyquist");
        for(const int drive:{128,256,384})for(const int feedback:{0,524288})for(unsigned poles=1;poles<=4;++poles) {
            ti2::AnalogCoefficients c;c.g=c.input=c.coupling=2097152;c.retain=6291456;c.feedback=feedback;c.drive=drive;c.onePoleGain=6291456;
            const auto mode=FilterMode(unsigned(FilterMode::analog1)+poles-1);
            Filter analog;analog.configureAnalog(c);
            for(const double frequency:{20.,500.,5000.}) {
                const double shown=virion_visual::configuredResponse(analog,mode,frequency,rate);
                const double expected=analogLinearImpulse(c,poles,frequency,rate);
                check(std::abs(shown-expected)<1e-9*std::max(1.0,expected),"analog response matches independent two-substep linearized time recurrence and pole gain");
            }
            auto reference=analog;
            for(unsigned n=0;n<128;++n) {
                (void)virion_visual::configuredResponse(analog,mode,80+n,rate);
                check(analog.process(n==0?.01:0,mode)==reference.process(n==0?.01:0,mode),"analog response analysis never advances ladder/dither state");
            }
            if(drive==256 && feedback==0) {
                Filter clean;clean.configureAnalog(c);
                const double shown=virion_visual::configuredResponse(clean,mode,500,rate);
                const double actual=nativeImpulse(clean,mode,500,rate,1./64);
                check(std::abs(shown-actual)<.03*std::max(1.0,shown),"small finite-level native analog impulse agrees within its rounding/nonlinearity bound");
            }
        }
        ti2::AnalogCoefficients critical;critical.g=critical.input=critical.coupling=4194304;critical.retain=4194304;critical.feedback=8388607;critical.drive=8388607;
        Filter near;near.configureAnalog(critical);
        for(unsigned poles=1;poles<=4;++poles)for(const double frequency:{0.,20.,1000.,rate*.5}) {
            const double shown=virion_visual::configuredResponse(near,FilterMode(unsigned(FilterMode::analog1)+poles-1),frequency,rate);
            check(std::isfinite(shown) && shown>=0 && shown<=1e12,"near-resonant or unstable small-signal display values remain finite and bounded");
        }
        if(tables) {
            for(unsigned mode=0;mode<=10;++mode)for(const double cutoff:{20.,80.,1200.,20480.})for(const double q:{.5,10.})for(const unsigned drive:{0u,64u,127u}) {
                Filter native;configureTI2FilterModel(native,*tables,cutoff,q,FilterMode(mode),mode==0,rate,drive);
                for(const double frequency:{20.,80.,1200.,18000.}) {
                    const double shown=virion_visual::configuredResponse(native,FilterMode(mode),frequency,rate);
                    check(std::isfinite(shown) && shown>=0 && shown<=1e12,"actual-resource static filter sweep remains finite at both rates and all modes/drive/cutoff/Q endpoints");
                }
            }
            for(const auto mode:{FilterMode::lowpass12,FilterMode::lowpass24,FilterMode::highpass12,FilterMode::highpass24,FilterMode::bandpass,FilterMode::notch})for(const bool serial6:{false,true}) {
                Filter native;configureTI2FilterModel(native,*tables,1200,.707,mode,serial6,rate,64);
                for(const double frequency:{100.,1000.,4000.}) {
                    const double shown=virion_visual::configuredResponse(native,mode,frequency,rate);
                    const double actual=nativeImpulse(native,mode,frequency,rate,.5);
                    check(std::abs(shown-actual)<.005*std::max(1.0,shown),"actual recovered clean-filter impulse agrees with coefficient response above its quantization floor");
                }
            }
            for(unsigned poles=1;poles<=4;++poles) {
                const auto mode=FilterMode(unsigned(FilterMode::analog1)+poles-1);
                Filter native;configureTI2FilterModel(native,*tables,1200,.5,mode,false,rate,64);
                for(const double frequency:{80.,1000.,4000.}) {
                    const double shown=virion_visual::configuredResponse(native,mode,frequency,rate);
                    const double expected=analogLinearImpulse(native.analogCoefficients(),poles,frequency,rate);
                    check(std::abs(shown-expected)<1e-7*std::max(1.0,expected),"actual analog coefficients match independent small-signal state impulse at each pole tap");
                }
            }
        }
    }
}
}

int main(int argc,char** argv) {
    configuredResponses();
    if(argc==2) {
        std::ifstream input(argv[1]);auto tables=std::make_unique<virion::ti2::FilterTables>();
        check(virion::ti2::loadFilterTables(input,*tables) && tables->hasAnalog,"actual filter response resource loads");
        configuredResponses(tables.get());
    }
    // Compare the display transfer function with the actual native DSP impulse
    // response, independently of its analytic formula and UI encoding.
    for(const double rate:{44100.,48000.})for(int mode=0;mode<=6;++mode)
    for(const double cutoff:{80.,1200.,16000.})for(const double q:{.5,.707,3.,10.}) {
        virion::Filter filter;filter.configure(cutoff,q,rate);
        std::array<std::complex<double>,4> sum{},phase{},rotation{};
        constexpr std::array<double,4> frequencies{80,800,8000,18000};
        for(size_t f=0;f<frequencies.size();++f){phase[f]=1;rotation[f]=std::polar(1.,-2*virion::pi*frequencies[f]/rate);}
        for(int sample=0;sample<65536;++sample) {
            const double value=filter.process(sample==0?1.:0.,virion::FilterMode(mode));
            for(size_t f=0;f<frequencies.size();++f){sum[f]+=value*phase[f];phase[f]*=rotation[f];}
        }
        for(size_t f=0;f<frequencies.size();++f) {
            const double actual=std::abs(sum[f]);
            const double shown=virion_visual::response(virion::FilterMode(mode),cutoff,q,frequencies[f],rate);
            if(std::abs(actual-shown)>2e-6*std::max(1.,actual)) {
                std::cerr<<"FAIL: filter plot/DSP mismatch: "<<mode<<" cutoff "<<cutoff<<" Q "<<q<<" frequency "<<frequencies[f]<<" shown "<<shown<<" actual "<<actual<<'\n';return 1;
            }
        }
    }
    for(int mode=7;mode<=10;++mode)if(virion_visual::response(virion::FilterMode(mode),1000,1,1000,48000)!=0)return 2;
    const double peak=20*std::log10(virion_visual::response(virion::FilterMode::lowpass24,1000,10,1000,48000));
    if(peak>virion_visual::filterDbMax || peak<39)return 3;
    std::cout<<"PASS: generic and native coefficient responses, low-cutoff resonant peaks, analog small-signal taps, state isolation and finite display bounds at 44.1/48 kHz\n";
}
