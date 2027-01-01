#pragma once
#include "ti2_canonical_activation.hpp"
// Native P5CC42: select the most active program with the original hysteresis,
// save the previous two on-chip banks and load the selected program's banks.
// Ordinary SR mode only. Read supplies actual initialized canonical memory;
// all pending writes use physical keys and are visible to subsequent reads.
// No allocation, I/O or implicit publication; failure preserves State/journal.
// maximumPrograms bounds next102 visits, including the terminal null visit.
namespace virion::ti2::canonical_buffer_cache {
using Word=wave_cache::Word;using I=wave_cache::I;using Space=wave_cache::Space;
using Registers=canonical_registers::State;using Journal=program_context::Journal;
enum class Status {applied,invalidInput,missingWord,invalidAddress,unsupportedAddressing,capacity,budgetExceeded};
template<class Read,class Writes>class Machine:public canonical_activation::Machine<Read,Writes> {
    using Base=canonical_activation::Machine<Read,Writes>;
public:
    using Base::r;using Base::get;using Base::put;using Base::y;using Base::sy;
    using Base::at;using Base::step;using Base::stored;using Base::bits;using Base::q;using Base::wrap;
    bool exhausted=false;
    Machine(const Read& read,Writes& writes,Registers& registers):Base{read,writes,registers}{}
    bool good()const noexcept{return this->status==linked_shrink::Status::applied&&!exhausted;}
    Status result()const noexcept {
        using S=linked_shrink::Status;const auto s=this->status;
        return s==S::applied?(exhausted?Status::budgetExceeded:Status::applied):
            s==S::missingWord?Status::missingWord:s==S::invalidAddress?Status::invalidAddress:
            s==S::unsupportedAddressing?Status::unsupportedAddressing:s==S::capacity?Status::capacity:Status::invalidInput;
    }
    Word postX(unsigned index)noexcept{const auto value=get(r.r[index]);step(index,1);return value;}
    Word postY(unsigned index)noexcept{const auto value=y(r.r[index]);step(index,1);return value;}
    // Both original DO loops retain their extra prefetch, including A/B and
    // the source address after the final discarded input pair.
    void savePair(unsigned destination)noexcept {
        for(unsigned pair=0;pair<0x300&&good();++pair) {
            const auto a=wave_cache::transfer(r.a),nextA=postY(6);
            put(r.r[destination],a);step(destination,1);r.a=I(nextA)*q;
            const auto b=wave_cache::transfer(r.b),nextB=postY(6);
            put(r.r[destination],b);step(destination,1);r.b=I(nextB)*q;
        }
    }
    void loadPair()noexcept {
        r.a=I(postX(0))*q;r.b=I(postX(0))*q;
        for(unsigned pair=0;pair<0x300&&good();++pair) {
            const auto a=wave_cache::transfer(r.a),nextA=postX(0);
            sy(r.r[6],a);step(6,1);r.a=I(nextA)*q;
            const auto b=wave_cache::transfer(r.b),nextB=postX(0);
            sy(r.r[6],b);step(6,1);r.b=I(nextB)*q;
        }
    }
    void process(unsigned maximumPrograms)noexcept {
        r.a=I(get(0x55248))*q;r.x0=0x400000;r.r[1]=bits(get(0x5cc3e));
        if(!good()||r.a>=I(r.x0)*q)return;
        this->select();r.a=I(stored(r.r[1]))*q;const bool cached=r.a!=0;
        r.y1=get(at(1,6));if(cached)r.a=I(r.y1)*q;put(0x5cc3f,wave_cache::transfer(r.a));
        r.x0=0;sy(0x34,0);sy(0x35,0);r.r[1]=0;
        unsigned visits=0;
        while(good()) {
            if(visits++==maximumPrograms){exhausted=true;return;}
            this->next();const bool present=r.a!=0;r.x1=y(0x35);
            if(!good()||!present)break;
            r.b=I(get(at(1,6)))*q;if(r.b<=I(r.x1)*q)continue;
            sy(0x35,wave_cache::transfer(r.b));r.x0=get(0x54132);sy(0x34,r.x0);
        }
        r.a=I(get(0x5cc3f))*q;r.x0=3;r.a=wrap(r.a+I(r.x0)*q);r.x0=y(0x35);
        if(!good()||r.a>=I(r.x0)*q)return;
        r.a=I(get(0x5cc3e))*q;r.r[6]=0x1000;const bool old=r.a!=0;r.r[1]=bits(wave_cache::transfer(r.a));
        if(old) {
            this->select();r.r[0]=bits(get(0x5cc40));r.r[2]=bits(get(0x5cc41));
            r.a=I(postY(6))*q;r.b=I(postY(6))*q;
            put(at(1,0x19),stored(r.r[0]));put(at(1,0x18),stored(r.r[2]));
            savePair(0);savePair(2);
        }
        r.r[1]=bits(y(0x34));r.r[6]=0x1000;put(0x5cc3e,stored(r.r[1]));this->select();
        r.r[0]=bits(get(at(1,0x18)));put(at(1,0x18),stored(r.r[6]));put(0x5cc40,stored(r.r[0]));
        loadPair();r.r[0]=bits(get(at(1,0x19)));put(at(1,0x19),stored(r.r[6]));put(0x5cc41,stored(r.r[0]));loadPair();
    }
};
template<class Read,class Writes=Journal>
Status process(Registers& registers,const Read& read,Writes& writes,unsigned maximumPrograms=32768)noexcept {
    if(!maximumPrograms)return Status::invalidInput;
    for(unsigned i=0;i<8;++i)if(registers.r[i]>0xffffff||registers.m[i]>0xffffff||registers.n[i]>0xffffff)return Status::invalidInput;
    if(!wave_cache::word(registers.x0)||!wave_cache::word(registers.x1)||!wave_cache::word(registers.y0)||!wave_cache::word(registers.y1)||
       registers.a<-(I(1)<<55)||registers.a>=(I(1)<<55)||registers.b<-(I(1)<<55)||registers.b>=(I(1)<<55))return Status::invalidInput;
    auto returned=registers;auto pending=writes;Machine<Read,Writes> machine{read,pending,returned};machine.process(maximumPrograms);
    const auto result=machine.result();if(result!=Status::applied)return result;registers=returned;writes=pending;return result;
}
}
