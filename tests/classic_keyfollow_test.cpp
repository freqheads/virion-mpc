#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <memory>
#include <sstream>
#include <vector>
namespace {
void check(bool okay,const char* message){if(!okay){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
using Audio=std::array<std::vector<float>,2>;
virion::Patch patch(unsigned source){
    virion::Patch p;p.oscillator1=p.oscillator2=virion::Waveform::sine;
    p.oscillatorMix=source?1:0;p.detuneCents=0;p.amplitude={0,0,1,0};p.gain=.1;
    p.filter1Mode=p.filter2Mode=virion::FilterMode::bypass;
    p.ti2PitchControls=true;p.ti2FineRaw=0;p.ti2OscInitPhase=1;
    return p;
}
virion::ti2::OscillatorTables hyperTables(){
    virion::ti2::OscillatorTables t;t.rateOffset=0x18b4ec;t.hasSubMix=true;
    for(unsigned i=0;i<65;++i)t.exponential[i]=int32_t(std::min(8388607.0,std::round(std::exp2(double(i)/64-1)*8388608.0)));
    t.distribution.fill(0x400000);for(unsigned i=19;i<28;++i)t.distribution[i]=0x7fffff;
    for(unsigned i=0;i<5;++i)t.density[i]=int32_t(std::min(8388607u,i*2097152u));
    for(unsigned i=0;i<33;++i)t.spread[i]=t.subMix[i]=t.pairedGain[i]=int32_t(std::min(8388607u,i*262144u));
    for(unsigned i=0;i<128;++i)t.impulse[i]=0x7fffff;
    return t;
}
struct OriginalResources { virion::ti2::OscillatorTables oscillators;virion::ti2::WaveLibrary waves; };
Audio render(const virion::Patch& p,unsigned note,unsigned block=256,bool resources=false,int profile=1,
             const OriginalResources* original=nullptr,int highFine=-1,int classicPitch=-1,bool bank=false,
             std::optional<unsigned> phaseEdit={}){
    auto primary=std::make_unique<virion::Engine>();
    if(profile>=0)check(primary->setTI2ClassicKeyfollow(profile!=0),"explicit instance profile configures before notes");
    if(original){
        check(primary->setTI2Waves(original->waves)&&primary->setTI2OscillatorTables(original->oscillators),"original pitch resources bind");
    } else if(resources){
        virion::ti2::WaveLibrary w;w.indexSharpness.fill(32768);
        auto& table=w.waves[1];table.frames=1;table.bands.push_back({0x7fffff,2,2,false});
        table.samples={-4194304,0,4194304,0,-4194304,0};
        check(primary->setTI2Waves(w)&&primary->setTI2OscillatorTables(hyperTables()),"authored advanced resources bind");
    }
    if(highFine>=0)check(primary->setTI2HighFinePitch(highFine!=0),"high-fine instance profile configures before notes");
    if(classicPitch>=0)check(primary->setTI2ClassicPitch(classicPitch!=0),"classic base-pitch profile configures before notes");
    auto worker=bank?primary->prepareVoiceBank(48000,false,false,false):nullptr;
    check(!bank||bool(worker),"keyfollow worker bank prepares");
    auto& e=bank?*worker:*primary;
    check(e.setPatch(p),"keyfollow patch accepted");e.prepare(48000);e.noteOn(int(note),100);
    if(phaseEdit){
        auto edited=p;edited.ti2OscInitPhase=uint8_t(*phaseEdit);
        check(e.setPatch(edited),"held phase edit accepted");
    }
    Audio result{{std::vector<float>(32768),std::vector<float>(32768)}};
    std::array<virion::Stereo,256> segment{};
    check(block<=segment.size(),"keyfollow fixture block fits the local buffer");
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned at=0;at<result[0].size();at+=block){
        const auto n=std::min<std::size_t>(block,result[0].size()-at);
        if(bank){
            e.renderVoiceBank(segment.data(),n);
            for(unsigned i=0;i<n;++i){result[0][at+i]=float(segment[i].left);result[1][at+i]=float(segment[i].right);}
        } else e.render(result[0].data()+at,result[1].data()+at,n);
    }
    allocation_probe::trackAllocations=false;check(!allocation_probe::allocations,"keyfollow render allocates nothing");
    return result;
}
double frequency(const Audio& audio){
    double first=0,last=0;unsigned count=0;
    for(unsigned i=2048;i+1<audio[0].size();++i){const double a=audio[0][i],b=audio[0][i+1];
        if(a<0&&b>=0){last=i-a/(b-a);if(!count)first=last;++count;}}
    check(count>4,"frequency fixture remains audible");return 48000*(count-1)/(last-first);
}
}
int main(int argc,char** argv){
    using namespace virion;
    // Original fixed-F1 sine probes independently establish these physical
    // note slopes: raw0=-2, raw64=0, raw96=1, raw127=2, centered on MIDI60.
    // These tests exercise audible consumers rather than duplicate helper math.
    const std::array<unsigned,4> keys{{0,64,96,127}};
    const std::array<int,4> slopes{{-2,0,1,2}};
    for(unsigned source=0;source<2;++source)for(unsigned k=0;k<keys.size();++k)for(unsigned note:{48u,60u,84u}){
        auto p=patch(source);p.ti2KeyfollowRaw[source]=uint8_t(keys[k]);
        const auto audio=render(p,note);const auto expectedNote=60+slopes[k]*(int(note)-60);
        const double expected=440*std::exp2((expectedNote-69.0)/12);
        check(std::abs(1200*std::log2(frequency(audio)/expected))<.02,"nondefault keyfollow reaches selected source frequency");
        auto changed=p;changed.ti2KeyfollowRaw[1-source]=0;
        check(audio==render(changed,note),"other source keyfollow does not alter selected source");
    }
    // Continuous UI overrides replace the existing recovered slope instead of
    // stacking a second key-follow correction over the profile.
    for(unsigned source=0;source<2;++source)for(unsigned raw:{64u,127u})for(unsigned note:{57u,69u,81u})for(double follow:{-1.,0.,1.}) {
        auto p=patch(source);p.oscillator1=p.oscillator2=Waveform::classic;
        p.ti2KeyfollowRaw[source]=uint8_t(raw);p.classicKeyFollow[source]=follow;p.classicKeyFollowOverride[source]=true;
        const double expected=440*std::exp2((60+(int(note)-60)*follow-69)/12);
        check(std::abs(1200*std::log2(frequency(render(p,note))/expected))<.02,"UI override replaces raw keyfollow slope after the existing profile");
    }
    for(unsigned source=0;source<2;++source)for(auto wave:{Waveform::sine,Waveform::saw,Waveform::pulse,Waveform::triangle})for(unsigned note:{57u,81u})for(double follow:{-1.,0.,1.}) {
        auto p=patch(source);p.oscillator1=p.oscillator2=wave;
        p.ti2KeyfollowRaw[source]=127;p.classicKeyFollow[source]=follow;p.classicKeyFollowOverride[source]=true;
        const double expected=440*std::exp2((60+(int(note)-60)*follow-69)/12);
        const auto audio=render(p,note);
        check(std::abs(1200*std::log2(frequency(audio)/expected))<.02,"Classic UI Key Follow reaches legacy basic endpoints without changing waveform mode");
        p.classicKeyFollowOverride[1-source]=true;p.classicKeyFollow[1-source]=-2;
        const auto other=render(p,note);
        double delta=0;
        for(size_t channel=0;channel<audio.size();++channel)for(size_t frame=0;frame<audio[channel].size();++frame)
            delta=std::max(delta,std::abs(double(audio[channel][frame])-other[channel][frame]));
        // The unchanged legacy mixer uses a + mix*(b-a). At mix=1 its
        // cancellation can retain double rounding noise from the muted a.
        check(delta<1e-12,"legacy endpoint Key Follow remains independent per source within mixer rounding");
    }
    for(unsigned source=0;source<2;++source) {
        auto p=patch(source);(source?p.oscillator2:p.oscillator1)=Waveform::saw;
        p.ti2HyperSaw[source]=true;p.hyperDensity[source]=96;p.hyperSpread[source]=64;
        const auto audio=render(p,81,256,true);
        p.classicKeyFollowOverride[source]=true;p.classicKeyFollow[source]=0;
        check(audio==render(p,81,256,true),"Classic override does not change active HyperSaw pitch or audio");
        (source?p.oscillator2:p.oscillator1)=Waveform::sine;
        const double expected=440*std::exp2((60-69.0)/12);
        check(std::abs(1200*std::log2(frequency(render(p,81))/expected))<.02,"stale HyperSaw metadata does not disable the active Classic endpoint override");
    }
    for(unsigned source=0;source<2;++source){
        auto p=patch(source);p.ti2KeyfollowRaw[source]=64;
        const auto audio=render(p,84);check(audio==render(p,84,37),"classic keyfollow ignores host callback partitions");
        check(render(p,84,256,false,-1)==render(p,84,256,false,0),"default leaves the non-imported fixture alone");
        auto neutral=p;neutral.ti2KeyfollowRaw[source]=96;
        check(render(p,84,256,false,-1)==render(neutral,84,256,false,-1),"default preserves legacy source pitch PCM");
        p.ti2PitchControls=false;const auto generic=render(p,84);p.ti2KeyfollowRaw[source]=127;
        check(generic==render(p,84),"native nonTI patch ignores retained raw keyfollow metadata");
        p=patch(source);const auto full=render(p,84);p.ti2PitchControls=false;
        check(full==render(p,84),"default raw96 preserves existing full keytracking PCM");
        p=patch(source);p.ti2KeyfollowRaw[source]=0;const auto center=render(p,60);p.ti2KeyfollowRaw[source]=127;
        check(center==render(p,60),"keyfollow center note is an exact PCM null");
        for(auto wave:{Waveform::saw,Waveform::pulse,Waveform::classic}){
            p=patch(source);(source?p.oscillator2:p.oscillator1)=wave;
            p.ti2KeyfollowRaw[source]=64;const auto held=render(p,84);
            check(held==render(p,60),"all classic source kinds consume the same zero-keytrack law");
        }
        for(bool hyper:{false,true}){
            p=patch(source);(source?p.oscillator2:p.oscillator1)=hyper?Waveform::saw:Waveform::wavetable;
            p.ti2HyperSaw[source]=hyper;p.hyperDensity[source]=96;p.hyperSpread[source]=64;p.wavetableIds[source]=1;
            p.ti2FineRaw=50;p.detuneCents=12;
            const auto before=render(p,84,256,true);p.ti2KeyfollowRaw[source]=64;
            const auto changed=render(p,84,256,true);
            check(before!=changed,"advanced source fallback with nonzero fine consumes keyfollow");
            check(changed==render(p,60,256,true),"advanced zero keytracking holds center pitch");
            check(changed==render(p,84,37,true),"advanced fallback ignores host callback partitions");
            check(render(p,84,256,true,-1)==render(p,84,256,true,0),"advanced fallback remains default off");
            p.ti2PitchControls=false;const auto nonTI=render(p,84,256,true);p.ti2KeyfollowRaw[source]=127;
            check(nonTI==render(p,84,256,true),"nonTI advanced sources ignore retained keyfollow");
        }
        p=patch(source);p.ti2KeyfollowRaw[source]=127;std::ostringstream saved;
        check(savePreset(saved,p),"retained source keyfollow serializes");Patch loaded;std::istringstream input(saved.str());
        check(loadPreset(input,loaded)&&render(loaded,84)==render(p,84),"existing preset metadata restores keyfollow behavior");
    }
    for(bool bank:{false,true})for(unsigned source=0;source<2;++source){
        auto p=patch(source);p.ti2OriginalParameters.present=true;p.ti2OriginalParameters.values[0]=12;
        p.ti2KeyfollowRaw[source]=64;
        const auto capture=[&](const Patch& test,unsigned note,int profile,unsigned block=256,bool resources=false){
            return render(test,note,block,resources,profile,nullptr,-1,-1,bank);
        };
        const auto automatic=capture(p,84,-1,37);
        check(automatic==capture(p,84,1),"ordinary Classic playback uses the recovered law");
        check(automatic!=capture(p,84,0),"explicit OFF bypasses the recovered law");
        check(automatic==capture(p,60,-1),"zero tracking holds the MIDI60 pitch on both render paths");
        auto free=p;free.ti2OscInitPhase=0;
        check(render(p,84,256,false,-1,nullptr,-1,-1,bank,0)==automatic,
              "a held fixed-phase note keeps its admitted keyfollow after a phase edit");
        check(render(free,84,256,false,-1,nullptr,-1,-1,bank,1)==capture(free,84,0),
              "changing a held free-phase note to fixed cannot enable the automatic correction");
        auto synced=p;synced.oscillatorSync=true;
        auto unison=p;unison.unison=UnisonCount::two;
        auto glide=p;glide.tiModulation.portamento=1;
        for(const auto* excluded:{&free,&synced,&unison,&glide})
            check(capture(*excluded,84,-1)==capture(*excluded,84,0),"unqualified Classic contexts leave the pitch route unchanged");
        auto mixed=p;
        (source?mixed.oscillator1:mixed.oscillator2)=Waveform::wavetable;
        mixed.wavetableIds[1-source]=1;
        check(capture(mixed,84,-1,37,true)==capture(mixed,84,0,256,true),
              "mixed wavetable and Classic pairs do not inherit the automatic correction");
        p.classicKeyFollowOverride[source]=true;p.classicKeyFollow[source]=1;
        const auto override=capture(p,84,-1);
        const double expected=440.*std::exp2((84.-69.)/12.);
        check(std::abs(1200*std::log2(frequency(override)/expected))<.02,"manual Classic Key Follow remains a replacement slope");
    }
    // Optional local resources exercise the real prepared-pitch overwrite,
    // including fine/detune fallthrough, without embedding original payloads.
    check(argc==1||argc==3,"optional arguments are oscillator tables and decoded waves");
    if(argc==3){
        auto original=std::make_unique<OriginalResources>();std::ifstream oscillators(argv[1],std::ios::binary),waves(argv[2],std::ios::binary);std::string error;
        check(ti2::loadOscillatorTables(oscillators,original->oscillators,&error)&&original->oscillators.hasRawPitch,"original raw pitch tables load");
        check(ti2::loadWaveLibrary(waves,original->waves,&error),"original decoded waves load");
        for(unsigned source=0;source<2;++source){
            auto p=patch(source);p.ti2CoarseRaw[source]=79;
            (source?p.oscillator2Semitones:p.oscillator1Semitones)=15;
            const auto legacy=render(p,57,256,false,1,original.get());
            check(legacy==render(p,57,256,false,1,original.get(),-1,0),"classic base-pitch profile stays default OFF");
            const auto enabled=render(p,57,256,false,1,original.get(),-1,1);
            check(enabled!=legacy&&frequency(enabled)>frequency(legacy),"non-ET coarse law reaches audible classic pitch");
            check(enabled==render(p,57,37,false,1,original.get(),-1,1),"classic base pitch is callback independent");
            if(source==0){
                p.ti2FineRaw=127;p.detuneCents=100;
                check(enabled==render(p,57,256,false,1,original.get(),-1,1),"muted source2 fine cannot change source1 base correction");
            } else {
                for(unsigned fine:{1u,48u,127u}){
                    p.ti2FineRaw=uint8_t(fine);p.detuneCents=100.0*fine/127;
                    const auto tuned=render(p,57,256,false,1,original.get(),-1,1);
                    check(std::abs(1200*std::log2(frequency(tuned)/frequency(enabled))-p.detuneCents)<.1,"base correction preserves the existing native fine interval, not a recovered TI fine law");
                }
            }
            p=patch(source);p.ti2PitchControls=false;
            check(render(p,57,256,false,1,original.get(),-1,1)==render(p,57,256,false,1,original.get(),-1,0),"nonTI patches ignore classic base correction");
        }
        {
            auto engine=std::make_unique<Engine>();
            check(engine->setTI2Waves(original->waves)&&engine->setTI2OscillatorTables(original->oscillators),"classic pitch lifecycle resources bind");
            check(!engine->setTI2ClassicPitch(true),"classic pitch requires explicit keyfollow profile");
            check(engine->setTI2ClassicKeyfollow(true)&&engine->setTI2ClassicPitch(true),"classic pitch enables in ready context");
            check(!engine->setTI2ClassicKeyfollow(false),"required keyfollow profile cannot be removed");
            auto missingRaw=original->oscillators;missingRaw.hasRawPitch=false;
            check(!engine->setTI2OscillatorTables(missingRaw),"required raw resources cannot be removed");
            check(engine->setPatch(patch(0)),"classic pitch lifecycle patch binds");engine->noteOn(57,100);
            check(engine->setTI2ClassicPitch(true)&&!engine->setTI2ClassicPitch(false),"active classic pitch profile is idempotent but cannot change");
            engine->panic();check(engine->setTI2ClassicPitch(false)&&engine->setTI2ClassicKeyfollow(false),"inactive classic profile dependencies disable in order");
        }
        for(unsigned source=0;source<2;++source)for(unsigned mode=1;mode<=7;++mode){
            auto p=patch(source);(source?p.oscillator2:p.oscillator1)=mode==1?Waveform::saw:Waveform::wavetable;
            p.ti2HyperSaw[source]=mode==1;p.ti2WavePhase=mode!=1;p.wavetableIds[source]=1;
            p.hyperDensity[source]=96;p.hyperSpread[source]=64;p.ti2KeyfollowRaw[source]=64;
            p.ti2WavePWM[source]=mode==3;p.ti2WavePWMWidth[source]=64;
            if(mode>=4){p.ti2GrainMode[source]=uint8_t(mode);p.ti2GrainShift[source]=64;}
            const auto exact=render(p,84,256,false,0,original.get());
            check(render(p,84,256,false,1,original.get(),-1,1)==render(p,84,256,false,1,original.get(),-1,0),"classic base correction leaves selected advanced generators unchanged");
            check(exact==render(p,84,256,false,1,original.get()),"eligible prepared pitch overwrites generic correction exactly once");
            check(exact==render(p,84,37,false,1,original.get()),"prepared pitch ignores callback partitions");
            p.ti2FineRaw=50;p.detuneCents=12;
            const auto enabled=render(p,84,256,false,1,original.get());
            const auto disabled=render(p,84,256,false,0,original.get());
            check(source?enabled!=disabled:enabled==disabled,"fine source2 falls through while source1 keeps exact pitch");
            check(enabled==render(p,84,37,false,1,original.get()),"nonzero fine advanced rendering ignores callback partitions");
            if(source){
                p.ti2FineRaw=0;
                check(render(p,84,256,false,1,original.get())!=render(p,84,256,false,0,original.get()),"native detune alone selects corrected generic fallthrough");
            }
        }
        for(unsigned mode=1;mode<=3;++mode)for(unsigned fine:{0u,63u,99u,107u,127u}){
            auto p=patch(1);p.oscillator2=mode==1?Waveform::saw:Waveform::wavetable;
            p.ti2HyperSaw[1]=mode==1;p.ti2WavePhase=mode!=1;p.ti2WavePWM[1]=mode==3;
            p.wavetableIds[1]=1;p.hyperDensity[1]=96;p.hyperSpread[1]=64;
            p.ti2FineRaw=uint8_t(fine);p.detuneCents=100.0*fine/127.0;
            const auto off=render(p,81,256,false,1,original.get(),0);
            check(off==render(p,81,256,false,1,original.get()),"high-fine profile remains default off");
            const auto on=render(p,81,256,false,1,original.get(),1);
            // Active HyperSaw already admits native Fine in the default engine.
            const bool usesOptionalHighFine=mode==2 && fine>=99;
            check((on!=off)==usesOptionalHighFine,"The optional high-fine profile only changes the admitted ordinary wavetable");
            check(on==render(p,81,37,false,1,original.get(),1),"high-fine profile ignores host callback partitions");
            p.detuneCents-=.1;
            check(render(p,81,256,false,1,original.get(),1)==render(p,81,256,false,1,original.get(),0),"extra native detune rejects high-fine adaptation");
            p=patch(0);p.oscillator1=Waveform::wavetable;p.ti2WavePhase=true;p.wavetableIds[0]=1;
            p.ti2FineRaw=uint8_t(fine);p.detuneCents=100.0*fine/127.0;
            check(render(p,81,256,false,1,original.get(),1)==render(p,81,256,false,1,original.get(),0),"source1 stays unchanged by high-fine profile");
        }
        // Retained unison detune is inactive for the only lane at signed index0.
        // Exercise the audible prepared-pitch consumer with original resources.
        for(bool hyper:{false,true}){
            auto p=patch(1);p.oscillator2=hyper?Waveform::saw:Waveform::wavetable;
            p.ti2HyperSaw[1]=hyper;p.ti2WavePhase=!hyper;p.wavetableIds[1]=1;
            p.hyperDensity[1]=96;p.hyperSpread[1]=64;
            p.ti2FineRaw=127;p.detuneCents=100;
            const auto zero=render(p,81,256,false,1,original.get(),1);
            for(unsigned retained:{0u,48u,127u}){
                p.ti2UnisonDetuneRaw=uint8_t(retained);
                p.unisonDetuneCents=100.0*retained/127.0;
                check(zero==render(p,81,256,false,1,original.get(),1),"singleton retained detune is an exact enabled-profile PCM null");
                check((zero==render(p,81,256,false,1,original.get(),0))==hyper,
                      "Default HyperSaw and opt-in plain wavetable admit singleton Fine");
                check(render(p,81,256,false,1,original.get())==render(p,81,256,false,1,original.get(),0),"retained detune leaves high-fine default off");
                p.unison=UnisonCount::two;
                check(render(p,81,256,false,1,original.get(),1)==render(p,81,256,false,1,original.get(),0),"multiple lanes reject high-fine at Engine boundary");
                p.unison=UnisonCount::one;p.oscillatorMix=0;
                check(render(p,81,256,false,1,original.get(),1)==render(p,81,256,false,1,original.get(),0),"retained detune does not change source1");
                p.oscillatorMix=1;
            }
        }
        {
            ti2::RawPitchInputs input;input.note=81;input.unisonDetune=48;
            ti2::HighFineGuards guards;guards.fineRaw=127;guards.nativeDetune=100;
            ti2::RawPitchFrame output;
            check(ti2::rawUnisonIndex(1,0)==0,"singleton recovered signed unison index is zero");
            check(ti2::prepareHighFine(original->oscillators,input,guards,output),"singleton retained detune accepts recovered high-fine producer");
            for(int index:{-1,1}){
                input.unisonIndex=index;
                check(!ti2::prepareHighFine(original->oscillators,input,guards,output),"nonzero signed unison index remains rejected");
            }
            input.unisonIndex=0;guards.lanes=2;
            check(!ti2::prepareHighFine(original->oscillators,input,guards,output),"multiple lanes remain rejected even at zero index");
        }
        auto lifecycle=std::make_unique<Engine>();
        { auto stale=patch(1);stale.ti2HyperSaw[1]=true;stale.oscillator2=Waveform::sine;
          stale.ti2FineRaw=127;stale.detuneCents=100;
          check(render(stale,81,256,false,1,original.get(),1)==render(stale,81,256,false,1,original.get(),0),"stale HyperSaw metadata does not adapt a classic oscillator"); }
        check(lifecycle->setTI2Waves(original->waves)&&lifecycle->setTI2OscillatorTables(original->oscillators),"high-fine lifecycle resources bind");
        check(!lifecycle->setTI2HighFinePitch(true),"high-fine enable requires keyfollow profile");
        check(lifecycle->setTI2ClassicKeyfollow(true)&&lifecycle->setTI2HighFinePitch(true),"high-fine enable accepts ready context");
        check(lifecycle->setPatch(patch(0)),"high-fine lifecycle patch binds");lifecycle->noteOn(81,100);
        check(lifecycle->setTI2HighFinePitch(true)&&!lifecycle->setTI2HighFinePitch(false),"active high-fine setting is idempotent but cannot change");
        lifecycle->panic();check(lifecycle->setTI2HighFinePitch(false),"high-fine disables after panic");
    }
    { Engine missing;check(!missing.setTI2HighFinePitch(true),"high-fine profile rejects missing original resources");
      check(!missing.setTI2ClassicPitch(true)&&missing.setTI2ClassicPitch(false),"classic base profile rejects missing resources and remains OFF"); }
    auto active=std::make_unique<Engine>();check(active->setPatch(patch(0)),"active profile fixture binds");active->prepare(48000);active->noteOn(69,100);
    check(!active->setTI2ClassicKeyfollow(true),"profile cannot change during active voices");active->panic();
    check(active->setTI2ClassicKeyfollow(true),"profile can change after panic");
    std::cout<<"PASS: primary source keyfollow isolation, physical pitch, guards, serialization and allocation-free partitions\n";
}
