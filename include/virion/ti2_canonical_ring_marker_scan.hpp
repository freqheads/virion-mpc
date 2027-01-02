#pragma once

#include "ti2_canonical_cold_x_tail.hpp"
#include "ti2_canonical_tempo_frame.hpp"

namespace virion::ti2::canonical_ring_marker_scan {
namespace counted=canonical_cold_x_tail;
namespace tempo=canonical_tempo_frame;
using tempo::Space;
using tempo::Word;

inline constexpr unsigned entry=0x53e91, terminal=0x53846;
inline constexpr unsigned firstSlot=0x4a00b, slotStride=16, slotCount=512;

struct Cursor {
    tempo::Registers registers;
    tempo::Counters counters;
    tempo::ReturnStack returns;
    counted::Loop loop;
    unsigned status=0;
    unsigned pc=entry;
    std::optional<unsigned> callStatus;
    unsigned iterations=0;
    bool found=false;
};

enum class Status {applied,complete,eventBoundary,invalidContext,missingWord,capacity,clockOverflow};

// One ring-marker search retirement after admission by the original board
// timeline. The counted-loop stack comes from the same representation used
// by the cold scheduled loops, so both LA/LC and SR_LF survive an IRQ.
template<class Read,class Writes>
Status step(Cursor& cursor,const Read& read,Writes& writes,bool ordinaryAdmitted) noexcept {
    using namespace tempo::detail;
    if(!ordinaryAdmitted)return Status::eventBoundary;
    auto next=cursor;
    auto& r=next.registers;
    auto& sr=next.status;
    auto& stack=next.returns;
    const auto& loop=cursor.loop;
    if(!cursor.counters.prepared||sr>0xffffffu||(sr&0x326c00u)||!stack.valid()||
       loop.address>0xffffffu||loop.count>0xffffffu||next.iterations>slotCount)
        return Status::invalidContext;
    if(cursor.pc==terminal)return Status::complete;

    const unsigned offset=loop.saved?2:0;
    if(!next.callStatus||*next.callStatus>0xffffffu||stack.size<=offset||stack.top[offset]!=terminal)
        return Status::invalidContext;
    unsigned cycles=1;
    std::optional<std::pair<unsigned,Word>> store;
    Status error=Status::applied;
    const auto get=[&](Space space,unsigned address){
        const auto key=canonical_bus::key(space,address);
        if(!key){error=Status::invalidContext;return Word(0);}
        const auto staged=writes.latest(*key);
        const auto result=staged?staged:read(space,address);
        if(!result||!wave_cache::word(*result)){error=Status::missingWord;return Word(0);}
        return *result;
    };
    const auto put=[&](Space space,unsigned address,Word value){
        const auto key=canonical_bus::key(space,address);
        if(!key){error=Status::invalidContext;return;}
        store={{*key,value}};
    };
    const auto arithmetic=[&](tempo::I& target,std::optional<dsp::Dsp56300Accumulator56> result){
        if(!result){error=Status::invalidContext;return;}
        target=wrap(tempo::I(result->accumulator));
        sr=result->status;
    };
    const auto subtract=[&](tempo::I& target,tempo::I value){
        arithmetic(target,dsp::subtractDsp56300Accumulator56({raw56(target),sr},raw56(value)));
    };
    const auto compare=[&](tempo::I target,tempo::I value){subtract(target,value);};
    const auto transfer=[&](tempo::I value){
        const auto conditions=dsp::classifyDsp56300Accumulator56(raw56(value),dsp::Dsp56300Scaling::none);
        if(conditions->extension)sr|=0x40u;
        return wave_cache::transfer(value);
    };
    const auto restoreLoop=[&](){
        sr=(sr&~counted::detail::loopFlags)|(loop.saved->status&counted::detail::loopFlags);
        pop(stack);
        next.loop={stack.top[0],loop.saved->count,{}};
        pop(stack);
    };

    constexpr unsigned loopHead=0x53e93, loopTail=0x53e98;
    const bool withinLoop=cursor.pc>=loopHead&&cursor.pc<=loopTail&&cursor.pc!=0x53e97;
    if(withinLoop&&(!loop.saved||loop.address!=loopTail||!loop.count||loop.count>slotCount||
                    stack.top[0]!=loopHead||!(sr&counted::detail::countedLoop)))
        return Status::invalidContext;
    if(!withinLoop&&loop.saved)return Status::invalidContext;

    next.pc=cursor.pc+1;
    switch(cursor.pc){
    case entry:
        if(stack.size>61||r.r[0]!=firstSlot||r.n[0]!=slotStride||next.iterations||next.found)
            return Status::invalidContext;
        push(stack,loop.address);
        push(stack,loopHead);
        next.loop={loopTail,slotCount,counted::SavedLoop{sr,loop.count}};
        sr=(sr&~counted::detail::loopFlags)|counted::detail::countedLoop;
        next.pc=loopHead;cycles=5;
        break;
    case loopHead:
        r.a=aligned(get(Space::y,r.r[0]));
        break;
    case 0x53e94:
        if(next.iterations==slotCount)return Status::invalidContext;
        compare(r.a,aligned(r.x1));++next.iterations;
        break;
    case 0x53e95:
        if(!(sr&4u))next.pc=loopTail;
        cycles=4;break;
    case 0x53e96:
        next.found=true;restoreLoop();break;
    case 0x53e97:
        if(!next.found)return Status::invalidContext;
        next.pc=0x53e9a;cycles=4;break;
    case loopTail: {
        const auto moved=dsp::advanceDsp56300Address24(r.r[0],raw(r.n[0]),r.m[0],dsp::AddressDirection::add);
        if(!moved)return Status::invalidContext;
        r.r[0]=*moved;
        if(loop.count==1)restoreLoop();
        else{--next.loop.count;next.pc=loopHead;}
        break;
    }
    case 0x53e99:
    case 0x53eb1:
        next.pc=stack.top[0];pop(stack);next.callStatus.reset();cycles=3;break;
    case 0x53e9a:
        if(!next.found)return Status::invalidContext;
        r.a=aligned(raw(r.r[0]));r.b=0;sr=(sr&~0x2au)|0x14u;break;
    case 0x53e9b: subtract(r.a,aligned(r.y1));break;
    case 0x53e9c: put(Space::x,r.r[0],transfer(r.b));break;
    case 0x53e9d: sr|=0x300u;cycles=3;break;
    case 0x53e9e: r.b=aligned(raw(r.r[7]));break;
    case 0x53e9f: subtract(r.b,r.a);r.x1=0x4a000;next.pc+=1;cycles=3;break;
    case 0x53ea1: compare(r.b,aligned(r.x1));r.x0=0x2000;next.pc+=1;cycles=3;break;
    case 0x53ea3: if(less(sr))r.b=wrap(r.b+aligned(r.x0));break;
    case 0x53ea4: break;
    case 0x53ea5: r.r[7]=bits(transfer(r.b));break;
    case 0x53ea6: r.b=aligned(get(Space::x,0x17));break;
    case 0x53ea7: subtract(r.b,r.a);break;
    case 0x53ea8: compare(r.b,aligned(r.x1));break;
    case 0x53ea9: if(less(sr))r.b=wrap(r.b+aligned(r.x0));break;
    case 0x53eaa: break;
    case 0x53eab: put(Space::x,0x17,transfer(r.b));cycles=2;break;
    case 0x53eac: sr&=~0x300u;cycles=3;break;
    case 0x53ead: r.x1=raw(0xedc987);next.pc+=1;cycles=3;break;
    case 0x53eaf: put(Space::y,firstSlot,r.x1);next.pc+=1;cycles=3;break;
    default:return Status::invalidContext;
    }
    if(error!=Status::applied)return error;
    if(!canonical_cold_role::detail::advance(next.counters,1,cycles))return Status::clockOverflow;
    if(store&&!writes.stage(store->first,store->second))return Status::capacity;
    cursor=next;
    return cursor.pc==terminal?Status::complete:Status::applied;
}
}
