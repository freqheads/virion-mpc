#include "virion/extended_effects.hpp"
#include "virion/ti2_word_output_runtime.hpp"
#include "virion/ti2_word_output_plan.hpp"
#include "ti2_distortion_native_fixture.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>
namespace t=virion::ti2::tape_delay;namespace wo=virion::ti2::word_output;
static t::Resources synthetic(){t::Resources r;r.exponential.fill(0x400000);r.constants={0,0,0,0,1902,1,0x400000,1024,0x5bed3,128,0};r.resonance.fill(0x100000);
 r.curves[0]=32;for(unsigned i=0;i<=32;++i)r.curves[i+1]=int(i)*65536;r.curves[0x44]=16;for(unsigned i=0;i<=16;++i)r.curves[0x45+i]=int(i)*65536;
 r.controls[0]=0x200000;r.controls[1]=0x4f0000;r.controls[3]=0x6200;r.controls[4]=0x2000;r.controls[5]=0xf38f8;
 for(unsigned table:{0x5e652u,0x5e658u}){const auto at=table - 0x5e64b;r.controls[at]=4;for(unsigned i=0;i<=4;++i)r.controls[at+1+i]=table==0x5e658?0x7fffff:int(i)*0x100000;}
 r.controls[0x5e65e - 0x5e64b]=32;for(unsigned i=0;i<=32;++i)r.controls[0x5e65f - 0x5e64b+i]=-int(i)*0x40000;
 r.controls[0x5e680 - 0x5e64b]=16;r.controls[0x5e692 - 0x5e64b]=12;for(unsigned i=0;i<=12;++i)r.controls[0x5e693 - 0x5e64b+i]=int(i+1)*3;
 r.controls[0x5e6a0 - 0x5e64b]=12;for(unsigned i=0;i<14;++i)r.controls[0x5e6a1 - 0x5e64b+i]=0x200000;return r;}
static wo::Resources resources(){wo::Resources r;r.volume.hasSustainSlope=true;for(unsigned i=0;i<33;++i){r.volume.sustain[i]=int(std::int64_t(i)*i*8388607/1024);r.postmix.master[i]=int(std::int64_t(i)*8388607/32);}r.postmix.descriptorCount=2;r.postmix.descriptor[0]={0x51ec4,0x55440,0x520b7,12};r.postmix.descriptor[1]={0x51ec9,0x55440,0x520b7,28};for(auto& route:r.postmix.route)route={0x451ec4,0,1};return r;}
static wo::Setup setup(){wo::Setup s;s.sampleRate=48000;s.owner=75;s.generation=1;s.graph={wo::Branch::absent,wo::Branch::present,wo::Branch::absent,wo::Branch::present,wo::Branch::absent,wo::Branch::absent,wo::Branch::absent,0};s.highpass={4194304,0,0};s.single={{0x7f0000,0x500000,0x400000,0x7f0000,true},{false,true,true},0x451ec4,0,8388607,0,0x7f0000,0x741e5};return s;}
static wo::Visit visit(){wo::Visit v;v.classicEqPhaserNull=virion::ti2::classic_eq_phaser::ImmediateNull{};v.owner=75;v.generation=1;v.commonGain=0x400000;v.silence.countdown=1;v.program.voices=1;v.program.deadline=v.program.reload=0x33ae;v.patchVolumeCoordinate=0x500000;v.decrement=64;v.coefficients.values[0]={0x520b7,0};v.classicReverbNull=virion::ti2::classic_reverb::ImmediateNull{0,0};return v;}

static void checkPublishedTapeControls(const t::Resources& table,
    const virion::ti2::distortion_classic_word::ControlResources& controls,
    const t::Allocation& allocation,const t::Context& context,const std::vector<int>& heap,
    t::Sources source,const t::Audio& input) {
 namespace cm=virion::ti2::canonical_memory;
 constexpr unsigned current=0x5668e,replacement=0x61027;
 const std::array<t::Word,t::publishedControlCount> expected{{
    0x10000,source.mix,source.time,source.sync,source.leftClock,source.rightClock,
    source.feedback,source.color,source.tuning,source.wow}};
 std::vector<cm::Seed> seeds;
 seeds.reserve(heap.size()+expected.size()*2);
 for(unsigned i=0;i<heap.size();++i)seeds.push_back({cm::Area::x,context.memory.base+i,heap[i]});
 cm::Owner physical,missing;
 assert(missing.prepare(seeds.data(),seeds.size())==cm::Status::applied);
 for(unsigned i=0;i<expected.size();++i) {
  seeds.push_back({cm::Area::x,current+i,expected[i]});
  seeds.push_back({cm::Area::y,replacement+i,i?expected[i]:0x20000});
 }
 assert(physical.prepare(seeds.data(),seeds.size())==cm::Status::applied);
 auto* const boundHeap=physical.initializedSpan(cm::Area::x,context.memory.base,heap.size());
 auto* const missingHeap=missing.initializedSpan(cm::Area::x,context.memory.base,heap.size());
 assert(boundHeap&&missingHeap&&boundHeap!=missingHeap);
 const auto sameHeap=[&](const std::vector<int>& other){return std::equal(other.begin(),other.end(),boundHeap);};
 auto r=resources();r.tapeDelay=wo::TapeDelayResources{table,controls};
 auto setupBound=setup();setupBound.graph.postWatchSelector=1;
 setupBound.tapeDelayAllocation=allocation;setupBound.tapeDelayOutput=t::Audio{};
 auto setupDirect=setupBound;
 setupBound.tapeDelayControlAddress=current;
 auto invalidSetup=setupBound;invalidSetup.tapeDelayControlAddress=cm::Owner::end-8;
 assert(wo::admit(r,invalidSetup)==wo::Status::invalidInput);
 auto bound=std::make_unique<wo::Runtime>(),direct=std::make_unique<wo::Runtime>();
 auto boundOutput=std::make_unique<wo::SingleOutputOwner>(),directOutput=std::make_unique<wo::SingleOutputOwner>();
 assert(bound->construct(r,setupBound)==wo::Status::applied&&direct->construct(r,setupDirect)==wo::Status::applied);
 assert(boundOutput->construct(r,setupBound.single,{})==wo::Status::applied);
 assert(directOutput->construct(r,setupDirect.single,{})==wo::Status::applied);
 auto boundVisit=visit(),directVisit=boundVisit;
 auto directHeap=heap;
 boundVisit.tapeDelayContext=context;directVisit.tapeDelayContext=context;
 boundVisit.tapeDelayContext->memory.data=missingHeap;
 directVisit.tapeDelayContext->memory.data=directHeap.data();
 boundVisit.tapeDelayControlOwner=&missing;
 directVisit.tapeDelaySources=source;
 wo::Result actual,reference;actual.words[0][0]=13;
 assert(bound->process(input,boundVisit,*boundOutput,actual)==wo::Status::missingMemory);
 assert(sameHeap(heap)&&std::equal(heap.begin(),heap.end(),missingHeap)&&actual.words[0][0]==13);
 boundVisit.tapeDelayControlOwner=&physical;
 assert(bound->process(input,boundVisit,*boundOutput,actual)==wo::Status::ownerMismatch);
 assert(sameHeap(heap)&&std::equal(heap.begin(),heap.end(),missingHeap)&&actual.words[0][0]==13);
 boundVisit.tapeDelayContext->memory.data=boundHeap;
 auto conflicting=boundVisit;conflicting.tapeDelaySources=source;
 assert(bound->process(input,conflicting,*boundOutput,actual)==wo::Status::invalidInput);
 assert(physical.write(cm::Area::p,current,0x30000)==cm::Status::applied);
 assert(bound->process(input,boundVisit,*boundOutput,actual)==wo::Status::ownerMismatch);
 assert(sameHeap(heap)&&actual.words[0][0]==13);
 assert(physical.write(cm::Area::y,current,expected[0])==cm::Status::applied);
 for(unsigned vector=0;vector<16;++vector) {
  // A newly edited program does not switch the held program's source bank.
  assert(physical.write(cm::Area::y,replacement,(vector%3+1)*65536)==cm::Status::applied);
  source.feedback=t::Word(0x300000+vector*0x21000);
  assert(physical.write(cm::Area::p,current+6,source.feedback)==cm::Status::applied);
  directVisit.tapeDelaySources=source;
  assert(bound->process(input,boundVisit,*boundOutput,actual)==wo::Status::applied);
  assert(direct->process(input,directVisit,*directOutput,reference)==wo::Status::applied);
  assert(actual.words==reference.words&&sameHeap(directHeap));
  assert(actual.tapeDelayContext&&reference.tapeDelayContext);
  boundVisit.tapeDelayContext=actual.tapeDelayContext;
  directVisit.tapeDelayContext=reference.tapeDelayContext;
 }
 assert(!sameHeap(heap));
}

static void checkSampleVisits(const t::Resources& table,
    const virion::ti2::distortion_classic_word::ControlResources& controls,
    const t::Allocation& allocation,const t::Context& context,const std::vector<int>& initial,
    t::Sources source,const t::Audio& input) {
 const auto earlier=[](unsigned)->std::optional<t::Word>{return {};};
 for(unsigned selected=1;selected<=3;++selected) {
  auto blockMemory=initial,sampleMemory=initial;
  auto blockContext=context,sampleContext=context;
  blockContext.memory.data=blockMemory.data();
  sampleContext.memory.data=sampleMemory.data();
  t::Graph block,sample,blockNext,sampleNext;
  assert(block.construct(selected,allocation,{})&&sample.construct(selected,allocation,{}));
  t::Graph::Vector vector;
  assert(!vector.step({0,0}));
  assert(sample.begin(sampleNext,vector,table,controls,source,sampleContext,earlier));
  assert(vector.step({input[0][0],input[1][0]}));
  assert(!t::Graph::finish(vector,sampleContext,earlier));
  vector.discard();
  assert(sampleMemory==initial&&sampleContext.random.y4a==context.random.y4a);
  if(allocation.identity) {
   auto clearContext=sampleContext;
   clearContext.bypass1FAF=-131072;
   assert(sample.begin(sampleNext,vector,table,controls,source,clearContext,earlier));
   assert(sampleNext.memory().clears()[0].count>0);
   vector.discard();
   sampleNext.commit();
   assert(sampleMemory==initial);
  }
  for(unsigned visit=0;visit<8;++visit) {
   auto settings=source;
   if(visit>=3) {
    settings.time+=0x70000;
    settings.rightClock=0x80000;
    settings.sync=0x30000;
   }
   sampleContext.bypass1FAF=blockContext.bypass1FAF=visit==6&&allocation.identity?-131072:0;
   const auto previousRandom=sampleContext.random;
   t::Audio expected{};
   assert(block.process(blockNext,table,controls,settings,blockContext,input,expected,earlier));
   allocation_probe::allocations=0;
   allocation_probe::trackAllocations=true;
   assert(sample.begin(sampleNext,vector,table,controls,settings,sampleContext,earlier));
   assert(!sample.begin(sampleNext,vector,table,controls,settings,sampleContext,earlier));
   assert(!vector.step({8388608,0}));
   for(unsigned i=0;i<64;++i) {
    const auto frame=vector.step({input[0][i],input[1][i]});
    assert(frame&&(*frame)[0]==expected[0][i]&&(*frame)[1]==expected[1][i]);
   }
   assert(!vector.step({0,0}));
   assert(sampleContext.random.y4a==previousRandom.y4a&&sampleContext.random.y4b==previousRandom.y4b);
   assert(t::Graph::finish(vector,sampleContext,earlier));
   assert(!t::Graph::finish(vector,sampleContext,earlier));
   sampleNext.commit();
   allocation_probe::trackAllocations=false;
   assert(allocation_probe::allocations==0);
   blockNext.commit();
   assert(sampleMemory==blockMemory&&sampleContext.activity1F48==blockContext.activity1F48);
   assert(sampleContext.random.y4a==blockContext.random.y4a&&sampleContext.random.y4b==blockContext.random.y4b);
   assert(sampleNext.memory().allocation().descriptor==blockNext.memory().allocation().descriptor);
   if(allocation.descriptor[4] && visit==0) {
    assert(sampleNext.memory().allocation().descriptor[4]!=allocation.descriptor[4]);
    assert(sampleMemory[unsigned(allocation.descriptor[4])-context.memory.base]!=
           initial[unsigned(allocation.descriptor[4])-context.memory.base]);
   }
   if(!allocation.identity)assert(sampleMemory==initial);
   block=blockNext;
   sample=sampleNext;
  }
 }
}

static void checkFractionalClockedTempo() {
 struct Witness {
  double rate,bpm;
  t::Word tempo,left,right;
 };
 // Original Y53EC4 and P5C48D targets for selectors 0 and 8.
 constexpr Witness witnesses[] {
  {44100.,63.5,444477,666715,8388607},
  {44100.,120.5,234225,351337,5621400},
  {44100.,190.-1./65536.,148547,222820,3565128},
  {48000.,63.5,483783,725674,8388607},
  {48000.,120.5,254938,382407,6118512},
  {48000.,190.-1./65536.,161684,242526,3880416},
 };
 for(const auto rate:{44100.,48000.}) {
  auto delay=std::make_unique<virion::ExtendedEffects>();
  delay->prepare(rate);
  delay->setTITapeClockProfile(true);
  virion::EffectsSettings settings;
  settings.delayType=1;
  settings.tapeLeftClock=0;
  settings.tapeRightClock=8;
  for(const auto& witness:witnesses) {
   if(witness.rate!=rate)continue;
   assert(t::settledTempoWord(witness.bpm,rate)==witness.tempo);
   delay->setSettings(settings,witness.bpm);
   const auto targets=delay->preparedDelayTimes();
   assert(std::llround(targets[0]*128.*rate)==witness.left);
   assert(std::llround(targets[1]*128.*rate)==witness.right);
  }
  assert(t::settledTempoWord(63.,rate)&&t::settledTempoWord(190.,rate));
  assert(t::settledTempoWord(120.5+.25/65536.,rate)==t::settledTempoWord(120.5,rate));
  assert(!t::settledTempoWord(63.-1./65536.,rate));
  assert(!t::settledTempoWord(190.+1./65536.,rate));
  assert(!t::settledTempoWord(std::numeric_limits<double>::quiet_NaN(),rate));
  delay->setTITapeClockProfile(false);
  delay->setSettings(settings,120.5);
  const auto ordinary=delay->preparedDelayTimes();
  assert(ordinary[0]==60.*.125/120.5&&ordinary[1]==60.*2./120.5);
 }
 assert(!t::settledTempoWord(120.5,96000.));
}

int main(int argc,char**argv){checkFractionalClockedTempo();assert(argc==1||argc==3);auto table=synthetic();auto controls=distortion_native_fixture::controls();if(argc==3){for(unsigned i=1;i<3;++i){std::ifstream f(argv[i],std::ios::binary);std::vector<std::uint8_t>b((std::istreambuf_iterator<char>(f)),{});if(i==1){const auto r=t::Resources::parse(b.data(),b.size());assert(r);table=*r;assert(!t::Resources::parse(nullptr,b.size()));assert(!t::Resources::parse(b.data(),b.size()-1));}else{const auto r=virion::ti2::distortion_classic_word::ControlResources::parse(b.data(),b.size());assert(r);controls=*r;}}}
 assert(table.valid()&&controls.valid());std::vector<int> heap(0x20000);for(unsigned i=0;i<heap.size();++i)heap[i]=int(i*977u%1000000)-500000;t::Memory memory{heap.data(),0x78000,heap.size()};t::Allocation allocation{0x68000,{0x80000,32765,0x80000,32766,0,0,0,0}};
 t::Context context;context.memory=memory;context.random={12345,-77777};context.rateY43=controls.firstOrder.rateWords[1];context.rateY45=0x400000;context.tempo1F75=16384;context.offsetY16=1;context.unityY17=context.unity1F04=0x7fffff;context.half1F05=0x400000;context.reload1FA7=128;context.driveOffset1FA8=0xc0000;context.cpu55248=0x200000;context.originalR1=0x1000;
 // Original P5C1EA replaces A(delta) with the absent second-bank pointer.
 // Both target directions use the same constant reader and publish the new
 // target history without a retune scratch write.
 {
  t::MemoryVisit owner;assert(owner.restore(allocation)&&owner.begin(memory));
  t::Reader up{0x3f8002,-17},down=up;std::array<int,64> a{},b{};int activityA=0,activityB=0;t::ReadEffects first,second;
  const auto earlier=[](unsigned)->std::optional<int>{return {};};const auto publish=[](unsigned,int){return true;};
  assert(owner.readTo(up,0x408002,activityA,a,earlier,64,13,publish,&first));
  assert(owner.readTo(down,0x3e8002,activityB,b,earlier,64,13,publish,&second));
  assert(a==b&&up.previousDelay==0x408002&&down.previousDelay==0x3e8002&&up.previousOutput==down.previousOutput&&!first.retuned&&!second.retuned);
 }
 t::Sources source;source.mix=0x300000;source.time=0x180000;source.sync=0x20000;source.leftClock=0x20000;source.rightClock=0x40000;source.feedback=0x300000;source.color=0x200000;source.tuning=0x300000;source.wow=0x300000;
 t::Audio input{};for(unsigned i=0;i<64;++i){input[0][i]=int(i)*177-2300;input[1][i]=5000-int(i)*103;}
 checkSampleVisits(table,controls,allocation,context,heap,source,input);
 checkPublishedTapeControls(table,controls,allocation,context,heap,source,input);
 {
  auto secondBank=allocation;
  secondBank.descriptor[4]=secondBank.descriptor[6]=0x88000;
  secondBank.descriptor[5]=253;
  secondBank.descriptor[7]=254;
  auto clockContext=context;
  clockContext.tempo1F75=480000;
  checkSampleVisits(table,controls,secondBank,clockContext,heap,source,input);
  auto checkedNull=allocation;
  checkedNull.identity=0;
  checkSampleVisits(table,controls,checkedNull,context,heap,source,input);

  t::Graph graph,pending;
  t::Graph::Vector vector;
  auto idleContext=context;
  assert(graph.construct(1,checkedNull,input));
  const auto earlier=[](unsigned)->std::optional<t::Word>{return {};};
  assert(graph.begin(pending,vector,table,controls,{},idleContext,earlier));
  for(unsigned i=0;i<64;++i) {
   const auto out=vector.step({0,0});
   assert(out&&(*out)[0]==input[0][i]&&(*out)[1]==input[1][i]);
  }
  assert(t::Graph::finish(vector,idleContext,earlier));
  pending.commit();
  assert(idleContext.random.y4a==context.random.y4a&&idleContext.random.y4b==context.random.y4b);
  assert(graph.begin(pending,vector,table,controls,{},idleContext,earlier,t::Graph::Destination::inPlace));
  for(unsigned i=0;i<64;++i) {
   const auto out=vector.step({input[1][i],input[0][i]});
   assert(out&&(*out)[0]==input[1][i]&&(*out)[1]==input[0][i]);
  }
  assert(t::Graph::finish(vector,idleContext,earlier));
  pending.commit();
  t::Audio shared=input;
  assert(graph.process(pending,table,controls,{},idleContext,shared,shared));
  assert(shared==input);
  pending.commit();

  auto rr=resources();
  rr.tapeDelay=wo::TapeDelayResources{table,controls};
  auto idleSetup=setup(),noTapeSetup=idleSetup;
  idleSetup.graph.postWatchSelector=1;
  idleSetup.tapeDelayAllocation=checkedNull;
  idleSetup.tapeDelayOutput=t::Audio{};
  noTapeSetup.graph.postWatch=wo::Branch::absent;
  auto idleRuntime=std::make_unique<wo::Runtime>(),noTape=std::make_unique<wo::Runtime>();
  auto idleOutput=std::make_unique<wo::SingleOutputOwner>(),noTapeOutput=std::make_unique<wo::SingleOutputOwner>();
  assert(idleRuntime->construct(rr,idleSetup)==wo::Status::applied);
  assert(noTape->construct(rr,noTapeSetup)==wo::Status::applied);
  assert(idleOutput->construct(rr,idleSetup.single,{})==wo::Status::applied);
  assert(noTapeOutput->construct(rr,noTapeSetup.single,{})==wo::Status::applied);
  auto dryVisit=visit(),idleVisit=dryVisit;
  idleVisit.tapeDelayContext=context;
  idleVisit.tapeDelaySources=t::Sources{};
  wo::Result dryResult,idleResult;
  assert(noTape->process(input,dryVisit,*noTapeOutput,dryResult)==wo::Status::applied);
  assert(idleRuntime->process(input,idleVisit,*idleOutput,idleResult)==wo::Status::applied);
  assert(dryResult.words!=t::Audio{}&&idleResult.words==dryResult.words);
 }
 for(unsigned selected=1;selected<=3;++selected){
  t::Graph graph,pending;assert(graph.construct(selected,allocation,{}));auto oldHeap=heap;auto c=context;t::Audio audio{};assert(graph.process(pending,table,controls,source,c,input,audio));assert(heap==oldHeap&&graph.memory().allocation().descriptor[0]==allocation.descriptor[0]);auto oldRandom=context.random;assert(c.random.y4a!=oldRandom.y4a);pending.commit();graph=pending;assert(heap!=oldHeap&&graph.memory().allocation().descriptor[0]!=allocation.descriptor[0]);
  auto rr=resources();rr.tapeDelay=wo::TapeDelayResources{table,controls};auto ss=setup();ss.graph.postWatchSelector=selected;ss.tapeDelayAllocation=allocation;ss.tapeDelayOutput=t::Audio{};auto runtime=std::make_unique<wo::Runtime>();auto output=std::make_unique<wo::SingleOutputOwner>();assert(runtime->construct(rr,ss)==wo::Status::applied);assert(output->construct(rr,ss.single,{})==wo::Status::applied);
  auto v=visit();v.tapeDelayContext=context;v.tapeDelaySources=source;auto invalid=v;invalid.tapeDelayContext.reset();wo::Result result;assert(runtime->process(input,invalid,*output,result)==wo::Status::invalidInput);
  auto before=heap;const auto cursor=runtime->tapeDelayGraph().memory().allocation().descriptor[0];invalid=v;invalid.coefficients={};result.words[0][0]=77;assert(runtime->process(input,invalid,*output,result)==wo::Status::missingCoefficient);assert(heap==before&&runtime->tapeDelayGraph().memory().allocation().descriptor[0]==cursor&&result.words[0][0]==77);
  auto copy=std::make_unique<wo::Runtime>(*runtime);assert(runtime->process(input,v,*output,result)==wo::Status::applied);assert(heap!=before&&runtime->tapeDelayGraph().memory().allocation().descriptor[0]!=cursor&&copy->tapeDelayGraph().memory().allocation().descriptor[0]==cursor&&result.tapeDelayContext);
  virion::ti2::fx_global::Resources globalsResource;globalsResource.boot={1,12345,-77777};virion::ti2::fx_global::Owner globals;assert(globals.initialize(globalsResource));auto expectedGlobals=globals;assert(expectedGlobals.serviceGlobal());auto globalsOutput=std::make_unique<wo::SingleOutputOwner>();assert(globalsOutput->construct(rr,ss.single,{})==wo::Status::applied);auto globalVisit=v;globalVisit.tapeDelayContext->random={0x123456,0x654321};auto late=globalVisit;late.coefficients={};const auto beforeGlobals=*globals.snapshot();assert(copy->process(input,late,*globalsOutput,result,globals)==wo::Status::missingCoefficient);assert(globals.snapshot()->randomY4A==beforeGlobals.randomY4A&&globals.snapshot()->randomY4B==beforeGlobals.randomY4B);assert(copy->process(input,globalVisit,*globalsOutput,result,globals)==wo::Status::applied);assert(globals.snapshot()->randomY4A==expectedGlobals.snapshot()->randomY4A&&globals.snapshot()->randomY4B==expectedGlobals.snapshot()->randomY4B);assert(copy->process(input,globalVisit,*globalsOutput,result,globals)==wo::Status::applied);assert(globals.snapshot()->randomY4A==expectedGlobals.snapshot()->randomY4A&&globals.snapshot()->randomY4B==expectedGlobals.snapshot()->randomY4B);
  auto plan=distortion_native_fixture::plan(0);plan.owner=75;plan.selections[2].choice.empty=true;for(unsigned j=0;j<2;++j)plan.selections[2].choice.ports[j]=0x980000u;auto& delay=plan.selections[4];delay.selector=selected;delay.choice.body=std::array<unsigned,4>{{0,0x573af,0x574ac,0x575c5}}[selected];for(unsigned j=0;j<4;++j)delay.choice.ports[j]=(j<2?0x980000u:0xa80000u)|(delay.choice.body+j);assert(wo::bindPlan(plan,ss)==wo::Status::applied&&ss.graph.postWatchSelector==selected);
  allocation_probe::allocations=0;allocation_probe::trackAllocations=true;for(unsigned i=0;i<128;++i)assert(runtime->process(input,v,*output,result)==wo::Status::applied);allocation_probe::trackAllocations=false;assert(allocation_probe::allocations==0);
 }

 // Serial publication is the independent order oracle for the combined
 // transaction: Tape (including complete clears), then separate Reverb.
 namespace rv=virion::ti2::classic_reverb;
 rv::Resources reverbResources;for(auto&g:reverbResources.geometry){g.fill(1);g[35]=0;g[36]=5;g[37]=-8;g[38]=17;g[39]=29;g[40]=41;g[41]=53;g[42]=6000;}for(auto&curve:reverbResources.curve)for(unsigned i=0;i<curve.size();++i)curve[i]=int(std::min(i*0x100000u,0x7fffffu));for(unsigned i=0;i<reverbResources.dampingCurve.size();++i)reverbResources.dampingCurve[i]=int(i*0x3ffffu);
 auto reverbRing=std::make_unique<rv::Ring>();rv::State reverbState;reverbState.common.wetX63=0x300000;reverbState.common.dryY63=0x7fffff;reverbState.common.modeX64=-1;reverbState.common.timeX65=0x200000;reverbState.common.stampY6F=1;reverbState.common.filter.feedback=0x400000;reverbState.common.history[0].input=123456;reverbState.common.history[0].output=-333333;reverbState.cursorY64=13;assert(rv::profile(reverbState,reverbResources,1));assert(rv::decay(reverbState,reverbResources,0x500000));assert(rv::damping(reverbState,reverbResources,0x400000));
 rv::Context reverbContext;reverbContext.common.rate484B5=0x400000;reverbContext.common.rampYB48=1024;reverbContext.enabled46D92=1;reverbContext.coefficients={0,0x400000,0,0,0x400000,0,0,7,3};
 for(unsigned clear=0;clear<3;++clear){
  std::vector<int> expectedHeap(0x20000),actualHeap(expectedHeap.size());for(unsigned i=0;i<expectedHeap.size();++i)expectedHeap[i]=int((i*977u+clear*111u)%1000000)-500000;actualHeap=expectedHeap;for(unsigned i=0;i<rv::Ring::count;++i)reverbRing->words[i]=expectedHeap[0x8000+i];
  auto referenceAllocation=allocation;if(clear==2){referenceAllocation.descriptor[4]=0x81000;referenceAllocation.descriptor[5]=4095;referenceAllocation.descriptor[6]=0x81000;referenceAllocation.descriptor[7]=4096;}
  auto actualContext=context;actualContext.memory={actualHeap.data(),0x78000,actualHeap.size()};actualContext.bypass1FAF=clear? -131072:0;actualContext.activity1F48=0x33ae;auto expectedContext=actualContext;expectedContext.memory={expectedHeap.data(),0x78000,expectedHeap.size()};
  t::Graph serialTape,serialPending;assert(serialTape.construct(2,referenceAllocation,{}));t::Audio zero{},serialAudio{};assert(serialTape.process(serialPending,table,controls,source,expectedContext,zero,serialAudio));serialPending.commit();rv::Owner serialReverb;assert(serialReverb.restore(*reverbRing,0x80000,reverbState));auto expectedReverb=reverbContext;expectedReverb.common.memory=expectedContext.memory;expectedReverb.common.activity1F48=expectedContext.activity1F48;assert(serialReverb.stage(reverbResources,expectedReverb,serialAudio)==rv::Status::applied);serialReverb.commit();
  auto rr=resources();rr.tapeDelay=wo::TapeDelayResources{table,controls};auto ss=setup();ss.graph.postWatchSelector=2;ss.tapeDelayAllocation=referenceAllocation;ss.tapeDelayOutput=t::Audio{};auto runtime=std::make_unique<wo::Runtime>();auto output=std::make_unique<wo::SingleOutputOwner>();assert(runtime->construct(rr,ss)==wo::Status::applied);assert(output->construct(rr,ss.single,{})==wo::Status::applied);assert(output->restoreClassicReverb(reverbResources,*reverbRing,0x80000,ss.single.partYAddress+0x1b,reverbState)==wo::Status::applied);
  auto v=visit();v.classicReverbNull.reset();v.tapeDelayContext=actualContext;v.tapeDelaySources=source;v.classicReverbContext=reverbContext;v.classicReverbContext->common.memory=actualContext.memory;auto invalid=v;invalid.classicReverbContext->common.memory=expectedContext.memory;wo::Result result;assert(runtime->process(zero,invalid,*output,result)==wo::Status::missingMemory);const auto before=actualHeap;invalid=v;invalid.coefficients={};assert(runtime->process(zero,invalid,*output,result)==wo::Status::missingCoefficient&&actualHeap==before);assert(runtime->process(zero,v,*output,result)==wo::Status::applied);assert(actualHeap==expectedHeap);assert(result.classicReverbContext&&!result.classicReverbContext->common.earlierOwner&&!result.classicReverbContext->common.earlierWord);
 }
 std::cout<<(argc==1?"Synthetic contract fixture; ":"Original resource fixture; ")<<"PASS Tape1–3 typed admission, retained graphs, sample visits, canonical heap staging, rollback/retry, copy isolation and zero allocations\n";
}
