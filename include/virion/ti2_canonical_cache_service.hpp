#pragma once
#include <virion/ti2_canonical_cache_workspace.hpp>
#include <virion/ti2_canonical_budget_primitives.hpp>
#include <dsp_lab/runtime_memory.hpp>
namespace virion::ti2::canonical_cache_service {
namespace workspace=canonical_cache_workspace;namespace fft=wave_cache::fft;namespace service=wave_cache::service;
using Registers=canonical_registers::State;using Status=workspace::Status;using Phase=service::Phase;using Completion=service::Completion;
using Space=workspace::Space;using I=workspace::I;
// Each successful visit is one published original prefix. The caller owns
// authoritative RAM, genuine DMA events and the executing producer R7.
struct Cursor {Registers registers;Phase phase=Phase::ageBegin;Completion completion=Completion::more;unsigned status=0;};
struct Scratch {wave_cache::Plan resources;fft::Scratch transform;fft::Plan transformed;};
inline bool valid(const Cursor& c)noexcept {
    if(unsigned(c.phase)>unsigned(Phase::done)||unsigned(c.completion)>unsigned(Completion::budget)||c.status>0xffffffu||(c.status&0x202c00u))return false;
    const auto& r=c.registers;
    for(unsigned i=0;i<8;++i)if(r.r[i]>0xffffffu||r.n[i]>0xffffffu||r.m[i]>0xffffffu)return false;
    for(auto v:{r.x0,r.x1,r.y0,r.y1})if(!wave_cache::word(v))return false;
    return r.a>=-(I(1)<<55)&&r.a<(I(1)<<55)&&r.b>=-(I(1)<<55)&&r.b<(I(1)<<55);
}
inline std::optional<Cursor> begin(const Registers& registers,unsigned actualStatus)noexcept {
    Cursor c;c.registers=registers;c.status=actualStatus;if(!valid(c))return {};return c;
}
template<class Read,class Writes>
Status step(Cursor& cursor,const Read& read,Writes& writes,resource_completion::State& manager,Scratch& scratch)noexcept {
    if(!valid(cursor)||cursor.phase==Phase::done)return Status::invalidInput;
    if(!manager.valid())return Status::invalidResource;
    auto next=cursor;auto pending=writes;auto returnedOwner=manager;next.completion=Completion::more;
    auto& r=next.registers;workspace::Machine<Read,Writes> machine{read,pending,r,&returnedOwner,&scratch.resources};
    const auto leaf=[&](unsigned entry,unsigned* continuation=nullptr){return workspace::process(r,read,pending,returnedOwner,scratch.resources,entry,continuation);};
    Status status=Status::applied;
    switch(cursor.phase){
    case Phase::ageBegin:case Phase::ageRow:{
        unsigned continuation=0;
        status=workspace::ageStep(r,read,pending,returnedOwner,scratch.resources,cursor.phase==Phase::ageBegin?0x5fbd2:0x5fbde,continuation);
        next.phase=continuation?Phase::ageRow:Phase::entryBudget;break;
    }
    case Phase::entryBudget:case Phase::frameBudget:{
        const auto measured=canonical_budget::process(canonical_budget::Entry::ringMeter55267,r,read,pending);
        using S=canonical_budget::Status;
        if(measured!=S::applied)return measured==S::missingWord?Status::missingWord:measured==S::capacity?Status::capacity:Status::invalidInput;
        r.x0=0x700000;
        if(r.a>I(r.x0)*machine.q){
            next.phase=cursor.phase==Phase::entryBudget?Phase::done:Phase::restorePause;
            if(next.phase==Phase::done)next.completion=Completion::budget;
        }else if(cursor.phase==Phase::frameBudget)next.phase=Phase::frame;
        else {
            r.a=I(machine.y(0x5fba9))*machine.q;r.b=I(machine.y(0x5fba8))*machine.q;
            if(!r.a){next.phase=Phase::done;next.completion=Completion::idle;}
            else next.phase=r.b?Phase::saveResume:Phase::selectPending;
        }
        break;
    }
    case Phase::selectPending:{unsigned continuation=0;status=leaf(0x5fc2a,&continuation);next.phase=continuation?Phase::savePending:Phase::done;if(!continuation)next.completion=Completion::idle;break;}
    case Phase::savePending:status=leaf(0x5fdfb);next.phase=Phase::decode;break;
    case Phase::saveResume:status=leaf(0x5fdfb);if(status==Status::applied)r.r[3]=machine.bits(machine.y(0x5fba0));next.phase=Phase::frame;break;
    case Phase::decode:status=leaf(0x5fdb1);next.phase=Phase::metadata;break;
    case Phase::metadata:{unsigned continuation=0;status=leaf(0x5fc4f,&continuation);next.phase=continuation?Phase::frameBudget:Phase::done;if(!continuation)next.completion=Completion::idle;break;}
    case Phase::frame:{
        const auto backing=[&](Space area,unsigned at){auto v=pending.latest(wave_cache::key(area,at));return v?v:read(area,at);};
        const fft::Registers input{r.a,r.b,r.x0,r.x1,r.y0,r.y1,r.r,r.n,r.m};fft::FrameResult produced;
        const auto transformed=fft::produceFrame(backing,input,cursor.status,scratch.transform,scratch.transformed,produced);
        using S=wave_cache::Status;
        if(transformed!=S::applied)return transformed==S::missingWord?Status::missingWord:transformed==S::capacity?Status::capacity:Status::invalidInput;
        // FFT RAM is a pure image at this declared publication boundary. Queue,
        // receiver and I/O journals elsewhere preserve their ordered stores.
        dsp_lab::runtime::LatestWriteJournal<wave_cache::Word,unsigned,8192> image;
        for(unsigned i=0;i<scratch.transformed.writes.size();++i){const auto* w=scratch.transformed.writes.at(i);if(!image.stage(w->address,w->value))return Status::capacity;}
        for(unsigned i=0;i<image.size();++i){const auto* w=image.at(i);if(!pending.stage(w->address,w->value))return Status::capacity;}
        const auto& v=scratch.transformed.registers;r={v.r,v.m,v.n,v.x0,v.x1,v.y0,v.y1,v.a,v.b};
        next.phase=produced.nextEntry==0x5fca1?Phase::frameBudget:Phase::restoreFinish;break;
    }
    case Phase::restorePause:status=leaf(0x5fe2e);next.phase=Phase::done;next.completion=Completion::budget;break;
    case Phase::restoreFinish:status=leaf(0x5fe2e);next.phase=Phase::releaseSpectrum;break;
    case Phase::releaseSpectrum:status=leaf(0x5fdf5);next.phase=Phase::clearActive;break;
    case Phase::clearActive:r.x0=0;machine.sy(0x5fba8,r.x0);next.phase=Phase::selectPending;break;
    case Phase::done:return Status::invalidInput;
    }
    if(status!=Status::applied)return status;
    if(!machine.good())return machine.result();
    returnedOwner.originalR3=r.r[3];
    const auto forwarded=canonical_resources::forwardManager(read,pending,returnedOwner);
    if(forwarded!=wave_cache::Status::applied)return forwarded==wave_cache::Status::missingWord?Status::missingWord:Status::invalidResource;
    cursor=next;writes=pending;manager=returnedOwner;return Status::applied;
}
} // namespace virion::ti2::canonical_cache_service
