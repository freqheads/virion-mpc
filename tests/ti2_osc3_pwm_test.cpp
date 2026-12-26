#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <vector>

namespace {
using namespace virion;
constexpr unsigned frameCount=1536;
unsigned renderCount=0,allocationErrors=0,finiteErrors=0,levelErrors=0;
double maximumPeak=0;

// Plugin-specific portable fixture: no resource files and no host transport.
Patch patch(unsigned flags,Waveform third,bool muted,unsigned edit) {
    Patch p;
    p.oscillator1=Waveform::pulse;p.oscillator2=Waveform::triangle;
    p.oscillator3=third;p.classicWaveIds[2]=0;
    p.ti2ClassicPulseWidth=(flags&1)!=0;p.ti2OscillatorMix=(flags&2)!=0;
    p.tiModulation.enabled=true;
    p.oscillator12Level=muted?.2:0.;p.oscillator3Level=muted?0.:.6;
    p.oscillatorMix=.4;p.pulseWidth=.35;p.pulseWidth2=.75;
    p.gain=.01;p.amplitude={0,0,1,0};p.amplitudeVelocityAmount=0;
    p.unison=UnisonCount::four;p.unisonPhaseSpread=0;
    p.unisonDetuneCents=0;p.unisonStereoSpread=0;p.detuneCents=0;
    p.filter1Mode=p.filter2Mode=FilterMode::lowpass12;
    p.cutoffHz=p.cutoff2Hz=14000;p.resonanceQ=p.resonance2Q=.5;
    p.filterRouting=FilterRouting::parallel;p.filterBalance=1;
    if(edit==1)p.pulseWidth=.45;
    if(edit==2)p.pulseWidth2=.65;
    if(edit>=3){auto& s=p.tiModulation.slots[0];s.source=24;
        s.destinations[0]=edit==3?7:12;s.amounts[0]=4;}
    return p;
}

std::vector<float> render(const Patch& p,unsigned mode,unsigned block) {
    auto e=std::make_unique<Engine>(48000);
    if(!e->setPatch(p)||!e->setSharedUnisonFilter((mode&1)!=0)||
       !e->setPairedFilterProcessing((mode&2)!=0))throw "fixture setup rejected";
    e->prepare(48000);
    std::vector<float> result(2*frameCount);
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    e->noteOn(60,100);
    for(unsigned at=0;at<frameCount;){const unsigned n=std::min(block,frameCount-at);
        e->render(result.data()+at,result.data()+frameCount+at,n);at+=n;}
    allocation_probe::trackAllocations=false;
    allocationErrors+=allocation_probe::allocations!=0;
    double peak=0;
    for(float sample:result){finiteErrors+=!std::isfinite(sample);
        peak=std::max(peak,std::abs(double(sample)));}
    levelErrors+=peak==0||peak>=1;maximumPeak=std::max(maximumPeak,peak);
    ++renderCount;return result;
}
}

int main() {
    unsigned routingErrors=0,nativeBehaviorErrors=0,partitionErrors=0,mutedErrors=0;
    unsigned routingChecks=0,nativeChecks=0,partitionChecks=0,mutedChecks=0;
    uint64_t excludedFingerprint=1469598103934665603ULL;
    const std::array<virion::Waveform,5> waves{{virion::Waveform::pulse,virion::Waveform::saw,
        virion::Waveform::sine,virion::Waveform::triangle,virion::Waveform::classic}};
    try {
        for(unsigned mode=0;mode<4;++mode)for(unsigned flags=0;flags<4;++flags)
        for(unsigned muted=0;muted<2;++muted){
            std::array<std::vector<float>,5> mutedReference;
            for(unsigned wave=0;wave<waves.size();++wave){
                const auto reference=render(patch(flags,waves[wave],muted,0),mode,256);
                for(unsigned edit=0;edit<5;++edit){
                    const auto a=edit==0?reference:render(patch(flags,waves[wave],muted,edit),mode,256);
                    const auto b=render(patch(flags,waves[wave],muted,edit),mode,37);
                    partitionErrors+=a!=b;++partitionChecks;
                    if(muted){if(wave==0)mutedReference[edit]=a;
                        else{mutedErrors+=a!=mutedReference[edit];++mutedChecks;}}
                    if(wave==0&&!muted&&edit!=0){
                        const bool same=a==reference;
                        if(flags==3){routingErrors+=same!=(edit==1||edit==3);++routingChecks;}
                        else{nativeBehaviorErrors+=same!=(edit==2||edit==4);++nativeChecks;}
                    }
                    // Scalar fingerprint permits an external immutable-variant guard
                    // without writing PCM. The sealed resource-backed cohort also
                    // compares complete arrays directly.
                    if(flags!=3||wave!=0||muted)for(float sample:a){uint32_t bits=0;
                        std::memcpy(&bits,&sample,sizeof(bits));excludedFingerprint=(excludedFingerprint^bits)*1099511628211ULL;}
                }
            }
        }
    } catch(const char* message){std::cerr<<message<<'\n';return 2;}
    const unsigned errors=routingErrors+nativeBehaviorErrors+partitionErrors+
        mutedErrors+allocationErrors+finiteErrors+levelErrors;
    std::cout<<"{\"renders\":"<<renderCount<<",\"routing_checks\":"<<routingChecks
        <<",\"routing_errors\":"<<routingErrors<<",\"native_first_width_checks\":"<<nativeChecks
        <<",\"native_first_width_errors\":"<<nativeBehaviorErrors
        <<",\"partition_checks\":"<<partitionChecks<<",\"partition_errors\":"<<partitionErrors
        <<",\"muted_source3_wave_checks\":"<<mutedChecks<<",\"muted_source3_errors\":"<<mutedErrors
        <<",\"allocation_errors\":"<<allocationErrors<<",\"nonfinite_errors\":"<<finiteErrors
        <<",\"level_errors\":"<<levelErrors<<",\"maximum_peak\":"<<std::setprecision(17)<<maximumPeak
        <<",\"excluded_fingerprint\":"<<excludedFingerprint<<",\"errors\":"<<errors
        <<",\"resource_files\":0,\"pcm_output_files\":0,\"paired_preference_fallback_only\":true}\n";
    return errors?1:0;
}
