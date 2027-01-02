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
inline constexpr unsigned panelTerminal=0x5384a, receiveTerminal=tempo::midiPanelReturn;
inline constexpr unsigned returnBody=0x101, globalEntry=0x5630a;
inline constexpr unsigned shortByteEntry=0x522dc, shortByteReturn=tempo::midiByteReturn;
inline constexpr unsigned shortImmediateEntry=0x522de, shortDeferredEntry=0x5592d;
inline constexpr unsigned channelMessageEntry=0x5231d, systemMessageEntry=0x52367, echoEntry=0x523df;
inline constexpr unsigned channelReceiver=0x54fa5, channelFanout=0x54f3c;
inline constexpr unsigned panelTimeoutCall=0xd9e, tempoProgramReturn=0x50eeb;
inline constexpr unsigned clockPhaseReconcile=0x54035, clockPrimeCall=0x5407e;

// These receivers need the enclosing packet or clock owner. The table lookup
// and indirect jump still retire before returning the receiver boundary.
inline constexpr bool systemReceiverBoundary(unsigned pc) noexcept {
    switch(pc) {
    case 0x5255b: case 0x5256c: case 0x52586:
    case clockPhaseReconcile: case clockPrimeCall: return true;
    default: return false;
    }
}

inline constexpr bool systemReceiver(unsigned pc) noexcept {
    return pc==returnBody || pc==0x19b || pc==0x52377 || pc==0x54008 ||
           pc==0x54081 || pc==0x5408f || pc==0x5409a || pc==0x558e2 ||
           pc==0x540a6 || systemReceiverBoundary(pc);
}

// Retire the stock P5586E queue path while its indirect callback is the
// shared RTS and the pending drain is inactive. Its clock and IRQ epoch
// remains with the caller. Panel service can then take its idle return;
// the short receive ring stages one populated byte for its parser. The
// parser retires channel status, data, echo and deferred storage in the same
// caller epoch. Completed messages retain the actual receiver continuation.
template<class Read,class Writes,class Program=tempo::detail::UnavailableProgram>
Status step(Cursor& cursor,const Read& read,Writes& writes,bool ordinaryAdmitted,
            const Program& program={}) noexcept {
    using namespace tempo::detail;
    if(!ordinaryAdmitted)return Status::eventBoundary;
    if(cursor.pc>=tempo::secondaryPhaseEntry&&cursor.pc<=tempo::secondaryPhaseEnd) {
        const auto result=tempo::step(cursor,read,writes,true,tempo::End::midiTransport);
        return result==Status::complete?Status::applied:result;
    }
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
    const bool channel=(cursor.pc>=channelMessageEntry&&cursor.pc<=0x52323)||
                       (cursor.pc>=channelReceiver&&cursor.pc<=0x54fc2)||cursor.pc==channelFanout;
    const bool system=(cursor.pc>=systemMessageEntry&&cursor.pc<=0x5237c)||
                      (cursor.pc>=0x19b&&cursor.pc<=0x1a1)||
                      (cursor.pc>=0x54008&&cursor.pc<=clockPhaseReconcile)||
                      (cursor.pc>=0x5404c&&cursor.pc<=clockPrimeCall)||
                      (cursor.pc>=0x54081&&cursor.pc<=0x540ac)||
                      (cursor.pc>=0x558e2&&cursor.pc<=0x558e8)||systemReceiverBoundary(cursor.pc);
    const bool tempoPublication=(cursor.pc>=0x5311c&&cursor.pc<=0x53138)||
                                cursor.pc==tempoProgramReturn;
    const bool echo=cursor.pc>=0x523d3&&cursor.pc<=0x523e3;
    const bool transmit=cursor.pc>=transmitEntry&&cursor.pc<=transmitReturn;
    const bool dispatch=cursor.pc==channelFanout||systemReceiverBoundary(cursor.pc);
    const bool byteService=cursor.pc==shortByteEntry||parser||channel||system||tempoPublication||echo||transmit||
                           (cursor.pc==returnBody&&next.tempoStatus&&stack.size>=depth+2&&
                            stack.top[depth]==shortByteReturn)||
                           (cursor.pc>=0x55920&&cursor.pc<=0x55938);
    if(byteService&&(!next.outerStatus||!next.tempoStatus||stack.size<depth+2||
                    stack.top[depth]!=shortByteReturn||stack.top[depth+1]!=receiveTerminal))
        return Status::invalidContext;
    if(depth&&(!byteService||next.nestedStatus[depth-1]>0xffffffu))return Status::invalidContext;
    if(tempoPublication) {
        if(depth!=2||(stack.top[0]!=0x5408c&&stack.top[0]!=0x54097)||stack.top[1]!=tempo::midiSystemReturn)
            return Status::invalidContext;
    } else if(system&&(depth!=1||stack.top[0]!=tempo::midiSystemReturn))return Status::invalidContext;
    if(channel) {
        if(cursor.pc==channelFanout) {
            if(depth!=3||stack.top[0]!=0x54fc4||stack.top[1]!=0x52325||stack.top[2]!=0x522e3)
                return Status::invalidContext;
        } else if(cursor.pc>=channelReceiver) {
            if(depth!=2||stack.top[0]!=0x52325||stack.top[1]!=0x522e3)return Status::invalidContext;
        } else if(depth!=1||stack.top[0]!=0x522e3)return Status::invalidContext;
    }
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
    const auto y=[&](unsigned address){return get(Space::y,address);};
    const auto stage=[&](Space space,unsigned address,Word value) {
        const auto key=canonical_bus::key(space,address);
        if(!key){error=Status::invalidContext;return;}
        store={{*key,value}};
    };
    const auto put=[&](unsigned address,Word value){stage(Space::x,address,value);};
    const auto putY=[&](unsigned address,Word value){stage(Space::y,address,value);};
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
    const auto shiftLeft=[&](I& target,unsigned bits) {
        apply(target,dsp::shiftLeftDsp56300Accumulator56({raw56(target),sr},bits));
    };
    const auto shiftRight=[&](I& target,unsigned bits) {
        apply(target,dsp::shiftRightDsp56300Accumulator56({raw56(target),sr},bits));
    };
    const auto multiply=[&](I& target,Word first,Word second) {
        apply(target,dsp::multiplyDsp56300Fractional24({raw56(target),sr},first,second,false));
    };
    const auto transfer=[&](I value) {
        const auto classification=dsp::classifyDsp56300Accumulator56(raw56(value),dsp::Dsp56300Scaling::none);
        if(classification->extension)sr|=0x40u;
        return wave_cache::transfer(value);
    };
    const auto greater=[&](){return !less(sr)&&!(sr&4u);};
    const auto setHigh=[&](I& target,unsigned value){
        target=wrap(I((raw56(target)&0xff000000ffffffULL)|(std::uint64_t(value)<<24)));
    };
    const auto andHigh=[&](I& target,unsigned mask) {
        const auto masked=bits(high(target))&mask;
        setHigh(target,masked);
        sr=(sr&~0x0eu)|((masked>>23)<<3)|(masked?0u:4u);
    };
    const auto clear=[&](I& target){target=0;sr=(sr&~0x2au)|0x14u;};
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
    const auto jumpPanelReceiver=[&](bool take){
        if(take&&r.r[0]!=0x522be&&r.r[0]!=returnBody){error=Status::unsupportedSelector;return;}
        jump(take,r.r[0]);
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
    case 0xd95: jumpPanelReceiver(bool(sr&4u));break;
    case 0xd96: add(r.a,aligned(1));break;
    case 0xd97: compare(r.a,aligned(0x2ee));longMove();cycles=2;break;
    case 0xd99: put(0x482c8,transfer(r.a));longMove();break;
    case 0xd9b: jumpPanelReceiver(!(sr&4u));break;
    case 0xd9c: put(0x482c9,transfer(r.b));longMove();break;
    case panelTimeoutCall: return Status::eventBoundary;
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
    case 0x522ce: andHigh(r.a,bits(r.x0));break;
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
    case channelMessageEntry: putY(0xe,raw(r.m[6]));break;
    case 0x5231e: r.m[6]=r.m[0];break;
    case 0x5231f: r.a=aligned(raw(r.m[6]));break;
    case 0x52320: compare(r.a,aligned(-1));longMove();cycles=2;break;
    case 0x52322: if(!(sr&4u))return Status::unsupportedSelector;cycles=5;break;
    case 0x52323: ++next.pc;callParser(channelReceiver,4);break;
    case channelReceiver: {
        const auto input=bits(high(r.b));
        const auto shifted=input>>1;
        put(0x482c4,transfer(r.b));
        setHigh(r.b,shifted);
        sr=(sr&~0x0fu)|(shifted?0u:4u)|(input&1u);
        longMove();break;
    }
    case 0x54fa7: put(0x482bb,r.y1);longMove();break;
    case 0x54fa9: put(0x482bc,r.y0);longMove();break;
    case 0x54fab: r.x1=high(r.b);r.b=aligned(r.y0);break;
    case 0x54fac: r.a=aligned(0x54f96);longMove();break;
    case 0x54fae:
        apply(r.a,dsp::multiplyDsp56300Fractional24({raw56(r.a),sr},r.x1,16,true));break;
    case 0x54faf: test(r.b);r.x0=0x54f9f;longMove();break;
    case 0x54fb1: r.a=aligned(transfer(r.a));break;
    case 0x54fb2: if(sr&4u)compare(r.a,aligned(r.x0));break;
    case 0x54fb3: r.x0=y(0x16);break;
    case 0x54fb4: if(sr&4u)r.a=wrap(r.a-aligned(r.x0));break;
    case 0x54fb5: break;
    case 0x54fb6: r.r[2]=bits(transfer(r.a));break;
    case 0x54fb7: r.b=aligned(x(0x482c4));longMove();break;
    case 0x54fb9: andHigh(r.b,0xf0000);longMove();cycles=2;break;
    case 0x54fbb: r.b=aligned(high(r.b));break;
    case 0x54fbc: shiftRight(r.b,16);break;
    case 0x54fbd: put(0x54ec5,r.y1);longMove();break;
    case 0x54fbf: put(0x54ec6,r.y0);longMove();break;
    case 0x54fc1: r.r[5]=bits(x(r.r[2]));break;
    case 0x54fc2: ++next.pc;callParser(channelFanout,4);break;
    case 0x52367: andHigh(r.a,0x0f0000);longMove();cycles=2;break;
    case 0x52369: r.b=aligned(0x482d1);longMove();break;
    case 0x5236b: r.x0=high(r.a);break;
    case 0x5236c: add(r.b,2*I(r.x0)*128);break;
    case 0x5236d: case 0x5236f: case 0x52370: case 0x52371:
    case 0x52373: case 0x52374: case 0x52375: break;
    case 0x5236e: r.r[2]=bits(transfer(r.b));break;
    case 0x52372: r.r[2]=bits(y(r.r[2]));break;
    case 0x52376:
        if(!systemReceiver(r.r[2]))return Status::unsupportedSelector;
        next.pc=r.r[2];cycles=3;break;
    case 0x19b: clear(r.b);r.x0=0x101;longMove();break;
    case 0x19d: put(0x482c0,r.x0);longMove();break;
    case 0x19f: put(0x482be,transfer(r.b));longMove();break;
    case 0x52377: clear(r.a);r.x0=0x10000;break;
    case 0x52378: put(0x482c9,r.x0);longMove();break;
    case 0x5237a: put(0x482c8,transfer(r.a));longMove();break;
    case 0x54008: case 0x54081: case 0x5408f: r.a=aligned(y(0x53eb2));longMove();break;
    case 0x5400a: test(r.a);break;
    case 0x5400b: case 0x54085: case 0x54092: jump(bool(sr&4u),returnBody);break;
    case 0x5400c: r.x0=0x80;longMove();break;
    case 0x5400e: putY(0x53ec7,r.x0);longMove();break;
    case 0x54010: jump(true,0x5404c);break;
    case 0x54011: case 0x54062: r.a=aligned(y(0x53eb9));longMove();break;
    case 0x54013: case 0x54064: add(r.a,aligned(1));break;
    case 0x54014: case 0x54027: case 0x54032: break;
    case 0x54015: putY(0x53eb9,transfer(r.a));longMove();break;
    case 0x54017: case 0x54070: putY(0x53eb3,transfer(r.a));longMove();break;
    case 0x54019: case 0x54072: putY(0x53eb4,raw(r.a));longMove();break;
    case 0x5401b: r.a=aligned(y(0x53ebb));longMove();break;
    case 0x5401d: r.y1=y(0x4a);longMove();break;
    case 0x5401f: r.b=aligned(r.y1);r.x1=y(0x53ecd);longMove();break;
    case 0x54021: subtract(r.b,aligned(r.x1));putY(0x53ecd,r.y1);longMove();break;
    case 0x54023: shiftRight(r.b,24);break;
    case 0x54024: add(r.a,r.b);break;
    case 0x54025: shiftLeft(r.a,14);break;
    case 0x54026: if(less(sr))r.a=0;break;
    case 0x54028: case 0x54060: putY(0x53ebc,transfer(r.a));longMove();break;
    case 0x5402a: r.b=aligned(y(0x53ec6));longMove();break;
    case 0x5402c: r.x1=0x100000;break;
    case 0x5402d: r.a=aligned(0x53f00);longMove();break;
    case 0x5402f: compare(r.b,aligned(r.x1));r.x0=returnBody;longMove();break;
    case 0x54031: if(greater())r.a=aligned(r.x0);break;
    case 0x54033: putY(0x53ecc,transfer(r.a));longMove();break;
    case 0x5404c: r.a=aligned(y(0x55868));longMove();break;
    case 0x5404e: r.x0=y(0x55865);longMove();break;
    case 0x54050: subtract(r.a,aligned(r.x0));r.r[5]=bits(y(0x53ecf));longMove();break;
    case 0x54052: break;
    case 0x54053: r.a=aligned(high(r.a));break;
    case 0x54054: shiftRight(r.a,10);break;
    case 0x54055:
        if(less(sr)) {
            if(r.r[5]!=0x54011&&r.r[5]!=0x54075)return Status::unsupportedSelector;
            next.pc=r.r[5];
        }
        cycles=4;break;
    case 0x54056: r.x1=transfer(r.a);r.y0=y(0x53ece);longMove();break;
    case 0x54058: subtract(r.a,aligned(r.y0));r.b=aligned(y(0x53ebb));longMove();break;
    case 0x5405a: shiftLeft(r.b,6);break;
    case 0x5405b: add(r.a,r.b);r.x0=0x54075;longMove();break;
    case 0x5405d: shiftLeft(r.a,8);break;
    case 0x5405e: case 0x54079: putY(0x53ecf,r.x0);longMove();break;
    case 0x54065: r.y1=y(0x53ebf);longMove();break;
    case 0x54067: multiply(r.b,r.y1,r.x1);putY(0x53ece,r.x1);longMove();break;
    case 0x54069: shiftRight(r.b,7);break;
    case 0x5406a: putY(0x53eb9,transfer(r.a));subtract(r.a,r.b);longMove();break;
    case 0x5406c: r.x0=0x53f00;longMove();break;
    case 0x5406e: putY(0x53ecc,r.x0);longMove();break;
    case 0x54074: jump(true,clockPhaseReconcile);break;
    case 0x54075: putY(0x53ece,transfer(r.a));longMove();break;
    case 0x54077: r.x0=0x54011;longMove();break;
    case 0x5407b: r.x0=0x10000;break;
    case 0x5407c: putY(0x53ec6,r.x0);longMove();break;
    case 0x54083: test(r.a);r.x0=-1;longMove();break;
    case 0x54086: case 0x54093: putY(0x53eba,r.x0);longMove();break;
    case 0x54088: putY(0x53eb9,r.x0);longMove();break;
    case 0x54091: test(r.a);r.x0=-0x10000;break;
    case 0x5408a: case 0x54095: ++next.pc;callParser(0x5311c,4);break;
    case 0x5408c: case 0x54097: jump(true,tempo::secondaryPhaseEntry);break;
    case 0x5311c: r.a=aligned(y(0x53eb7));longMove();break;
    case 0x5311e: r.a=lowInto(r.a,y(0x53eb8));longMove();break;
    case 0x53120: put(0xb56,transfer(r.a));longMove();break;
    case 0x53122: putY(0xb56,raw(r.a));longMove();break;
    case 0x53124: r.a=aligned(y(0x53ec0));longMove();break;
    case 0x53126: case 0x5312e: shiftRight(r.a,7);break;
    case 0x53127: case 0x5312f: shiftLeft(r.a,8);break;
    case 0x53128: case 0x53130: break;
    case 0x53129: case 0x53131: r.y0=transfer(r.a);break;
    case 0x5312a: putY(0xb54,transfer(r.a));longMove();break;
    case 0x5312c: r.a=aligned(y(0x53ec1));longMove();break;
    case 0x53132: put(0xb58,transfer(r.a));longMove();break;
    case 0x53134: r.x0=y(0x53eba);longMove();break;
    case 0x53136: put(0x46d94,r.x0);longMove();break;
    case 0x53138: jump(true,tempoProgramReturn);break;
    case tempoProgramReturn: {
        const auto key=canonical_memory::Owner::key(canonical_memory::Area::p,tempoProgramReturn);
        const auto staged=writes.latest(*key);
        const auto code=staged?staged:program(tempoProgramReturn);
        if(!code)return Status::missingWord;
        if(*code!=0xc)return Status::unsupportedSelector;
        returnToCaller();break;
    }
    case 0x5409a: r.x0=0;break;
    case 0x5409b: putY(0x53eba,r.x0);longMove();break;
    case 0x5409d: r.a=aligned(y(0x53ec6));longMove();break;
    case 0x5409f: r.x0=0x100000;break;
    case 0x540a0: compare(r.a,aligned(r.x0));break;
    case 0x540a1: if(greater())r.a=aligned(r.x0);break;
    case 0x540a2: break;
    case 0x540a3: putY(0x53ec6,transfer(r.a));longMove();break;
    case 0x540a6: r.x0=0x540ad;longMove();break;
    case 0x558e2: r.x0=0x558e9;longMove();break;
    case 0x540a8: case 0x558e4: put(0x482c0,r.x0);longMove();break;
    case 0x540aa: case 0x558e6: put(0x482be,r.x0);longMove();break;
    case 0x1a1: case 0x5237c: case 0x540a5: case 0x540ac: case 0x558e8:
        returnToCaller();break;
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
