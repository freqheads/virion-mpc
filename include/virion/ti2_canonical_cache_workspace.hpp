#pragma once
#include <virion/ti2_canonical_activation.hpp>
#include <virion/ti2_canonical_resource_release.hpp>
#include <virion/ti2_canonical_resources.hpp>
#include <virion/ti2_wave_cache_service.hpp>
namespace virion::ti2::canonical_cache_workspace {
using Registers=canonical_registers::State;using Journal=program_context::Journal;
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
enum class Status {applied,invalidInput,missingWord,invalidAddress,unsupportedAddressing,capacity,requiresResourceOwner,invalidResource};
template<class Read,class Writes>class Machine:public canonical_activation::Machine<Read,Writes> {
    using Base=canonical_activation::Machine<Read,Writes>;
public:
    using Base::r;using Base::get;using Base::put;using Base::y;using Base::sy;
    using Base::step;using Base::bits;using Base::wrap;using Base::q;using Base::status;
    resource_completion::State* manager=nullptr;wave_cache::Plan* resources=nullptr;
    Status issue=Status::applied;unsigned continuation=0;
    Machine(const Read& read,Writes& writes,Registers& registers,resource_completion::State* owner=nullptr,wave_cache::Plan* scratch=nullptr):Base{read,writes,registers},manager(owner),resources(scratch){}
    bool good()const noexcept{return status==linked_shrink::Status::applied&&issue==Status::applied;}
    Status result()const noexcept {
        using S=linked_shrink::Status;
        return status==S::applied?issue:status==S::missingWord?Status::missingWord:
            status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:
            status==S::capacity?Status::capacity:Status::invalidInput;
    }
    void release()noexcept {
        if(!good())return;
        if(r.y0>32&&(!manager||!resources)){issue=Status::requiresResourceOwner;return;}
        std::optional<resource_completion::State> before;
        if(manager&&resources){
            before=*manager;canonical_resources::FreeRegisters projection;
            const auto planned=canonical_resources::stageReleaseRange(this->original,*manager,bits(r.y1),r.y0,r.r[3],this->writes,*resources,projection);
            using S=wave_cache::Status;
            if(planned!=S::applied){issue=planned==S::missingWord?Status::missingWord:planned==S::capacity?Status::capacity:Status::invalidResource;return;}
        }
        const auto released=canonical_release::process(canonical_release::Entry::free53BDC,r,this->original,this->writes);
        using S=canonical_release::Status;
        if(released!=S::applied){issue=released==S::missingWord?Status::missingWord:
            released==S::invalidAddress?Status::invalidAddress:released==S::unsupportedAddressing?Status::unsupportedAddressing:
            released==S::capacity?Status::capacity:Status::invalidInput;return;}
        if(before){
            const auto transfer=wave_cache::service::issued(*before,resources->manager);
            if(resources->manager.dma.issue!=before->dma.issue&&!transfer){issue=Status::invalidResource;return;}
            // CPU command stores and the actual native resource owner's
            // issued fixed-source payload are one publication. Completion/IRQ
            // remains the existing separate genuine owner/event phase.
            if(transfer)for(unsigned i=0;i<transfer->count&&good();++i)put(transfer->first+i,transfer->value);
            if(good())*manager=resources->manager;
        }
    }
    void nextStore(Word value)noexcept{put(r.r[2],value);step(2,1);}
    bool beginAge()noexcept {
        r.a=wrap(I(y(0x5fbd1))*q-q);r.x0=24;sy(0x5fbd1,wave_cache::transfer(r.a));
        if(r.a>0||!good())return false;sy(0x5fbd1,r.x0);r.a=I(0x5ff2c)*q;return good();
    }
    bool ageRow()noexcept {
        r.x0=0x5fff3;r.r[2]=bits(wave_cache::transfer(r.a));
        if(r.a>I(r.x0)*q||!good())return false;
        r.b=I(get(r.r[2]))*q;r.a=wrap(r.a+2*q);r.r[0]=bits(wave_cache::transfer(r.b));
        if(!r.b||r.b==I(0x5fb90)*q)return good();
        sy(0x5fba3,wave_cache::transfer(r.a));r.a=I(get(r.r[0]))*q;
        const auto timestamp=wave_cache::transfer(r.a);const bool used=(bits(timestamp)&1u)!=0;
        r.a=I(Base::stored(bits(timestamp)&0xfffffeu))*q;r.x0=192;
        if(used)r.a=wrap(r.a+I(r.x0)*q);r.x0=48;
        if(!used)r.a=wrap(r.a-I(r.x0)*q);r.x0=0x15f900;
        if(r.a>I(r.x0)*q)r.a=I(r.x0)*q;
        const bool alive=r.a>0;put(r.r[0],wave_cache::transfer(r.a));r.a=I(y(0x5fba3))*q;
        if(alive||!good())return good();
        r.a=0;r.y1=Base::stored(r.r[0]);step(0,1);r.y0=get(r.r[0]);put(r.r[2],0);
        release();if(!good())return false;
        r.a=I(y(0x5fba3))*q;return good();
    }
    void age()noexcept {
        if(!beginAge())return;
        for(unsigned row=0;row<=100&&good();++row)if(!ageRow())return;
        if(good())issue=Status::invalidInput;
    }
    Word post(unsigned index)noexcept {const auto value=get(r.r[index]);step(index,1);return value;}
    void spectrum()noexcept {
        r.y0=y(0x5fb9e);r.a=I(y(0x5fba4))*q;r.a=wrap(I(std::uint64_t(r.a)<<(bits(r.y0)&63u)));
        r.a=wrap(r.a+3*q);r.y0=wave_cache::transfer(r.a);sy(0x5fdb0,r.y0);
        status=canonical_allocation::process(canonical_allocation::Entry::low53B0F,r,this->original,this->writes);
        if(!good())return;
        r.r[1]=bits(y(0x5fba2));r.r[0]=bits(r.y1);sy(0x5fba2,r.y1);
        r.x0=0x2aaaaa;r.a=wrap(2*I(r.y0)*r.x0);sy(0x5fdaf,r.y1);
        const auto groups=bits(wave_cache::transfer(r.a));r.x0=y(0x5fba7);r.b=wrap(2*I(r.x0)*r.x0);r.x0=0x517cc2;
        r.y0=wave_cache::transfer(r.b);r.b=wrap(2*I(r.y0)*r.x0);r.b=dsp_lab::runtime::detail::floorShiftI64<1>(r.b);
        r.y1=wave_cache::transfer(r.b);r.b=I(post(1))*q;
        for(unsigned group=0;group<groups&&good();++group)for(unsigned byte=0;byte<3&&good();++byte){
            const unsigned raw=(bits(wave_cache::transfer(r.b))>>(16-8*byte))&255u;
            r.a=I(raw)<<40;r.x0=Base::stored(unsigned(std::uint64_t(r.a)>>24));
            r.a=wrap(2*I(r.x0)*r.x0);r.x0=wave_cache::transfer(r.a);r.a=wrap(2*I(r.x0)*r.y1);
            if(byte==2)r.b=I(post(1))*q;
            put(r.r[0],wave_cache::transfer(r.a));step(0,1);
        }
    }
    void releaseSpectrum()noexcept {r.y1=y(0x5fdaf);r.y0=y(0x5fdb0);release();}
    void select()noexcept {
        r.x0=0;sy(0x5fba9,r.x0);r.a=I(0x5ff2b)*q;
        for(unsigned row=0;row<=101&&good();++row){
            r.x0=0x5fff3;r.r[2]=bits(wave_cache::transfer(r.a));if(r.a>I(r.x0)*q)return;
            r.b=I(get(this->at(2,1)))*q;r.a=wrap(r.a+2*q);if(r.b!=I(0x5fb90)*q)continue;
            r.r[0]=bits(post(2));sy(0x5fba3,Base::stored(r.r[2]));sy(0x5fba9,Base::stored(r.r[2]));
            for(unsigned target:{0x5fb9eu,0x5fba4u,0x5fba6u,0x5fba7u}){r.x0=post(0);sy(target,r.x0);}
            sy(0x5fba2,Base::stored(r.r[0]));continuation=0x5fc4b;return;
        }
        if(good())issue=Status::invalidInput;
    }
    void metadata()noexcept {
        r.a=I(y(0x5fb9e))*q;r.x0=y(0x16);r.a=wrap(r.a+I(r.x0)*q);r.x0=9;r.x1=6;
        if(r.a>I(r.x0)*q)r.a=I(r.x0)*q;r.a=wrap(r.a-I(r.x1)*q);r.x0=0x5fe51;
        if(r.a<0)r.a=0;r.a=wrap(r.a+I(r.x0)*q);r.r[2]=bits(wave_cache::transfer(r.a));r.r[3]=bits(get(r.r[2]));
        r.x1=y(0x5fba4);r.x0=get(r.r[3]);r.a=wrap(2*I(r.x1)*r.x0);r.a=wrap(I(std::uint64_t(r.a)<<23));r.a=wrap(r.a+45*q);
        sy(0x5fba0,Base::stored(r.r[3]));sy(0x5fba1,Base::stored(r.r[4]));r.y0=wave_cache::transfer(r.a);
        status=canonical_allocation::process(canonical_allocation::Entry::checkedHigh53B54,r,this->original,this->writes);
        if(!good())return;
        if(!r.a){restore();if(good())releaseSpectrum();return;}
        r.r[2]=bits(y(0x5fba3));r.r[4]=bits(r.y1);sy(0x5fba1,r.y1);sy(r.r[2],r.y1);r.r[3]=bits(y(0x5fba0));sy(0x5fba8,r.y1);
        r.x0=y(0x16);put(r.r[4],r.x0);step(4,1);put(r.r[4],r.y0);step(4,1);
        r.a=I(y(0x5fba4))*q;sy(0x5fba5,wave_cache::transfer(r.a));r.a=wrap(r.a-I(r.x0)*q);put(r.r[4],wave_cache::transfer(r.a));step(4,1);
        r.x0=y(0x5fba6);put(r.r[4],r.x0);step(4,1);r.x0=post(3);put(r.r[4],r.x0);step(4,1);r.y0=post(3);
        const auto bands=bits(r.y0);
        for(unsigned band=0;band<bands&&good();++band){
            r.a=wrap(I(post(3))*q+I(r.y1)*q);put(r.r[4],wave_cache::transfer(r.a));step(4,1);
            for(unsigned field=0;field<3&&good();++field){r.x0=post(3);put(r.r[4],r.x0);step(4,1);}
        }
        r.a=wrap(I(y(0x5fba1))*q+45*q);sy(0x5fba1,wave_cache::transfer(r.a));sy(0x5fba0,Base::stored(r.r[3]));continuation=0x5fca1;
    }
    void restore()noexcept {
        r.r[2]=bits(y(0x5fbaa));
        for(unsigned base:{0x200u,0x400u,0x600u,0x800u}){
            r.r[1]=base;
            for(unsigned i=0;i<0x200&&good();++i){
                if(base==0x600){r.x0=get(r.r[2]);step(2,1);put(r.r[1],r.x0);step(1,1);}
                else {r.x1=get(r.r[2]);step(2,1);r.x0=get(r.r[2]);step(2,1);put(r.r[1],r.x1);sy(r.r[1],r.x0);step(1,1);}
            }
        }
        r.y1=y(0x5fbaa);r.y0=0xe00;release();
    }
    void save()noexcept {
        r.y0=0xe00;
        status=canonical_allocation::process(canonical_allocation::Entry::low53B0F,r,this->original,this->writes);
        if(!good())return;
        sy(0x5fbaa,r.y1);r.r[2]=bits(r.y1);
        for(unsigned base:{0x200u,0x400u,0x600u,0x800u}){
            r.r[1]=base;
            for(unsigned i=0;i<0x200&&good();++i){
                if(base==0x600){r.x0=get(r.r[1]);step(1,1);nextStore(r.x0);}
                else {r.x1=get(r.r[1]);r.x0=y(r.r[1]);step(1,1);nextStore(r.x1);nextStore(r.x0);}
            }
        }
        r.n[0]=1;r.r[0]=0x5f886;r.r[1]=0x5f786;r.n[1]=r.n[0];r.r[2]=0x800;
        for(unsigned i=0;i<0x200&&good();++i){
            r.a=I(y(r.r[0]))*q;step(0,int(r.n[0]));r.b=I(y(r.r[1]))*q;step(1,int(r.n[1]));
            r.a=wrap(I(std::uint64_t(r.a)<<2));r.b=wrap(I(std::uint64_t(r.b)<<2));
            put(r.r[2],wave_cache::transfer(r.a));sy(r.r[2],wave_cache::transfer(r.b));step(2,1);
        }
    }
};
template<class Read,class Writes=Journal>
Status processActual(Registers& registers,const Read& read,Writes& writes,unsigned entry,
        resource_completion::State* manager,wave_cache::Plan* resources,unsigned* continuation,bool boundedAge=false)noexcept {
    if(entry!=0x5fdfb&&entry!=0x5fbd2&&entry!=0x5fbde&&entry!=0x5fe2e&&entry!=0x5fdb1&&entry!=0x5fdf5&&entry!=0x5fc2a&&entry!=0x5fc4f)return Status::invalidInput;
    for(unsigned i=0;i<8;++i)if(registers.r[i]>0xffffffu||registers.n[i]>0xffffffu||registers.m[i]>0xffffffu)return Status::invalidInput;
    for(auto value:{registers.x0,registers.x1,registers.y0,registers.y1})if(!wave_cache::word(value))return Status::invalidInput;
    if(registers.a<-(I(1)<<55)||registers.a>=(I(1)<<55)||registers.b<-(I(1)<<55)||registers.b>=(I(1)<<55))return Status::invalidInput;
    std::optional<resource_completion::State> returnedOwner;if(manager){returnedOwner=*manager;returnedOwner->originalR3=registers.r[3];}
    auto returned=registers;auto pending=writes;
    Machine<Read,Writes> machine{read,pending,returned,returnedOwner?&*returnedOwner:nullptr,resources};
    if(entry==0x5fdfb)machine.save();else if(entry==0x5fe2e)machine.restore();else if(entry==0x5fdb1)machine.spectrum();
    else if(entry==0x5fbde){if(machine.ageRow())machine.continuation=0x5fbde;}
    else if(entry==0x5fbd2&&boundedAge){if(machine.beginAge())machine.continuation=0x5fbde;}
    else if(entry==0x5fdf5)machine.releaseSpectrum();else if(entry==0x5fc2a)machine.select();else if(entry==0x5fc4f)machine.metadata();else machine.age();
    const auto result=machine.result();if(result!=Status::applied)return result;
    if(returnedOwner){
        returnedOwner->originalR3=returned.r[3];
        const auto forwarded=canonical_resources::forwardManager(read,pending,*returnedOwner);
        if(forwarded!=wave_cache::Status::applied)return forwarded==wave_cache::Status::missingWord?Status::missingWord:Status::invalidResource;
    }
    registers=returned;writes=pending;if(manager)*manager=*returnedOwner;if(continuation)*continuation=machine.continuation;return Status::applied;
}
template<class Read,class Writes=Journal>
Status process(Registers& registers,const Read& read,Writes& writes,unsigned entry=0x5fdfb,unsigned* continuation=nullptr)noexcept {
    return processActual(registers,read,writes,entry,nullptr,nullptr,continuation);
}
template<class Read,class Writes=Journal>
Status process(Registers& registers,const Read& read,Writes& writes,resource_completion::State& manager,
        wave_cache::Plan& resources,unsigned entry=0x5fdfb,unsigned* continuation=nullptr)noexcept {
    return processActual(registers,read,writes,entry,&manager,&resources,continuation);
}
}

namespace virion::ti2::canonical_cache_workspace {
// Bounded original aging prefixes. Continuation5FBDE includes the final
// out-of-bounds comparison visit; continuation0 denotes the actual return.
template<class Read,class Writes=Journal>
Status ageStep(Registers& registers,const Read& read,Writes& writes,resource_completion::State& manager,
        wave_cache::Plan& resources,unsigned entry,unsigned& continuation)noexcept {
    if(entry!=0x5fbd2&&entry!=0x5fbde)return Status::invalidInput;
    return processActual(registers,read,writes,entry,&manager,&resources,&continuation,true);
}
} // namespace virion::ti2::canonical_cache_workspace
