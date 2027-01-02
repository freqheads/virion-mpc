#pragma once
#include "ti2_canonical_tape_scalars.hpp"

namespace virion::ti2::canonical_filterbank_nodes {
using Word=wave_cache::Word;
using I=wave_cache::I;
using Space=wave_cache::Space;
using Registers=canonical_registers::State;
using Journal=program_context::Journal;
using Status=canonical_release::Status;

enum class Entry:unsigned {
    resonance=0x5b818,
    subtract=0x5b975,
    slope=0x5ab4f,
    outerWeight=0x5abaa,
    shape=0x5bb95,
    numerator=0x59674,
};

inline constexpr bool supports(unsigned entry) noexcept {
    switch(static_cast<Entry>(entry)) {
    case Entry::resonance: case Entry::subtract: case Entry::slope:
    case Entry::outerWeight: case Entry::shape: case Entry::numerator:
        return true;
    }
    return false;
}

namespace detail {
template<class Read,class Writes>
class Machine:public canonical_tape_scalars::detail::Machine<Read,Writes> {
    using Base=canonical_tape_scalars::detail::Machine<Read,Writes>;
    using Base::r;using Base::q;using Base::x;using Base::y;
    using Base::put;using Base::store;using Base::take;using Base::takeY;
    using Base::wrap;using Base::high;using Base::low;using Base::half;
    using Base::bits;using Base::transfer;using Base::fraction;

    void arguments(unsigned count) noexcept {
        for(unsigned i=0;i<count;++i)r.r[i]=bits(take(3));
    }
    void resonanceSetup() noexcept {
        arguments(3);
        r.r[6]=bits(take(3));
        r.x1=-0x800000;
        r.x0=x(r.r[1]);
        r.a=I(x(r.r[2]))*q;
        r.a=wrap(r.a+2*I(r.x1)*r.x0);
        r.y0=x(r.r[0]);
        r.a=wrap(r.a+2*I(r.y0)*r.x0);
        r.r[5]=bits(take(3));
        r.a=wrap(r.a+2*I(r.y0)*r.x0);
        put(r.r[6],transfer(r.a));
    }
    void subtract() noexcept {
        arguments(3);
        r.r[5]=bits(take(3));
        r.x0=x(r.r[0]);
        r.a=wrap((I(x(r.r[1]))-r.x0)*q);
        put(r.r[2],transfer(r.a));
    }
    void slope() noexcept {
        arguments(3);
        r.y1=x(r.r[0]);
        r.y0=x(r.r[1]);
        r.x1=x(r.r[2]);
        r.a=wrap(I(-0x60000)*q+2*I(r.y1)*r.x1);
        r.r[0]=bits(take(3));
        r.r[5]=bits(take(3));
        const auto stored=transfer(r.a);
        r.x0=0x400000;
        r.a=wrap(I(r.x0)*q+2*I(r.y0)*stored);
        put(r.r[0],transfer(r.a));
    }
    void outerWeight() noexcept {
        arguments(3);
        r.y1=x(r.r[0]);
        r.y0=x(r.r[1]);
        r.x1=x(r.r[2]);
        r.x0=0x5a75f;
        const auto offset=dsp_lab::runtime::detail::floorShiftI64<16>(2*I(r.x1)*(0x400000-r.y1));
        r.a=std::min<I>(0,offset)+I(r.x0)*q;
        r.r[6]=bits(transfer(r.a));
        r.a=fraction(r.a);
        r.r[0]=bits(take(3));
        r.r[5]=bits(take(3));
        const auto first=takeY(6);
        r.x1=low(r.a);
        r.x0=y(r.r[6]);
        r.a=dsp_lab::runtime::interpolateSigned24Accumulator(first,r.x0,r.x1);
        const auto amplitude=transfer(r.a);
        r.x0=0x4000;
        r.a=canonical_clock::detail::shift(wrap(2*I(r.y0)*(I(amplitude)+r.x0)),9);
        put(r.r[0],transfer(r.a));
    }
    void shape() noexcept {
        arguments(2);
        r.x0=x(r.r[0]);
        store(Space::y,0x34,r.x0);
        r.b=wrap(2*std::abs(I(0x400000-r.x0))*q);
        r.x1=0x20;
        r.x0=transfer(r.b);
        r.b=wrap(I(0x5bb36)*q+2*I(r.x1)*r.x0);
        r.a=wrap(I(0x5bb36+r.x1)*q-2*I(r.x1)*r.x0);
        r.y1=x(r.r[1]);
        r.r[0]=bits(take(3));
        r.r[4]=bits(transfer(r.a));
        r.a=fraction(r.a);
        r.r[1]=bits(take(3));
        r.r[6]=bits(transfer(r.b));
        r.b=fraction(r.b);
        r.r[2]=bits(take(3));

        const auto center=takeY(4);
        const auto centerRight=y(r.r[4]);
        r.a=dsp_lab::runtime::interpolateSigned24Accumulator(center,centerRight,low(r.a));
        const auto edge=takeY(6);
        const auto edgeRight=y(r.r[6]);
        r.x1=low(r.b);
        r.b=dsp_lab::runtime::interpolateSigned24Accumulator(edge,edgeRight,r.x1);
        r.x0=transfer(r.a);
        r.r[5]=bits(take(3));
        const auto edgeWord=transfer(r.b);
        r.b=2*I(r.x0)*r.y1;
        r.x0=edgeWord;
        r.a=2*I(r.x0)*r.y1;
        put(r.r[1],transfer(r.b));
        r.y0=transfer(r.a);
        const auto position=y(0x34);
        r.x0=0x400000;
        r.a=position>r.x0?0:I(r.y0)*q;
        r.b=position<r.x0?0:I(r.y0)*q;
        put(r.r[0],transfer(r.a));
        put(r.r[2],transfer(r.b));
    }
    void numerator() noexcept {
        arguments(3);
        r.y0=0x400000;
        r.y1=x(r.r[0]);
        r.x1=y(0x3c);
        r.a=2*I(r.y1)*r.y0;
        r.a=wrap(r.a-2*I(r.y1)*r.x1);
        r.x0=y(0x3b);
        r.a=half(wrap(r.a-2*I(r.x0)*r.y1));
        r.y1=x(r.r[2]);
        r.b=2*I(r.y1)*r.y0;
        r.r[5]=bits(take(3));
        r.b=wrap(r.b-2*I(r.y1)*r.x1);
        r.b=half(wrap(r.b+2*I(r.x0)*r.y1));
        r.a=wrap(r.a-r.b);
        store(Space::y,0x39,transfer(r.a));
        r.a=wrap(half(r.a)+r.b);
        r.y1=x(r.r[1]);
        r.b=2*I(r.y1)*r.y0;
        r.b=canonical_clock::detail::shift(wrap(r.b+2*I(r.y1)*r.x1),8);
        r.a=wrap(r.a+r.b);
        store(Space::y,0x38,transfer(r.a));
        r.b=canonical_clock::detail::shift(r.b,1);
        r.a=wrap(r.a-r.b);
        store(Space::y,0x3a,transfer(r.a));
    }
public:
    using Base::Machine;
    using Base::status;
    void run(Entry entry) noexcept {
        switch(entry) {
        case Entry::resonance: resonanceSetup();break;
        case Entry::subtract: subtract();break;
        case Entry::slope: slope();break;
        case Entry::outerWeight: outerWeight();break;
        case Entry::shape: shape();break;
        case Entry::numerator: numerator();break;
        }
    }
};
}

// Concrete original Filter Bank records. All control values come from the
// scheduled graph's X/Y memory, including signed coordinates and live tables.
template<class Read,class Writes=Journal>
Status process(Entry entry,unsigned mode,Registers& registers,const Read& read,Writes& writes) noexcept {
    if(!supports(unsigned(entry))||mode>0xffffffu||(mode&0x326c00u))return Status::invalidInput;
    auto next=registers;
    auto pending=writes;
    detail::Machine<Read,Writes> machine{read,pending,next,nullptr};
    if(!machine.valid())return machine.status;
    machine.run(entry);
    if(machine.status!=Status::applied)return machine.status;
    registers=next;
    writes=pending;
    return Status::applied;
}
}
