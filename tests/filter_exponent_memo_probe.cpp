// Virion-specific exactness fixture; orchestration is DSP Lab compare_git_revision.
// -fno-access-control inspects declared scalars without a production observer API.
#include <virion/engine.hpp>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>

namespace {
void check(bool ok,const char* message) {
    if(!ok){std::fprintf(stderr,"%s\n",message);std::exit(1);}
}
template<class T> void emit(T value) {
    check(std::fwrite(&value,sizeof(value),1,stdout)==1,"probe write");
}
template<class T,std::size_t N> void values(const std::array<T,N>& a) {
    for(const auto value:a)emit(value);
}
std::uint64_t bits(double value) {
    std::uint64_t key;std::memcpy(&key,&value,sizeof(key));return key;
}
template<class E,class=void> struct HasMemo:std::false_type {};
template<class E> struct HasMemo<E,std::void_t<decltype(std::declval<E>().filterExponentKeys_)>>:std::true_type {};
template<class E> void directDomain(E& e) {
    for(unsigned voice=0;voice<E::voiceCount;++voice)for(unsigned filter=0;filter<2;++filter)
      for(double x:{0.,-0.,1.,-1.,16.,-16.,std::nextafter(16.,0.),
          std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),
          std::numeric_limits<double>::quiet_NaN()}) {
        const auto expected=std::exp2(x);double actual=expected;
        if constexpr(HasMemo<E>::value) {
            const auto oldKey=e.filterExponentKeys_[voice][filter];
            const auto oldReady=e.filterExponentReady_[voice][filter];
            actual=e.filterCutoffRatio(voice,filter,x);
            if(std::isfinite(x)) {
                check(e.filterExponentReady_[voice][filter]&&e.filterExponentKeys_[voice][filter]==bits(x),"complete finite bit key");
                check(bits(actual)==bits(e.filterCutoffRatio(voice,filter,x)),"exact finite hit");
            } else check(oldKey==e.filterExponentKeys_[voice][filter]&&oldReady==e.filterExponentReady_[voice][filter],"nonfinite bypass keeps finite memo");
        }
        check(bits(actual)==bits(expected),"libm ratio equality");emit(bits(actual));
    }
    if constexpr(HasMemo<E>::value) {
        for(unsigned voice=0;voice<E::voiceCount;++voice)for(unsigned filter=0;filter<2;++filter)
            (void)e.filterCutoffRatio(voice,filter,double(voice)/16+filter);
        for(unsigned voice=0;voice<E::voiceCount;++voice)for(unsigned filter=0;filter<2;++filter)
            check(e.filterExponentKeys_[voice][filter]==bits(double(voice)/16+filter),"per-voice/filter ownership");
        e.invalidateFilterDesignCache();
        for(const auto& ready:e.filterExponentReady_)for(bool value:ready)check(!value,"invalidation clears readiness");
    }
}
void envelope(const virion::Envelope& e) {
    emit(e.ti2Enabled_);emit(e.stage_);emit(e.level_);emit(e.releaseStep_);
    const auto& t=e.ti2Envelope_;emit(t.state_.level48);emit(t.state_.stage);
    emit(t.stage_);emit(t.remaining_);emit(t.slopeFinished_);emit(t.sustainRetarget_);
    emit(t.output_);emit(t.increment_);
}
void filter(const virion::Filter& f) {
    emit(f.analogNoise_);emit(f.injectAnalogNoise_);values(f.analog_.value);
    const auto a=f.analogCoefficients_;emit(a.g);emit(a.retain);emit(a.input);emit(a.feedback);
    emit(a.coupling);emit(a.drive);emit(a.onePoleGain);emit(f.recoveredEnabled_);emit(f.cascade_);
    values(f.recovered_.c);values(f.recovered_.hx);values(f.recovered_.hz);values(f.recovered_.hy);
    for(const auto& s:f.stages_){emit(s.k_);emit(s.a1_);emit(s.a2_);emit(s.a3_);emit(s.state1_);emit(s.state2_);}
}
void lfo(const virion::Lfo& l) {
    emit(l.phase_);emit(l.held_);emit(l.previous_);emit(l.wrapped_);emit(l.noise_.state_);
}
void state(const virion::Engine& e) {
    emit(e.activeVoices());emit(e.analogDither_.first);emit(e.analogDither_.second);
    for(const auto& l:e.lfos_)lfo(l);
    for(const auto& v:e.voices_) {
        emit(v.note);emit(v.held);emit(v.usedLanes);emit(v.frequency);emit(v.velocity);emit(v.fade);
        emit(v.tick);emit(v.controlPhase);emit(v.serial);emit(v.tiGlide);
        emit(v.tail.left);emit(v.tail.right);emit(v.last.left);emit(v.last.right);
        envelope(v.envelope);envelope(v.filterEnvelope);for(const auto& m:v.modEnvelopes)envelope(m);
        values(v.tiOffsets);values(v.tiDepthOffsets);for(const auto& l:v.tiLfo)lfo(l);
        for(const auto& lane:v.lanes) {
            emit(lane.dt1);emit(lane.dt2);emit(lane.dt3);emit(lane.dtSub);
            emit(lane.osc1.phase());emit(lane.osc2.phase());emit(lane.osc3.phase());emit(lane.sub.phase());
            emit(lane.noise.state_);emit(lane.allocationPhase);emit(lane.rawPitchReady);
            values(lane.preparedPitch);filter(lane.filter1);filter(lane.filter2);
        }
    }
    for(const auto& f:e.filterDesignCache_) {
        emit(f.ready);emit(f.version);emit(f.key.hz);emit(f.key.q);emit(f.key.rate);emit(f.key.mode);
        emit(f.key.drive);emit(f.key.serial6);emit(f.key.recovered);emit(f.key.generation);
        emit(f.coordinates.cutoff);emit(f.coordinates.resonance);
    }
    for(const auto& s:e.filterCopyStamps_){values(s.versions);values(s.indices);emit(s.count);}
    const auto& fine=e.ti2FineDriftRuntime();emit(fine.running());emit(fine.sourceActive());
    emit(fine.periodicServices());emit(fine.admissions());emit(fine.advances());
    emit(fine.context().state().position);emit(fine.context().state().derivative);emit(fine.context().quarter());
}
void render(virion::Engine& e,unsigned frames,unsigned block) {
    std::array<float,256> left{},right{};
    for(unsigned at=0;at<frames;) {
        const auto n=std::min(block,frames-at);e.render(left.data(),right.data(),n);
        for(unsigned i=0;i<n;++i){check(std::isfinite(left[i])&&std::isfinite(right[i]),"finite PCM");emit(left[i]);emit(right[i]);}
        at+=n;
    }
    state(e);
}
virion::Patch patch(unsigned lanes,bool moving,bool glide) {
    using namespace virion;Patch p;p.ti2ClassicFilters=false;
    p.unison=UnisonCount(lanes);p.unisonDetuneCents=19;p.gain=.015;
    p.oscillator1=Waveform::saw;p.oscillator2=Waveform::pulse;p.noiseLevel=.02;
    p.filter1Mode=FilterMode((lanes-1)%7);p.filter2Mode=FilterMode(lanes%7);
    p.cutoffHz=730;p.cutoff2Hz=4200;p.resonanceQ=3.2;p.resonance2Q=1.7;
    p.amplitude={.001,.004,.7,.004};p.filterEnvelope={.002,.009,.35,.007};
    p.filterRouting=FilterRouting(lanes%4);p.filterCutoffLink=lanes%2;p.filter2OffsetSemitones=-7;
    p.keyTracking=.25;p.filter1KeyTracking=.7;p.filter2KeyTracking=-.35;
    p.filterKeytrackBase=57;p.velocityToCutoff=.2;
    if(moving) {
        p.filterEnvelopeOctaves=-.7;p.filter1EnvelopeOctaves=2.1;p.filter2EnvelopeOctaves=1.3;
        p.filter1EnvelopePositive=false;p.filter1VelocityEnvelope=.6;p.filter2VelocityEnvelope=-.7;
        p.filter1VelocityResonance=.3;p.filter2VelocityResonance=-.2;
        p.lfos[0].rateHz=19;p.lfos[1].rateHz=7;
        p.modulation[0]={ModSource::lfo1,ModDestination::cutoff1,.6};
        p.modulation[1]={ModSource::modWheel,ModDestination::cutoff2,-.8};
        p.modulation[2]={ModSource::aftertouch,ModDestination::cutoff1,.5};
        p.modulation[3]={ModSource::envelope1,ModDestination::cutoff2,.3};
        p.modulation[4]={ModSource::key,ModDestination::pitch,.03};
        p.tiModulation.enabled=true;p.tiModulation.slots[0]={26,{{24,25,28}},{{13,-19,11}}};
        p.tiModulation.slots[1]={27,{{29,26,27}},{{-17,12,-8}}};
    }
    if(glide){p.keyMode=KeyMode::mono4;p.tiModulation.portamento=83;}
    return p;
}
void sequence(virion::Engine& e,virion::Patch p,unsigned block,bool modeEdit=true) {
    check(e.setPatch(p),"fixture patch");
    for(const auto nv:{std::array<int,2>{{48,73}},{{64,101}},{{81,119}}})e.noteOn(nv[0],nv[1]);
    render(e,1025,block);e.modWheel(.73);e.aftertouch(.41);e.pitchBend(2.5);render(e,513,block);
    p.cutoffHz=14300;p.cutoff2Hz=170;p.filter2OffsetSemitones=13;p.filterCutoffLink=!p.filterCutoffLink;
    p.filter1KeyTracking=-.4;p.filter2KeyTracking=1.2;p.filterKeytrackBase=72;
    p.filter1EnvelopePositive=!p.filter1EnvelopePositive;p.filter2EnvelopeOctaves=3.7;
    p.filterEnvelope={.001,.003,.8,.002};p.ti2AmplitudeControls[2]=94;
    check(e.setPatch(p),"held cutoff/envelope/link/keytrack edit");render(e,1025,block);
    e.noteOn(57,88);e.noteOff(64);render(e,513,block);
    p.unison=virion::UnisonCount(9-unsigned(p.unison));p.filterBalance=.83;p.pan=-.31;
    if(modeEdit){p.filter1Mode=virion::FilterMode::highpass24;p.filter2Mode=virion::FilterMode::bandpass;}
    check(e.setPatch(p),"held routing/lane/mode edit");render(e,513,block);
    e.sustain(true);e.allNotesOff();render(e,513,block);e.sustain(false);render(e,2049,block);
    e.panic();state(e);e.noteOn(57,99);render(e,513,block);e.panic();
}
void genericCases() {
    for(double rate:{44100.,48000.,96000.})for(unsigned block:{1u,37u,256u})
      for(unsigned lanes=1;lanes<=8;++lanes)for(bool moving:{false,true}) {
        auto e=std::make_unique<virion::Engine>(rate);sequence(*e,patch(lanes,moving,false),block);
        e->prepare(rate==48000?44100:48000);e->noteOn(69,90);render(*e,513,block);
    }
    for(unsigned block:{1u,37u,256u})for(unsigned lanes=1;lanes<=8;++lanes) {
        auto e=std::make_unique<virion::Engine>();sequence(*e,patch(lanes,true,true),block);
    }
}
void resourceCases(const std::string& content) {
    using namespace virion;
    auto filters=std::make_unique<ti2::FilterTables>();auto env=std::make_unique<ti2::EnvelopeTables>();
    auto oscillators=std::make_unique<ti2::OscillatorTables>();auto waves=std::make_unique<ti2::WaveLibrary>();
    std::ifstream f(content+"/ti2-filter.tables"),a(content+"/ti2-envelope.tables"),
        o(content+"/ti2-oscillators.tables"),w(content+"/ti2-waves.t2w");std::string error;
    check(ti2::loadFilterTables(f,*filters,&error)&&ti2::loadEnvelopeTables(a,*env,&error)&&
        ti2::loadOscillatorTables(o,*oscillators,&error)&&ti2::loadWaveLibrary(w,*waves,&error),"actual resource parsing");
    for(double rate:{44100.,48000.})for(unsigned block:{1u,37u,256u})for(unsigned mode=0;mode<8;++mode) {
        auto e=std::make_unique<Engine>(rate);auto p=patch(mode%2?8:4,mode%2,false);
        check(e->setTI2FilterTables(*filters)&&e->setTI2EnvelopeTables(*env),"filter/envelope bindings");
        check(e->setSharedUnisonFilter(mode%2),"shared filter profile");
        p.ti2ClassicFilters=true;p.ti2Amplitude=p.ti2FilterEnvelope=true;
        p.ti2AmplitudeControls={{0,11,105,64,0}};p.ti2FilterEnvelopeControls={{1,15,90,64,3}};
        p.filter1Mode=mode<4?FilterMode(mode):FilterMode(unsigned(FilterMode::analog1)+mode-4);
        p.filter2Mode=mode<4?FilterMode::notch:FilterMode::analog2;p.analogDriveRaw=87;
        sequence(*e,p,block,false);
        check(e->setTI2FilterTables(*filters)&&e->setTI2EnvelopeTables(*env),"stopped resource replacement");
        e->prepare(rate==44100?48000:44100);e->noteOn(72,107);render(*e,1025,block);
    }
    for(unsigned profile=0;profile<6;++profile)for(unsigned block:{1u,37u,256u}) {
        auto e=std::make_unique<Engine>();auto p=patch(profile%2?4:1,true,false);
        check(e->setTI2FilterTables(*filters)&&e->setTI2EnvelopeTables(*env)&&
            e->setTI2Waves(*waves)&&e->setTI2OscillatorTables(*oscillators),"all actual bindings");
        p.ti2ClassicFilters=true;p.filter1Mode=profile%2?FilterMode::analog3:FilterMode::lowpass24;
        p.ti2PitchControls=true;p.ti2FineRaw=0;p.detuneCents=0;p.ti2OscInitPhase=1;
        p.ti2ClassicSourceGain=true;p.ti2Amplitude=true;p.ti2AmplitudeControls={{0,0,127,64,0}};
        check(e->setTI2ClassicKeyfollow(true),"keyfollow profile");
        if(profile<2){p.oscillator1=p.oscillator2=Waveform::wavetable;p.wavetableIds={{1,1,0}};p.ti2WavePhase=true;}
        else {p.oscillator1=p.oscillator2=Waveform::sine;check(e->setTI2ClassicPitch(true),"classic profile");
            if(profile==3)check(e->setTI2ClassicCyclePitch(true),"cycle profile");
            if(profile>=4){p.oscillator1=Waveform::saw;p.oscillator2=Waveform::pulse;p.ti2FineRaw=47;p.detuneCents=100.*47/127;
                check(e->setTI2FineBase(true),"fine profile");}}
        sequence(*e,p,block,false);
        check(e->setTI2OscillatorTables(*oscillators)&&e->setTI2Waves(*waves),"source resource replacement");
    }
}
}
int main(int argc,char** argv) {
    check(argc==2,"Content directory required");auto e=std::make_unique<virion::Engine>();directDomain(*e);
    genericCases();resourceCases(argv[1]);
}
