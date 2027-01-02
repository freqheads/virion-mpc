#include "virion/ti2_canonical_source_voice_init.hpp"
#include "virion/ti2_canonical_startup.hpp"
#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
namespace a=virion::ti2::canonical_source_init;namespace s=virion::ti2::canonical_startup;namespace cm=virion::ti2::canonical_memory;
struct Context {std::optional<a::Word> m0,m1,m5,m6,r5,n5,r3,r6;};
struct Call {unsigned entry=0x564cb,physical=0x50,program=0; a::Word pitch=0,velocity=0;Context context{-1,-1,-1,-1,0x1234,0x5678,0x2345,0x3456};};
struct Matrix {
 unsigned calls=0;
 template<class Read>bool operator()(unsigned,unsigned,unsigned,unsigned,const Read&,a::Journal& journal,Context& context)noexcept {
  ++calls;context.r3=0x4567;return journal.stage(0x71000,123);
 }
};
static virion::ti2_control_receivers::Metadata metadata(){
 using M=virion::ti2_control_receivers::Metadata;std::array<std::uint8_t,M::byteSize> bytes{};
 const auto put=[&](unsigned at,unsigned value){for(unsigned i=0;i<4;++i)bytes[4*at+i]=std::uint8_t(value>>(8*i));};
 for(unsigned i=0;i<M::header.size();++i)put(i,M::header[i]);
 for(unsigned i=0;i<512;++i)put(8+2*i,i==153?0x51afb:0x101);
 put(8+2*10,0x504ed);const auto result=M::parse(bytes.data(),bytes.size());assert(result);return *result;
}
int main(){
 s::Owner fresh;assert(fresh.freshOsTirusAllocation()==s::Status::applied);auto bank=fresh.memory();
 const auto put=[&](cm::Area space,unsigned at,a::Word value){assert(bank.write(space,at,value)==cm::Status::applied);};
 for(auto row:std::array<std::array<unsigned,2>,7>{{{{0,0xc40}},{{2,0x50}},{{3,0x3c0000}},{{0xc4f,1}},{{0xd51,0x20000}},{{0x49238,0xff0000}},{{0x7b,0x45c80}}}})put(cm::Area::x,row[0],a::wrap(row[1]));
 put(cm::Area::y,0,0xc40);put(cm::Area::y,2,0x45c80);put(cm::Area::y,3,0x400000);
 for(unsigned lane=0;lane<3;++lane){put(cm::Area::y,0xc1a+8*lane,0x30000);put(cm::Area::y,0xc1c+8*lane,3);}
 for(unsigned at:{0x53104u,0x50c42u,0x50b3cu})put(cm::Area::x,at,0xc);
 bool missing=false;const auto read=[&](a::Space space,unsigned at)->std::optional<a::Word>{if(missing&&space==a::Space::x&&at==0x50b3c)return {};return bank.read(space,at);};
 std::array<a::Word,4> emptyNoise{};a::I fullAccumulator=0;
 const auto rawSeed=virion::ti2::shared_noise::randomizeFilterSeed(emptyNoise,&fullAccumulator);
 assert(rawSeed&&a::transfer(fullAccumulator)==0x7fffff&&*rawSeed!=0x7fffff);
 a::VoiceOwner<> owner;Call invocation;a::Journal journal;assert(journal.stage(0x70000,7));
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;const bool passed=owner(invocation,read,journal);allocation_probe::trackAllocations=false;
 assert(passed&&!allocation_probe::allocations&&invocation.context.n5==0&&invocation.context.r5==0xc26&&invocation.pitch==0x3c0000&&invocation.velocity==0x400000&&invocation.program==0xc40);
 assert(journal.latest(0x1000000|0xd66)==0x50&&bank.read(a::Space::y,0xd66)==0);
 const auto previous=journal.size();auto bad=invocation;bad.context.m1.reset();assert(!owner(bad,read,journal)&&journal.size()==previous);
 missing=true;bad=invocation;bad.context.r5=0x1234;assert(!owner(bad,read,journal)&&journal.size()==previous&&bad.context.r5==0x1234);missing=false;
 put(cm::Area::x,0xcf2,1);assert(!owner(invocation,read,journal)&&journal.size()==previous);
 a::VoiceOwner<Matrix> matrix;missing=true;assert(!matrix(invocation,read,journal)&&matrix.matrix.calls==0&&journal.size()==previous);missing=false;
 assert(matrix(invocation,read,journal)&&matrix.matrix.calls==1&&invocation.context.r3==0x4567&&journal.latest(0x71000)==123);
 auto copy=matrix;copy.matrix.calls=9;assert(matrix.matrix.calls==1);
 // The default source owner binds and executes actual C79 processing. One
 // recovered constant source reaches Panorama through the real target law.
 namespace cc=virion::ti2::canonical_control;namespace mw=virion::ti2::matrix_words;
 cc::Resources resources;resources.sources.envelope.envelope.hasSustainSlope=true;
 resources.sources.lfo.waves={0x4f51a,0x334,0x4f4eb,0x4f525,0x4f549,0x4f55c};
 mw::Resources routes;for(auto& source:routes.sources)source={0x481c0,0x51dc0,false};
 routes.sources[34]={0x481c2,0x51e62,true};assert(routes.valid());
 const auto meta=metadata();a::VoiceOwner<> actual;assert(actual.initialize(resources,meta,routes));
 constexpr unsigned part=0xc40;
 put(cm::Area::x,part+0xb4,0x51e62);
 for(unsigned i=0;i<20;++i){put(cm::Area::y,part+0xc1+i,int(3*i));put(cm::Area::x,part+0xd5+3*i,0x481c0);}
 put(cm::Area::x,part+0xc1,0x400000);put(cm::Area::x,part+0xd5,int(meta.binding(10)->descriptor));
 virion::ti2::MatrixTarget target(0x400000);put(cm::Area::x,part+0xd6,target.high());put(cm::Area::x,part+0xd7,a::wrap(target.low()));
 a::Journal actualWrites;auto actualCall=invocation;
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 const bool routed=actual(actualCall,read,actualWrites);allocation_probe::trackAllocations=false;
 assert(routed&&!allocation_probe::allocations);
 assert(actualWrites.latest(virion::ti2::wave_cache::key(a::Space::y,part+0xb3))==0x14600);
 assert(actualWrites.latest(virion::ti2::wave_cache::key(a::Space::y,part+0x2b))==0x14600);
 assert(bank.read(a::Space::y,part+0xb3)==0&&bank.read(a::Space::y,part+0x2b)==0);
 auto independent=actual;auto invalid=routes;invalid.sources[0].descriptor=0;
 assert(!actual.initialize(resources,meta,invalid));a::Journal retry;auto retryCall=invocation;
 assert(actual(retryCall,read,retry)&&retry.size()==actualWrites.size());
 for(unsigned i=0;i<retry.size();++i)assert(retry.at(i)->address==actualWrites.at(i)->address&&retry.at(i)->value==actualWrites.at(i)->value);
 missing=true;const auto saved=retry.size();const auto returned=retryCall.context.r5;
 assert(!independent(retryCall,read,retry)&&retry.size()==saved&&retryCall.context.r5==returned);missing=false;
 // Engine setup binds the same original source/matrix owner as control
 // ingress. Copies must rebind; moves transfer the executing owner once.
 constexpr unsigned externalPart=0x72040,externalY=externalPart+0x169;
 for(unsigned i=0;i<virion::ti2::part_control::PartSnapshot::count;++i){
  put(cm::Area::x,externalPart-0x40+i,*bank.read(a::Space::x,part-0x40+i));
  put(cm::Area::y,externalY-0x40+i,*bank.read(a::Space::y,part-0x40+i));
 }
 put(cm::Area::x,0,externalPart);put(cm::Area::y,0,externalY);put(cm::Area::x,0x7c,externalPart);
 a::Journal expectedEngine;auto expectedCall=invocation;assert(actual(expectedCall,read,expectedEngine));
 auto engine=std::make_unique<virion::Engine>();virion::VirusSingle carrier;carrier.parameters[0]=12;
 assert(engine->configureFreshTI2CanonicalControls(resources,meta,externalPart,0x45c80,carrier,&routes));
 assert(engine->ti2CanonicalSourceInitializationConfigured());
 virion::Engine::TI2CanonicalControlJournal engineWrites;auto engineCall=invocation;
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 const bool initialized=engine->initializeTI2CanonicalSource(engineCall,read,engineWrites);allocation_probe::trackAllocations=false;
 assert(initialized&&!allocation_probe::allocations&&engineWrites.size()==expectedEngine.size());
 for(unsigned i=0;i<engineWrites.size();++i)assert(engineWrites.at(i)->address==expectedEngine.at(i)->address&&engineWrites.at(i)->value==expectedEngine.at(i)->value);
 auto worker=std::make_unique<virion::Engine>(*engine);assert(!worker->ti2CanonicalSourceInitializationConfigured());
 const auto engineBefore=engineWrites.size();assert(!worker->initializeTI2CanonicalSource(engineCall,read,engineWrites)&&engineWrites.size()==engineBefore);
 // Exercise the retained supervisor's actual Engine dispatch binding. This
 // explicitly empty caller bank reaches the cache frontier without inventing
 // a program/plan or requiring a source-code epoch that was never selected.
 namespace retained=virion::ti2::canonical_retained_schedule;
 s::Owner executing;assert(executing.freshOsTirusAllocation()==s::Status::applied);
 constexpr cm::Seed startupSeeds[]={{cm::Area::p,0xd0c,0x84},{cm::Area::p,0x53c3b,0x60f400},
  {cm::Area::x,0x53b03,0x53983},{cm::Area::x,0x53b04,0x53983},{cm::Area::x,0x53b05,0x53b03},
  {cm::Area::p,0x53c40,0x6f8bd},{cm::Area::p,0x53c43,0x50743},{cm::Area::y,0x16,1},
  {cm::Area::y,0x4d,-7}};
 assert(executing.load(startupSeeds,std::size(startupSeeds))==s::Status::applied);
 assert(executing.initializeHeap()==s::Status::applied);
 auto programs=std::make_unique<retained::registry::Registry<1>>();
 auto retainedScratch=std::make_unique<retained::Scratch>();
 virion::ti2::canonical_bus::Peripherals ports;
 assert(ports.prepareActual(nullptr,0)==virion::ti2::canonical_bus::Status::applied);
 retained::schedule::Cursor visit;retained::schedule::Registers context;context.m.fill(0xffffff);
 const retained::schedule::ReturnStack stack{};
 const auto noCode=[](unsigned)->std::optional<a::Word>{return {};};
 const auto advance=[](unsigned at,int n,unsigned m){return dsp_lab::runtime::advanceDsp56300Address24(at,n,m,dsp_lab::runtime::AddressDirection::add);};
 const auto retainedStep=[&](const virion::Engine& selected){
  return selected.stepTI2CanonicalRetainedSupervisorSchedule(*programs,executing,ports,visit,context,
   *retainedScratch,noCode,noCode,advance,stack,0x123,0);
 };
 assert(retainedStep(*worker).status==retained::Status::scheduleRejected&&visit.stage==retained::schedule::Stage::begin);
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 const auto began=retainedStep(*engine);const auto completed=retainedStep(*engine);
 allocation_probe::trackAllocations=false;
 assert(began&&completed&&!allocation_probe::allocations&&completed.visit.nextEntry==0x53859&&
        visit.stage==retained::schedule::Stage::complete);
 assert(!engine->configureFreshTI2CanonicalControls(resources,meta,externalPart,0x45c80,carrier,&invalid)&&engine->ti2CanonicalSourceInitializationConfigured());
 auto moved=std::make_unique<virion::Engine>(std::move(*engine));
 assert(moved->ti2CanonicalSourceInitializationConfigured()&&!engine->ti2CanonicalSourceInitializationConfigured());
 assert(moved->configureFreshTI2CanonicalControls(resources,meta,externalPart,0x45c80,carrier)&&!moved->ti2CanonicalSourceInitializationConfigured());
 assert(moved->configureFreshTI2CanonicalControls(resources,meta,externalPart,0x45c80,carrier,&routes));
 moved->prepare(44100);assert(!moved->initializeTI2CanonicalSource(engineCall,read,engineWrites)&&engineWrites.size()==engineBefore);
 while(journal.size()<journal.capacity())assert(journal.stage(0x70000,7));const auto originalCalls=matrix.matrix.calls;
 assert(!matrix(invocation,read,journal)&&matrix.matrix.calls==originalCalls&&journal.size()==journal.capacity());
 std::cout<<"PASS canonical source zero allocations, default real C79/Panorama, actual register results, staged-only publication, missing-context/resource/capacity rollback, matrix-policy rollback and independent copies\n";
 std::cout<<"PASS retained Engine supervisor empty-program cache frontier, configured/copy admission and zero allocations\n";
}
