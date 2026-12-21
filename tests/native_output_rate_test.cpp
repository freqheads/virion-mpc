#include "../include/virion/native_output_rate.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>
static void check(bool value,const char* message){if(!value){std::cerr<<message<<'\n';std::exit(1);}}
struct Source {
    uint64_t frames=0;double frequency=440;bool on=true;
    void operator()(float* l,float* r,size_t n){for(size_t i=0;i<n;++i){l[i]=on?float(std::sin(6.283185307179586*frequency*double(frames)/48000)):0;r[i]=-l[i];++frames;}}
};
static std::vector<float> run(double rate,size_t block,double frequency=440) {
    auto adapter=std::make_unique<virion::NativeOutputRate>();adapter->prepare(rate,true);Source source;source.frequency=frequency;
    const size_t frames=size_t(rate);std::vector<float> l(frames),r(frames);
    for(size_t i=0;i<frames;) {const size_t n=std::min(block,frames-i);adapter->render(l.data()+i,r.data()+i,n,source);i+=n;}
    check(source.frames==48000,"one second must consume exactly 48000 native frames");
    for(size_t i=0;i<frames;++i) {
        check(l[i]==-r[i],"stereo channels remain aligned");
    }
    return l;
}
int main(){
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
    std::cout<<"Native output rate: block/event clock, passband, alias suppression, reset and allocation checks pass\n";
}
