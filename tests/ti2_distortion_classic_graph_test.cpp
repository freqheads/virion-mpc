#include "virion/ti2_word_output_runtime.hpp"
#include "virion/ti2_word_output_plan.hpp"
#include "allocation_probe.hpp"
#include "ti2_distortion_native_fixture.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>
namespace c=virion::ti2::distortion_classic_word;
namespace wo=virion::ti2::word_output;
static std::vector<unsigned char> read(const char* path){std::ifstream f(path,std::ios::binary);return {(std::istreambuf_iterator<char>(f)),{}};}
static wo::Resources resources(){
 wo::Resources r;r.volume.hasSustainSlope=true;for(unsigned i=0;i<33;++i){r.volume.sustain[i]=int(std::int64_t(i)*i*8388607/1024);r.postmix.master[i]=int(std::int64_t(i)*8388607/32);}
 r.postmix.descriptorCount=2;r.postmix.descriptor[0]={0x51ec4,0x55440,0x520b7,12};r.postmix.descriptor[1]={0x51ec9,0x55440,0x520b7,28};for(auto& route:r.postmix.route)route={0x451ec4,0,1};return r;
}
static wo::Setup setup(){
 wo::Setup s;s.sampleRate=48000;s.owner=67;s.generation=1;s.graph={wo::Branch::absent,wo::Branch::present,wo::Branch::absent,wo::Branch::absent,wo::Branch::absent,wo::Branch::absent,wo::Branch::absent,0};s.highpass={4194304,0,0};
 s.single={{0x7f0000,0x500000,0x400000,0x7f0000,true},{false,true,true},0x451ec4,0,8388607,0,0x7f0000,0x741e5};return s;
}
static wo::Visit visit(){wo::Visit v;v.classicEqPhaserNull=virion::ti2::classic_eq_phaser::ImmediateNull{0,0,0,0,0};v.classicReverbNull=virion::ti2::classic_reverb::ImmediateNull{0,0};v.owner=67;v.generation=1;v.commonGain=0x400000;v.silence.countdown=1;v.program.voices=1;v.program.deadline=0x33ae;v.program.reload=0x33ae;v.patchVolumeCoordinate=0x500000;v.decrement=64;v.coefficients.values[0]={0x520b7,0};return v;}

static void verifyHardCurveOwner(c::Resources curve,const c::ControlResources& control,bool synthetic) {
 namespace cm=virion::ti2::canonical_memory;
 constexpr unsigned firstAddress=0x45b61-512;
 if(synthetic)curve.drive.fill(0x600000); // The ordinary synthetic fixture never reaches the live neighbor.
 auto r=resources();r.classicDistortion=wo::ClassicDistortionResources{control,curve};
 auto settings=setup();settings.rateWord=control.firstOrder.rateWords[1];
 settings.graph.distortion=wo::Branch::present;settings.graph.distortionSelector=4;
 c::GraphVisit raw;raw.mix=0x7fffff;raw.unity=0x7fffff;raw.rate=settings.rateWord;
 raw.legacySelector=4;raw.legacy={0x200000,0x7fffff};
 const auto coefficients=c::controls(curve,4,raw.legacy);
 assert(coefficients&&coefficients->scale>257&&coefficients->scale<=512);
 const unsigned liveIndex=511+unsigned(coefficients->scale);
 assert(firstAddress+liveIndex>=0x45c63);
 cm::Owner owner;
 std::vector<cm::Seed> seed;
 for(unsigned i=0;i<curve.curve[3].size();++i) {
  const auto word=int(i)*2048-0x100000;
  curve.curve[3][i]=word;curve.initialized[3][i]=1;
  if(i!=liveIndex+1)seed.push_back({cm::Area::y,firstAddress+i,word});
 }
 assert(owner.prepare(seed.data(),seed.size())==cm::Status::applied);
 raw.hardCurveOwner=&owner;
 auto runtime=std::make_unique<wo::Runtime>(),baseline=std::make_unique<wo::Runtime>();
 auto output=std::make_unique<wo::SingleOutputOwner>(),baseOutput=std::make_unique<wo::SingleOutputOwner>();
 assert(runtime->construct(r,settings)==wo::Status::applied);
 assert(baseline->construct(r,settings)==wo::Status::applied);
 assert(output->construct(r,settings.single,{})==wo::Status::applied);
 assert(baseOutput->construct(r,settings.single,{})==wo::Status::applied);
 auto v=visit();v.classicDistortion=raw;v.classicDistortionResources=curve;
 wo::Stereo input{};input[0].fill(-0x800000);input[1].fill(0x7fffff);
 wo::Result result,baseResult;result.words[0][0]=11;
 // The archived snapshot deliberately contains the missing current word.
 // The live visit must reject without consuming a snapshot or publishing audio.
 assert(runtime->process(input,v,*output,result)==wo::Status::invalidInput&&result.words[0][0]==11);
 assert(owner.write(cm::Area::p,firstAddress+liveIndex+1,curve.curve[3][liveIndex+1])==cm::Status::applied);
 auto dryVisit=v;dryVisit.classicDistortion->hardCurveOwner=nullptr;
 assert(runtime->process(input,v,*output,result)==wo::Status::applied);
 assert(baseline->process(input,dryVisit,*baseOutput,baseResult)==wo::Status::applied&&result.words==baseResult.words);
 const auto first=result.words;
 assert(owner.write(cm::Area::y,firstAddress+liveIndex+1,-0x300000)==cm::Status::applied);
 assert(runtime->process(input,v,*output,result)==wo::Status::applied);
 assert(baseline->process(input,dryVisit,*baseOutput,baseResult)==wo::Status::applied);
 assert(result.words[0]==baseResult.words[0]&&result.words[1]!=baseResult.words[1]&&result.words!=first);
 assert(owner.write(cm::Area::x,firstAddress+liveIndex+1,curve.curve[3][liveIndex+1])==cm::Status::applied);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 assert(runtime->process(input,v,*output,result)==wo::Status::applied);
 allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
}

int main(int argc,char** argv){
 assert(argc==1||argc==4);
 std::optional<c::Resources> curve=distortion_native_fixture::legacy();
 std::optional<c::ControlResources> control=distortion_native_fixture::controls();
 std::optional<virion::ti2::main_graph::Resources> plan;
 if(argc==4){
  const auto a=read(argv[1]),b=read(argv[2]),p=read(argv[3]);
  curve=c::Resources::parse(a.data(),a.size());control=c::ControlResources::parse(b.data(),b.size());plan=virion::ti2::main_graph::Resources::parse(p.data(),p.size());
  assert(curve&&control&&plan);assert(!c::ControlResources::parse(b.data(),b.size()-1));
 }
 assert(curve&&curve->valid()&&control&&control->valid());
 assert(!c::ControlResources::parse(nullptr,0));assert(!c::trebleCoefficients(*control,-1,0));assert(!c::highcutCoefficients(*control,0x800000,0,0));
 auto r=resources();r.classicDistortion=wo::ClassicDistortionResources{*control,*curve};auto s=setup();s.rateWord=control->firstOrder.rateWords[1];s.graph.distortion=wo::Branch::present;s.graph.distortionSelector=1;
 assert(wo::admit(r,s)==wo::Status::applied);auto bad=s;bad.rateWord++;assert(wo::admit(r,bad)==wo::Status::invalidInput);bad=s;bad.graph.distortionSelector=5;assert(wo::admit(r,bad)==wo::Status::missingResource);bad=s;bad.graph.preHighpass=wo::Branch::present;assert(wo::admit(r,bad)==wo::Status::unsupportedPreHighpass);
 wo::Runtime runtime,baseline;wo::SingleOutputOwner output,baseOutput;assert(runtime.construct(r,s)==wo::Status::applied);assert(output.construct(r,s.single,{})==wo::Status::applied);auto baseSetup=s;baseSetup.graph.distortion=wo::Branch::absent;assert(baseline.construct(r,baseSetup)==wo::Status::applied);assert(baseOutput.construct(r,s.single,{})==wo::Status::applied);
 wo::Stereo input{};for(unsigned i=0;i<64;++i){input[0][i]=int(i)*7777;input[1][i]=-int(i)*17171;}
 c::Graph reference;assert(reference.construct(1));c::GraphVisit raw;raw.mix=0x358187;raw.treble=0x5f9173;raw.highcut=0x6c2311;raw.unity=0x7fffff;raw.reload=128;raw.rate=s.rateWord;raw.legacySelector=1;raw.legacy={0x200000,0x471893};
 auto v=visit();v.classicDistortion=raw;wo::Result result,baseResult;
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 for(unsigned test=0;test<128;++test){
  raw.mix=test%7==0?0x7fffff:raw.mix;raw.treble=test%11==0?0:raw.treble;raw.highcut=test%13==0?0:raw.highcut;v.classicDistortion=raw;
  auto prepared=input;assert(reference.processOriginal(*curve,*control,raw,prepared));assert(runtime.process(input,v,output,result)==wo::Status::applied);assert(baseline.process(prepared,v,baseOutput,baseResult)==wo::Status::applied);assert(result.words==baseResult.words);
 }
 auto failed=runtime;auto failedOutput=output;const auto countdown=failed.classicDistortionGraph().trebleCountdown();auto invalid=v;invalid.coefficients.values[0].address=0;wo::Result unchanged;unchanged.words[0].fill(77);
 assert(failed.process(input,invalid,failedOutput,unchanged)==wo::Status::missingCoefficient);assert(unchanged.words[0][0]==77&&failed.classicDistortionGraph().trebleCountdown()==countdown);
 assert(failed.process(input,v,failedOutput,result)==wo::Status::applied);assert(runtime.process(input,v,output,baseResult)==wo::Status::applied);assert(result.words==baseResult.words);
 invalid=v;invalid.classicDistortion.reset();assert(runtime.process(input,invalid,output,result)==wo::Status::invalidInput);
 invalid=v;invalid.classicDistortion->legacySelector=6;assert(runtime.process(input,invalid,output,result)==wo::Status::invalidInput);
 auto dormant=runtime;auto dormantOutput=output;auto silent=v;silent.silence.countdown=0;assert(dormant.process(input,silent,dormantOutput,result)==wo::Status::applied);const auto history=dormant.classicDistortionGraph().dryHistory();silent.classicDistortion.reset();assert(dormant.process(input,silent,dormantOutput,result)==wo::Status::applied);assert(dormant.classicDistortionGraph().dryHistory()[0].previousTarget==history[0].previousTarget);
 c::Graph graph;assert(graph.construct(4));auto copy=graph;auto first=input,second=input;assert(graph.processOriginal(*curve,*control,raw,first)&&copy.processOriginal(*curve,*control,raw,second)&&first==second);raw.treble=-1;second=input;assert(!graph.processOriginal(*curve,*control,raw,second)&&second==input);
 allocation_probe::trackAllocations=false;assert(!allocation_probe::allocations);
 verifyHardCurveOwner(*curve,*control,argc==1);
 for(unsigned selector=1;selector<=5;++selector){auto selected=distortion_native_fixture::plan(selector);if(plan){for(unsigned i=0;i<7;++i){const auto m=virion::ti2::main_graph::Module(i);selected.selections[i]={m,0,plan->row(m).choices[0]};}const auto m=virion::ti2::main_graph::Module::distortion;selected.selections[2]={m,selector,plan->row(m).choices[selector]};}auto bound=setup();assert(wo::bindPlan(selected,bound)==wo::Status::applied);assert(bound.graph.distortion==wo::Branch::present&&bound.graph.distortionSelector==selector);}
 std::cout<<(argc==1?"Synthetic native fixture: ":"Explicit original resources: ")<<"PASS primary distortion typed plan, before-HP composition, retained/copy/retry state, invalid guards and zero allocations\n";
}
