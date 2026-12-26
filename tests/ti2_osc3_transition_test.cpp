// Proposal regression only: no original-reference or resource-backed parity claim.
// Link tests/allocation_probe.cpp; use -Iinclude -Itests and the normal DSP Lab pin.
#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "virion/patch_equal.hpp"
#include "allocation_probe.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace virion;
constexpr unsigned frames=1024, warmFrames=512;
constexpr float guard=12345.25f;
bool portableClassicPrimary=false;
unsigned renders=0,checks=0,errors=0,routingChecks=0,partitionChecks=0;
unsigned heldChecks=0,roundtripChecks=0,allocationChecks=0,boundsChecks=0;
unsigned transitionRuns=0,transitionPartitionChecks=0,transitionRoutingChecks=0;
unsigned transitionVoiceChecks=0,endpointChecks=0;
unsigned finiteErrors=0,allocationErrors=0,boundsErrors=0,levelErrors=0;
std::size_t maximumRenderAllocations=0,maximumSetPatchAllocations=0;
double maximumPeak=0;
void check(bool yes,const char* label) {
    ++checks;if(!yes){++errors;std::cerr<<"FAIL "<<label<<'\n';}
}
Patch fixture(unsigned flags,Waveform wave,double shape,unsigned edit=0) {
    Patch p;
    p.oscillator1=Waveform::pulse;p.oscillator2=Waveform::triangle;
    p.oscillator3=wave;p.classicWaveIds[2]=0;p.classicShapes[2]=shape;
    p.ti2ClassicPulseWidth=(flags&1)!=0;p.ti2OscillatorMix=(flags&2)!=0;
    p.tiModulation.enabled=true;p.oscillator12Level=0;p.oscillator3Level=.6;
    p.oscillatorMix=.4;p.pulseWidth=.35;p.pulseWidth2=.75;
    p.gain=.01;p.amplitude={0,0,1,0};p.amplitudeVelocityAmount=0;
    p.unison=UnisonCount::four;p.unisonPhaseSpread=0;
    p.unisonDetuneCents=0;p.unisonStereoSpread=0;p.detuneCents=0;
    p.filter1Mode=p.filter2Mode=FilterMode::lowpass12;
    p.cutoffHz=p.cutoff2Hz=14000;p.resonanceQ=p.resonance2Q=.5;
    p.filterRouting=FilterRouting::parallel;p.filterBalance=1;
    if(portableClassicPrimary) {
        p.oscillator1=p.oscillator2=Waveform::classic;
        p.filter1Mode=p.filter2Mode=FilterMode::lowpass24;
    }
    if(edit==1)p.pulseWidth=.45;
    if(edit==2)p.pulseWidth2=.65;
    if(edit>=3){auto& s=p.tiModulation.slots[0];s.source=24;
        s.destinations[0]=edit==3?7:12;s.amounts[0]=4;}
    return p;
}
struct Tracking {
    Tracking(){allocation_probe::allocations=0;allocation_probe::trackAllocations=true;}
    ~Tracking(){allocation_probe::trackAllocations=false;}
};
// Engine::setPatch is a control operation. Count its allocations separately;
// the zero-allocation assertion covers noteOn and render, like the parent test.
void setHeld(Engine& engine,const Patch& p) {
    bool accepted=false;std::size_t count=0;
    {Tracking tracking;accepted=engine.setPatch(p);count=allocation_probe::allocations;}
    maximumSetPatchAllocations=std::max(maximumSetPatchAllocations,count);
    if(!accepted)throw std::runtime_error("held setPatch rejected");
}
void renderInto(Engine& engine,std::vector<float>& samples,unsigned count,unsigned block,bool note) {
    samples.assign(2*(count+2),guard);std::size_t allocations=0;
    {Tracking tracking;if(note)engine.noteOn(60,100);
        for(unsigned at=0;at<count;){const unsigned n=std::min(block,count-at);
            engine.render(samples.data()+1+at,samples.data()+count+3+at,n);at+=n;}
        allocations=allocation_probe::allocations;}
    ++renders;++allocationChecks;
    maximumRenderAllocations=std::max(maximumRenderAllocations,allocations);
    allocationErrors+=allocations!=0;
    const bool intact=samples[0]==guard&&samples[count+1]==guard&&
        samples[count+2]==guard&&samples[2*count+3]==guard;
    ++boundsChecks;boundsErrors+=!intact;
    double peak=0;
    for(unsigned channel=0;channel<2;++channel)for(unsigned i=0;i<count;++i){
        const float value=samples[1+channel*(count+2)+i];
        finiteErrors+=!std::isfinite(value);peak=std::max(peak,std::abs(double(value)));}
    maximumPeak=std::max(maximumPeak,peak);levelErrors+=peak==0||peak>=1;
}
std::unique_ptr<Engine> engine(const Patch& p,unsigned mode) {
    auto e=std::make_unique<Engine>(48000);
    if(!e->setPatch(p)||!e->setSharedUnisonFilter((mode&1)!=0)||
       !e->setPairedFilterProcessing((mode&2)!=0))throw std::runtime_error("setup rejected");
    e->prepare(48000);return e;
}
std::vector<float> render(const Patch& p,unsigned mode,unsigned block) {
    auto e=engine(p,mode);std::vector<float> samples;
    renderInto(*e,samples,frames,block,true);return samples;
}
std::vector<float> held(const Patch& initial,const Patch& target,unsigned mode,unsigned block) {
    auto e=engine(initial,mode);std::vector<float> warm,result;
    renderInto(*e,warm,warmFrames,block,true);
    const auto voices=e->activeVoices();setHeld(*e,target);
    ++heldChecks;check(voices>0&&e->activeVoices()==voices,"held edit preserves active voice count");
    renderInto(*e,result,frames,block,false);return result;
}
bool widthAudible(Waveform wave,double shape) {
    return wave==Waveform::pulse||shape>64.0/127.0;
}
bool shouldChange(unsigned flags,Waveform wave,double shape,unsigned edit) {
    if(!widthAudible(wave,shape))return false;
    return flags==3?(edit==2||edit==4):(edit==1||edit==3);
}
using Transition=std::array<std::vector<float>,4>;
// All paths edit at absolute samples512,1536,2560,3584. Each segment
// deliberately ends at the edit boundary even when block37 leaves a remainder.
Transition transition(unsigned flags,unsigned mode,unsigned block,unsigned edit) {
    auto initial=fixture(flags,Waveform::pulse,1);
    initial.ti2ClassicSourceGain=false;
    auto e=engine(initial,mode);std::vector<float> warm;Transition result;
    renderInto(*e,warm,warmFrames,block,true);
    const std::array<double,4> targets{{1,.75,64.0/127.0,1}};
    for(unsigned stage=0;stage<targets.size();++stage){
        auto target=fixture(flags,Waveform::classic,targets[stage],edit);
        target.ti2ClassicSourceGain=false;
        const auto voices=e->activeVoices();setHeld(*e,target);
        ++transitionVoiceChecks;
        check(voices>0&&e->activeVoices()==voices,"Pulse Classic transition preserves active voices");
        renderInto(*e,result[stage],frames,block,false);
    }
    ++transitionRuns;return result;
}
}
int main(int argc,char** argv) {
    portableClassicPrimary=argc==2 && std::string(argv[1])=="--portable-classic";
    if(argc!=1 && !portableClassicPrimary)return 2;
    try {
        // Pulse once, then Classic spanning spectral/saw and pulse-bearing sides.
        const std::array<double,5> shapes{{0,.25,64.0/127.0,.75,1}};
        for(unsigned mode=0;mode<4;++mode)for(unsigned flags=0;flags<4;++flags)
        for(unsigned sourceCase=0;sourceCase<6;++sourceCase){
            const auto wave=sourceCase==0?Waveform::pulse:Waveform::classic;
            const double shape=sourceCase==0?1:shapes[sourceCase-1];
            const auto base=fixture(flags,wave,shape);
            const auto reference=render(base,mode,256);
            const auto heldReference=held(base,base,mode,256);
            for(unsigned edit=0;edit<5;++edit){
                const auto target=fixture(flags,wave,shape,edit);
                const auto a=edit==0?reference:render(target,mode,256);
                const auto b=render(target,mode,37);
                ++partitionChecks;check(a==b,"fresh block partition exact");
                const auto h=edit==0?heldReference:held(base,target,mode,256);
                const auto h37=held(base,target,mode,37);
                ++partitionChecks;check(h==h37,"held block partition exact");
                if(edit){const bool changed=shouldChange(flags,wave,shape,edit);
                    ++routingChecks;check((a!=reference)==changed,"fresh effective width routing");
                    ++routingChecks;check((h!=heldReference)==changed,"held effective width routing");}
                // Every variant, including modulation destinations7/12, survives
                // the maintained preset API before its sound is compared.
                std::ostringstream saved;const bool wrote=savePreset(saved,target);
                Patch restored;std::istringstream input(saved.str());
                const bool read=wrote&&loadPreset(input,restored);
                ++roundtripChecks;check(read&&samePatch(target,restored),"preset field roundtrip");
                if(read){++roundtripChecks;
                    check(render(restored,mode,256)==a,"preset audio roundtrip");}
            }
        }
        for(unsigned mode=0;mode<4;++mode)for(unsigned flags=0;flags<4;++flags){
            auto pulse=fixture(flags,Waveform::pulse,1);
            auto classic=fixture(flags,Waveform::classic,1);
            pulse.ti2ClassicSourceGain=classic.ti2ClassicSourceGain=false;
            // Source3 Classic otherwise starts at its intentional free-running
            // phase .618..., while legacy Pulse starts at zero. Explicit phase
            // makes this an endpoint transfer check, not a free-phase comparison.
            pulse.ti2OscInitPhase=classic.ti2OscInitPhase=1;
            ++endpointChecks;
            check(render(pulse,mode,256)==render(classic,mode,256),
                "fresh Pulse equals Classic pulse endpoint without source gain");
            const auto baseline=transition(flags,mode,256,0);
            for(unsigned edit=0;edit<3;++edit){
                const auto a=edit==0?baseline:transition(flags,mode,256,edit);
                const auto b=transition(flags,mode,37,edit);
                for(unsigned stage=0;stage<a.size();++stage){
                    ++transitionPartitionChecks;
                    check(a[stage]==b[stage],"held Pulse Classic sequence partition exact");
                    if(edit){
                        const bool activeWidth=flags==3?edit==2:edit==1;
                        // The inactive width must remain null throughout the
                        // sequence. Active-width positivity applies only at
                        // pulse-bearing target shapes: filter history from the
                        // preceding stage can persist at the saw endpoint.
                        if(!activeWidth||stage!=2){
                            ++transitionRoutingChecks;
                            check((a[stage]!=baseline[stage])==activeWidth,
                                "held Pulse Classic sequence effective width routing");
                        }
                    }
                }
            }
        }
    }catch(const std::exception& error){++errors;std::cerr<<error.what()<<'\n';}
    errors+=allocationErrors+boundsErrors+finiteErrors+levelErrors;
    std::cout<<"{\"renders\":"<<renders<<",\"checks\":"<<checks
        <<",\"routing_checks\":"<<routingChecks<<",\"partition_checks\":"<<partitionChecks
        <<",\"held_voice_checks\":"<<heldChecks<<",\"roundtrip_checks\":"<<roundtripChecks
        <<",\"transition_runs\":"<<transitionRuns
        <<",\"transition_partition_checks\":"<<transitionPartitionChecks
        <<",\"transition_routing_checks\":"<<transitionRoutingChecks
        <<",\"transition_voice_checks\":"<<transitionVoiceChecks
        <<",\"fresh_pulse_classic_endpoint_checks\":"<<endpointChecks
        <<",\"allocation_checks\":"<<allocationChecks<<",\"bounds_checks\":"<<boundsChecks
        <<",\"allocation_errors\":"<<allocationErrors<<",\"bounds_errors\":"<<boundsErrors
        <<",\"nonfinite_errors\":"<<finiteErrors<<",\"level_errors\":"<<levelErrors
        <<",\"maximum_render_allocations\":"<<maximumRenderAllocations
        <<",\"maximum_control_set_patch_allocations\":"<<maximumSetPatchAllocations
        <<",\"maximum_peak\":"<<std::setprecision(17)<<maximumPeak
        <<",\"errors\":"<<errors<<",\"frames_per_capture\":"<<frames
        <<",\"held_preroll_frames\":"<<warmFrames
        <<",\"sample_rate\":48000,\"resource_files\":0,\"pcm_output_files\":0"
        <<",\"portable_classic_primary_fixture\":"<<(portableClassicPrimary?"true":"false")
        <<",\"original_reference_claim\":false,\"paired_preference_fallback_only\":true}\n";
    return errors?1:0;
}
