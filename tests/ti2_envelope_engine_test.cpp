#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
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
}
int main(int argc,char** argv){
    using namespace virion;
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
