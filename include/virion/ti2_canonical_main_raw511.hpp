#pragma once

#include "ti2_canonical_delay_construction.hpp"
#include "ti2_canonical_program_supervisor.hpp"
#include "ti2_raw511_late_delay.hpp"

namespace virion::ti2::canonical_main_raw511 {
using canonical_program_supervisor::Registers;
using canonical_program_supervisor::Result;
using canonical_program_supervisor::Status;
using canonical_clock::I;
using canonical_clock::Space;
using canonical_clock::Word;

namespace detail {
constexpr unsigned registerMask=0xffffff;
using raw511_late_delay::secondaryOrigin;
using raw511_late_delay::secondaryThreshold;

template<class NodeStatus>
Status convert(NodeStatus status) noexcept {
    if(status==NodeStatus::applied)return Status::applied;
    if(status==NodeStatus::missingWord)return Status::missingWord;
    if(status==NodeStatus::invalidAddress)return Status::invalidAddress;
    if(status==NodeStatus::capacity)return Status::capacity;
    if(status==NodeStatus::unsupportedAddressing)return Status::unsupportedAddressing;
    return Status::invalidInput;
}

template<class Read,class Writes>
class Visit final:public canonical_retirement::detail::Visit<Read,Writes> {
    using Base=canonical_retirement::detail::Visit<Read,Writes>;
    using LocalStatus=canonical_release::Status;
public:
    using Base::r;using Base::status;using Base::original;using Base::writes;
    using Base::take;using Base::get;using Base::put;using Base::x;using Base::bits;
    using Base::q;using Base::transfer;using Base::word;using Base::step;using Base::store;

    Visit(const Read& read,Writes& pending,Registers& registers)noexcept:Base{read,pending,registers} {}

    Status allocate(unsigned arithmeticMode) noexcept {
        return convert(canonical_delay_construction::process(
            canonical_delay_construction::Entry::graph5C3DE,
            arithmeticMode,r,original,writes));
    }

    Status writeSignal(bool advanceFirst=true) noexcept {
        r.r[4]=bits(take(3));
        r.r[0]=bits(take(3));
        r.n[0]=bits(y(0x27));
        r.r[5]=bits(take(3));
        r.a=I(x(r.r[4]))*q;
        r.r[4]=bits(transfer(r.a));
        step(0,word(r.n[0]));
        if(!good()||!r.a)return convert(status);

        r.r[6]=bits(x(r.r[4]));
        r.m[6]=bits(x(r.r[4]+1));
        if(advanceFirst)r.n[6]=bits(y(0x22));
        r.n[2]=bits(y(0x25));
        if((advanceFirst&&r.n[6]>512)||r.n[2]<1||r.n[2]>256)return Status::invalidInput;
        prefetch(Space::x,0);
        if(advanceFirst){step(6,word(r.n[6]));put(r.r[4],word(r.r[6]));}
        copyPairs(Space::x,0,Space::y,6,r.n[2]);
        if(!advanceFirst)put(r.r[4],word(r.r[6]));
        r.m[6]=advanceFirst?r.m[0]:r.m[1];
        r.b=I(x(r.r[4]+4))*q;
        if(!good()||!r.b)return convert(status);

        r.y0=y(0x22);
        r.a=I(raw511_late_delay::mirrorDisplacement+r.y0)*q;
        r.m[6]=bits(x(r.r[4]+1));
        r.n[6]=bits(transfer(r.a));
        r.m[0]=bits(x(r.r[4]+5));
        r.r[0]=bits(transfer(r.b));
        if(advanceFirst)r.n[0]=bits(y(0x22));
        step(6,-word(r.n[6]));
        prefetch(Space::x,6);
        if(advanceFirst){step(0,word(r.n[0]));put(r.r[4]+4,word(r.r[0]));}
        copyPairs(Space::x,6,Space::y,0,r.n[2]);
        if(!advanceFirst)put(r.r[4]+4,word(r.r[0]));
        r.m[6]=r.m[0]=r.m[1];
        return convert(status);
    }

    Status readNearest() noexcept {
        r.r[0]=bits(take(3));
        r.r[4]=bits(take(3));
        const auto activity=I(x(0x1f48))*q;
        r.a=std::max(activity,raw511_late_delay::activityAccumulator(x(r.r[0])));
        r.n[2]=bits(y(0x27));
        r.b=I(x(r.r[4]))*q;
        put(0x1f48,transfer(r.a));
        if(!good())return convert(status);
        if(!r.b)return readEmpty();

        r.r[4]=bits(x(r.r[4]));
        r.b=I(x(r.r[0]))*q;
        step(3,1);
        r.x0=secondaryThreshold;
        r.n[4]=4;
        if(r.b>=I(secondaryThreshold)*q){
            r.a=I(x(r.r[4]+r.n[4]))*q;
            r.x0=secondaryOrigin;
            if(r.a){
                r.b-=I(secondaryOrigin)*q;
                step(4,int(r.n[4]));
            }
        }
        r.y1=transfer(r.b);
        r.r[6]=bits(x(r.r[4]));
        r.m[6]=bits(x(r.r[4]+1));
        r.b=raw511_late_delay::nearestAccumulator(x(r.r[4]+3),r.y1);
        const auto rounded=dsp_lab::runtime::roundShiftEvenClampI64x2<24,32>({r.b,0})[0];
        r.r[0]=bits(take(3));
        r.n[6]=bits(transfer(I(rounded)*q));
        r.n[0]=bits(y(0x27));
        r.n[2]=bits(y(0x26));
        r.r[5]=bits(take(3));
        if(r.n[2]>255)return Status::invalidInput;
        step(6,word(r.n[6]));
        prefetch(Space::y,6);
        step(0,word(r.n[0]));
        copyPairs(Space::y,6,Space::x,0,r.n[2]);
        give(Space::x,0,transfer(r.a));
        give(Space::x,0,transfer(r.b));
        r.m[6]=r.m[0];
        return convert(status);
    }

private:
    bool good()const noexcept{return status==LocalStatus::applied;}
    Word y(unsigned address) noexcept{return get(Space::y,address);}

    Word take(Space bank,unsigned index) noexcept {
        const auto value=get(bank,r.r[index]);
        step(index,1);
        return value;
    }

    void give(Space bank,unsigned index,Word value) noexcept {
        store(bank,r.r[index],value);
        step(index,1);
    }

    void prefetch(Space space,unsigned index) noexcept {
        r.a=I(take(space,index))*q;
        r.b=I(take(space,index))*q;
    }

    void copyPairs(Space input,unsigned source,Space output,unsigned destination,unsigned pairs) noexcept {
        for(unsigned i=0;i<pairs&&good();++i){
            const auto nextA=take(input,source);
            give(output,destination,transfer(r.a));
            r.a=I(nextA)*q;
            const auto nextB=take(input,source);
            give(output,destination,transfer(r.b));
            r.b=I(nextB)*q;
        }
    }

    Status readEmpty() noexcept {
        r.x0=x(r.r[0]);
        Base::give(3,r.x0);
        r.r[2]=bits(take(3));
        r.r[5]=bits(take(3));
        r.a=0;
        r.y0=y(0x22);
        if(r.y0<1||r.y0>512)return Status::invalidInput;
        step(2,word(r.n[2]));
        for(int i=0;i<r.y0&&good();++i)give(Space::x,2,0);
        return convert(status);
    }

};
} // namespace detail

// The live allocator record owns the retained descriptor pointer. The writer
// and reader use its actual words, and staged source/heap aliases stay live.
template<class Read,class Writes>
Result process(unsigned body,unsigned arithmeticMode,Registers& registers,const Read& read,Writes& writes) noexcept {
    if(body!=0x5c3de&&body!=0x5c34a&&body!=0x5c30d&&body!=0x5c273)return {Status::unsupportedGraph,body};
    if(arithmeticMode>detail::registerMask||(arithmeticMode&0x326c00u))return {Status::invalidInput,body};
    if((registers.m[3]&0xffffu)!=0xffffu||(registers.m[4]&0xffffu)!=0xffffu)
        return {Status::unsupportedAddressing,body};
    auto returned=registers;
    auto pending=writes;
    detail::Visit<Read,Writes> visit{read,pending,returned};
    if(!visit.valid())return {detail::convert(visit.status),body};
    const auto status=body==0x5c3de?visit.allocate(arithmeticMode):
                      body==0x5c34a||body==0x5c30d?visit.writeSignal(body==0x5c34a):visit.readNearest();
    if(status!=Status::applied)return {status,body};
    registers=returned;
    writes=pending;
    return {status,body,returned.r[5]};
}
} // namespace virion::ti2::canonical_main_raw511
