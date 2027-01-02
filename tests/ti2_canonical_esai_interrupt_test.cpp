#include "virion/ti2_canonical_esai_interrupt.hpp"
#include "allocation_probe.hpp"
#include <cassert>
#include <iostream>
#include <memory>
namespace p=virion::ti2::canonical_esai_interrupt;namespace port=virion::ti2::canonical_esai_interface;
int main(){
 p::Registers r;r.m.fill(0xffffff);r.r[7]=0x4a007;r.x0=71;const auto original=r;
 virion::ti2::canonical_dax::Transmitter dax;dax.prepareActualConstruction();port::Interface x,y;x.prepareActualReset(port::Bank::x,false,true,true);y.prepareActualReset(port::Bank::y,false,true,true);port::DMA dma;dma.prepared=true;x.writeTCR(int(dsp_lab::sign_extend(0x80001c,24)),false,dma,{true,true});x.writeRCR(1);y.writeTCR(3,false,dma,{true,true});y.writeRCR(3);
 const auto read=[](p::Space area,unsigned at)->std::optional<int>{if(area==p::Space::x&&at==0x17)return 0x4a000;return 0;};
 const auto code=[](unsigned at)->std::optional<int>{if(at==0x38)return 0x0d0d5e;if(at==0x3e)return 0x0bf080;if(at==0x3f)return 0x52012;if(at==0x70)return 0x071fc8;if(at==0x71)return 0x071fc9;return {};};
 auto writes=std::make_unique<virion::ti2::wave_cache::Writes>();p::Admission actual{0x38,0,0x1ef4,true,true,false,true,false};
 allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
 auto result=p::process(r,x,y,dax,actual,read,code,*writes,100);
 allocation_probe::trackAllocations=false;
 assert(result.status==p::Status::applied&&result.returnedRTI&&!result.fast&&result.instructions==19&&result.cycles==32&&result.returnedStatus==0&&result.returnedPC==0x1ef4&&r.r[7]==0x4a010&&r.x0==71&&writes->latest(0x17)==0x4a010&&!allocation_probe::allocations);
 r=original;writes->clear();actual.vector=0x3e;auto retainedX=x.snapshot();assert(p::process(r,x,y,dax,actual,read,code,*writes,5).status==p::Status::budget&&!writes->size()&&r.r==original.r&&x.snapshot().tcr==retainedX.tcr);
 actual.knownFixedBodies=false;assert(p::process(r,x,y,dax,actual,read,code,*writes,100).status==p::Status::unknownCode);actual.knownFixedBodies=true;
 const auto changed=[](unsigned)->std::optional<int>{return 0;};assert(p::process(r,x,y,dax,actual,read,changed,*writes,100).status==p::Status::unknownCode&&!writes->size());
 actual.savedStatus=0x300;assert(p::process(r,x,y,dax,actual,read,code,*writes,100).status==p::Status::masked);actual.savedStatus=0x4000;assert(p::process(r,x,y,dax,actual,read,code,*writes,100).status==p::Status::unsupportedMode);actual.savedStatus=0;
 using Tiny=dsp_lab::runtime::FixedWriteJournal<int,unsigned,1>;Tiny tiny;assert(p::process(r,x,y,dax,actual,read,code,tiny,100).status==p::Status::capacity&&!tiny.size()&&r.r==original.r&&x.snapshot().tcr==retainedX.tcr);
 actual.vector=0x38;actual.instructions=std::uint64_t(-1);assert(p::process(r,x,y,dax,actual,read,code,*writes,100).status==p::Status::invalidInput&&!writes->size());actual.instructions=0;
 virion::ti2::canonical_dax::Transmitter unknownDax;assert(p::process(r,x,y,unknownDax,actual,read,code,*writes,100).status==p::Status::unknownDAX&&!writes->size()&&r.r==original.r);
 actual.vector=0x70;result=p::process(r,x,y,dax,actual,read,code,*writes,100);assert(result.status==p::Status::applied&&result.fast&&!result.returnedRTI&&result.ordinaryInsideSamePreludeRequired&&result.prevented&&result.instructions==2&&result.cycles==4&&r.r[7]==original.r[7]+2);
 const auto stockY=[](unsigned at)->std::optional<int>{
  switch(at){case 0x70:return 0x071fc8;case 0x71:return 0x071fc9;
   case 0x78:return 0x079fc0;case 0x79:return 0x079fc1;case 0x7e:return 0x0d0d1f;default:return {};}
 };
 p::YRingCursor ring{0x4a036,0x4a030,16,0x1fff};
 for(unsigned vector:{0x70u,0x78u,0x70u})
  assert(p::advanceAdmittedYRing(ring,vector,true,stockY)==p::Status::applied);
 assert(ring.producer==0x4a03c&&ring.frameHead==0x4a030);
 assert(p::advanceAdmittedYRing(ring,0x7e,true,stockY)==p::Status::applied&&
        ring.producer==0x4a040&&ring.frameHead==0x4a040);
 ring={0x4bffe,0x4bff0,16,0x1fff};
 assert(p::advanceAdmittedYRing(ring,0x70,true,stockY)==p::Status::applied&&
        ring.producer==0x4a000&&ring.frameHead==0x4bff0);
 assert(p::advanceAdmittedYRing(ring,0x78,true,stockY)==p::Status::applied&&
        ring.producer==0x4a002&&ring.frameHead==0x4bff0);
 auto slaveY=[&](unsigned at)->std::optional<int>{if(at==0x7e)return 0x0d0d3f;return stockY(at);};
 assert(p::advanceAdmittedYRing(ring,0x7e,true,slaveY)==p::Status::applied&&
        ring.producer==0x4a000&&ring.frameHead==0x4a000);
 const auto partial=[](unsigned at)->std::optional<int>{if(at==0x70)return 0x071fc8;return {};};
 assert(p::advanceAdmittedYRing(ring,0x70,true,partial)==p::Status::missingWord);
 assert(p::advanceAdmittedYRing(ring,0x70,true,changed)==p::Status::unknownCode);
 assert(p::advanceAdmittedYRing(ring,0x70,false,stockY)==p::Status::unknownCode);
 assert(p::advanceAdmittedYRing(ring,0x74,true,stockY)==p::Status::unsupportedSource);
 assert(ring.producer==0x4a000&&ring.frameHead==0x4a000);
 actual.vector=0x7e;r=original;r.r[7]=0x4a006;r.n[7]=16;r.m[7]=0x1fff;
 writes->clear();dax.prepareActualConstruction();
 result=p::process(r,x,y,dax,actual,read,stockY,*writes,100);
 assert(result.status==p::Status::applied&&result.kind==p::Kind::yFrameMaster&&
        result.returnedRTI&&r.r[7]==0x4a010&&writes->latest(0x17)==0x4a010&&
        r.x0==original.x0&&r.y0==original.y0&&r.a==original.a);
 r=original;r.r[7]=0x4a006;r.n[7]=16;r.m[7]=0x1fff;writes->clear();
 result=p::process(r,x,y,dax,actual,read,slaveY,*writes,100);
 assert(result.status==p::Status::applied&&result.kind==p::Kind::yFrameSlave&&
        result.returnedRTI&&r.r[7]==0x4a010&&writes->latest(0x17)==0x4a010&&
        r.x0==original.x0&&r.y0==original.y0&&r.a==original.a);
 auto badRing=ring;badRing.increment=15;
 assert(p::advanceAdmittedYRing(badRing,0x70,true,stockY)==p::Status::invalidInput&&
        badRing.producer==ring.producer&&badRing.frameHead==ring.frameHead);
 std::cout<<"PASS concreteESAIIRQ/nativefast+RTI/realcallerboundary/changedvector+unknownbody+modebudgetstrict/latecapacityrollback/noallocation\n";
}
