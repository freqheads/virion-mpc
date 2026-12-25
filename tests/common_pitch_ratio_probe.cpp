// Plugin-specific exact-output fixture for the common pitch ratio memo.
// Use DSP Lab compare_git_revision; -fno-access-control enables scalar state
// inspection only, avoiding any production diagnostic API or raw padding reads.
#include <virion/engine.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <tuple>

namespace {
void check(bool ok,const char* message) {
    if(!ok){std::fprintf(stderr,"%s\n",message);std::exit(1);}
}
template<class T> void emit(T value) {
    check(std::fwrite(&value,sizeof(value),1,stdout)==1,"probe write");
}
std::uint64_t bits(double value) {
    std::uint64_t result;std::memcpy(&result,&value,sizeof(result));return result;
}
void directRatioDomain() {
    auto e=std::make_unique<virion::Engine>();
    for(double value:{0.,-0.,1.,-1.,2.5,-2.5,20.,-20.,
        std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),
        std::numeric_limits<double>::quiet_NaN()}) {
        const auto expected=std::exp2(value);
        double actual=expected;
        if constexpr(std::tuple_size<decltype(e->sourcePitchKeys_)>::value==4) {
            const auto oldKey=e->sourcePitchKeys_[3];
            const auto oldReady=e->sourcePitchReady_[3];
            actual=e->sourcePitchRatio(3,value);
            if(std::isfinite(value)) {
                check(e->sourcePitchReady_[3]&&e->sourcePitchKeys_[3]==bits(value),"finite complete bit key");
                check(bits(actual)==bits(e->sourcePitchRatio(3,value)),"finite hit exact");
            } else check(e->sourcePitchKeys_[3]==oldKey&&e->sourcePitchReady_[3]==oldReady,
                         "nonfinite bypass retains cached finite key");
        }
        check(bits(actual)==bits(expected),"ratio libm bits exact");emit(bits(actual));
    }
}
void state(const virion::Engine& e) {
    emit(e.activeVoices());
    for(const auto& v:e.voices_) {
        emit(v.note);emit(v.held);emit(v.usedLanes);emit(v.frequency);emit(v.fade);
        emit(v.tick);emit(v.controlPhase);emit(v.serial);emit(v.tiGlide);
        emit(v.envelope.level());emit(v.envelope.active());emit(v.envelope.releasing());
        emit(v.filterEnvelope.level());
        for(const auto offset:v.tiOffsets)emit(offset);
        for(const auto& lane:v.lanes) {
            emit(lane.dt1);emit(lane.dt2);emit(lane.dt3);emit(lane.dtSub);
            emit(lane.osc1.phase());emit(lane.osc2.phase());emit(lane.osc3.phase());
            emit(lane.allocationPhase);emit(lane.rawPitchReady);emit(lane.source1CycleFraction);
            for(const auto pitch:lane.preparedPitch)emit(pitch);
        }
    }
    const auto& fine=e.ti2FineDriftRuntime();
    emit(fine.running());emit(fine.sourceActive());emit(fine.periodicServices());
    emit(fine.admissions());emit(fine.advances());emit(fine.context().state().position);
    emit(fine.context().state().derivative);emit(fine.context().quarter());
}
void render(virion::Engine& e,unsigned frames,unsigned block) {
    std::array<float,256> left{},right{};
    for(unsigned at=0;at<frames;) {
        const auto n=std::min(block,frames-at);e.render(left.data(),right.data(),n);
        for(unsigned i=0;i<n;++i) {
            check(std::isfinite(left[i])&&std::isfinite(right[i]),"finite PCM");
            emit(left[i]);emit(right[i]);
        }
        at+=n;
    }
    state(e);
}
virion::Patch ordinary(unsigned lanes,bool moving,bool glide) {
    using namespace virion;
    Patch p;p.unison=UnisonCount(lanes);p.unisonDetuneCents=13;
    p.oscillator1=Waveform::sine;p.oscillator2=Waveform::pulse;p.oscillator3=Waveform::triangle;
    p.oscillator3Level=.2;p.oscillator1Semitones=7;p.oscillator2Semitones=-5;
    p.oscillator3Semitones=3;p.detuneCents=32;p.oscillator3DetuneCents=-11;
    p.gain=.02;p.amplitude={.001,.003,.7,.003};
    p.filter1Mode=p.filter2Mode=FilterMode::bypass;
    p.classicKeyFollowOverride={{true,true}};p.classicKeyFollow={{.5,-.5}};
    if(moving) {
        p.lfos[0].rateHz=17;
        p.modulation[0]={ModSource::lfo1,ModDestination::pitch,.07};
        p.modulation[1]={ModSource::key,ModDestination::pitch,.11};
        p.modulation[2]={ModSource::modWheel,ModDestination::pitch,.2};
        p.tiModulation.enabled=true;
        p.tiModulation.slots[0]={26,{{9,14,98}},{{17,-23,11}}};
    }
    if(glide){p.keyMode=KeyMode::mono4;p.tiModulation.portamento=100;}
    return p;
}
void ordinaryCases() {
    for(double rate:{44100.,48000.,96000.})for(unsigned block:{1u,37u,256u})
      for(unsigned lanes=1;lanes<=8;++lanes)for(bool moving:{false,true}) {
        auto e=std::make_unique<virion::Engine>();auto p=ordinary(lanes,moving,false);
        check(e->setPatch(p),"ordinary patch");e->prepare(rate);
        for(int note:{57,69,81})e->noteOn(note,100);
        render(*e,1024,block);e->pitchBend(-0.);render(*e,513,block);
        e->pitchBend(2.75);e->modWheel(.7);render(*e,1025,block);
        p.oscillator1Semitones=-13;p.oscillator2Semitones=2.5;p.oscillator3Semitones=-7;
        p.detuneCents=-17;p.classicKeyFollow={{-1,2}};check(e->setPatch(p),"held pitch edit");
        render(*e,1025,block);e->pitchBend(-3.125);render(*e,513,block);
        e->allNotesOff();render(*e,1024,block);e->panic();
        e->prepare(rate==48000?44100:48000);e->noteOn(64,90);render(*e,513,block);
    }
    for(unsigned block:{1u,37u,256u})for(unsigned lanes=1;lanes<=8;++lanes) {
        auto e=std::make_unique<virion::Engine>();auto p=ordinary(lanes,true,true);
        check(e->setPatch(p),"glide patch");e->prepare(48000);e->noteOn(48,110);
        render(*e,513,block);e->noteOn(76,97);render(*e,2049,block);
        e->noteOff(76);render(*e,1025,block);e->noteOff(48);render(*e,1025,block);
    }
}
void resourceCases(const char* oscillatorPath,const char* wavePath) {
    using namespace virion;
    auto tables=std::make_unique<ti2::OscillatorTables>();auto waves=std::make_unique<ti2::WaveLibrary>();
    std::ifstream osc(oscillatorPath),wave(wavePath);std::string error;
    check(ti2::loadOscillatorTables(osc,*tables,&error)&&ti2::loadWaveLibrary(wave,*waves,&error),"actual resources");
    for(unsigned profile=0;profile<6;++profile)for(unsigned block:{1u,37u,256u}) {
        auto e=std::make_unique<Engine>();Patch p;
        p.oscillator1=p.oscillator2=Waveform::sine;p.oscillatorMix=profile>=4?1:0;
        p.ti2PitchControls=true;p.ti2FineRaw=0;p.detuneCents=0;p.ti2OscInitPhase=1;
        p.ti2ClassicSourceGain=true;p.amplitude={0,0,1,.003};p.gain=.03;
        p.filter1Mode=p.filter2Mode=FilterMode::bypass;
        check(e->setTI2Waves(*waves)&&e->setTI2OscillatorTables(*tables),"resource bindings");
        check(e->setTI2ClassicKeyfollow(true),"raw keyfollow profile");
        if(profile<2) {
            p.oscillator1=p.oscillator2=Waveform::wavetable;p.wavetableIds={{1,1,0}};p.ti2WavePhase=true;
            p.unison=profile?UnisonCount::eight:UnisonCount::one;
        } else {
            check(e->setTI2ClassicPitch(true),"classic pitch profile");
            if(profile==3)check(e->setTI2ClassicCyclePitch(true),"cycle profile");
            if(profile>=4) {
                p.oscillator1=Waveform::saw;p.oscillator2=Waveform::pulse;
                p.ti2FineRaw=47;p.detuneCents=100.*47/127;
                check(e->setTI2FineBase(true),"fine base profile");
            }
        }
        check(e->setPatch(p),"resource patch");e->prepare(48000);
        if(profile==5)check(e->setTI2FineDrift(true),"retained fine profile");
        e->noteOn(69,100);render(*e,8193,block);e->noteOff(69);render(*e,2049,block);
        e->noteOn(76,101);render(*e,4097,block);e->panic();
        if(profile<4) {
            e->pitchBend(1.25);e->noteOn(57,99);render(*e,1025,block);e->panic();
            check(e->setTI2OscillatorTables(*tables)&&e->setTI2Waves(*waves),"stopped resource replacement");
        }
        e->prepare(48000);e->noteOn(81,105);render(*e,1025,block);
    }
}
}
int main(int argc,char** argv) {
    check(argc==1||argc==3,"optional oscillator and decoded-wave resources");
    directRatioDomain();ordinaryCases();
    if(argc==3)resourceCases(argv[1],argv[2]);
}
