#include "../include/virion/native_output_rate.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <limits>
#include <vector>
static void check(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(1);}}
struct Source {
    uint64_t frames=0;double frequency=440;bool on=true;
    void operator()(float* l,float* r,size_t n){for(size_t i=0;i<n;++i){l[i]=on?float(std::sin(6.283185307179586*frequency*double(frames)/48000)):0;r[i]=-l[i];++frames;}}
};
using ClockMode=virion::NativeOutputRate::ClockMode;
static std::vector<float> run(double rate,size_t block,double frequency=440,
                              ClockMode mode=ClockMode::platformDefault,size_t frames=0) {
    auto adapter=std::make_unique<virion::NativeOutputRate>();adapter->prepare(rate,true,mode);Source source;source.frequency=frequency;
    if(!frames)frames=size_t(rate);
    std::vector<float> l(frames),r(frames);
    for(size_t i=0;i<frames;) {const size_t n=std::min(block,frames-i);adapter->render(l.data()+i,r.data()+i,n,source);i+=n;}
    check(source.frames==uint64_t(std::ceil(static_cast<long double>(frames)*48000/rate)),"native input count follows the absolute event ceiling");
    for(size_t i=0;i<frames;++i) {
        check(l[i]==-r[i],"stereo channels remain aligned");
    }
    return l;
}
static void clockChecks() {
    for(const double rate:{8000.,11025.,16000.,22050.,32000.,44100.,44101.,47999.,48000.,48001.,88200.,96000.,176400.,191999.,192000.}) {
        const auto a=run(rate,256,440,ClockMode::integerIfIntegral,4096);
        check(a==run(rate,37,440,ClockMode::integerIfIntegral,4096)&&
              a==run(rate,1,440,ClockMode::integerIfIntegral,4096),"integer output is invariant to block partitioning");
#if defined(__aarch64__) && LDBL_MANT_DIG > 64
        check(a==run(rate,256,440,ClockMode::platformDefault,4096),"binary128 AArch64 defaults to integer mapping");
#else
        check(run(rate,256,440,ClockMode::legacy,4096)==run(rate,256,440,ClockMode::platformDefault,4096),"other platform defaults retain legacy mapping");
#endif
        auto converter=std::make_unique<virion::NativeOutputRate>();converter->prepare(rate,true,ClockMode::integerIfIntegral);
        dsp_lab::runtime::IntegerRateFrameMapper mapper;check(mapper.configure(uint32_t(rate),48000),"integral test rate configures");
        Source source;std::array<float,257> l{},r{};
        uint64_t host=0;
        for(const size_t segment:{size_t(1),size_t(37),size_t(147),size_t(256),size_t(257),size_t(13),size_t(211)}) {
            converter->render(l.data(),r.data(),segment,source);host+=segment;
            uint64_t expected=0;check(mapper.ceil(host,expected),"operable event boundary is representable");
            check(source.frames==expected&&converter->nativeFrames()==expected,"event ceiling and source cadence remain exact");
            source.on=!source.on;source.frequency+=113;
        }
        const auto before=converter->nativeFrames();converter->clearHistory();
        check(converter->nativeFrames()==before,"history clearing does not reset the native clock");
        converter->reset();source={};converter->render(l.data(),r.data(),257,source);
        for(size_t i=0;i<257;++i)check(l[i]==a[i],"integer reset clears history and both clocks");
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        converter->render(l.data(),r.data(),257,source);
        allocation_probe::trackAllocations=false;
        check(allocation_probe::allocations==0,"integer output mapping does not allocate");
    }
    for(const double rate:{8000.25,44100.5,191999.5}) {
        check(run(rate,37,440,ClockMode::integerIfIntegral,4096)==run(rate,37,440,ClockMode::legacy,4096),"nonintegral rates retain the exact legacy fallback");
    }
    // The mapper rejects unrepresentable output before mutation. The adapter
    // keeps the legacy expression on such failures; a uint64 clock wrap is not
    // made into a supported audio lifetime by this optimization.
    dsp_lab::runtime::IntegerRateFrameMapper mapper;mapper.configure(8000,48000);
    uint64_t target=123;check(!mapper.ceil(std::numeric_limits<uint64_t>::max(),target)&&target==123,"target overflow leaves its output unchanged");
    dsp_lab::runtime::FrameLocation location{123,.5};
    check(!mapper.locate(std::numeric_limits<uint64_t>::max(),0,location)&&location.frame==123&&location.fraction==.5,"coordinate overflow leaves its output unchanged");
    mapper.configure(44100,48000);check(mapper.locate(0,120,location)&&location.frame==-131&&location.fraction==57./147.,"negative preroll uses floor and a positive fraction");
#if LDBL_MANT_DIG == 53
    const uint64_t enormous=35184372089299ULL;mapper.ceil(enormous,target);
    const auto rounded=uint64_t(std::ceil(static_cast<long double>(enormous)*48000/44100.));
    check(target==38295915199238ULL&&rounded==38295915199237ULL,"retain the huge-clock legacy counterexample rather than claim universal bit parity");
#endif
}
static void reprepareChecks() {
    auto reused=std::make_unique<virion::NativeOutputRate>();
    for(const auto mode:{ClockMode::integerIfIntegral,ClockMode::legacy,ClockMode::platformDefault}) {
        for(const double rate:{44100.,48000.,47999.,96000.,44100.5,22050.,192000.,11025.}) {
            reused->prepare(rate,true,mode);Source source;
            const auto expected=run(rate,37,440,mode,4096);
            std::array<float,4096> l{},r{};
            reused->render(l.data(),r.data(),l.size(),source);
            for(size_t i=0;i<l.size();++i)
                check(l[i]==expected[i],"reprepare replaces the complete rate/clock coefficient configuration");
            reused->clearHistory();reused->reset();source={};
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            reused->render(l.data(),r.data(),l.size(),source);
            allocation_probe::trackAllocations=false;
            check(allocation_probe::allocations==0,"prepared coefficient reuse and reset do not allocate");
            for(size_t i=0;i<l.size();++i)
                check(l[i]==expected[i],"reset retains only the correct prepared coefficient configuration");
        }
    }
}
int main(){
    clockChecks();reprepareChecks();
    for(const double rate:{8000.,44100.,48000.,96000.,192000.}) {
        const auto a=run(rate,256),b=run(rate,37),c=run(rate,1);
        check(a==b&&a==c,"output must be invariant to block partitioning");
        double error=0,signal=0;const int latency=rate==48000?0:int(std::ceil(130*rate/48000));
        for(size_t i=1024;i<a.size();++i){const double expected=std::sin(6.283185307179586*440*(double(i)-latency)/rate);error+=(a[i]-expected)*(a[i]-expected);signal+=expected*expected;}
        check(error/signal<1e-6,"passband pitch, gain and declared delay must agree");
    }
    const auto high=run(44100,256,20000);double highPower=0;for(size_t i=2048;i<high.size();++i)highPower+=high[i]*high[i];
    check(std::abs(highPower/(high.size()-2048)-.5)<.002,"20 kHz passband must remain within .02 dB");
    const auto rejected=run(44100,256,23000);double power=0;for(size_t i=2048;i<rejected.size();++i)power+=rejected[i]*rejected[i];
    check(power/(rejected.size()-2048)<1e-7,"23 kHz must be suppressed before 44.1 kHz downsampling");
    auto adapter=std::make_unique<virion::NativeOutputRate>();adapter->prepare(44100,true);Source source;source.on=false;
    std::array<float,1024> l{},r{};
    adapter->render(l.data(),r.data(),147,source);check(source.frames==160,"MIDI boundary 147 maps exactly to native frame 160");source.on=true;
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;adapter->render(l.data()+147,r.data()+147,877,source);allocation_probe::trackAllocations=false;const auto allocations=allocation_probe::allocations;
    check(allocations==0,"rate conversion must not allocate");
    adapter->reset();source={};adapter->render(l.data(),r.data(),1024,source);const auto fresh=run(44100,256);
    for(size_t i=0;i<1024;++i)check(l[i]==fresh[i],"reset must clear all sample history and clock state");
    adapter->prepare(44100,false);source={};adapter->render(l.data(),r.data(),1024,source);check(source.frames==1024&&adapter->latency()==0,"legacy host-rate path stays direct");
    std::cout<<"Native output rate: legacy/integer clocks, block/event cadence, fallback, passband, reset and allocation checks pass\n";
}
