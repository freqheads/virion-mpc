#include "virion/dsp.hpp"
#include "virion/ti2_waves.hpp"
#include "virion/ti2_wavetable_phase.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
#include <limits>

namespace {
int32_t referenceQuantize(int64_t sum){
    constexpr int64_t unit=int64_t{1}<<22,half=unit/2;
    auto q=sum/unit,r=sum%unit;
    if(r<0){r+=unit;--q;}
    if(r>half||(r==half&&q%2))++q;
    return int32_t(std::clamp(q,int64_t{-8388608},int64_t{8388607}));
}
bool sameBits(double a,double b){
    uint64_t x=0,y=0;std::memcpy(&x,&a,sizeof(x));std::memcpy(&y,&b,sizeof(y));return x==y;
}
int32_t referenceWaveRound(int64_t sum){
    constexpr int64_t unit=int64_t{1}<<24,half=unit/2;
    auto q=sum/unit,r=sum%unit;
    if(r<0){r+=unit;--q;}
    if(r>half||(r==half&&q%2))++q;
    return int32_t(std::clamp(q,int64_t{-8388608},int64_t{8388607}));
}
int32_t referencePhaseRound(int64_t sum){
    constexpr int64_t unit=int64_t{1}<<24;
    auto q=sum/unit,r=sum%unit;
    if(r<0){r+=unit;--q;}
    if(r>unit/2||(r==unit/2&&q%2))++q;
    return virion::ti2::OscillatorRandom::wrap(q);
}
void words(){
    const auto check=[](int64_t value){
        assert(virion::ti2::quantize(value)==referenceQuantize(value));
        constexpr int64_t unit=int64_t{1}<<24;
        const auto q=value/unit-(value%unit<0);
        assert(virion::ti2::filterWord(value)==std::clamp(q,int64_t{-8388608},int64_t{8388607}));
        assert(virion::ti2::waveRound(value)==referenceWaveRound(value));
        assert(uint32_t(uint64_t(value)>>24)==uint32_t(q));
        assert(virion::ti2::phaseWord(value)==virion::ti2::OscillatorRandom::wrap(q));
        assert(virion::ti2::phaseRound(value)==referencePhaseRound(value));
    };
    for(auto x:{std::numeric_limits<int64_t>::min(),std::numeric_limits<int64_t>::max(),int64_t{0},int64_t{-1}})check(x);
    for(int64_t q=-100;q<=100;++q)for(int64_t r:{0LL,2097151LL,2097152LL,2097153LL,4194303LL})check(q*4194304+r);
    for(int64_t q=-100;q<=100;++q)for(int64_t r:{0LL,8388607LL,8388608LL,8388609LL,16777215LL})check(q*16777216+r);
    uint64_t random=0x123456789abcdefu;
    for(unsigned i=0;i<100000;++i){
        random^=random<<13;random^=random>>7;random^=random<<17;
        check(int64_t(random&0x3fffffffffffffu)-int64_t{0x1fffffffffffff});
    }
}
void identityHistory(){
    virion::ti2::Cascade full,fast;
    uint32_t random=111;
    for(unsigned epoch=0;epoch<12;++epoch){
        const bool identity=epoch%2==0;
        full.c=fast.c={{2097152,1048576,524288,0,0,4194304,identity?0:-1048576,0,identity?0:524288,0}};
        for(unsigned frame=0;frame<1024;++frame){
            random=1664525*random+1013904223;const auto x=int32_t(random&0x3fffff)-0x200000;
            const auto z=referenceQuantize(int64_t(full.c[0])*x+int64_t(full.c[1])*full.hx[0]+int64_t(full.c[2])*full.hx[1]+int64_t(full.c[3])*full.hz[0]+int64_t(full.c[4])*full.hz[1]);
            const auto y=referenceQuantize(int64_t(full.c[5])*z+int64_t(full.c[6])*full.hz[0]+int64_t(full.c[7])*full.hz[1]+int64_t(full.c[8])*full.hy[0]+int64_t(full.c[9])*full.hy[1]);
            full.hx={x,full.hx[0]};full.hz={z,full.hz[0]};full.hy={y,full.hy[0]};
            assert(fast.step(x,!identity)==y);
            assert(full.hx==fast.hx&&full.hz==fast.hz&&full.hy==fast.hy);
        }
    }
}
void stationaryControls(){
    virion::Smoother s;s.prepare(48000);s.reset(0);s.target(2200);
    double value=0;for(unsigned i=0;i<50000;++i)value=s.next();
    assert(s.stationaryAt(value)&&!s.settledAt(value));
    for(unsigned i=0;i<1000;++i){assert(s.stationaryAt(value));assert(sameBits(value,s.next()));}
    s.target(12000);assert(!s.stationaryAt(value));assert(!sameBits(value,s.next()));
    s.reset(-0.0);s.target(0.0);assert(!s.stationaryAt(-0.0));
    const auto zero=s.next();assert(!std::signbit(zero)&&s.stationaryAt(zero));
}
void preparedEnvelopes(){
    for(double rate:{1000.,8000.,44100.,48000.,96000.,192000.})
      for(auto settings:{virion::EnvelopeSettings{0,0,0,0},virion::EnvelopeSettings{.001,.003,1,.005},
                         virion::EnvelopeSettings{.02,.07,.65,.1},virion::EnvelopeSettings{.7,.4,.2,.2}}){
        virion::Envelope direct,prepared;
        auto rates=virion::prepareEnvelopeRates(settings,rate);
        direct.start();prepared.start();
        for(unsigned frame=0;frame<5000;++frame){
            if(frame==73 || frame==611){
                settings.attack=.003;settings.decay=.02;settings.sustain=.4;
                rates=virion::prepareEnvelopeRates(settings,rate);
            }
            if(frame==417 || frame==1500){direct.stop(settings.release,rate);prepared.stop(settings.release,rate);}
            if(frame==543){direct.start();prepared.start();}
            const auto a=direct.process(settings,rate),b=prepared.process(settings,rates);
            assert(sameBits(a,b)&&direct.active()==prepared.active()&&direct.releasing()==prepared.releasing());
        }
    }
}
void boundedWaveSamples(){
    virion::ti2::WaveTable wave;wave.frames=2;wave.stride=16;
    wave.bands.push_back({8388607,4,4,false});wave.samples.resize(32);
    for(std::size_t i=0;i<wave.samples.size();++i)wave.samples[i]=i%2?8388607:-8388608;
    assert(wave.valid());
    for(int32_t phase:{-8388608,-1,0,1,1048576,8388607})
      for(int32_t ratio:{0,1,32768,65536,8388352})
       for(int32_t blend:{0,4194304,8388607}){
        const virion::ti2::WaveControls c{4,blend,ratio,4};
        assert(virion::ti2::waveSample(wave,phase,c)==virion::ti2::waveSampleBounded(wave,phase,c));
    }
    // General public controls can extrapolate: their output must still clamp.
    const virion::ti2::WaveControls extrapolating{4,0,-32768,4};
    assert(virion::ti2::waveSample(wave,1048576,extrapolating)==-8388608);
}
void wordFilterInputs(){
    virion::Filter floated,worded,generic;
    generic.configure(1400,.8,48000);
    assert(!generic.wordKernel(virion::FilterMode::lowpass12));
    const std::array<int32_t,10> c{{2097152,1048576,0,0,0,4194304,0,0,0,0}};
    floated.configureTI2(c);worded.configureTI2(c);
    assert(floated.wordKernel(virion::FilterMode::lowpass12));
    assert(!floated.wordKernel(virion::FilterMode::bypass));
    uint32_t state=123;
    for(unsigned i=0;i<8192;++i){
        state=state*1664525u+1013904223u;
        const auto source=int32_t(state&0xffffffu)-8388608;
        const double input=source/1048576.0;
        assert(virion::Filter::inputWord(input)==source);
        const double a=floated.process(input,virion::FilterMode::lowpass12);
        const double b=worded.processWord(virion::Filter::inputWord(input),virion::FilterMode::lowpass12)/1048576.0;
        assert(sameBits(a,b));
    }
    floated.configure(700,2,48000);
    assert(!floated.wordKernel(virion::FilterMode::lowpass12));
}
}
int main(){words();identityHistory();stationaryControls();preparedEnvelopes();boundedWaveSamples();wordFilterInputs();std::cout<<"PASS: unison filter/wave rounding, word bridge, bounded sampling, histories and prepared controls\n";}
