#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "virion/virus_import.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <vector>

namespace {
void check(bool value,const char* message) { if(!value){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);} }
virion::Patch tone(virion::KeyMode mode) {
    virion::Patch p;p.keyMode=mode;p.oscillator1=p.oscillator2=virion::Waveform::sine;
    p.oscillatorMix=0;p.detuneCents=0;p.amplitude={0,0,1,.001};p.amplitudeVelocityAmount=0;
    p.filter1Mode=p.filter2Mode=virion::FilterMode::bypass;return p;
}
std::vector<float> render(virion::Engine& e,unsigned frames) {
    std::vector<float> l(frames),r(frames);e.render(l.data(),r.data(),frames);
    for(unsigned i=0;i<frames;++i)check(std::isfinite(l[i])&&std::isfinite(r[i]),"finite render");
    return l;
}
double frequency(const std::vector<float>& x,double rate=48000) {
    double first=-1,last=0;unsigned count=0;
    for(unsigned i=1;i<x.size();++i)if(x[i-1]<=0&&x[i]>0){
        const double crossing=i-1+double(-x[i-1])/(x[i]-x[i-1]);
        if(first<0)first=crossing;
        last=crossing;++count;
    }
    check(count>2,"sufficient tone crossings");return (count-1)*rate/(last-first);
}
void modes() {
    using namespace virion;
    for(auto mode:{KeyMode::mono1,KeyMode::mono2,KeyMode::mono3,KeyMode::mono4}) {
        Engine e;e.setPatch(tone(mode));e.noteOn(69,100);render(e,128);
        e.noteOn(81,100);check(e.activeVoices()==1,"mono always one voice");render(e,512);
        check(std::abs(frequency(render(e,4096))-880)<1,"newest key wins");
        e.noteOff(81);render(e,512);check(std::abs(frequency(render(e,4096))-440)<1,"last held key recalled");
        e.noteOff(40);check(e.activeVoices()==1,"unmatched note off ignored");
        e.noteOn(69,100);e.noteOff(69);render(e,128);check(e.activeVoices()==1,"duplicate note-ons counted");
        e.sustain(true);e.noteOff(69);render(e,1000);check(e.activeVoices()==1,"mono sustain holds");
        e.sustain(false);render(e,128);check(e.activeVoices()==0,"pedal up releases");
        e.noteOn(69,100);e.noteOn(81,100);e.noteOff(69);
        check(std::abs(frequency(render(e,4096))-880)<1,"non-current release leaves target alone");
        e.noteOn(81,0);render(e,128);check(e.activeVoices()==0,"velocity zero note off");
        for(int n=0;n<128;++n)e.noteOn(n,100);
        check(e.activeVoices()==1,"entire MIDI range fits mono stack");
        for(int n=127;n>=0;--n)e.noteOff(n);
        render(e,128);check(e.activeVoices()==0,"stack drains without hanging");
        e.noteOn(69,100);auto changed=e.patch();changed.keyMode=KeyMode::poly;e.setPatch(changed);
        check(e.activeVoices()==0,"mode switch clears prior allocation and keys");
        e.noteOn(69,100);e.noteOn(81,100);check(e.activeVoices()==2,"poly chords retained");
    }
}
void legatoEnvelopes() {
    using namespace virion;
    // Each envelope independently affects audible output; an overlapping same
    // note must preserve phases and all four envelope histories in Mono3/4.
    for(auto mode:{KeyMode::mono1,KeyMode::mono2,KeyMode::mono3,KeyMode::mono4})for(unsigned env=0;env<4;++env) {
        auto p=tone(mode);p.amplitude={.05,.01,.7,.01};
        if(env){p.amplitude={0,0,1,.01};p.modulation[0].destination=ModDestination::amplitude;
            p.modulation[0].source=env==1?ModSource::filterEnvelope:env==2?ModSource::envelope1:ModSource::envelope2;
            p.modulation[0].amount=-.7;
            if(env==1)p.filterEnvelope={.05,.01,.7,.01};else p.modulationEnvelopes[env-2]={.05,.01,.7,.01};}
        Engine subject,control;check(subject.setPatch(p)&&control.setPatch(p),"envelope fixture");
        render(subject,16000);render(control,16000);
        subject.noteOn(69,100);control.noteOn(69,100);render(subject,1200);render(control,1200);
        subject.noteOn(69,100);const auto a=render(subject,256),b=render(control,256);
        check((a==b)==singleTrigger(mode),"all four envelopes preserve only in single-trigger modes");
        subject.allNotesOff();render(subject,1000);subject.noteOn(69,100);
        Engine fresh;fresh.setPatch(p);render(fresh,16000);fresh.noteOn(69,100);
        const auto restarted=render(subject,256),initial=render(fresh,256);
        double error=0;for(unsigned i=0;i<256;++i)error=std::max(error,std::abs(double(restarted[i])-initial[i]));
        if(error>=1e-4)std::cerr<<"detached mode="<<int(mode)<<" env="<<env<<" err="<<error<<"\n";
        check(error<1e-4,"detached phrase restarts envelopes and oscillators");
    }
}
void glide() {
    using namespace virion;
    for(auto mode:{KeyMode::poly,KeyMode::mono1,KeyMode::mono2,KeyMode::mono3,KeyMode::mono4})
    for(bool overlap:{false,true}) {
        if(mode==KeyMode::poly&&overlap)continue;
        Engine e;auto p=tone(mode);p.tiModulation.portamento=127;e.setPatch(p);
        e.noteOn(69,100);render(e,256);
        if(!overlap){e.noteOff(69);render(e,128);}
        e.noteOn(81,100);const double hz=frequency(render(e,2048));
        const bool slides=!legatoGlide(mode)||overlap;
        check(slides?hz>440&&hz<500:std::abs(hz-880)<1,"full vs legato-only glide across overlap and gaps");
        const double later=frequency(render(e,4096));
        check(slides?later>hz:std::abs(later-880)<1,"glide progresses toward target");
        p.tiModulation.portamento=0;e.setPatch(p);
        check(std::abs(frequency(render(e,4096))-880)<1,"raw zero snaps existing glide off");
    }
    Engine e;auto p=tone(KeyMode::mono4);p.tiModulation.portamento=127;e.setPatch(p);
    e.noteOn(69,100);render(e,512);e.noteOn(81,100);render(e,512);e.noteOn(76,100);
    const double hz=frequency(render(e,2048));check(hz>440&&hz<520,"mid-glide retarget starts from current pitch");
    e.noteOff(76);check(frequency(render(e,2048))<600,"fallback also starts from current pitch");
    Engine fixedPitch;p.classicKeyFollowOverride[0]=true;p.classicKeyFollow[0]=0;
    check(fixedPitch.setPatch(p),"fixed Key Follow fixture");
    render(fixedPitch,16000);fixedPitch.noteOn(60,100);render(fixedPitch,512);
    fixedPitch.noteOn(72,100);
    check(std::abs(frequency(render(fixedPitch,4096))-261.626)<1,"zero Key Follow stays fixed throughout glide");
    // Temporal response must agree across rates for the same elapsed time.
    for(double rate:{44100.,48000.,96000.}){
        double offset=-12;const unsigned steps=unsigned(rate)/16;
        for(unsigned i=0;i<steps;++i)offset*=1-portamentoCoefficient(100,rate,16);
        const double seconds=double(steps*16)/rate;
        const double expected=-12*std::exp(-seconds/(.005*std::exp2(800./127)));
        check(std::abs(offset-expected)<1e-10,"rate-independent portable glide coefficient");
    }
}
void recoveredVelocity() {
    using namespace virion;
    ti2::EnvelopeTables tables;
    tables.hasVelocityGuard=tables.hasSustainSlope=true;
    tables.velocityGuard=123;
    tables.attack.fill(16384);tables.decay.fill(8192);
    for(unsigned i=0;i<33;++i)tables.sustain[i]=static_cast<int>(i*200000);
    auto p=tone(KeyMode::mono4);p.ti2AmplitudeVelocity=true;p.ti2AmplitudeVelocityDepth=127;
    Engine legato,loud,quiet;
    for(auto* e:{&legato,&loud,&quiet})check(e->setTI2EnvelopeTables(tables)&&e->setPatch(p),"velocity fixture");
    legato.noteOn(69,32);loud.noteOn(69,127);quiet.noteOn(69,32);
    render(legato,512);render(loud,512);render(quiet,512);
    legato.noteOn(69,127);
    const auto current=render(legato,512);
    check(current==render(loud,512)&&current!=render(quiet,512),"legato retarget updates recovered AMP velocity without restarting the envelope");
}
void persistence() {
    using namespace virion;
    for(int mode=0;mode<=5;++mode){
        auto p=tone(KeyMode(mode));p.tiModulation.portamento=91;
        for(bool sparse:{false,true}){std::stringstream s;check(sparse?saveSparsePreset(s,p):savePreset(s,p),"save key mode");
            Patch q;check(loadPreset(s,q)&&q.keyMode==p.keyMode&&q.tiModulation.portamento==91,"mode and glide round trip");}
    }
    std::stringstream old("VirionPatch 3\n");Patch p;
    check(loadPreset(old,p)&&p.keyMode==KeyMode::poly,"old sparse defaults remain Poly");
    for(auto field:{"keyMode -1","keyMode 6","keyMode 1.5","tiModulation.portamento 128"}){
        std::stringstream s(std::string("VirionPatch 3\n")+field+"\n");check(!loadPreset(s,p),"invalid mode/glide rejected");}
    auto original=tone(KeyMode::poly);std::stringstream full;savePreset(full,original);
    auto legacy=full.str();const auto pos=legacy.find("keyMode 0\n");check(pos!=std::string::npos,"complete preset field");legacy.erase(pos,std::string("keyMode 0\n").size());
    std::stringstream s(legacy);check(loadPreset(s,p)&&p.keyMode==KeyMode::poly,"old complete presets load");
    for(int mode=0;mode<=5;++mode){VirusSingle source;source.parameterCount=512;source.parameters[94]=mode;source.parameters[5]=73;
        const auto imported=importVirusSingle(source);check(imported.patch.keyMode==KeyMode(mode)&&imported.patch.tiModulation.portamento==73,"SysEx A94/A5 mapped");}
}
void effectTails() {
    using namespace virion;
    Engine e;auto p=tone(KeyMode::mono4);
    p.effects.delaySeconds=.02;p.effects.delayFeedback=.9;p.effects.delayMix=.7;
    e.setPatch(p);e.noteOn(69,100);render(e,4800);e.noteOff(69);
    render(e,128);check(e.activeVoices()==0,"AMP release frees voice before effects tail ends");
    const auto tail=render(e,4800);double power=0;for(float x:tail)power+=x*x;
    check(power>1e-6&&e.activeVoices()==0,"audible delay tail consumes no voice slots");
    p.keyMode=KeyMode::poly;e.setPatch(p);
    const auto continued=render(e,1024);power=0;for(float x:continued)power+=x*x;
    check(power>1e-8,"Mono switch preserves existing shared effect tails");
    e.pitchBend(12);render(e,16000);p.effects={};p.keyMode=KeyMode::mono1;e.setPatch(p);
    e.noteOn(69,100);render(e,512);
    check(std::abs(frequency(render(e,4096))-880)<1,"Mono switch preserves pitch bend");
}
void blocksAndAllocation() {
    using namespace virion;
    auto p=tone(KeyMode::mono4);p.tiModulation.portamento=100;
    Engine a,b;a.setPatch(p);b.setPatch(p);a.noteOn(69,100);b.noteOn(69,100);
    render(a,1000);render(b,1000);a.noteOn(81,100);b.noteOn(81,100);
    const auto expected=render(a,4096);std::vector<float> actual;
    for(unsigned n:{1u,63u,511u,7u,1024u,2490u}){const auto x=render(b,n);actual.insert(actual.end(),x.begin(),x.end());}
    check(expected==actual,"glide independent of host block partition");
    float l[64]{},r[64]{};allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(int i=0;i<256;++i){a.noteOn(i%128,100);a.render(l,r,64);a.noteOff(i%128);}
    a.allNotesOff();a.panic();allocation_probe::trackAllocations=false;
    check(allocation_probe::allocations==0,"mono events, glide, panic allocate nothing");
    a.noteOn(81,100);check(std::abs(frequency(render(a,4096))-880)<1,"panic clears glide history");
    p.keyMode=KeyMode::hold;a.setPatch(p);a.noteOn(69,100);a.noteOn(76,100);a.noteOff(69);a.noteOff(76);render(a,256);
    check(a.activeVoices()==2,"Hold sustains complete chord");a.noteOn(81,100);render(a,128);
    check(a.activeVoices()==1,"new Hold phrase releases old chord");a.allNotesOff();render(a,128);check(a.activeVoices()==0,"Hold obeys all notes off");
}
}
int main(){modes();legatoEnvelopes();glide();recoveredVelocity();persistence();effectTails();blocksAndAllocation();std::cout<<"PASS: key modes, legato, glide, stack, sustain, presets, import, allocation\n";}
