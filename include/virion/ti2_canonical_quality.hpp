#pragma once
#include "ti2_canonical_activation.hpp"
#include "ti2_canonical_budget_primitives.hpp"
// Native load/quality callbacks retain complete arithmetic/address registers
// and literal RAM/P patch stores. Ordinary SR mode, at most55 physical voices.
// Readers supply initialized live physical memory; external P aliases X.
// Bounded table traversal rejects unknown callbacks. No allocation, firmware
// execution, inferred resource data or implicit publication occurs. Failure
// preserves the complete caller State and ordered pending journal.
namespace virion::ti2::canonical_quality {
using Registers=canonical_registers::State;using Journal=program_context::Journal;
using Space=wave_cache::Space;using I=wave_cache::I;using Word=wave_cache::Word;
enum class Status {applied,invalidInput,missingWord,invalidAddress,unsupportedAddressing,capacity,unsupportedEntry,unsupportedCall,budgetExceeded};
template<class Read,class Writes>class Machine:public canonical_activation::Machine<Read,Writes> {
    using Base=canonical_activation::Machine<Read,Writes>;
public:
    using Base::r;using Base::get;using Base::put;using Base::y;using Base::sy;
    using Base::at;using Base::step;using Base::bits;using Base::stored;using Base::wrap;using Base::q;
    Status issue=Status::applied;
    Machine(const Read& read,Writes& writes,Registers& registers):Base{read,writes,registers}{}
    bool good()const noexcept{return this->status==linked_shrink::Status::applied&&issue==Status::applied;}
    Status result()const noexcept {
        using S=linked_shrink::Status;const auto s=this->status;
        return s==S::applied?issue:s==S::missingWord?Status::missingWord:
            s==S::invalidAddress?Status::invalidAddress:s==S::unsupportedAddressing?Status::unsupportedAddressing:
            s==S::capacity?Status::capacity:Status::invalidInput;
    }
    static I rounded(I a)noexcept {
        return wrap(I(dsp_lab::runtime::roundShiftEvenClampI64x2<24,32>({a,0})[0])*q);
    }
    static I shift(I a,unsigned n)noexcept{return wrap(I(std::uint64_t(a)<<(n&63u)));}
    Word nextX()noexcept {const auto value=get(r.r[0]);step(0,1);return value;}
    Word nextY(unsigned index)noexcept {const auto value=y(r.r[index]);step(index,1);return value;}
    void code(unsigned target,unsigned source)noexcept {
        // P source is external physical RAM, aliased to X. Target is on-chip P.
        r.x0=get(source);
        if(good()&&!this->writes.stage(0x2000000u|target,r.x0))this->status=linked_shrink::Status::capacity;
    }
    void refresh()noexcept {
        r.a=I(y(0x545fd))*q;if(r.a||!good())return;
        r.r[0]=0x50;r.n[0]=0x32;r.a=I(get(0x49236))*q;
        const auto count=bits(wave_cache::transfer(r.a));
        if(count>55){issue=Status::invalidInput;return;}
        for(unsigned i=0;i<count&&good();++i){
            r.x0=stored(bits(get(at(0,0x26)))|0x400000u);put(at(0,0x26),r.x0);
            r.x0=get(at(0,0x18));put(at(0,0x15),r.x0);sy(at(0,0x15),r.x0);
            put(at(0,0x16),r.x0);sy(at(0,0x16),r.x0);put(at(0,0x23),r.x0);step(0,int(r.n[0]));
        }
    }
    void oscillatorFirst()noexcept {
        const bool zero=r.a==0;r.x0=64;
        if(!zero){
            r.a=I(y(0x46a5d))*q;if(r.a>=I(r.x0)*q||!good())return;
            r.x0=64;sy(0x46a5d,r.x0);r.x0=2;sy(0x46a5c,r.x0);r.x0=0xc000;sy(0x46a5e,r.x0);
            code(0x4a3,0x4f926);code(0x4a9,0x4f929);code(0x4aa,0x4f92a);
        }else {
            r.x0=1;r.a=I(y(0x46a5d))*q;if(r.a==I(r.x0)*q||!good())return;
            r.x0=1;sy(0x46a5d,r.x0);r.x0=64;sy(0x46a5c,r.x0);r.x0=0;sy(0x46a5e,r.x0);
            code(0x4a3,0x4f925);code(0x4a9,0x4f927);code(0x4aa,0x4f928);
        }
        if(good())refresh();
    }
    void oscillatorSecond()noexcept {
        r.x0=wave_cache::transfer(r.a);r.a=wrap(I(0x469ca)*q+I(r.x0)*512);
        r.r[2]=bits(wave_cache::transfer(r.a));r.a=I(y(0x46a5a))*q;
        r.y1=nextY(2);r.y0=y(r.r[2]);if(r.a==I(r.y1)*q||!good())return;
        sy(0x46a5a,r.y1);sy(0x46a5b,r.y0);refresh();
    }
    void quality()noexcept {
        r.b=0;r.x0=0x10000;r.y0=0x10000;if(r.a<I(r.x0)*q)r.b=I(r.y0)*q;sy(0x34,wave_cache::transfer(r.b));
        r.b=0;r.x0=0x20000;r.y0=0x10000;if(r.a>=I(r.x0)*q)r.b=I(r.y0)*q;
        r.y0=wave_cache::transfer(r.b);r.a=I(r.y0)*q;put(0x4816d,r.y0);oscillatorFirst();
        if(!good())return;r.y0=y(0x34);r.a=I(r.y0)*q;put(0x4816f,r.y0);oscillatorSecond();
    }
    void span()noexcept {
        r.b=I(get(0x54ab5))*q;const bool old=r.b!=0;r.x0=get(0x5412e);put(0x54ab5,r.x0);
        bool fast=!old;if(old){r.b=I(get(0x545fd))*q;fast=r.b!=0;}
        r.x0=wave_cache::transfer(r.a);r.y0=4;r.a=I(r.y0)*q;
        r.a=rounded(wrap(r.a-2*I(r.y0)*r.x0));r.y0=1;r.a=wrap(r.a-I(r.y0)*q);r.y1=6;
        if(r.a<0)r.a=0;r.y0=y(0x2b);
        const auto increment=wave_cache::transfer(r.a);r.a=wrap(r.a+I(r.y1)*q);
        if(fast){
            put(0x54ab3,increment);r.b=I(y(0x16))*q;r.x0=wave_cache::transfer(r.a);sy(0x2b,r.x0);
            r.b=shift(r.b,bits(r.x0));sy(0x2a,wave_cache::transfer(r.b));return;
        }
        r.x1=increment;put(0x54ab4,r.x1);
        if(r.a>I(r.y0)*q){r.b=I(get(0x54144))*q;r.x0=-0x10000;if(!r.b)put(0x54144,r.x0);return;}
        if(r.a==I(r.y0)*q)return;
        r.b=I(y(0x16))*q;r.x0=wave_cache::transfer(r.a);sy(0x2b,r.x0);r.b=shift(r.b,bits(r.x0));
        r.a=0;put(0x54ab3,r.x1);sy(0x2a,wave_cache::transfer(r.b));put(0x54143,0);put(0x54144,0);
    }
    void target()noexcept {
        r.a=I(get(0x54a2c))*q;r.x0=0x100000;r.a=wrap(r.a-I(r.x0)*q);r.b=I(y(0x2a))*q;
        if(r.a<0)r.a=0;r.a=shift(r.a,2);r.b=shift(r.b,1);
        r.x0=192;r.y0=wave_cache::transfer(r.a);r.a=I(r.x0)*q;
        r.a=wrap(r.a-2*I(r.y0)*r.x0);r.x1=1536;
        r.a=rounded(wrap(r.a+2*I(r.x1)*r.y0));r.x0=wave_cache::transfer(r.b);
        const bool below=r.a<I(r.x0)*q;r.b=I(get(0x54144))*q;if(below)r.a=I(r.x0)*q;
        if(r.b)r.a=I(r.x1)*q;put(0x5413b,wave_cache::transfer(r.a));
    }
    void dispatch()noexcept {
        r.n[0]=3;r.b=I(get(0x54a2c))*q;r.x0=get(0x54a2d);put(0x54a2e,stored(r.r[0]));
        r.x0=nextX();if(r.b<=I(r.x0)*q||!good())return;
        for(unsigned visits=0;visits<32768&&good();++visits){
            r.a=I(nextX())*q;r.r[5]=bits(nextX());r.x0=nextX();
            if(r.b>I(r.x0)*q)continue;
            step(0,-1);put(0x54a2e,stored(r.r[0]));execute(r.r[5]);return;
        }
        if(good())issue=Status::budgetExceeded;
    }
    void load(bool override)noexcept {
        if(override){r.b=I(get(0x54a2f))*q;if(r.b)r.a=r.b;}
        r.x0=get(0x54a2d);const bool same=r.a==I(r.x0)*q;put(0x54a2c,wave_cache::transfer(r.a));
        if(same||!good())return;
        r.r[0]=0x54a7b;dispatch();if(!good())return;r.x0=get(0x54a2e);put(0x54a7a,r.x0);target();
        if(!good())return;r.r[0]=0x54a8f;dispatch();if(!good())return;r.x0=get(0x54a2e);put(0x54a8e,r.x0);
        r.r[0]=0x54aa6;dispatch();if(!good())return;r.x0=get(0x54a2e);put(0x54aa5,r.x0);
        r.x0=get(0x54a2c);put(0x54a2d,r.x0);
    }
    void execute(unsigned entry)noexcept {
        if(!good())return;
        switch(entry){
        case 0x101:return;
        case 0x54a35:load(true);return;case 0x54a39:load(false);return;
        case 0x54ab6:span();return;case 0x54b1e:target();return;
        case 0x56274:quality();return;case 0x4f8e2:oscillatorFirst();return;case 0x4f8bb:oscillatorSecond();return;
        case 0x56268:{const auto status=canonical_budget::process(canonical_budget::Entry::workLimit56268,r,this->original,this->writes);
            using S=canonical_budget::Status;if(status!=S::applied)issue=status==S::missingWord?Status::missingWord:status==S::capacity?Status::capacity:status==S::invalidAddress?Status::invalidAddress:status==S::unsupportedAddressing?Status::unsupportedAddressing:Status::invalidInput;return;}
        default:issue=Status::unsupportedCall;return;
        }
    }
};
template<class Read,class Writes=Journal>Status process(unsigned entry,Registers& registers,const Read& read,Writes& writes)noexcept {
    if(entry!=0x54a35&&entry!=0x54a39&&entry!=0x54ab6&&entry!=0x54b1e&&entry!=0x56268&&entry!=0x56274&&entry!=0x4f8e2&&entry!=0x4f8bb)return Status::unsupportedEntry;
    for(unsigned i=0;i<8;++i)if(registers.r[i]>0xffffffu||registers.m[i]>0xffffffu||registers.n[i]>0xffffffu)return Status::invalidInput;
    for(auto value:{registers.x0,registers.x1,registers.y0,registers.y1})if(!wave_cache::word(value))return Status::invalidInput;
    if(registers.a<-(I(1)<<55)||registers.a>=(I(1)<<55)||registers.b<-(I(1)<<55)||registers.b>=(I(1)<<55))return Status::invalidInput;
    auto returned=registers;auto pending=writes;Machine<Read,Writes> machine{read,pending,returned};machine.execute(entry);
    const auto status=machine.result();if(status!=Status::applied)return status;registers=returned;writes=pending;return status;
}
}
