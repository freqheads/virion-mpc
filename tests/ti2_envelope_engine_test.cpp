#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <vector>
namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
virion::ti2::EnvelopeTables tables(){
    virion::ti2::EnvelopeTables t;t.hasSustainSlope=true;
    t.attack.fill(16384);t.decay.fill(8192);
    for(unsigned i=0;i<33;++i)t.sustain[i]=static_cast<int>(i*200000);
    return t;
}
void advance(virion::ti2::AudibleEnvelope& envelope,unsigned frames){
    for(unsigned i=0;i<frames;++i)envelope.process();
}
void testLiveAmplitudeEnvelopes(){
    using namespace virion;
    const ti2::EnvelopeParameters initial{16384,-16384,0x200000,0,-16384};
    // configureTI2 copies coefficients without touching a running envelope. It
    // is the independent existing-path oracle for live A/D/R parameter copies.
    for(unsigned stage=0;stage<4;++stage){
        Envelope subject;subject.configureTI2(&initial);subject.start();
        const unsigned prefix=stage==0?37:stage==1?2069:22037;
        for(unsigned i=0;i<prefix;++i)subject.process({},48000);
        if(stage==3){subject.stop(0,48000);for(unsigned i=0;i<37;++i)subject.process({},48000);}
        auto oracle=subject,unchanged=subject,noOp=subject;
        noOp.updateTI2(initial);
        auto changed=initial;
        if(stage==0)changed.attack=32768;
        else if(stage==1)changed.decay=-32768;
        else changed.release=-32768;
        const double level=subject.level();
        subject.updateTI2(changed);oracle.configureTI2(&changed);
        check(subject.active() && subject.level()==level,"live AMP coefficient copy preserves level and stage");
        if(stage==2){subject.stop(0,48000);oracle.stop(0,48000);unchanged.stop(0,48000);noOp.stop(0,48000);}
        const unsigned remaining=16-((prefix+(stage==3?37:0))%16);
        bool difference=false;
        for(unsigned i=0;i<2048;++i){
            const double actual=subject.process({},48000),expected=oracle.process({},48000);
            const double previous=unchanged.process({},48000);
            check(noOp.process({},48000)==previous,"no-op AMP updates preserve exact unedited envelope output");
            check(actual==expected,"live AMP A/D/R edits equal the state-preserving configure oracle");
            if(i<remaining)check(actual==previous,"live AMP A/D/R edits finish the existing 16-sample ramp");
            difference=difference || actual!=previous;
        }
        check(difference,"live AMP A/D/R coefficients change the current or next release trajectory");
    }
    const ti2::EnvelopeParameters held{262144,-524288,0x400000,0,-16384};
    for(const int target:{0x600000,0x100000,0,0x7fffff}){
        ti2::AudibleEnvelope subject;subject.configure(held);subject.start();advance(subject,517);
        check(subject.level()==.5,"live sustain test starts on a held off-grid level");
        auto changed=held;changed.sustain=target;subject.update(changed);
        for(unsigned i=0;i<11;++i)check(subject.process()==.5,"sustain edit waits for the unfinished control ramp");
        const double destination=double(target)/8388608;
        for(unsigned i=1;i<=16;++i)
            check(subject.process()==.5+(destination-.5)*i/16,"held sustain moves up/down/to zero over one 16-sample ramp");
        for(unsigned i=0;i<32;++i)check(subject.process()==destination,"held sustain retains its edited value");
        check(subject.active(),"zero sustain does not reset or retire a held AMP voice");
    }
    for(const int slope:{-524288,0,524288}){
        auto parameters=held;parameters.slope=slope;
        ti2::AudibleEnvelope subject;subject.configure(parameters);subject.start();advance(subject,4101);
        const double endpoint=slope<0?256.0/8388608:slope>0?127.0/128:.5;
        check(subject.level()==endpoint,"slope edit test reaches its completed or neutral sustain");
        parameters.sustain=0x200000;parameters.slope=0;subject.update(parameters);advance(subject,4101);
        check(subject.level()==.25,"neutral slope accepts a new sustain after either completed slope");
        parameters.slope=524288;subject.update(parameters);advance(subject,4101);
        check(subject.level()==127.0/128,"positive slope resumes after a completed or neutral sustain");
        parameters.slope=-524288;subject.update(parameters);advance(subject,4101);
        check(subject.level()==256.0/8388608,"negative slope resumes after a completed positive slope");
    }
    {
        ti2::AudibleEnvelope subject;subject.configure(held);subject.start();advance(subject,517);
        auto oracle=subject;auto changed=held;changed.sustain=0x600000;
        subject.update(changed);oracle.configure(changed);subject.stop();oracle.stop();
        for(unsigned i=0;i<4096;++i)
            check(subject.process()==oracle.process(),"note-off cancels a pending AMP sustain retarget");
    }
    {
        ti2::AudibleEnvelope subject;subject.configure(held);auto changed=held;changed.sustain=0x600000;
        subject.update(changed);
        for(unsigned i=0;i<32;++i)check(subject.process()==0 && !subject.active(),"updating an idle AMP envelope never revives it");
        auto terminal=held;terminal.release=-2097152;
        subject.configure(terminal);subject.start();advance(subject,512);subject.stop();subject.process();
        check(subject.active() && subject.releasing(),"terminal release retains only its final interpolation ramp");
        changed.release=-1;subject.update(changed);
        for(unsigned i=0;i<15;++i)check(std::isfinite(subject.process()),"terminal release finishes its original finite ramp");
        check(subject.level()==0,"terminal release reaches zero despite a slower live release edit");
        for(unsigned i=0;i<32;++i)check(subject.process()==0 && !subject.active(),"terminal AMP release edits never revive the voice");
    }
}
virion::ti2::EnvelopeTables varyingTables(){
    auto result=tables();
    for(unsigned i=0;i<result.attack.size();++i)result.attack[i]=65536-int(i)*1800;
    for(unsigned i=0;i<result.decay.size();++i)result.decay[i]=32768-int(i)*800;
    return result;
}
void testRecoveredAmplitudeReleaseRetirement() {
    using namespace virion::ti2;
    const auto resource = varyingTables();
    const std::array<std::uint8_t,5> raw{{0,0,127,64,93}};
    auto ampParameters = envelopeParameters(resource, raw, 0x3e8000);
    auto filterParameters = filterEnvelopeParameters(resource, raw, 0x3e8000);
    // Use the same initial trajectory in both roles. The filter envelope
    // serves as the continuing release oracle across the AMP retirement level.
    ampParameters.release = -571;
    filterParameters.attack = ampParameters.attack;
    filterParameters.attackTarget = ampParameters.attackTarget;
    filterParameters.sustain = ampParameters.sustain;
    filterParameters.release = ampParameters.release;
    AudibleEnvelope amp, filter, modulationOwner;
    amp.configure(ampParameters);
    filter.configure(filterParameters);
    modulationOwner.configure(ampParameters);
    amp.start();
    filter.start();
    modulationOwner.start();
    advance(amp, 4096);
    advance(filter, 4096);
    advance(modulationOwner, 4096);
    check(amp.level() == filter.level() && amp.level() > .5,
          "AMP and filter begin release at the same held level");
    amp.stop();
    filter.stop();
    modulationOwner.stop();
    for (unsigned step=0; step<100000; ++step) {
        advance(amp, 16);
        advance(filter, 16);
        for (unsigned frame=0; frame<16; ++frame) modulationOwner.process(false);
        if (filter.level() == 256.0/8388608) {
            check(amp.level() == 0. && amp.releasing(),
                  "recovered AMP finishes its final ramp at high word 256");
            check(amp.process() == 0. && !amp.active(), "silent AMP voice is released for allocation");
            check(filter.process() > 0. && filter.active(), "the filter envelope continues its ordinary release");
            check(modulationOwner.process(false) == filter.level() && modulationOwner.active(),
                  "an AMP envelope that owns shared modulation continues its ordinary release");
            return;
        }
        check(filter.level() > 256.0/8388608 && amp.level() == filter.level(),
              "release trajectory is exact above the AMP retirement threshold");
    }
    check(false, "slow AMP release reaches the tested threshold");
}
void renderPrefix(virion::Engine& engine,unsigned frames){
    std::array<float,37> left{},right{};
    for(unsigned i=0;i<frames;){const auto count=std::min(37u,frames-i);engine.render(left.data(),right.data(),count);i+=count;}
}
void testLiveAmplitudeEngine(){
    using namespace virion;
    const auto resource=varyingTables();
    Patch base;base.oscillator1=base.oscillator2=Waveform::sine;
    base.filter1Mode=base.filter2Mode=FilterMode::bypass;
    base.amplitudeVelocityAmount=0;base.ti2Amplitude=true;base.ti2AmplitudeControls={64,64,64,64,64};
    for(const double rate:{44100.,48000.}){
    const auto coefficient=ti2::attackCoefficient(resource,64,rate==44100?0x4406f7:0x3e8000);
    const unsigned attackFrames=unsigned((0x7f0000+4*coefficient-1)/(4*coefficient))*16;
    for(const unsigned control:{0u,1u,2u,4u}){
        auto subject=std::make_unique<Engine>(),partitioned=std::make_unique<Engine>(),unchanged=std::make_unique<Engine>();
        for(auto* engine:{subject.get(),partitioned.get(),unchanged.get()}){
            engine->prepare(rate);
            check(engine->setTI2EnvelopeTables(resource)&&engine->setPatch(base),"varying live AMP fixture installs");
            engine->noteOn(69,100);
        }
        const unsigned prefix=control==0?37:control==1?attackFrames+37:8197;
        for(auto* engine:{subject.get(),partitioned.get(),unchanged.get()}){
            renderPrefix(*engine,prefix);
            if(control==4){engine->noteOff(69);renderPrefix(*engine,37);}
        }
        auto edited=base;edited.ti2AmplitudeControls[control]=0;
        constexpr unsigned frames=4096;
        std::vector<float> left(frames),right(frames),splitLeft(frames),splitRight(frames),oldLeft(frames),oldRight(frames);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        const bool installed=subject->setPatch(edited)&&partitioned->setPatch(edited);
        const bool retained=subject->activeVoices()==1 && partitioned->activeVoices()==1;
        subject->render(left.data(),right.data(),frames);unchanged->render(oldLeft.data(),oldRight.data(),frames);
        for(unsigned i=0;i<frames;){const auto count=std::min(37u,frames-i);partitioned->render(splitLeft.data()+i,splitRight.data()+i,count);i+=count;}
        allocation_probe::trackAllocations=false;
        check(installed && retained,"each live raw AMP ADSR edit preserves the existing voice");
        check(!allocation_probe::allocations,"live raw AMP updates and rendering remain allocation-free");
        check(left==splitLeft && right==splitRight,"live raw AMP updates are exact across nonaligned host blocks");
        const unsigned remaining=16-((prefix+(control==4?37:0))%16);
        double difference=0,energy=0;
        for(unsigned i=0;i<frames;++i){
            check(std::isfinite(left[i]) && std::isfinite(right[i]),"live raw AMP edits produce finite audio");
            if(i<remaining)check(left[i]==oldLeft[i] && right[i]==oldRight[i],"live raw AMP edits retain oscillator phase and unfinished amplitude ramp");
            difference+=std::abs(left[i]-oldLeft[i])+std::abs(right[i]-oldRight[i]);energy+=std::abs(left[i])+std::abs(right[i]);
        }
        check(energy>0 && difference>1e-6,"varying raw AMP coefficients reach held-note or release audio");
    }
    }
    {
        auto subject=std::make_unique<Engine>(),reference=std::make_unique<Engine>();auto legacy=base;legacy.ti2Amplitude=false;
        for(auto* engine:{subject.get(),reference.get()}){
            check(engine->setTI2EnvelopeTables(resource)&&engine->setPatch(legacy),"inactive AMP fixture installs");
            engine->noteOn(69,100);renderPrefix(*engine,517);
        }
        auto edited=legacy;edited.ti2AmplitudeControls={127,0,0,127,0};
        check(subject->setPatch(edited)&&subject->activeVoices()==1,"inactive raw AMP changes preserve a legacy held voice");
        std::array<float,4096> left{},right{},expectedLeft{},expectedRight{};
        subject->render(left.data(),right.data(),left.size());reference->render(expectedLeft.data(),expectedRight.data(),expectedLeft.size());
        check(left==expectedLeft && right==expectedRight,"inactive raw AMP edits preserve exact legacy PCM");
        edited.ti2Amplitude=true;check(subject->setPatch(edited)&&subject->activeVoices()==0,"enabling TI2 AMP retains its existing mode reset");
        subject->noteOn(69,100);renderPrefix(*subject,37);edited.ti2Amplitude=false;
        check(subject->setPatch(edited)&&subject->activeVoices()==0,"disabling TI2 AMP retains its existing mode reset");
        subject->noteOn(69,100);renderPrefix(*subject,37);edited.ti2FilterEnvelope=true;
        check(subject->setPatch(edited)&&subject->activeVoices()==0,"filter envelope mode changes retain their existing reset");
        subject->noteOn(69,100);renderPrefix(*subject,37);edited.ti2FilterEnvelopeControls[0]=127;
        edited.gain*=.75;
        check(subject->setPatch(edited)&&subject->activeVoices()==1,"combined filter-envelope and gain edits retain the held voice");
        edited.ti2FilterEnvelope=false;
        check(subject->setPatch(edited)&&subject->activeVoices()==0,"disabling TI2 filter envelope retains its existing mode reset");
    }
}

void testLiveFilterEngine(){
    using namespace virion;
    const auto resource=varyingTables();
    constexpr unsigned frames=4096;
    constexpr double depth=.75;
    for(const double rate:{44100.,48000.})for(const bool matrix:{false,true})for(unsigned control=0;control<5;++control){
        Patch patch;
        patch.oscillator1=patch.oscillator2=Waveform::sine;
        patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
        patch.amplitude={0,0,1,.5};
        patch.amplitudeVelocityAmount=0;
        patch.gain=.1;
        patch.ti2FilterEnvelope=true;
        patch.ti2FilterEnvelopeControls={32,52,72,64,70};
        // Observe the filter envelope directly through the output gain.
        patch.modulation[0]={ModSource::filterEnvelope,ModDestination::amplitude,-depth};
        if(matrix){
            patch.tiModulation.enabled=true;
            patch.tiModulation.slots[0]={24,{std::uint8_t(33+control),0,0},{7,0,0}};
        }
        auto carrierPatch=patch;
        carrierPatch.modulation[0]={};
        auto subject=std::make_unique<Engine>(rate),split=std::make_unique<Engine>(rate);
        auto unchanged=std::make_unique<Engine>(rate),carrier=std::make_unique<Engine>(rate);
        for(auto* engine:{subject.get(),split.get(),unchanged.get(),carrier.get()}){
            check(engine->setTI2EnvelopeTables(resource)&&engine->setPatch(engine==carrier.get()?carrierPatch:patch),
                  "live filter envelope fixture installs");
            engine->noteOn(69,127);
        }
        const auto rateScale=rate==44100?0x4406f7:0x3e8000;
        const auto parameters=[&](const Patch& state,bool applyMatrix){
            auto raw=state.ti2FilterEnvelopeControls;
            raw[3]=state.filterEnvelopeSlope;
            if(applyMatrix)raw[control]=std::uint8_t(std::min(127,int(raw[control])+7));
            return ti2::filterEnvelopeParameters(resource,raw,rateScale);
        };
        const auto base=parameters(patch,false);
        const unsigned attackFrames=unsigned((base.attackTarget+4*base.attack-1)/(4*base.attack))*16;
        // Retarget once just before and once exactly at a ramp boundary.
        const unsigned after=matrix?32:37;
        const unsigned sustainFrames=48000;
        const unsigned prefix=control==0?after:control==1?attackFrames+after:sustainFrames+(control==4?0:after);
        ti2::AudibleEnvelope oracle;
        oracle.configure(base);
        oracle.start();
        oracle.process();
        if(matrix)oracle.update(parameters(patch,true)); // First matrix tick follows the first sample.
        advance(oracle,prefix-1);
        for(auto* engine:{subject.get(),split.get(),unchanged.get(),carrier.get()})renderPrefix(*engine,prefix);
        if(control==4){
            oracle.stop();
            advance(oracle,after);
            for(auto* engine:{subject.get(),split.get(),unchanged.get(),carrier.get()}){
                engine->noteOff(69);
                renderPrefix(*engine,after);
            }
        }

        auto edited=patch;
        if(control==3)edited.filterEnvelopeSlope=0;
        else edited.ti2FilterEnvelopeControls[control]=0;
        oracle.update(parameters(edited,matrix));
        std::array<float,frames> left{},right{},splitLeft{},splitRight{},oldLeft{},oldRight{},dryLeft{},dryRight{};
        allocation_probe::allocations=0;
        allocation_probe::trackAllocations=true;
        const bool installed=subject->setPatch(edited)&&split->setPatch(edited);
        const bool retained=subject->activeVoices()==1 && split->activeVoices()==1;
        subject->render(left.data(),right.data(),frames);
        unchanged->render(oldLeft.data(),oldRight.data(),frames);
        carrier->render(dryLeft.data(),dryRight.data(),frames);
        for(unsigned i=0;i<frames;){
            const auto count=std::min(37u,frames-i);
            split->render(splitLeft.data()+i,splitRight.data()+i,count);
            i+=count;
        }
        allocation_probe::trackAllocations=false;
        check(installed && retained,"live filter attack, decay, sustain, slope and release preserve voices");
        check(!allocation_probe::allocations && left==splitLeft && right==splitRight,
              "live filter edits are allocation-free and host-block independent");
        const unsigned remaining=(16-(prefix+(control==4?after:0))%16)%16;
        double difference=0;
        for(unsigned i=0;i<frames;++i){
            const double scale=1-depth*oracle.process();
            check(std::abs(left[i]-dryLeft[i]*scale)<2e-8 && std::abs(right[i]-dryRight[i]*scale)<2e-8,
                  "filter edit uses the new coefficient and last matrix offsets at the next natural ramp boundary");
            if(i<remaining)
                check(left[i]==oldLeft[i] && right[i]==oldRight[i],"live filter edit finishes the existing ramp exactly");
            difference+=std::abs(left[i]-oldLeft[i])+std::abs(right[i]-oldRight[i]);
        }
        check(difference>1e-6,"each live filter envelope coefficient changes the sounding note or tail");
    }
}

void testLiveFilterEnvelopeCadence(){
    using namespace virion;
    const auto resource=varyingTables();
    Patch patch;
    patch.oscillator1=patch.oscillator2=Waveform::sine;
    patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
    patch.ti2FilterEnvelope=true;
    patch.ti2FilterEnvelopeControls={1,64,120,64,64};
    patch.modulation[0]={ModSource::filterEnvelope,ModDestination::amplitude,-.5};
    patch.tiModulation.enabled=true;
    // The sustain edit is inaudible after the fixed velocity offset clamps
    // both values. The independent LFO route detects a restarted matrix tick.
    patch.tiModulation.slots[0]={24,{35,0,0},{20,0,0}};
    patch.tiModulation.slots[1]={21,{1,0,0},{30,0,0}};
    patch.lfos[0]={LfoWave::sine,19.,false,1.};
    auto subject=std::make_unique<Engine>(),reference=std::make_unique<Engine>();
    for(auto* engine:{subject.get(),reference.get()}){
        check(engine->setTI2EnvelopeTables(resource)&&engine->setPatch(patch),"filter modulation cadence fixture installs");
        engine->noteOn(69,127);
        renderPrefix(*engine,4101);
    }
    patch.ti2FilterEnvelopeControls[2]=127;
    check(subject->setPatch(patch)&&subject->activeVoices()==1,"clamped raw edit preserves the current voice");
    std::array<float,1024> left{},right{},expectedLeft{},expectedRight{};
    subject->render(left.data(),right.data(),left.size());
    reference->render(expectedLeft.data(),expectedRight.data(),expectedLeft.size());
    check(left==expectedLeft && right==expectedRight,"filter-only edit preserves the existing matrix cadence");
}
}
int main(int argc,char** argv){
    using namespace virion;
    testLiveAmplitudeEnvelopes();testRecoveredAmplitudeReleaseRetirement();testLiveAmplitudeEngine();
    testLiveFilterEngine();testLiveFilterEnvelopeCadence();
    std::cout<<"PASS: live AMP and filter stage/ramp/slope updates, terminal states, two-rate audio, matrix cadence and mode resets\n";
    // A linear attack at Q23/128 per tick reaches the observed 127/128 target at 127*16 samples.
    ti2::AudibleEnvelope env;env.configure({16384,-16384,0x200000,0,-524288});env.start();
    double last=0;
    for(unsigned frame=0;frame<2032;++frame){const auto value=env.process();check(value>=last,"attack monotonic");last=value;}
    check(last==127.0/128 && env.active(),"control cadence produces a 2032-sample attack");
    for(unsigned frame=0;frame<20000;++frame)last=env.process();
    check(std::abs(last-.25)<1e-12,"multiplicative decay clamps and holds exact sustain");
    env.stop();last=env.level();
    for(unsigned frame=0;frame<2048;++frame){const auto v=env.process();check(v<=last+1e-14,"release monotonic");last=v;}
    check(!env.active() && last==0,"release retires its fractional residue");
    env.configure({16384,-16384,0x200000,-16384,-524288});env.start();
    for(unsigned frame=0;frame<100000;++frame)last=env.process();
    check(last==256.0/8388608.0,"negative sustain slope reaches its firmware target");
    // Repeated starts must reset the completed-slope state.
    env.start();for(unsigned frame=0;frame<100000;++frame)last=env.process();
    check(last==256.0/8388608.0,"slope is retriggered after reuse");
    env.configure({16384,-16384,0x200000,16384,-524288});env.start();
    for(unsigned frame=0;frame<100000;++frame)last=env.process();
    check(last==127.0/128,"positive sustain slope reaches its firmware target");
    env.start();for(int i=0;i<137;++i)env.process();env.stop();
    for(int i=0;i<2048;++i) { env.process(); }
    check(!env.active(),"note-off during attack retires");

    Patch patch;patch.oscillator1=patch.oscillator2=Waveform::sine;
    patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
    patch.ti2AmplitudeVelocity=true;patch.ti2AmplitudeVelocityDepth=17;
    patch.ti2Amplitude=true;patch.ti2AmplitudeControls={32,64,64,64,0};
    std::ostringstream saved;check(savePreset(saved,patch),"raw TI2 controls serialize");
    Patch loaded;std::istringstream input(saved.str());check(loadPreset(input,loaded),"raw controls reload");
    check(loaded.ti2Amplitude && loaded.ti2AmplitudeControls==patch.ti2AmplitudeControls&&loaded.ti2AmplitudeVelocity&&loaded.ti2AmplitudeVelocityDepth==17,"raw controls round-trip");
    auto incompleteVelocity=saved.str();const auto velocityLine=incompleteVelocity.find("ti2AmplitudeVelocityDepth ");
    incompleteVelocity.erase(velocityLine,incompleteVelocity.find('\n',velocityLine)-velocityLine+1);std::istringstream missingVelocity(incompleteVelocity);
    check(!loadPreset(missingVelocity,loaded)&&loaded.ti2AmplitudeVelocityDepth==17,"partial velocity metadata is rejected atomically");
    std::istringstream oldRows(saved.str());std::ostringstream oldFile;std::string row;
    while(std::getline(oldRows,row))if(row.rfind("ti2Amplitude",0)!=0)oldFile<<row<<'\n';
    std::istringstream oldInput(oldFile.str());Patch oldPatch;
    check(loadPreset(oldInput,oldPatch)&&!oldPatch.ti2Amplitude,"previous v2 presets remain readable");
    auto partial=saved.str();const auto line=partial.find("ti2Amplitude0 ");
    partial.erase(line,partial.find('\n',line)-line+1);std::istringstream partialInput(partial);
    check(!loadPreset(partialInput,loaded),"partial raw control groups are rejected");
    patch.ti2FilterEnvelope=true;patch.ti2FilterEnvelopeControls={32,64,32,48,96};patch.filterEnvelopeSlope=48;
    std::ostringstream filterSaved;check(savePreset(filterSaved,patch),"raw filter controls serialize");
    std::istringstream filterInput(filterSaved.str());
    check(loadPreset(filterInput,loaded)&&loaded.ti2FilterEnvelope &&
        loaded.ti2FilterEnvelopeControls==patch.ti2FilterEnvelopeControls,"filter controls survive native preset round trip");
    std::istringstream filterRows(filterSaved.str());std::ostringstream filterOld;
    while(std::getline(filterRows,row))if(row.rfind("ti2FilterEnvelope",0)!=0)filterOld<<row<<'\n';
    std::istringstream filterOldInput(filterOld.str());
    check(loadPreset(filterOldInput,oldPatch)&&!oldPatch.ti2FilterEnvelope,"older presets retain legacy filter envelope");
    auto filterPartial=filterSaved.str();const auto filterLine=filterPartial.find("ti2FilterEnvelope0 ");
    filterPartial.erase(filterLine,filterPartial.find('\n',filterLine)-filterLine+1);std::istringstream filterPartialInput(filterPartial);
    check(!loadPreset(filterPartialInput,loaded),"partial filter control group fails atomically");
    patch.ti2FilterEnvelope=false;
    Engine a,b;auto resource=tables();
    check(a.setTI2EnvelopeTables(resource),"valid native resource installs");
    const auto originalResource=resource;resource.attack.fill(1);
    check(b.setTI2EnvelopeTables(originalResource),"independent resource installs");
    check(a.setPatch(patch)&&b.setPatch(patch),"recovered amplitude patch installs");
    a.noteOn(69,100);b.noteOn(69,100);
    check(!a.setTI2EnvelopeTables(resource),"resource replacement rejected while playing");
    constexpr unsigned size=16384;
    std::vector<float> al(size),ar(size),bl(size),br(size);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    a.render(al.data(),ar.data(),size);
    for(unsigned i=0;i<size;){const unsigned n=std::min(37u,size-i);b.render(bl.data()+i,br.data()+i,n);i+=n;}
    allocation_probe::trackAllocations=false;
    check(allocation_probe::allocations==0,"native kernel audio path does not allocate");
    check(al==bl && ar==br,"audio is invariant to nonaligned host block boundaries");
    double energy=0;for(float v:al)energy+=v*v;check(energy>.01,"recovered stages drive audible synthesis");
    a.panic();check(a.activeVoices()==0,"panic clears recovered voices");
    bool rejected=false;try{a.prepare(96000);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected && a.sampleRate()==48000,"unsupported rate fails atomically");
    a.prepare(44100);check(a.sampleRate()==44100,"validated second sample rate prepares");
    auto invalid=originalResource;invalid.decay[0]=-1;
    check(!a.setTI2EnvelopeTables(invalid),"invalid signed resources rejected");
    {
    Engine latent;check(latent.setTI2EnvelopeTables(tables()),"latent-control test resource installs");Patch latentPatch;latentPatch.filter1Mode=latentPatch.filter2Mode=FilterMode::bypass;
    check(latent.setPatch(latentPatch),"latent-control patch installs");latent.noteOn(60,100);std::array<float,128> latentL{},latentR{};latent.render(latentL.data(),latentR.data(),128);
    latentPatch.ti2FilterEnvelopeControls[0]=64;latentPatch.filterEnvelopeSlope=32;
    check(latent.setPatch(latentPatch)&&latent.activeVoices()==1,"editing inactive experimental controls preserves sounding legacy voices");
    Patch fp;fp.oscillator1=fp.oscillator2=Waveform::saw;fp.cutoffHz=200;fp.filterEnvelopeOctaves=4;fp.amplitude={0,0,1,0};
    fp.ti2FilterEnvelope=true;fp.ti2FilterEnvelopeControls={64,96,32,64,96};fp.filterEnvelopeSlope=32;
    std::ostringstream filterSaved;check(savePreset(filterSaved,fp),"raw filter envelope metadata saves");
    std::istringstream filterInput(filterSaved.str());Patch reloaded;
    check(loadPreset(filterInput,reloaded)&&reloaded.ti2FilterEnvelope&&reloaded.filterEnvelopeSlope==32,"raw filter envelope mode and canonical existing slope reload");
    for(const unsigned stage:{0u,1u,2u,4u})check(reloaded.ti2FilterEnvelopeControls[stage]==fp.ti2FilterEnvelopeControls[stage],"raw filter ADSR survives serialization");
    std::istringstream rows(filterSaved.str());std::ostringstream legacyFile;std::string filterRow;
    while(std::getline(rows,filterRow))if(filterRow.rfind("ti2FilterEnvelope",0)!=0)legacyFile<<filterRow<<'\n';
    std::istringstream legacyInput(legacyFile.str());check(loadPreset(legacyInput,reloaded)&&!reloaded.ti2FilterEnvelope,"legacy presets keep legacy filter envelope");
    auto partialFilter=filterSaved.str();auto missingLine=partialFilter.find("ti2FilterEnvelope0 ");partialFilter.erase(missingLine,partialFilter.find('\n',missingLine)-missingLine+1);
    std::istringstream partialFilterInput(partialFilter);check(!loadPreset(partialFilterInput,reloaded),"partial filter raw group is rejected atomically");
    Engine fa,fb,fl;const auto filterResource=tables();check(fa.setTI2EnvelopeTables(filterResource)&&fb.setTI2EnvelopeTables(filterResource)&&fl.setTI2EnvelopeTables(filterResource),"filter envelope resources install");
    check(fa.setPatch(fp)&&fb.setPatch(fp),"native raw filter envelope binds");fp.ti2FilterEnvelope=false;check(fl.setPatch(fp),"legacy filter envelope comparison binds");
    fa.noteOn(69,100);fb.noteOn(69,100);fl.noteOn(69,100);std::vector<float> ll(size),lr(size);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;fa.render(al.data(),ar.data(),size);
    for(unsigned j=0;j<size;){const auto count=std::min(37u,size-j);fb.render(bl.data()+j,br.data()+j,count);j+=count;}
    allocation_probe::trackAllocations=false;check(allocation_probe::allocations==0&&al==bl&&ar==br,"filter envelope is allocation-free and host-block independent");
    fl.render(ll.data(),lr.data(),size);double difference=0;for(unsigned j=0;j<size;++j)difference+=std::abs(al[j]-ll[j]);check(difference>1e-3,"recovered filter envelope reaches audible cutoff modulation");
    }
    {
    // The new velocity path must drive audio, leave old-resource playback intact,
    // and keep its cached gain independent of callback partitioning.
    std::array<float,size> ll{},lr{};
    Engine va,vb,vlegacy;auto velocityResource=tables();velocityResource.hasVelocityGuard=true;velocityResource.velocityGuard=123;
    check(va.setTI2EnvelopeTables(velocityResource)&&vb.setTI2EnvelopeTables(velocityResource),"velocity resource installs");
    auto noGuard=velocityResource;noGuard.hasVelocityGuard=false;check(vlegacy.setTI2EnvelopeTables(noGuard),"legacy resource remains supported");
    Patch vp;vp.oscillator1=vp.oscillator2=Waveform::sine;vp.filter1Mode=vp.filter2Mode=FilterMode::bypass;
    vp.amplitude={0,0,1,0};vp.gain=.01;vp.amplitudeVelocityAmount=0;vp.ti2AmplitudeVelocity=true;vp.ti2AmplitudeVelocityDepth=127;
    check(va.setPatch(vp)&&vb.setPatch(vp)&&vlegacy.setPatch(vp),"native velocity metadata binds");
    va.noteOn(69,32);vb.noteOn(69,32);vlegacy.noteOn(69,32);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    va.render(al.data(),ar.data(),size);for(unsigned j=0;j<size;){auto n=std::min(37u,size-j);vb.render(bl.data()+j,br.data()+j,n);j+=n;}
    allocation_probe::trackAllocations=false;check(!allocation_probe::allocations&&al==bl&&ar==br,"cached velocity gain is allocation-free and callback-independent");
    vlegacy.render(ll.data(),lr.data(),size);double nativeEnergy=0,legacyEnergy=0;
    for(unsigned j=0;j<size;++j){check(std::isfinite(al[j]),"finite native velocity output");nativeEnergy+=al[j]*al[j];legacyEnergy+=ll[j]*ll[j];}
    check(nativeEnergy>0&&nativeEnergy<legacyEnergy/8,"recovered velocity lookup attenuates audible output beyond legacy neutral fallback");
    auto signedEndpoint=velocityResource;check(ti2::amplitudeVelocityWord(signedEndpoint,0,127)<0,"inverse full-velocity endpoint safely uses the preceding private lookup word");
    check(ti2::amplitudeVelocityWord(signedEndpoint,127,0)==0,"MIDI velocity zero is note-off");
    if(argc==2) {
        std::ifstream resourceFile(argv[1]);ti2::EnvelopeTables actual;
        check(ti2::loadEnvelopeTables(resourceFile,actual)&&actual.hasVelocityGuard,"optional original velocity resource loads");
        for(unsigned depth=0;depth<128;++depth)for(unsigned velocity=0;velocity<128;++velocity) {
            const auto word=ti2::amplitudeVelocityWord(actual,depth,velocity);
            check(word>=-8388608&&word<=8388607,"original velocity endpoint/interpolation sweep stays in range");
        }
    }
    }
    std::cout<<"PASS: audible TI2 stages, slopes, retrigger, lifecycle, preset controls, blocks, allocation and rates\n";
}
