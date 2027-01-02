#pragma once

#include "ti2_canonical_cold_part_address.hpp"
#include "ti2_canonical_cold_prototype.hpp"
#include <dsp_lab/runtime_accumulator_flags.hpp>
#include <dsp_lab/runtime_addressing.hpp>

namespace virion::ti2::canonical_cold_receiver_catalog {
namespace mem = canonical_memory;
namespace role = canonical_cold_role;
namespace stack = canonical_cold_x_tail;
namespace part = canonical_cold_part_address;
namespace rt = dsp_lab::runtime;
using canonical_cold_x_serial::Cursor;
using canonical_cold_x_serial::Status;

inline constexpr unsigned entry = canonical_cold_prototype::terminal;
inline constexpr unsigned nextPrototype = 0x52f44;
inline constexpr unsigned rowDispatch = 0x52f87;
inline constexpr unsigned rowReturn = 0x52f88;
inline constexpr unsigned sentinel = 0x52f89;
inline constexpr unsigned firstTable = 0x47b51;
inline constexpr unsigned secondTable = 0x47f53;

// Lower halves of the owned return frames: catalog, part or receiver, helpers.
// The two inherited return frames remain in the original cursor.
inline constexpr unsigned voiceUpdateLoop=0x4fcd8;
inline constexpr unsigned voiceUpdateBegin=0x4fcda;
inline constexpr unsigned voiceUpdateLast=0x4fce4;

struct Context {
    std::array<unsigned,4> savedStatus{};
    unsigned inheritedLA=0,inheritedLC=0;
    unsigned voiceUpdates=0,voiceUpdateStatus=0,voiceUpdateCaller=0;

    unsigned loopAddress() const noexcept {return voiceUpdates?voiceUpdateLast:inheritedLA;}
    unsigned loopCount() const noexcept {return voiceUpdates?voiceUpdates:inheritedLC;}
};

// Retire one ordinary operation admitted by the live board owner. Table rows
// and callback targets are consumed from current RAM. The hardware return
// stack at an indirect call is available to the selected receiver owner. An
// unavailable receiver leaves the cursor at its entry for external dispatch.
inline Status step(Cursor& cursor,Context& context,mem::Owner& ram,bool ordinaryAdmitted) noexcept {
    if(!canonical_cold_serial_call::entered(cursor)||!cursor.stack.valid()||
       cursor.stack.size<2||cursor.stack.size>2+context.savedStatus.size()||
       cursor.stack.top[cursor.stack.size-2]!=0x4f110||cursor.stack.top[cursor.stack.size-1]!=0x51ffe||
       !cursor.callSavedStatus||*cursor.callSavedStatus>0xffffffu||cursor.cpu.status&0x326c00u||
       context.inheritedLA>0xffffffu||context.inheritedLC>0xffffffu||
       context.voiceUpdates>canonical_cold_prototype::voices||context.voiceUpdateStatus>0xffffffu||
       context.voiceUpdateCaller>0xffffffu)
        return Status::invalidEntry;
    if(!ordinaryAdmitted)return Status::unavailable;

    auto next=cursor;
    auto updated=context;
    auto& r=next.cpu.registers;
    auto& sr=next.cpu.status;
    const unsigned at=cursor.pc;
    const auto depth=cursor.stack.size-2;
    unsigned cycles=1;
    std::optional<mem::Seed> store;
    const auto put=[&](mem::Area area,unsigned address,mem::Word value) {
        store=mem::Seed{area,address,value};
    };
    const auto aligned=[](mem::Word value) {return wave_cache::I(value)*part::unit;};
    const auto raw56=[](wave_cache::I value) {return std::uint64_t(value)&0xffffffffffffffULL;};
    const auto compare=[&](wave_cache::I lhs,wave_cache::I rhs) {
        const auto result=rt::subtractDsp56300Accumulator56({raw56(lhs),sr},raw56(rhs));
        if(!result)return false;
        sr=result->status;
        return true;
    };
    const auto testB=[&] {
        const auto result=rt::testDsp56300Accumulator56({raw56(r.b),sr});
        if(!result)return false;
        sr=result->status;
        return true;
    };
    const auto applyA=[&](const std::optional<rt::Dsp56300Accumulator56>& result) {
        if(!result)return false;
        sr=result->status;
        r.a=dsp_lab::sign_extend(result->accumulator,56);
        return true;
    };
    const auto applyB=[&](const std::optional<rt::Dsp56300Accumulator56>& result) {
        if(!result)return false;
        sr=result->status;
        r.b=dsp_lab::sign_extend(result->accumulator,56);
        return true;
    };
    const auto macA=[&](mem::Word first,mem::Word second,bool negate=false) {
        return applyA(rt::multiplyDsp56300Fractional24({raw56(r.a),sr},first,second,true,negate));
    };
    const auto mulA=[&] {
        return applyA(rt::multiplyDsp56300Fractional24({raw56(r.a),sr},r.x0,r.y1,false));
    };
    const auto shiftA=[&] {
        return applyA(rt::shiftRightDsp56300Accumulator56({raw56(r.a),sr},1));
    };
    const auto push=[&](unsigned target,unsigned continuation,unsigned cost) {
        if(depth>=updated.savedStatus.size())return false;
        updated.savedStatus[depth]=*cursor.callSavedStatus;
        stack::detail::push(next.stack,continuation);
        next.callSavedStatus=sr;
        next.pc=target;
        cycles=cost;
        return true;
    };
    const auto pop=[&] {
        if(!depth||updated.savedStatus[depth-1]>0xffffffu)return false;
        next.pc=next.stack.top[0];
        stack::detail::pop(next.stack);
        next.callSavedStatus=updated.savedStatus[depth-1];
        cycles=3;
        return true;
    };
    const auto extended=[&](unsigned cost=3u) {next.pc=at+2;cycles=cost;};
    const auto readReg=[&](mem::Area space,unsigned address,unsigned& out) {
        const auto value=ram.read(space,address);
        if(!value)return false;
        out=unsigned(*value)&0xffffffu;
        return true;
    };
    const auto advanceRow=[&](int delta) {
        const auto advanced=rt::advanceDsp56300Address24(r.r[2],delta,r.m[2],rt::AddressDirection::add);
        if(!advanced)return false;
        r.r[2]=*advanced;
        return true;
    };
    const auto transfer=[&](wave_cache::I value) {
        const auto flags=rt::classifyDsp56300Accumulator56(raw56(value),rt::Dsp56300Scaling::none);
        if(flags&&flags->extension)sr|=0x40u;
        return wave_cache::transfer(value);
    };
    const auto shiftMiddleA=[&](unsigned addressRegister) {
        r.r[addressRegister]=unsigned(transfer(r.a))&0xffffffu;
        // LSL targets the middle word and retains the low word and extension.
        constexpr auto upperWord=0xffffff000000ULL;
        const auto a=raw56(r.a);
        const auto middle=((a&upperWord)<<1)&upperWord;
        sr=(sr&~0xfu)|(a>>47&1u)|(middle?0u:4u)|(middle>>44&8u);
        r.a=dsp_lab::sign_extend((a&~upperWord)|middle,56);
    };
    const auto inCatalog=depth&&
        (cursor.stack.top[depth-1]==0x52f3f||cursor.stack.top[depth-1]==nextPrototype);
    const auto inReceiver=depth>=2&&inCatalog&&cursor.stack.top[depth-2]==rowReturn;
    const auto inVolume=depth==2&&inReceiver&&r.m[1]==0xffffffu&&r.m[4]==0xffffffu&&
        r.r[1]<=0xffffffu-0x34&&r.r[4]<=0xffffffu-0x29;
    const auto inCurve=depth==3&&inReceiver&&
        (cursor.stack.top[0]==0x504ba||cursor.stack.top[0]==0x504bd||
         cursor.stack.top[0]==0x504c3||cursor.stack.top[0]==0x504c9||cursor.stack.top[0]==0x4fc9c);
    const auto inNormalize=inReceiver&&
        ((depth==4&&(cursor.stack.top[0]==0x234||cursor.stack.top[0]==0x245||cursor.stack.top[0]==0x239))||
         (depth==3&&(cursor.stack.top[0]==0x4fc51||cursor.stack.top[0]==0x4fc54||
                     cursor.stack.top[0]==0x4fc60||cursor.stack.top[0]==0x4fc63)));
    const auto inInterpolation=inCurve||(depth==3&&inReceiver&&
        (cursor.stack.top[0]==0x4fbb4||cursor.stack.top[0]==0x4fba2||
         cursor.stack.top[0]==0x4fc8c||cursor.stack.top[0]==0x4fc3b||cursor.stack.top[0]==0x4fc8f))||
        (depth==4&&inReceiver&&(cursor.stack.top[0]==0x249||cursor.stack.top[0]==0x23d||
                                cursor.stack.top[0]==0x50437||cursor.stack.top[0]==0x5043b));
    const auto inPan=depth==2&&inReceiver&&r.m[4]==0xffffffu&&r.r[4]<=0xffffffu-0x2b;
    const auto hasPartControl=depth==2&&inReceiver&&r.m[1]==0xffffffu&&
        r.m[4]==0xffffffu&&r.r[1]<=0xffffffu-0x11&&r.r[4]<=0xffffffu-0x11;
    const auto secondWave=at>=0x4fd21&&at<=0x4fd3b;
    const auto waveSpace=secondWave?mem::Area::y:mem::Area::x;
    const auto waveBase=r.r[secondWave?4:1];
    const auto inBipolar=depth==3&&inReceiver&&
        (cursor.stack.top[0]==0x504f2||cursor.stack.top[0]==0x4fb9d||cursor.stack.top[0]==0x4fca3||
         cursor.stack.top[0]==0x4fc2d||cursor.stack.top[0]==0x4fc34);
    const auto inPitch=hasPartControl&&r.r[1]>=4;
    const auto inDetune=hasPartControl&&r.r[4]>=4;
    const auto secondPitch=at>=0x4fc0b&&at<=0x4fc2b;
    const auto conditionalGreater=[&] {return !(sr&4u)&&bool(sr&8u)==bool(sr&2u);};
    const auto conditionalLess=[&] {return bool(sr&8u)!=bool(sr&2u);};
    const auto inRemap=inReceiver&&
        ((depth==4&&(cursor.stack.top[0]==0x1b5||cursor.stack.top[0]==0x4fc44||cursor.stack.top[0]==0x1c3))||
         (depth==3&&cursor.stack.top[0]==0x4fc87));
    const auto inMixer=hasPartControl&&r.r[4]>=12;
    const auto partGainRange=r.m[1]==0xffffffu&&r.m[4]==0xffffffu&&
        r.r[1]>0&&r.r[1]<=0xffffffu-0x27&&r.r[4]<=0xffffffu-0x26;
    const auto inSectionGain=depth==2&&inReceiver&&partGainRange;
    const auto inLinkedGain=depth==3&&inReceiver&&partGainRange&&cursor.stack.top[0]==0x4fca1;
    const auto inVoiceUpdate=depth==4&&inReceiver&&context.voiceUpdates&&
        (sr&stack::detail::countedLoop)&&cursor.stack.top[0]==voiceUpdateBegin;
    const auto inNoiseControl=hasPartControl&&r.r[1]<=0xffffffu-0x13&&r.r[4]<=0xffffffu-0x13;
    const auto inSustainCurve=depth==3&&inReceiver&&
        (cursor.stack.top[0]==0x4fcc3||cursor.stack.top[0]==0x4fe8e);
    const auto inSourceCurve=depth==3&&inReceiver&&
        (cursor.stack.top[0]==0x4fc3b||cursor.stack.top[0]==0x4fc8f);

    const auto inPartValue=depth==3&&inReceiver&&
        (cursor.stack.top[0]==0x519b6||cursor.stack.top[0]==0x5049b||cursor.stack.top[0]==0x504f1);
    next.pc=at+1;
    switch(at){
    case entry:
    case 0x52f3f:
        if(depth)return Status::invalidEntry;
        r.r[2]=at==entry?firstTable:secondTable;
        if(at==entry){r.b=0;sr=(sr&~0x3eu)|0x14u;}
        extended();break;
    case 0x52f38:case 0x52f41:
        if(depth)return Status::invalidEntry;
        put(mem::Area::y,0x48479,mem::Word(r.r[2]));extended();break;
    case 0x52f3a:case 0x52f3c:
        if(depth)return Status::invalidEntry;
        put(mem::Area::y,at==0x52f3a?0x481a6u:0x481a8u,transfer(r.b));extended();break;
    case 0x52f3e:case 0x52f43:
        if(depth||!push(0x52f6f,at+1,4))return Status::invalidEntry;
        break;
    case 0x52f6f:
        if(depth!=1||!inCatalog)return Status::invalidEntry;
        r.r[1]=part::singlePart;r.b=0;sr=(sr&~0x3eu)|0x14u;extended();break;
    case 0x52f71:case 0x52f73:
        if(depth!=1||!inCatalog)return Status::invalidEntry;
        if(at==0x52f71)put(mem::Area::y,0x482e6,mem::Word(r.r[1]));
        else put(mem::Area::y,0x481a8,transfer(r.b));
        extended();break;
    case 0x52f75:case 0x52f77:
        if(depth!=1||!inCatalog)return Status::invalidEntry;
        if(!readReg(mem::Area::y,at==0x52f75?0x48479u:0x482e6u,r.r[at==0x52f75?2:1]))
            return Status::unavailable;
        extended();break;
    case 0x52f79:
        if(depth!=1||!inCatalog||!push(part::entry,0x52f7a,3))return Status::invalidEntry;
        break;
    case part::entry:case 0x1d8:case 0x1d9:case 0x1da:case 0x1dc:case 0x1dd:
        if(depth!=2||!inCatalog||cursor.stack.top[0]!=0x52f7a||!part::step(next,at,cycles))
            return Status::invalidEntry;
        break;
    case part::returnInstruction:
        if(depth!=2||!inCatalog||cursor.stack.top[0]!=0x52f7a||!pop())return Status::invalidEntry;
        break;
    case 0x52f7a: {
        if(depth!=1||!inCatalog)return Status::invalidEntry;
        const auto value=ram.read(mem::Area::x,r.r[2]);
        if(!value||!advanceRow(1))return Status::unavailable;
        r.y0=*value;break;
    }
    case 0x52f7b:case 0x52f7e:
        if(depth!=1||!inCatalog||!advanceRow(at==0x52f7b?1:-1))return Status::invalidEntry;
        break;
    case 0x52f7c:
        if(depth!=1||!inCatalog)return Status::invalidEntry;
        put(mem::Area::y,0x48479,mem::Word(r.r[2]));extended();break;
    case 0x52f7f:
        if(depth!=1||!inCatalog)return Status::invalidEntry;
        if(!readReg(mem::Area::x,r.r[2],r.r[0])||!advanceRow(-1))return Status::unavailable;
        break;
    case 0x52f80:r.x0=sentinel;extended();break;
    case 0x52f82:r.b=aligned(mem::Word(dsp_lab::sign_extend(r.r[0],24)));break;
    case 0x52f83:
        if(!compare(r.b,aligned(r.x0)))return Status::invalidEntry;
        break;
    case 0x52f84:
        if(sr&4u)next.pc=0x101;
        cycles=4;break;
    case 0x52f85:r.a=aligned(r.y0);break;
    case 0x52f86:r.x0=r.y0;break;
    case rowDispatch:
        if(depth!=1||!inCatalog||!r.r[0]||!push(r.r[0],rowReturn,3))
            return Status::invalidEntry;
        break;
    case rowReturn:
        if(depth!=1||!inCatalog)return Status::invalidEntry;
        next.pc=0x52f75;cycles=4;break;
    case 0x519b0:
        if(depth!=2||!inReceiver)return Status::invalidEntry;
        break;
    case 0x519b1:
        if(depth!=2||!inReceiver||!pop())return Status::invalidEntry;
        break;
    case 0x519b5:
        if(depth!=2||!inReceiver||!push(0x21e,0x519b6,3))return Status::invalidEntry;
        break;
    case 0x21e: {
        if(!inPartValue)return Status::invalidEntry;
        const auto bulk=ram.read(mem::Area::y,0x481a6);
        if(!bulk)return Status::unavailable;
        r.b=aligned(*bulk);extended();break;
    }
    case 0x220: {
        if(!inPartValue||!testB())return Status::invalidEntry;
        break;
    }
    case 0x221:
        if(!inPartValue)return Status::invalidEntry;
        if(!(sr&4u))return Status::unavailable;
        next.pc=0x101;cycles=4;break;
    case 0x101:
        if(!inCatalog||!pop())return Status::invalidEntry;
        break;
    case 0x519b6:
        if(depth!=2||!inReceiver)return Status::invalidEntry;
        put(mem::Area::x,0x482c6,mem::Word(r.r[1]));extended();break;
    case 0x519b8:
        if(depth!=2||!inReceiver)return Status::invalidEntry;
        put(mem::Area::x,r.r[2],transfer(r.a));cycles=1;break;
    case 0x519b9:
        if(depth!=2||!inReceiver||!pop())return Status::invalidEntry;
        break;
    case 0x4fbb0:
        if(depth!=2||!inReceiver)return Status::invalidEntry;
        r.a=aligned(0x46a88);extended();break;
    case 0x4fbb2:
        if(depth!=2||!inReceiver||!macA(r.y0,8))return Status::invalidEntry;
        break;
    case 0x4fbb3:
        if(depth!=2||!inReceiver||!push(0x1a8,0x4fbb4,3))return Status::invalidEntry;
        break;
    case 0x4fbb4:
        if(depth!=2||!inReceiver)return Status::invalidEntry;
        break;
    case 0x4fbb5:
        if(depth!=2||!inReceiver||r.m[1]!=0xffffffu||r.r[1]<12)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]-12,transfer(r.a));cycles=2;break;
    case 0x4fbb6:
        if(depth!=2||!inReceiver||!pop())return Status::invalidEntry;
        break;
    case 0x1a8:
        if(!inInterpolation)return Status::invalidEntry;
        put(mem::Area::y,0x4847a,mem::Word(dsp_lab::sign_extend(r.r[4],24)));extended();break;
    case 0x1aa:
        if(!inInterpolation)return Status::invalidEntry;
        shiftMiddleA(4);break;
    case 0x1ab:
        if(!inInterpolation||!shiftA())return Status::invalidEntry;
        break;
    case 0x1ac:case 0x1ad:
        if(!inInterpolation)return Status::invalidEntry;
        break;
    case 0x1ae: {
        if(!inInterpolation)return Status::invalidEntry;
        const auto first=ram.read(mem::Area::y,r.r[4]);
        const auto address=rt::advanceDsp56300Address24(r.r[4],1,r.m[4],rt::AddressDirection::add);
        if(!first||!address)return Status::unavailable;
        r.x0=*first;r.r[4]=*address;break;
    }
    case 0x1af:
        if(!inInterpolation)return Status::invalidEntry;
        r.x1=mem::Word(dsp_lab::sign_extend(raw56(r.a)&0xffffffu,24));r.a=aligned(r.x0);break;
    case 0x1b0: {
        if(!inInterpolation||!macA(r.x1,r.x0,true))return Status::invalidEntry;
        const auto second=ram.read(mem::Area::y,r.r[4]);
        if(!second)return Status::unavailable;
        r.x0=*second;break;
    }
    case 0x1b1:
        if(!inInterpolation||!macA(r.x1,r.x0))return Status::invalidEntry;
        if(!readReg(mem::Area::y,0x4847a,r.r[4]))return Status::unavailable;
        extended();break;
    case 0x1b3:
        if(!inInterpolation||!pop())return Status::invalidEntry;
        break;
    case 0x5049a:
        if(depth!=2||!inReceiver||!push(0x21e,0x5049b,3))return Status::invalidEntry;
        break;
    case 0x504a5: {
        if(!inVolume)return Status::invalidEntry;
        const auto bulk=ram.read(mem::Area::y,0x481a6);
        if(!bulk)return Status::unavailable;
        r.b=aligned(*bulk);extended();break;
    }
    case 0x504a7:
        if(!inVolume||!testB())return Status::invalidEntry;
        r.x0=0x7f0000;break;
    case 0x504a8:
        if(!inVolume)return Status::invalidEntry;
        if(!(sr&4u))r.a=aligned(r.x0);
        break;
    case 0x504a9:
    case 0x5049b: {
        if(depth!=2||!inReceiver||r.m[4]!=0xffffffu||r.r[4]>0xffffffu-0x2a)
            return Status::invalidEntry;
        const auto enabled=ram.read(mem::Area::y,r.r[4]+0x2a);
        if(!enabled)return Status::unavailable;
        r.b=aligned(*enabled);cycles=2;break;
    }
    case 0x504aa:
    case 0x5049c:
        if(depth!=2||!inReceiver||!testB())return Status::invalidEntry;
        put(mem::Area::x,0x482c6,mem::Word(r.r[1]));extended();break;
    case 0x504ac:
    case 0x5049e:
        if(depth!=2||!inReceiver)return Status::invalidEntry;
        if(sr&4u)next.pc=0x101;
        cycles=4;break;
    case 0x504ad:
    case 0x5049f: {
        if(depth!=2||!inReceiver)return Status::invalidEntry;
        const auto available=ram.read(mem::Area::x,0x48101);
        if(!available)return Status::unavailable;
        r.b=aligned(*available);extended();break;
    }
    case 0x504af:
    case 0x504a1:
        if(depth!=2||!inReceiver||!testB())return Status::invalidEntry;
        break;
    case 0x504b0:
    case 0x504a2:
        if(!inVolume)return Status::invalidEntry;
        if(sr&4u)next.pc=0x101;
        cycles=4;break;
    case 0x504b1:
    case 0x504a3:
        if(!inVolume)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]+(at==0x504a3?0x28u:0x29u),transfer(r.a));cycles=2;break;
    case 0x504b2:
    case 0x504a4:
        if(!inVolume)return Status::invalidEntry;
        next.pc=0x504b8;cycles=4;break;
    case 0x504b8:case 0x504bb:case 0x504c1:case 0x504c7: {
        if(!inVolume)return Status::invalidEntry;
        const auto value=at==0x504bb?ram.read(mem::Area::y,r.r[4]+0x28):
            ram.read(mem::Area::x,r.r[1]+(at==0x504b8?0x28u:at==0x504c1?0x2au:0x29u));
        if(!value)return Status::unavailable;
        r.a=aligned(*value);cycles=2;break;
    }
    case 0x504b9:case 0x504bc:case 0x504c2:case 0x504c8:
        if(!inVolume||!push(at==0x504b9||at==0x504bc?0x233:0x244,at+1,3))return Status::invalidEntry;
        break;
    case 0x233:case 0x244:
        if(!inCurve||!push(0x1b9,at+1,3))return Status::invalidEntry;
        break;
    case 0x1b9:
        if(!inNormalize)return Status::invalidEntry;
        r.y0=transfer(r.a);break;
    case 0x1ba:case 0x1bb:
        if(!inNormalize||!macA(r.y0,at==0x1ba?65536:512))return Status::invalidEntry;
        break;
    case 0x1bc:
        if(!inNormalize||!pop())return Status::invalidEntry;
        break;
    case 0x234:case 0x245:
        if(!inCurve)return Status::invalidEntry;
        r.y0=transfer(r.a);r.a=aligned(0x46d05);extended();break;
    case 0x236:case 0x247:
        if(!inCurve||!macA(r.y0,32))return Status::invalidEntry;
        break;
    case 0x237:
        if(!inCurve)return Status::invalidEntry;
        next.pc=0x1a8;cycles=3;break;
    case 0x248:
        if(!inCurve||!push(0x1a8,0x249,3))return Status::invalidEntry;
        break;
    case 0x249:
        if(!inCurve||!shiftA())return Status::invalidEntry;
        break;
    case 0x24a:
        if(!inCurve||!macA(r.y0,0x400000))return Status::invalidEntry;
        break;
    case 0x24b:
        if(!inCurve||!pop())return Status::invalidEntry;
        break;
    case 0x504ba:case 0x504c0:case 0x504c6:case 0x504cd:case 0x504d4:
        if(!inVolume)return Status::invalidEntry;
        r.y1=transfer(r.a);break;
    case 0x504bd:case 0x504c3:case 0x504c9:
        if(!inVolume)return Status::invalidEntry;
        r.x0=transfer(r.a);break;
    case 0x504be:case 0x504c4:case 0x504ca:case 0x504d5:
        if(!inVolume||!mulA())return Status::invalidEntry;
        break;
    case 0x504bf:case 0x504c5:case 0x504d6:
        if(!inVolume)return Status::invalidEntry;
        break;
    case 0x504cb:case 0x504d2:
        if(!inVolume)return Status::invalidEntry;
        r.x0=0x5a7efa;extended();break;
    case 0x504ce: {
        if(!inVolume)return Status::invalidEntry;
        const auto mode=ram.read(mem::Area::x,r.r[1]+0x2e);
        if(!mode)return Status::unavailable;
        r.x1=*mode;extended();break;
    }
    case 0x504d0:
        if(!inVolume)return Status::invalidEntry;
        sr=(sr&~1u)|((unsigned(r.x1)>>22)&1u);cycles=2;break;
    case 0x504d1: {
        if(!inVolume)return Status::invalidEntry;
        const auto earlier=sr;
        if(!(sr&1u)&&!mulA())return Status::invalidEntry;
        sr=earlier;break;
    }
    case 0x504d7:
        if(!inVolume)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]+0x29,transfer(r.a));cycles=2;break;
    case 0x504d8:
        if(!inVolume)return Status::invalidEntry;
        r.x0=0x200000;break;
    case 0x504d9:case 0x504da:
        if(!inVolume)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]+(at==0x504d9?0x2bu:0x34u),r.x0);
        if(at==0x504d9)cycles=2;else extended();
        break;
    case 0x504dc:
        if(!inVolume||!pop())return Status::invalidEntry;
        break;
    case 0x504ed: {
        if(!inPan)return Status::invalidEntry;
        const auto mode=ram.read(mem::Area::y,r.r[4]+0x2b);
        if(!mode)return Status::unavailable;
        r.x0=*mode;cycles=2;break;
    }
    case 0x504ee:
        if(!inPan)return Status::invalidEntry;
        next.pc=(r.x0&1)?0x504f0u:0x504f1u;cycles=4;break;
    case 0x504f0:
        if(!inPan||!push(0x21e,0x504f1,3))return Status::invalidEntry;
        break;
    case 0x504f1:
        if(!inPan||!push(0x1b4,0x504f2,3))return Status::invalidEntry;
        break;
    case 0x1b4:
        if(!inBipolar||!push(0x1bd,0x1b5,3))return Status::invalidEntry;
        break;
    case 0x1b5:
        if(!inBipolar)return Status::invalidEntry;
        r.x0=0x400000;break;
    case 0x1bd:
        if(!inRemap)return Status::invalidEntry;
        r.x0=0x7e0000;break;
    case 0x1b6:case 0x1be:
        if(!(at==0x1b6?inBipolar:inRemap)||
           !applyA(rt::subtractDsp56300Accumulator56({raw56(r.a),sr},raw56(aligned(r.x0)))))
            return Status::invalidEntry;
        break;
    case 0x1b7:
        if(!inBipolar||!applyA(rt::shiftLeftDsp56300Accumulator56({raw56(r.a),sr},1)))
            return Status::invalidEntry;
        break;
    case 0x1bf:
        if(!inRemap)return Status::invalidEntry;
        if(bool(sr&8u)==bool(sr&2u))
            r.a=dsp_lab::sign_extend((raw56(r.a)<<1)&0xffffffffffffffULL,56);
        break;
    case 0x1c0:
        if(!inRemap||!applyA(rt::addDsp56300Accumulator56({raw56(r.a),sr},raw56(aligned(r.x0)))))
            return Status::invalidEntry;
        break;
    case 0x1b8:case 0x1c1:
        if(!(at==0x1b8?inBipolar:inRemap)||!pop())return Status::invalidEntry;
        break;
    case 0x504f2:
        if(!inPan)return Status::invalidEntry;
        r.y0=transfer(r.a);break;
    case 0x504f3:
        if(!inPan)return Status::invalidEntry;
        sr=(sr&~1u)|(unsigned(r.y0)&1u);r.y0&=~1;cycles=2;break;
    case 0x504f4:
        if(!inPan)return Status::invalidEntry;
        break;
    case 0x504f5:
        if(!inPan)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]+0x2b,r.y0);cycles=2;break;
    case 0x504f6:
        if(!inPan||!pop())return Status::invalidEntry;
        break;
    case 0x4fc50:case 0x4fc53:case 0x4fc5f:case 0x4fc62:
        if(!hasPartControl||!push(0x1b9,at+1,3))return Status::invalidEntry;
        break;
    case 0x4fc51:case 0x4fc54:case 0x4fc60:case 0x4fc63: {
        if(!hasPartControl)return Status::invalidEntry;
        const bool second=at==0x4fc54||at==0x4fc63;
        put(second?mem::Area::y:mem::Area::x,r.r[second?4:1]+(at<0x4fc60?1u:6u),transfer(r.a));
        cycles=2;break;
    }
    case 0x4fc52:case 0x4fc55:case 0x4fc61:case 0x4fc64:
        if(!hasPartControl||!pop())return Status::invalidEntry;
        break;
    case 0x4fd06:case 0x4fd21:case 0x4fd17:case 0x4fd32:
        if(!hasPartControl)return Status::invalidEntry;
        break;
    case 0x4fd07:case 0x4fd22:
        if(!hasPartControl)return Status::invalidEntry;
        r.b=r.a;r.x0=0xffff;extended();break;
    case 0x4fd09:case 0x4fd24: {
        if(!hasPartControl)return Status::invalidEntry;
        constexpr auto a1Mask=0xffffff000000ULL;
        const auto middle=(raw56(r.a)>>24)&unsigned(r.x0);
        r.a=dsp_lab::sign_extend((raw56(r.a)&~a1Mask)|(middle<<24),56);
        // AND targets A1 and changes only N, Z and V.
        sr=(sr&~0xeu)|(middle?0u:4u)|unsigned(middle>>20&8u);
        break;
    }
    case 0x4fd0a:case 0x4fd25: {
        if(!hasPartControl)return Status::invalidEntry;
        const auto value=ram.read(waveSpace,waveBase+0x11);
        if(!value)return Status::unavailable;
        r.x0=*value;cycles=2;break;
    }
    case 0x4fd0b:case 0x4fd26:
        if(!hasPartControl)return Status::invalidEntry;
        if(!(sr&4u))r.b=aligned(r.x0);
        break;
    case 0x4fd0c:case 0x4fd27:
        if(!hasPartControl)return Status::invalidEntry;
        r.a=aligned(r.y0);break;
    case 0x4fd0d:case 0x4fd28:
        if(!hasPartControl)return Status::invalidEntry;
        put(waveSpace,waveBase+0x11,transfer(r.b));cycles=2;break;
    case 0x4fd0e:case 0x4fd29:
        if(!hasPartControl)return Status::invalidEntry;
        r.a=aligned(0x40002);extended();break;
    case 0x4fd10:case 0x4fd2b:
        if(!hasPartControl||!macA(r.y0,256))return Status::invalidEntry;
        break;
    case 0x4fd11:case 0x4fd2c:
        if(!hasPartControl)return Status::invalidEntry;
        r.x0=0x40082;extended();break;
    case 0x4fd13:case 0x4fd2e: {
        if(!hasPartControl)return Status::invalidEntry;
        constexpr auto lowA1=std::uint64_t{1}<<24;
        sr=(sr&~1u)|unsigned((raw56(r.a)&lowA1)!=0);
        r.a=dsp_lab::sign_extend(raw56(r.a)&~lowA1,56);cycles=2;break;
    }
    case 0x4fd14:case 0x4fd2f:
        if(!hasPartControl||!compare(r.a,aligned(r.x0)))return Status::invalidEntry;
        r.x0=0x40002;extended();break;
    case 0x4fd16:case 0x4fd31:
        if(!hasPartControl)return Status::invalidEntry;
        if(conditionalGreater())r.a=aligned(r.x0);
        break;
    case 0x4fd18:case 0x4fd33:
        if(!hasPartControl)return Status::invalidEntry;
        r.r[2]=unsigned(transfer(r.a))&0xffffffu;break;
    case 0x4fd19:case 0x4fd34:
        if(!hasPartControl)return Status::invalidEntry;
        r.b=aligned(0x40000);extended();break;
    case 0x4fd1b:case 0x4fd36: {
        if(!hasPartControl)return Status::invalidEntry;
        const auto shifted=rt::shiftLeftDsp56300Accumulator56({raw56(r.b),sr},4);
        if(!shifted)return Status::invalidEntry;
        r.b=dsp_lab::sign_extend(shifted->accumulator,56);sr=shifted->status;break;
    }
    case 0x4fd1c:case 0x4fd37: {
        if(!hasPartControl)return Status::invalidEntry;
        const auto value=ram.read(mem::Area::y,r.r[2]);
        if(!value||!advanceRow(1))return Status::unavailable;
        r.a=aligned(*value);break;
    }
    case 0x4fd1d:case 0x4fd38: {
        if(!hasPartControl||!applyA(rt::addDsp56300Accumulator56({raw56(r.a),sr},raw56(r.b))))
            return Status::invalidEntry;
        const auto value=ram.read(mem::Area::y,r.r[2]);
        if(!value)return Status::unavailable;
        r.x0=*value;break;
    }
    case 0x4fd1e:case 0x4fd39:
        if(!hasPartControl)return Status::invalidEntry;
        put(waveSpace,waveBase+5,r.x0);cycles=2;break;
    case 0x4fd1f:case 0x4fd3a:
        if(!hasPartControl)return Status::invalidEntry;
        put(waveSpace,waveBase+4,transfer(r.a));cycles=2;break;
    case 0x4fd20:case 0x4fd3b:
        if(!hasPartControl||!pop())return Status::invalidEntry;
        break;
    case 0x4fbea:case 0x4fc0b:
        if(!inPitch)return Status::invalidEntry;
        r.x0=0x700000;break;
    case 0x4fbeb:case 0x4fc0c:
        if(!inPitch||!compare(r.a,aligned(r.x0)))return Status::invalidEntry;
        r.x1=0x100000;break;
    case 0x4fbec:case 0x4fc0d:
        if(!inPitch)return Status::invalidEntry;
        if(conditionalGreater())r.a=aligned(r.x0);
        break;
    case 0x4fbed:case 0x4fc0e:
        if(!inPitch||!compare(r.a,aligned(r.x1)))return Status::invalidEntry;
        break;
    case 0x4fbee:case 0x4fc0f:
        if(!inPitch)return Status::invalidEntry;
        if(conditionalLess())r.a=aligned(r.x1);
        break;
    case 0x4fbef:case 0x4fc10:
        if(!inPitch)return Status::invalidEntry;
        r.x0=0x400000;break;
    case 0x4fbf0:case 0x4fc11:
        if(!inPitch)return Status::invalidEntry;
        r.b=0;sr=(sr&~0x3eu)|0x14u;break;
    case 0x4fbf1:case 0x4fc12:
        if(!inPitch||!applyA(rt::subtractDsp56300Accumulator56({raw56(r.a),sr},raw56(aligned(r.x0)))))
            return Status::invalidEntry;
        r.x0=0xc0000;break;
    case 0x4fbf2:case 0x4fc13:
        if(!inPitch||!compare(r.a,aligned(r.x0)))return Status::invalidEntry;
        break;
    case 0x4fbf3:case 0x4fc14:
    case 0x4fbf4:case 0x4fc15:
    case 0x4fbf7:case 0x4fc18:
    case 0x4fbf8:case 0x4fc19: {
        if(!inPitch)return Status::invalidEntry;
        const auto earlier=sr;
        const auto phase=secondPitch?at-0x21u:at;
        const auto value=raw56(aligned(r.x0));
        if(phase==0x4fbf3&&!conditionalLess()){
            if(!applyA(rt::subtractDsp56300Accumulator56({raw56(r.a),sr},value)))return Status::invalidEntry;
        }
        if(phase==0x4fbf4&&!conditionalLess()){
            if(!applyB(rt::addDsp56300Accumulator56({raw56(r.b),sr},value)))return Status::invalidEntry;
        }
        if(phase==0x4fbf7&&conditionalLess()){
            if(!applyA(rt::addDsp56300Accumulator56({raw56(r.a),sr},value)))return Status::invalidEntry;
        }
        if(phase==0x4fbf8&&conditionalLess()){
            if(!applyB(rt::subtractDsp56300Accumulator56({raw56(r.b),sr},value)))return Status::invalidEntry;
        }
        sr=earlier;break;
    }
    case 0x4fbf5:case 0x4fc16:
        if(!inPitch)return Status::invalidEntry;
        if(!conditionalLess())next.pc=secondPitch?0x4fc13u:0x4fbf2u;
        cycles=4;break;
    case 0x4fbf6:case 0x4fc17: {
        if(!inPitch)return Status::invalidEntry;
        const auto flags=rt::testDsp56300Accumulator56({raw56(r.a),sr});
        if(!flags)return Status::invalidEntry;
        sr=flags->status;break;
    }
    case 0x4fbf9:case 0x4fc1a:
        if(!inPitch)return Status::invalidEntry;
        if(conditionalLess())next.pc=secondPitch?0x4fc17u:0x4fbf6u;
        cycles=4;break;
    case 0x4fbfa:case 0x4fc1b:
        if(!inPitch)return Status::invalidEntry;
        r.x0=0x59280;extended();break;
    case 0x4fbfc:case 0x4fc1d:
        if(!inPitch||!applyA(rt::shiftRightDsp56300Accumulator56({raw56(r.a),sr},16)))
            return Status::invalidEntry;
        break;
    case 0x4fbfd:case 0x4fc1e:
        if(!inPitch||!applyA(rt::addDsp56300Accumulator56({raw56(r.a),sr},raw56(aligned(r.x0)))))
            return Status::invalidEntry;
        break;
    case 0x4fbfe:case 0x4fc1f:case 0x4fc01:case 0x4fc22:
    case 0x4fc02:case 0x4fc23:case 0x4fc08:case 0x4fc29:
        if(!inPitch)return Status::invalidEntry;
        break;
    case 0x4fbff:case 0x4fc20:
        if(!inPitch)return Status::invalidEntry;
        shiftMiddleA(5);break;
    case 0x4fc00:case 0x4fc21:
        if(!inPitch||!shiftA())return Status::invalidEntry;
        break;
    case 0x4fc03:case 0x4fc24: {
        if(!inPitch)return Status::invalidEntry;
        const auto value=ram.read(mem::Area::y,r.r[5]);
        const auto addressed=rt::advanceDsp56300Address24(r.r[5],1,r.m[5],rt::AddressDirection::add);
        if(!value||!addressed)return Status::unavailable;
        r.x0=*value;r.r[5]=*addressed;break;
    }
    case 0x4fc04:case 0x4fc25:
        if(!inPitch||!applyB(rt::addDsp56300Accumulator56({raw56(r.b),sr},raw56(aligned(r.x0)))))
            return Status::invalidEntry;
        r.x1=mem::Word(dsp_lab::sign_extend(raw56(r.a)&0xffffffu,24));break;
    case 0x4fc05:case 0x4fc26: {
        if(!inPitch||!applyB(rt::multiplyDsp56300Fractional24({raw56(r.b),sr},r.x1,r.x0,true,true)))
            return Status::invalidEntry;
        const auto value=ram.read(mem::Area::y,r.r[5]);
        if(!value)return Status::unavailable;
        r.x0=*value;break;
    }
    case 0x4fc06:case 0x4fc27:
        if(!inPitch||!applyB(rt::multiplyDsp56300Fractional24({raw56(r.b),sr},r.x1,r.x0,true)))
            return Status::invalidEntry;
        break;
    case 0x4fc07:case 0x4fc28:
        if(!inPitch||!applyB(rt::shiftLeftDsp56300Accumulator56({raw56(r.b),sr},1)))
            return Status::invalidEntry;
        break;
    case 0x4fc09:case 0x4fc2a:
        if(!inPitch)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]-(secondPitch?3u:4u),transfer(r.b));cycles=2;break;
    case 0x4fc0a:case 0x4fc2b:
        if(!inPitch||!pop())return Status::invalidEntry;
        break;
    case 0x4fc2c:case 0x4fc33:
        if(!inDetune||!push(0x1b4,at+1,3))return Status::invalidEntry;
        break;
    case 0x4fc2d:case 0x4fc34:
        if(!inDetune)return Status::invalidEntry;
        r.x0=0x400000;break;
    case 0x4fc2e:case 0x4fc35:
        if(!inDetune||!applyA(rt::subtractDsp56300Accumulator56({raw56(r.a),sr},raw56(aligned(r.x0)))))
            return Status::invalidEntry;
        break;
    case 0x4fc2f:case 0x4fc36:
        if(!inDetune||!applyA(rt::shiftRightDsp56300Accumulator56({raw56(r.a),sr},3)))
            return Status::invalidEntry;
        break;
    case 0x4fc30:case 0x4fc37:
        if(!inDetune)return Status::invalidEntry;
        break;
    case 0x4fc31:case 0x4fc38:
        if(!inDetune)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]-(at==0x4fc31?4u:3u),transfer(r.a));cycles=2;break;
    case 0x4fc32:case 0x4fc39:
        if(!inDetune||!pop())return Status::invalidEntry;
        break;
    case 0x4fb9b:
        if(!inMixer)return Status::invalidEntry;
        r.y1=transfer(r.a);break;
    case 0x4fb9c:
        if(!inMixer||!push(0x1b5,0x4fb9d,3))return Status::invalidEntry;
        break;
    case 0x4fb9d:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]+0x10,transfer(r.a));cycles=2;break;
    case 0x4fb9e:
        if(!inMixer)return Status::invalidEntry;
        r.a=aligned(0x46a7f);extended();break;
    case 0x4fba0:
        if(!inMixer||!macA(r.y1,8))return Status::invalidEntry;
        break;
    case 0x4fba1:case 0x4fc8b:
        if(!inMixer||!push(0x1a8,at+1,3))return Status::invalidEntry;
        break;
    case 0x4fba2:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]-10,transfer(r.a));cycles=2;break;
    case 0x4fba3:case 0x4fc8d:case 0x4fc99:case 0x4fc3c:case 0x4fc90:
        if(!inMixer||!pop())return Status::invalidEntry;
        break;
    case 0x4fc86:
        if(!inMixer||!push(0x1bd,0x4fc87,3))return Status::invalidEntry;
        break;
    case 0x4fc87:
        if(!inMixer)return Status::invalidEntry;
        r.y0=transfer(r.a);r.a=aligned(0x46ab7);extended();break;
    case 0x4fc89:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]-12,r.y0);cycles=2;break;
    case 0x4fc8a:
        if(!inMixer||!macA(r.y0,4))return Status::invalidEntry;
        break;
    case 0x4fc8c:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]+10,transfer(r.a));cycles=2;break;
    case 0x4fc97:
        if(!inMixer)return Status::invalidEntry;
        break;
    case 0x4fc98:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]-2,transfer(r.a));cycles=2;break;
    case 0x4fc3a:
        if(!inMixer||!push(0x4fc43,0x4fc3b,4))return Status::invalidEntry;
        break;
    case 0x4fc8e:
        if(!inMixer||!push(0x1c2,0x4fc8f,3))return Status::invalidEntry;
        break;
    case 0x4fc43:case 0x1c2:
        if(!inSourceCurve||!push(0x1bd,at+1,3))return Status::invalidEntry;
        break;
    case 0x4fc44:case 0x1c3:
        if(!inSourceCurve)return Status::invalidEntry;
        r.y0=transfer(r.a);r.a=aligned(at==0x4fc44?0x46a91:0x4847d);extended();break;
    case 0x4fc46:case 0x1c5:
        if(!inSourceCurve||!macA(r.y0,at==0x4fc46?16:8))return Status::invalidEntry;
        break;
    case 0x4fc47:case 0x1c6:
        if(!inSourceCurve)return Status::invalidEntry;
        next.pc=0x1a8;cycles=3;break;
    case 0x4fc3b:case 0x4fc8f:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]+(at==0x4fc3b?2u:10u),transfer(r.a));cycles=2;break;
    case 0x4fc9a:
        if(!inSectionGain)return Status::invalidEntry;
        r.y1=transfer(r.a);
        if(!applyA(rt::shiftLeftDsp56300Accumulator56({raw56(r.a),sr},1)))
            return Status::invalidEntry;
        break;
    case 0x4fc9b:
        if(!inSectionGain||!push(0x244,0x4fc9c,3))return Status::invalidEntry;
        break;
    case 0x4fc9c:
        if(!inSectionGain||!applyA(rt::shiftRightDsp56300Accumulator56({raw56(r.a),sr},2)))
            return Status::invalidEntry;
        break;
    case 0x4fc9d:
        if(!inSectionGain)return Status::invalidEntry;
        break;
    case 0x4fc9e:
        if(!inSectionGain)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]-1,transfer(r.a));cycles=2;break;
    case 0x4fc9f:
        if(!inSectionGain||!push(0x5042a,0x4fca1,4))return Status::invalidEntry;
        break;
    case 0x4fca1:
        if(!inSectionGain)return Status::invalidEntry;
        next.pc=0x4fca4;cycles=4;break;
    case 0x5042a:
        if(!inLinkedGain)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]+0x26,r.y1);cycles=2;break;
    case 0x5042b: {
        if(!inLinkedGain)return Status::invalidEntry;
        const auto input=ram.read(mem::Area::x,r.r[1]+0x25);
        if(!input)return Status::unavailable;
        r.a=aligned(*input);cycles=2;break;
    }
    case 0x5042c: {
        if(!inLinkedGain)return Status::invalidEntry;
        const auto flags=rt::testDsp56300Accumulator56({raw56(r.a),sr});
        if(!flags)return Status::invalidEntry;
        sr=flags->status;break;
    }
    case 0x5042d:
        if(!inLinkedGain)return Status::invalidEntry;
        if(sr&4u)next.pc=0x5043d;
        cycles=4;break;
    case 0x5042e:
        if(!inLinkedGain)return Status::invalidEntry;
        r.a=aligned(-0x400000);break;
    case 0x5042f:
        if(!inLinkedGain||!applyA(rt::addDsp56300Accumulator56({raw56(r.a),sr},raw56(aligned(r.y1)))))
            return Status::invalidEntry;
        break;
    case 0x50430:
        if(!inLinkedGain||!applyA(rt::shiftLeftDsp56300Accumulator56({raw56(r.a),sr},1)))
            return Status::invalidEntry;
        break;
    case 0x50431:
        if(!inLinkedGain)return Status::invalidEntry;
        if(conditionalLess())r.a=0;
        break;
    case 0x50432:
        if(!inLinkedGain)return Status::invalidEntry;
        break;
    case 0x50433:
        if(!inLinkedGain)return Status::invalidEntry;
        r.y0=transfer(r.a);r.a=aligned(0x4541c);extended();break;
    case 0x50435:case 0x50439:
        if(!inLinkedGain||!macA(r.y0,8))return Status::invalidEntry;
        break;
    case 0x50436:case 0x5043a:
        if(!inLinkedGain||!push(0x1a8,at+1,3))return Status::invalidEntry;
        break;
    case 0x50437:case 0x5043b:
        if(!inLinkedGain)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]+(at==0x50437?0x26u:0x27u),transfer(r.a));cycles=2;break;
    case 0x50438: {
        if(!inLinkedGain)return Status::invalidEntry;
        const auto curve=ram.read(mem::Area::y,r.r[4]+0x24);
        if(!curve)return Status::unavailable;
        r.a=aligned(*curve);cycles=2;break;
    }
    case 0x5043c:
        if(!inLinkedGain||!pop())return Status::invalidEntry;
        break;
    case 0x5043d:case 0x50440:
        if(!inLinkedGain)return Status::invalidEntry;
        r.x0=0x7fffff;extended();break;
    case 0x5043f:case 0x50442:
        if(!inLinkedGain)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]+(at==0x5043f?0x26u:0x27u),r.x0);cycles=2;break;
    case 0x50443:
        if(!inLinkedGain||!pop())return Status::invalidEntry;
        break;
    case 0x4fca2:
        if(!inMixer||!push(0x1b4,0x4fca3,3))return Status::invalidEntry;
        break;
    case 0x4fca3:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]-1,transfer(r.a));cycles=2;break;
    case 0x4fca4:
        if(!inMixer)return Status::invalidEntry;
        r.r[2]=0xb2a;extended();break;
    case 0x4fca6: {
        if(!inMixer)return Status::invalidEntry;
        const auto balance=ram.read(mem::Area::y,r.r[4]-1);
        if(!balance)return Status::unavailable;
        r.a=aligned(*balance);cycles=2;break;
    }
    case 0x4fca7:
        if(!inMixer)return Status::invalidEntry;
        break;
    case 0x4fca8: {
        if(!inMixer)return Status::invalidEntry;
        const auto result=rt::testDsp56300Accumulator56({raw56(r.a),sr});
        if(!result)return Status::invalidEntry;
        sr=result->status;r.y0=transfer(r.a);break;
    }
    case 0x4fca9:case 0x4fcaa:case 0x4fcac: {
        if(!inMixer)return Status::invalidEntry;
        const auto x=ram.read(mem::Area::x,r.r[2]),y=ram.read(mem::Area::y,r.r[2]);
        if(!x||!y||(at!=0x4fcac&&!advanceRow(1)))return Status::unavailable;
        if(at==0x4fca9){r.a=aligned(*x);r.b=aligned(*y);}
        else {r.x1=*x;r.x0=*y;}
        break;
    }
    case 0x4fcab:
        if(!inMixer)return Status::invalidEntry;
        if(conditionalLess())next.pc=0x4fcad;
        cycles=4;break;
    case 0x4fcad:
        if(!inMixer||!macA(r.x1,r.y0))return Status::invalidEntry;
        break;
    case 0x4fcae:
        if(!inMixer||!applyB(rt::multiplyDsp56300Fractional24({raw56(r.b),sr},r.y0,r.x0,true)))
            return Status::invalidEntry;
        break;
    case 0x4fcaf:
        if(!inMixer)return Status::invalidEntry;
        r.y1=transfer(r.a);break;
    case 0x4fcb0:
        if(!inMixer)return Status::invalidEntry;
        r.y0=transfer(r.b);break;
    case 0x4fcb1:case 0x4fcc4: {
        if(!inMixer)return Status::invalidEntry;
        const auto gain=ram.read(mem::Area::x,r.r[1]-1);
        if(!gain)return Status::unavailable;
        r.x0=*gain;cycles=2;break;
    }
    case 0x4fcb2:
        if(!inMixer||!mulA())return Status::invalidEntry;
        break;
    case 0x4fcb3:
        if(!inMixer||!applyB(rt::multiplyDsp56300Fractional24({raw56(r.b),sr},r.y0,r.x0,false)))
            return Status::invalidEntry;
        break;
    case 0x4fcb4:case 0x4fcb5:
        if(!inMixer)return Status::invalidEntry;
        put(at==0x4fcb4?mem::Area::x:mem::Area::y,r.r[at==0x4fcb4?1:4],
            transfer(at==0x4fcb4?r.a:r.b));cycles=2;break;
    case 0x4fcbf:
    case 0x4fcb6: {
        if(!inMixer)return Status::invalidEntry;
        const auto subLevel=ram.read(mem::Area::x,r.r[1]+12);
        if(!subLevel)return Status::unavailable;
        r.a=aligned(*subLevel);cycles=2;break;
    }
    case 0x4fcb7:
        if(!inMixer)return Status::invalidEntry;
        next.pc=0x4fcc1;cycles=4;break;
    case 0x4fcb8:case 0x4fcbc:
        if(!inMixer)return Status::invalidEntry;
        break;
    case 0x4fcb9:
        if(!inMixer)return Status::invalidEntry;
        r.x0=0x10000;break;
    case 0x4fcba:
        if(!inMixer||!compare(r.a,aligned(r.x0)))return Status::invalidEntry;
        break;
    case 0x4fcbb:
        if(!inMixer)return Status::invalidEntry;
        if(conditionalGreater())r.a=aligned(r.x0);
        break;
    case 0x4fcbd:
        if(!inMixer)return Status::invalidEntry;
        r.b=r.a;r.x0=0x10000;break;
    case 0x4fcbe:
        if(!inMixer||!applyB(rt::subtractDsp56300Accumulator56({raw56(r.b),sr},raw56(aligned(r.x0)))))
            return Status::invalidEntry;
        break;
    case 0x4fcc0:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]+0xd,transfer(r.b));cycles=2;break;
    case 0x4fcc1:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::x,r.r[1]+12,transfer(r.a));cycles=2;break;
    case 0x4fcc2:
        if(!inMixer||!push(0x238,0x4fcc3,3))return Status::invalidEntry;
        break;
    case 0x238:
        if(!inSustainCurve||!push(0x1b9,0x239,3))return Status::invalidEntry;
        break;
    case 0x239:
        if(!inSustainCurve)return Status::invalidEntry;
        r.y0=transfer(r.a);r.a=aligned(0x46d05);extended();break;
    case 0x23b:
        if(!inSustainCurve||!macA(r.y0,32))return Status::invalidEntry;
        break;
    case 0x23c:
        if(!inSustainCurve||!push(0x1a8,0x23d,3))return Status::invalidEntry;
        break;
    case 0x23d:
        if(!inSustainCurve)return Status::invalidEntry;
        // The parallel accumulator move transfers one saturated 24-bit word.
        r.b=aligned(transfer(r.a));r.a=aligned(r.y0);break;
    case 0x23e:
        if(!inSustainCurve||!applyA(rt::shiftRightDsp56300Accumulator56({raw56(r.a),sr},2)))
            return Status::invalidEntry;
        break;
    case 0x23f:case 0x241:
        if(!inSustainCurve||!applyB(rt::shiftRightDsp56300Accumulator56({raw56(r.b),sr},1)))
            return Status::invalidEntry;
        break;
    case 0x240:case 0x242:
        if(!inSustainCurve||!applyA(rt::addDsp56300Accumulator56({raw56(r.a),sr},raw56(r.b))))
            return Status::invalidEntry;
        break;
    case 0x243:
        if(!inSustainCurve||!pop())return Status::invalidEntry;
        break;
    case 0x4fcc3:
        if(!inMixer)return Status::invalidEntry;
        r.y0=transfer(r.a);break;
    case 0x4fcc5:
        if(!inMixer||!applyA(rt::multiplyDsp56300Fractional24({raw56(r.a),sr},r.y0,r.x0,false)))
            return Status::invalidEntry;
        break;
    case 0x4fcc6: {
        if(!inMixer)return Status::invalidEntry;
        const auto subShape=ram.read(mem::Area::y,r.r[4]+13);
        if(!subShape)return Status::unavailable;
        r.b=aligned(*subShape);cycles=2;break;
    }
    case 0x4fcc7:
        if(!inMixer||!testB())return Status::invalidEntry;
        break;
    case 0x4fcc8:
        if(!inMixer)return Status::invalidEntry;
        if(!(sr&4u))next.pc=0x4fcca;
        cycles=4;break;
    case 0x4fcc9:
        if(!inMixer||!applyA(rt::shiftLeftDsp56300Accumulator56({raw56(r.a),sr},2)))
            return Status::invalidEntry;
        break;
    case 0x4fcca:
        if(!inMixer||!shiftA())return Status::invalidEntry;
        r.x0=1;extended();break;
    case 0x4fccc:
        if(!inMixer||!applyA(rt::addDsp56300Accumulator56({raw56(r.a),sr},raw56(aligned(r.x0)))))
            return Status::invalidEntry;
        break;
    case 0x4fccd:
        if(!inMixer)return Status::invalidEntry;
        r.x0=mem::Word(r.r[1]);break;
    case 0x4fcce:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::y,r.r[4]+12,transfer(r.a));cycles=2;break;
    case 0x4fccf: {
        if(!inMixer)return Status::invalidEntry;
        r.y1=transfer(r.a);
        const auto carry=sr&1u;
        if(!applyA(rt::subtractDsp56300Accumulator56({0,sr},raw56(r.a))))return Status::invalidEntry;
        sr=(sr&~1u)|carry;break;
    }
    case 0x4fcd0:
        if(!inMixer)return Status::invalidEntry;
        r.r[2]=0x7c;extended();break;
    case 0x4fcd2:
        if(!inMixer)return Status::invalidEntry;
        r.r[0]=0x73;break;
    case 0x4fcd3:
        if(!inMixer)return Status::invalidEntry;
        r.y0=transfer(r.a);break;
    case 0x4fcd4:
        if(!inMixer)return Status::invalidEntry;
        r.n[2]=0x32;break;
    case 0x4fcd5:
        if(!inMixer)return Status::invalidEntry;
        r.n[0]=r.n[2];break;
    case 0x4fcd6: {
        if(!inMixer)return Status::invalidEntry;
        const auto voiceCount=ram.read(mem::Area::x,0x49236);
        if(!voiceCount)return Status::unavailable;
        r.a=aligned(*voiceCount);extended();break;
    }
    case voiceUpdateLoop: {
        if(!inMixer||context.voiceUpdates)return Status::invalidEntry;
        const auto count=unsigned(transfer(r.a))&0xffffffu;
        if(!count||count>canonical_cold_prototype::voices)return Status::unavailable;
        stack::detail::push(next.stack,context.inheritedLA);
        stack::detail::push(next.stack,voiceUpdateBegin);
        updated.voiceUpdates=count;
        updated.voiceUpdateStatus=sr;
        updated.voiceUpdateCaller=*cursor.callSavedStatus;
        next.callSavedStatus=sr;
        sr=(sr&~stack::detail::loopFlags)|stack::detail::countedLoop;
        next.pc=voiceUpdateBegin;cycles=5;break;
    }
    case voiceUpdateBegin:case 0x4fcdd: {
        if(!inVoiceUpdate)return Status::invalidEntry;
        const auto value=at==voiceUpdateBegin?ram.read(mem::Area::x,r.r[2]):ram.read(mem::Area::y,r.r[0]);
        if(!value)return Status::unavailable;
        r.a=aligned(*value);break;
    }
    case 0x4fcdb:
        if(!inVoiceUpdate||!compare(r.a,aligned(r.x0)))return Status::invalidEntry;
        break;
    case 0x4fcdc:
        if(!inVoiceUpdate)return Status::invalidEntry;
        if(!(sr&4u))next.pc=0x4fce3;
        cycles=4;break;
    case 0x4fcde: {
        if(!inVoiceUpdate)return Status::invalidEntry;
        const auto flags=rt::testDsp56300Accumulator56({raw56(r.a),sr});
        if(!flags)return Status::invalidEntry;
        sr=flags->status;break;
    }
    case 0x4fcdf:case 0x4fce0:
        if(!inVoiceUpdate)return Status::invalidEntry;
        if(conditionalLess()==(at==0x4fce0))r.a=aligned(at==0x4fce0?r.y0:r.y1);
        break;
    case 0x4fce1:
        if(!inVoiceUpdate)return Status::invalidEntry;
        break;
    case 0x4fce2:
        if(!inVoiceUpdate)return Status::invalidEntry;
        put(mem::Area::y,r.r[0],transfer(r.a));break;
    case 0x4fce3:case voiceUpdateLast: {
        if(!inVoiceUpdate)return Status::invalidEntry;
        const auto reg=at==0x4fce3?0u:2u;
        const auto delta=int(dsp_lab::sign_extend(r.n[reg],24));
        const auto address=rt::advanceDsp56300Address24(r.r[reg],delta,r.m[reg],rt::AddressDirection::add);
        if(!address)return Status::invalidEntry;
        r.r[reg]=*address;
        if(at==voiceUpdateLast){
            if(--updated.voiceUpdates)next.pc=voiceUpdateBegin;
            else{
                sr=(sr&~stack::detail::loopFlags)|(context.voiceUpdateStatus&stack::detail::loopFlags);
                next.callSavedStatus=context.voiceUpdateCaller;
                stack::detail::pop(next.stack);
                stack::detail::pop(next.stack);
            }
        }
        break;
    }
    case 0x4fce5: {
        if(!inMixer)return Status::invalidEntry;
        const auto current=ram.read(mem::Area::x,0x55fe4);
        if(!current)return Status::unavailable;
        r.a=aligned(*current);extended();break;
    }
    case 0x4fce7:
        if(!inMixer||!applyA(rt::addDsp56300Accumulator56({raw56(r.a),sr},raw56(aligned(0x201)))))
            return Status::invalidEntry;
        extended(2);break;
    case 0x4fce9:
        if(!inMixer)return Status::invalidEntry;
        break;
    case 0x4fcea:
        if(!inMixer)return Status::invalidEntry;
        put(mem::Area::x,0x55fe4,transfer(r.a));extended();break;
    case 0x4fcec:
        if(!inMixer||!pop())return Status::invalidEntry;
        break;
    case 0x4fe8d:
        if(!inNoiseControl||!push(0x238,0x4fe8e,3))return Status::invalidEntry;
        break;
    case 0x4fe8e:
        if(!inNoiseControl||!applyA(rt::shiftRightDsp56300Accumulator56({raw56(r.a),sr},3)))
            return Status::invalidEntry;
        break;
    case 0x4fe8f:
        if(!inNoiseControl)return Status::invalidEntry;
        break;
    case 0x4fe90:case 0x4fe92:
        if(!inNoiseControl)return Status::invalidEntry;
        put(at==0x4fe90?mem::Area::x:mem::Area::y,r.r[at==0x4fe90?1:4]+0x13,transfer(r.a));
        cycles=2;break;
    case 0x4fe91:case 0x4fe93:
        if(!inNoiseControl||!pop())return Status::invalidEntry;
        break;
    default:return Status::unavailable;
    }
    if(!role::detail::advance(next.cpu.counters,1,cycles))return Status::clockOverflow;
    if(store&&ram.write(store->area,store->address,store->value)!=mem::Status::applied)
        return Status::portRejected;
    cursor=next;
    context=updated;
    return Status::applied;
}
} // namespace virion::ti2::canonical_cold_receiver_catalog
