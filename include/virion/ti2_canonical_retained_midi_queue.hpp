#pragma once

#include "ti2_canonical_tempo_frame.hpp"

namespace virion::ti2::canonical_retained_midi_queue {
namespace tempo=canonical_tempo_frame;
using tempo::Cursor;
using tempo::Space;
using tempo::Status;
using tempo::Word;
using tempo::I;

inline constexpr unsigned entry=0x53846, terminal=0x53848;
inline constexpr unsigned panelTerminal=0x5384a, receiveTerminal=0x5384b;
inline constexpr unsigned returnBody=0x101, globalEntry=0x5630a;
inline constexpr unsigned shortByteEntry=0x522dc, shortByteReturn=0x522d3;
inline constexpr unsigned shortImmediateEntry=0x522de, shortDeferredEntry=0x5592d;
inline constexpr unsigned channelMessageEntry=0x5231d, systemMessageEntry=0x52367, echoEntry=0x523df;

// Retire the stock P5586E queue path while its indirect callback is the
// shared RTS and the pending drain is inactive. Its clock and IRQ epoch
// remains with the caller. Panel service can then take its idle return;
// the short receive ring stages one populated byte for its parser. The
// parser retires channel status, data, echo and deferred storage in the same
// caller epoch. Completed messages retain the actual receiver continuation.
template<class Read,class Writes>
Status step(Cursor& cursor,const Read& read,Writes& writes,bool ordinaryAdmitted) noexcept {
    using namespace tempo::detail;
    if(!ordinaryAdmitted)return Status::eventBoundary;
    auto next=cursor;
    auto& r=next.registers;
    auto& sr=next.status;
    auto& stack=next.returns;
    if(!next.counters.prepared||sr>0xffffffu||(sr&0x326c00u)||!stack.valid()||
       next.nestedCount>next.nestedStatus.size()||next.outerStatus.value_or(0)>0xffffffu||
       next.tempoStatus.value_or(0)>0xffffffu)
        return Status::invalidContext;
    if(cursor.pc==globalEntry)return Status::complete;
    const auto depth=next.nestedCount;
    const bool parser=cursor.pc>=shortImmediateEntry&&cursor.pc<=channelMessageEntry;
    const bool echo=cursor.pc>=0x523d3&&cursor.pc<=0x523e3;
    const bool transmit=cursor.pc>=transmitEntry&&cursor.pc<=transmitReturn;
    const bool dispatch=cursor.pc==channelMessageEntry||cursor.pc==systemMessageEntry;
    const bool byteService=cursor.pc==shortByteEntry||parser||echo||transmit||dispatch||
                           (cursor.pc==returnBody&&next.tempoStatus&&stack.size>=depth+2&&
                            stack.top[depth]==shortByteReturn)||
                           (cursor.pc>=0x55920&&cursor.pc<=0x55938);
    if(byteService&&(!next.outerStatus||!next.tempoStatus||stack.size<depth+2||
                    stack.top[depth]!=shortByteReturn||stack.top[depth+1]!=receiveTerminal))
        return Status::invalidContext;
    if(depth&&(!byteService||next.nestedStatus[depth-1]>0xffffffu))return Status::invalidContext;
    if(transmit&&(!depth||stack.top[0]!=0x523e1))return Status::invalidContext;
    if(dispatch)return Status::eventBoundary;

    const bool atCall=cursor.pc==entry||cursor.pc==terminal||cursor.pc==panelTerminal||cursor.pc==receiveTerminal;
    if(atCall?(next.outerStatus||next.tempoStatus):!next.outerStatus||!stack.size)
        return Status::invalidContext;
    unsigned cycles=1;
    std::optional<std::pair<unsigned,Word>> store;
    Status error=Status::applied;
    const auto get=[&](Space space,unsigned address) {
        const auto key=canonical_bus::key(space,address);
        if(!key){error=Status::invalidContext;return Word(0);}
        const auto staged=writes.latest(*key);
        const auto value=staged?staged:read(space,address);
        if(!value||!wave_cache::word(*value)){error=Status::missingWord;return Word(0);}
        return *value;
    };
    const auto x=[&](unsigned address){return get(Space::x,address);};
    const auto put=[&](unsigned address,Word value) {
        const auto key=canonical_bus::key(Space::x,address);
        if(!key){error=Status::invalidContext;return;}
        store={{*key,value}};
    };
    const auto apply=[&](I& target,std::optional<dsp::Dsp56300Accumulator56> result) {
        if(!result){error=Status::invalidContext;return;}
        target=wrap(I(result->accumulator));
        sr=result->status;
    };
    const auto subtract=[&](I& target,I value) {
        apply(target,dsp::subtractDsp56300Accumulator56({raw56(target),sr},raw56(value)));
    };
    const auto add=[&](I& target,I value) {
        apply(target,dsp::addDsp56300Accumulator56({raw56(target),sr},raw56(value)));
    };
    const auto compare=[&](I a,I b){subtract(a,b);};
    const auto test=[&](I value){apply(value,dsp::testDsp56300Accumulator56({raw56(value),sr}));};
    const auto transfer=[&](I value) {
        const auto classification=dsp::classifyDsp56300Accumulator56(raw56(value),dsp::Dsp56300Scaling::none);
        if(classification->extension)sr|=0x40u;
        return wave_cache::transfer(value);
    };
    const auto greater=[&](){return !less(sr)&&!(sr&4u);};
    const auto longMove=[&](){++next.pc;cycles=3;};
    const auto jump=[&](bool take,unsigned target){
        if(take)next.pc=target;
        cycles=4;
    };
    const auto callParser=[&](unsigned target,unsigned callCycles){
        if(stack.size>=63||next.nestedCount==next.nestedStatus.size()) {
            error=Status::invalidContext;
            return;
        }
        next.nestedStatus[next.nestedCount++]=sr;
        push(stack,next.pc);
        next.pc=target;
        cycles=callCycles;
    };
    const auto returnToCaller=[&](){
        next.pc=stack.top[0];
        pop(stack);
        cycles=3;
        if(next.nestedCount)--next.nestedCount;
        else if(next.tempoStatus)next.tempoStatus.reset();
        else next.outerStatus.reset();
    };

    next.pc=cursor.pc+1;
    switch(cursor.pc){
    case entry:
    case terminal:
    case panelTerminal:
    case receiveTerminal:
        if(stack.size>=63)return Status::invalidContext;
        next.outerStatus=sr;
        if(cursor.pc==receiveTerminal){
            push(stack,0x5384d);next.pc=globalEntry;cycles=4;
        }else if(cursor.pc==panelTerminal){
            push(stack,receiveTerminal);next.pc=0xd8f;cycles=3;
        }else{
            push(stack,cursor.pc+2);
            next.pc=cursor.pc==entry?0x5586eu:0x529fdu;cycles=4;
        }
        break;
    case 0x5586e: r.a=aligned(x(0x5413b));longMove();break;
    case 0x55870: r.x0=get(Space::y,0x2a);break;
    case 0x55871: subtract(r.a,aligned(r.x0));r.y1=0x3ff;longMove();break;
    case 0x55873: compare(r.a,aligned(r.y1));r.b=aligned(x(0x5586b));longMove();break;
    case 0x55875: if(greater())r.a=aligned(r.y1);break;
    case 0x55876: compare(r.b,r.a);r.x1=0x10;longMove();break;
    case 0x55878: if(greater())next.pc=0x5587d;cycles=4;break;
    case 0x55879: add(r.b,aligned(r.x1));break;
    case 0x5587a: compare(r.b,r.a);break;
    case 0x5587b: if(greater())r.b=r.a;break;
    case 0x5587c: next.pc=0x55880;cycles=4;break;
    case 0x5587d: subtract(r.b,aligned(r.x1));break;
    case 0x5587e: compare(r.b,r.a);break;
    case 0x5587f: if(less(sr))r.b=r.a;break;
    case 0x55880: r.r[5]=bits(x(0x5595e));longMove();break;
    case 0x55882: r.a=aligned(x(0x5412e));longMove();break;
    case 0x55884: put(0x5586b,transfer(r.b));test(r.a);longMove();break;
    case 0x55886: if(sr&4u)r.b=aligned(r.y1);break;
    case 0x55887: break;
    case 0x55888: put(0x5586c,transfer(r.b));longMove();break;
    case 0x5588a:
        if(r.r[5]!=returnBody)return Status::unsupportedSelector;
        if(stack.size>=63||next.tempoStatus)return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,next.pc);
        next.pc=r.r[5];cycles=3;
        break;
    case returnBody:
        if(!byteService&&(next.tempoStatus?stack.top[0]!=0x5588b:
                            stack.top[0]!=panelTerminal&&stack.top[0]!=receiveTerminal)
            )return Status::invalidContext;
        returnToCaller();
        break;
    case 0x5588b: r.b=aligned(x(0x55865));longMove();break;
    case 0x5588d: r.a=aligned(get(Space::y,0x16));break;
    case 0x5588e: apply(r.a,dsp::shiftLeftDsp56300Accumulator56({raw56(r.a),sr},16));break;
    case 0x5588f: add(r.b,r.a);break;
    case 0x55890: r.a=aligned(x(0x55867));longMove();break;
    case 0x55892: put(0x55865,high(r.b));test(r.a);longMove();break;
    case 0x55894: if(sr&4u)next.pc=0x558cf;cycles=4;break;
    case 0x55895: return Status::unsupportedSelector;
    case 0x558cf: r.y1=x(0x55868);longMove();break;
    case 0x558d1: r.a=aligned(r.y1);r.b=aligned(x(0x55865));longMove();break;
    case 0x558d3: subtract(r.a,r.b);break;
    case 0x558d4: break;
    case 0x558d5: r.a=aligned(high(r.a));break;
    case 0x558d6: test(r.a);r.x0=0x10000;break;
    case 0x558d7: if(!greater())r.b=wrap(r.b-aligned(r.x0));break;
    case 0x558d8: if(greater())r.b=aligned(r.y1);break;
    case 0x558d9: break;
    case 0x558da: put(0x55868,high(r.b));longMove();break;
    case 0x558dc: r.m[0]=r.m[1];break;
    case 0x558dd:
        if(next.tempoStatus||stack.top[0]!=terminal)return Status::invalidContext;
        returnToCaller();break;
    case 0x529fd: r.a=aligned(x(0x483d7));longMove();break;
    case 0x529ff: test(r.a);break;
    case 0x52a00: if(sr&4u)next.pc=returnBody;cycles=4;break;
    case 0x52a01: return Status::unsupportedSelector;
    case 0xd8f: r.r[0]=bits(x(0x482c2));r.b=0;sr=(sr&~0x2au)|0x14u;longMove();break;
    case 0xd91: r.a=aligned(x(0x482c9));longMove();break;
    case 0xd93: test(r.a);r.a=aligned(x(0x482c8));longMove();break;
    case 0xd95:
        if(sr&4u){
            if(r.r[0]!=0x522be&&r.r[0]!=returnBody)return Status::unsupportedSelector;
            next.pc=r.r[0];
        }
        cycles=4;break;
    case 0xd96: return Status::unsupportedSelector;
    case 0x522be: r.a=aligned(x(0x26));r.b=0;sr=(sr&~0x2au)|0x14u;break;
    case 0x522bf: r.x0=x(0x25);break;
    case 0x522c0: compare(r.a,aligned(r.x0));r.r[0]=bits(transfer(r.a));break;
    case 0x522c1: if(sr&4u)next.pc=0x522d4;cycles=4;break;
    case 0x522c2: r.a=aligned(x(0x5586a));longMove();break;
    case 0x522c4: test(r.a);r.a=aligned(x(0x482be));longMove();break;
    case 0x522c6: if(sr&4u)next.pc=0x522c9;cycles=4;break;
    case 0x522c7: test(r.a);break;
    case 0x522c8: if(!greater())next.pc=returnBody;cycles=4;break;
    case 0x522c9: r.m[0]=0x7f;break;
    case 0x522ca: r.x0=raw(0xff0000);break;
    case 0x522cb: put(0x482c8,transfer(r.b));longMove();break;
    case 0x522cd: {
        const auto moved=dsp::advanceDsp56300Address24(r.r[0],1,r.m[0],dsp::AddressDirection::add);
        if(!moved)return Status::invalidContext;
        r.a=aligned(x(r.r[0]));r.r[0]=*moved;
        break;
    }
    case 0x522ce: {
        const auto masked=bits(high(r.a))&bits(r.x0);
        r.a=wrap(I((raw56(r.a)&0xff000000ffffffULL)|(std::uint64_t(masked)<<24)));
        sr=(sr&~0x0eu)|((masked>>23)<<3)|(masked?0u:4u);
        break;
    }
    case 0x522cf: put(0x26,raw(r.r[0]));cycles=2;break;
    case 0x522d0: r.m[0]=r.m[1];break;
    case 0x522d1: r.y0=transfer(r.a);break;
    case 0x522d2:
        if(next.tempoStatus||stack.size>=63||stack.top[0]!=receiveTerminal)
            return Status::invalidContext;
        next.tempoStatus=sr;
        push(stack,shortByteReturn);
        next.pc=shortByteEntry;cycles=4;break;
    case shortByteEntry: next.pc=0x55920;cycles=4;break;
    case 0x55920: r.b=aligned(x(0x55866));longMove();break;
    case 0x55922: test(r.b);break;
    case 0x55923:
        longMove();if(sr&4u)next.pc=shortImmediateEntry;
        cycles=4;break;
    case 0x55925: r.a=aligned(r.y0);r.x0=raw(0xf50000);break;
    case 0x55926: compare(r.a,aligned(r.x0));break;
    case 0x55927: if(sr&4u)r.b=0;break;
    case 0x55928: break;
    case 0x55929: put(0x55866,transfer(r.b));longMove();break;
    case 0x5592b:
        next.pc=(sr&4u)?shortImmediateEntry:shortDeferredEntry;
        cycles=4;break;
    case shortImmediateEntry: r.a=aligned(r.y0);r.r[2]=bits(x(0x482c0));longMove();break;
    case 0x522e0: put(0x482bd,r.y0);test(r.a);longMove();break;
    case 0x522e2:
        if(!less(sr)){
            switch(r.r[2]){
            case returnBody: case 0x52303: case 0x52305: case 0x5230e: case 0x52310: case 0x52313:
                callParser(r.r[2],4);break;
            default:return Status::unsupportedSelector;
            }
        }else cycles=4;
        break;
    case 0x522e3: r.a=aligned(x(0x482bd));longMove();break;
    case 0x522e5: test(r.a);break;
    case 0x522e6:
        if(less(sr))callParser(0x522e9,4);
        else cycles=4;
        break;
    case 0x522e7: jump(true,0x523da);break;
    case 0x522e9: r.a=aligned(r.y0);r.x0=raw(0xf00000);break;
    case 0x522ea: compare(r.a,aligned(r.x0));break;
    case 0x522eb: jump(!less(sr),systemMessageEntry);break;
    case 0x522ec: r.x0=0x10000;break;
    case 0x522ed: put(0x482be,r.x0);longMove();break;
    case 0x522ef: r.a=aligned(r.y0);r.x0=raw(0xc00000);break;
    case 0x522f0: subtract(r.a,aligned(r.x0));r.x0=0x200000;break;
    case 0x522f1: jump(less(sr),0x522fc);break;
    case 0x522f2: subtract(r.a,aligned(r.x0));r.x0=0x100000;break;
    case 0x522f3: jump(less(sr),0x522f5);break;
    case 0x522f4: jump(true,0x522fc);break;
    case 0x522f5: case 0x522fc: put(0x482b9,r.y0);longMove();break;
    case 0x522f7: r.x0=0x52310;longMove();break;
    case 0x522fe: r.x0=0x52305;longMove();break;
    case 0x522f9: case 0x52300: case 0x5230b: put(0x482c0,r.x0);longMove();break;
    case 0x522fb: case 0x52302: case 0x5230d:
        if(!depth)return Status::invalidContext;
        returnToCaller();break;
    case 0x52303: case 0x5230e: ++next.pc;callParser(0x523d3,4);break;
    case 0x52305: put(0x482ba,r.y0);longMove();break;
    case 0x52307: r.x0=0x52313;longMove();break;
    case 0x52309: put(0x482be,r.x0);longMove();break;
    case 0x52310: r.x0=0x5230e;longMove();break;
    case 0x52312: jump(true,0x52315);break;
    case 0x52313: r.x0=0x52303;longMove();break;
    case 0x52315: put(0x482c0,r.x0);r.a=0;sr=(sr&~0x2au)|0x14u;longMove();break;
    case 0x52317: r.y1=x(0x482ba);longMove();break;
    case 0x52319: r.b=aligned(x(0x482b9));longMove();break;
    case 0x5231b: put(0x482be,transfer(r.a));longMove();break;
    case 0x523d3: case 0x523da: r.a=aligned(x(0x48157));longMove();break;
    case 0x523d5: test(r.a);break;
    case 0x523d6: jump(bool(sr&4u),returnBody);break;
    case 0x523d7: r.y0=x(0x482b9);longMove();break;
    case 0x523d9: jump(true,echoEntry);break;
    case 0x523dc: test(r.a);r.y0=x(0x482bd);longMove();break;
    case 0x523de: jump(bool(sr&4u),returnBody);break;
    case echoEntry: ++next.pc;callParser(transmitEntry,4);break;
    case 0x523e1: r.y0=x(0x482bd);longMove();break;
    case 0x523e3: returnToCaller();break;
    case transmitEntry: case 0x523ba: case 0x523bc: case 0x523bd:
    case 0x523be: case 0x523bf: case 0x523c0: case 0x523c1: case transmitReturn: {
        const auto status=retireTransmit(cursor.pc,next,cycles,x,put,returnToCaller);
        if(status!=Status::applied)return status;
        break;
    }
    case shortDeferredEntry: r.r[0]=bits(x(0x55863));longMove();break;
    case 0x5592f: r.m[0]=0x7fd;longMove();break;
    case 0x55931: case 0x55932: case 0x55933: break;
    case 0x55934: {
        const auto moved=dsp::advanceDsp56300Address24(r.r[0],1,r.m[0],dsp::AddressDirection::add);
        if(!moved||!wave_cache::word(r.y0))return Status::invalidContext;
        put(r.r[0],r.y0);
        r.r[0]=*moved;
        break;
    }
    case 0x55935: put(0x55863,raw(r.r[0]));longMove();break;
    case 0x55937: r.m[0]=r.m[1];break;
    case 0x55938: returnToCaller();break;
    case shortByteReturn:
        if(next.tempoStatus||stack.top[0]!=receiveTerminal)return Status::invalidContext;
        next.pc=0x522be;cycles=4;break;
    case 0x522d4: r.a=aligned(x(0x482be));longMove();break;
    case 0x522d6: test(r.a);r.x0=0x522be;longMove();break;
    case 0x522d8: put(0x482c2,r.x0);longMove();break;
    case 0x522da: if(!greater())next.pc=0x5226e;cycles=4;break;
    case 0x522db:
        if(next.tempoStatus||stack.top[0]!=receiveTerminal)return Status::invalidContext;
        returnToCaller();break;
    case 0x5226e: r.a=aligned(x(0x28));break;
    case 0x5226f: r.x0=x(0x27);break;
    case 0x52270: compare(r.a,aligned(r.x0));r.x0=x(0x482c0);longMove();break;
    case 0x52272: if(sr&4u)next.pc=returnBody;cycles=4;break;
    case 0x52273: return Status::unsupportedSelector;
    default:return Status::invalidContext;
    }
    if(error!=Status::applied)return error;
    if(next.counters.instructions==UINT64_MAX||next.counters.cycles>UINT64_MAX-cycles)
        return Status::clockOverflow;
    ++next.counters.instructions;
    next.counters.cycles+=cycles;
    if(store&&!writes.stage(store->first,store->second))return Status::capacity;
    cursor=next;
    return cursor.pc==globalEntry?Status::complete:Status::applied;
}
}
