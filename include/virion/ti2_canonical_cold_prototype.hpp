#pragma once

#include "ti2_canonical_cold_catalog_entry.hpp"

namespace virion::ti2::canonical_cold_prototype {
namespace mem=canonical_memory;
namespace role=canonical_cold_role;
namespace stack=canonical_cold_x_tail;
using canonical_cold_x_serial::Cursor;
using canonical_cold_x_serial::Status;

inline constexpr unsigned entry=canonical_cold_catalog_entry::catalogEntry,terminal=0x52f36;
inline constexpr unsigned firstCall=0x52f35,lastCall=0x52f44;
inline constexpr unsigned voiceBase=0x50,voiceWords=50,scalarBase=0x45c80,scalarWords=59,voices=55;

struct LoopShape {unsigned control,begin,end,count,depth;};
inline constexpr std::array<LoopShape,5> loops{{
    {0x52f49,0x52f4b,0x52f53,voiceWords,0},
    {0x52f4d,0x52f4f,0x52f50,voices-1,1},
    {0x52f57,0x52f59,0x52f61,scalarWords,0},
    {0x52f5b,0x52f5d,0x52f5e,voices-1,1},
    {0x52f66,0x52f68,0x52f6e,voices,0}
}};

struct ActiveLoop {
    unsigned index=0,remaining=0,savedStatus=0,savedStackStatus=0;
};
struct Context {
    unsigned inheritedLA=0,inheritedLC=0,depth=0;
    std::array<ActiveLoop,2> active{};
    std::optional<unsigned> catalogSavedStatus;
    unsigned loopAddress()const noexcept {return depth?loops[active[depth-1].index].end-1:inheritedLA;}
    unsigned loopCount()const noexcept {return depth?active[depth-1].remaining:inheritedLC;}
};
inline bool beginsOuterLoop(unsigned pc)noexcept {
    return pc==loops[0].control||pc==loops[2].control||pc==loops[4].control;
}

// P52F46 copies the live prototype words and links the resulting voice
// banks. One admitted operation can publish an X/Y pair atomically. The
// separate retained DO levels leave the board free to service real IRQs
// at any ordinary boundary without collapsing either copy loop.
inline Status step(Cursor& cursor,Context& context,mem::Owner& ram,bool ordinaryAdmitted)noexcept {
    if(!canonical_cold_serial_call::entered(cursor)||!cursor.callSavedStatus||
       *cursor.callSavedStatus>0xffffffu||context.catalogSavedStatus.value_or(0)>0xffffffu||
       context.depth>context.active.size()||context.inheritedLA>0xffffffu||context.inheritedLC>0xffffffu)
        return Status::invalidEntry;
    for(unsigned i=0;i<context.depth;++i){
        const auto& loop=context.active[i];
        if(loop.index>=loops.size()||loops[loop.index].depth!=i||!loop.remaining||
           loop.remaining>loops[loop.index].count||loop.savedStatus>0xffffffu||loop.savedStackStatus>0xffffffu)
            return Status::invalidEntry;
    }
    const auto at=cursor.pc;
    const bool inCaller=at==entry||at==firstCall||at==lastCall;
    const unsigned frame=2*context.depth;
    if(inCaller){
        if(context.depth||context.catalogSavedStatus||cursor.stack.size!=2||
           cursor.stack.top[0]!=0x4f110||cursor.stack.top[1]!=0x51ffe)
            return Status::invalidEntry;
    }else if(!context.catalogSavedStatus||cursor.stack.size!=frame+3||
             (cursor.stack.top[frame]!=terminal&&cursor.stack.top[frame]!=canonical_cold_catalog_entry::catalogReturn)||
             cursor.stack.top[frame+1]!=0x4f110||
             cursor.stack.top[frame+2]!=0x51ffe||at<0x52f46||at>0x52f6e)
        return Status::invalidEntry;
    if(!ordinaryAdmitted)return Status::unavailable;

    auto next=cursor;
    auto updated=context;
    auto& r=next.cpu.registers;
    auto& sr=next.cpu.status;
    unsigned cycles=1;
    next.pc=at+1;
    std::optional<unsigned> startLoop;
    dsp_lab::runtime::FixedWriteJournal<mem::Word,unsigned,2> stores;
    const auto stage=[&](mem::Area area,unsigned target,mem::Word word){
        const auto key=mem::Owner::key(area,target);
        return key&&stores.stage(*key,word);
    };
    const auto move=[&](unsigned reg,unsigned count){
        using namespace dsp_lab::runtime;
        return advanceDsp56300Address24(r.r[reg],int(count),r.m[reg],AddressDirection::add);
    };
    const auto linear=r.m[0]==0xffffffu&&r.m[1]==0xffffffu&&r.m[2]==0xffffffu;
    if(!linear)return Status::invalidEntry;
    if(context.depth){
        const auto& shape=loops[context.active[context.depth-1].index];
        if(at<shape.begin||at>=shape.end||cursor.stack.top[0]!=shape.begin||
           !(sr&stack::detail::countedLoop))return Status::invalidEntry;
    }

    switch(at){
    case entry:break;
    case firstCall:case lastCall:
        updated.catalogSavedStatus=cursor.callSavedStatus;
        stack::detail::push(next.stack,at+1);
        next.callSavedStatus=sr;
        next.pc=0x52f46;cycles=4;break;
    case 0x52f46:r.r[1]=voiceBase;break;
    case 0x52f47:r.n[1]=voiceWords;break;
    case 0x52f48:r.n[0]=r.n[1];break;
    case 0x52f49:startLoop=0;break;
    case 0x52f4b:case 0x52f59: {
        const auto target=move(1,r.n[1]);
        if(!target)return Status::invalidEntry;
        r.r[0]=*target;cycles=3;break;
    }
    case 0x52f4c:case 0x52f5a: {
        const bool packed=at==0x52f4c;
        const auto value=ram.read(mem::Area::x,r.r[1]);
        if(!value)return Status::unavailable;
        if(packed){
            const auto other=ram.read(mem::Area::y,r.r[1]);
            if(!other)return Status::unavailable;
            r.x1=*value;r.x0=*other;
        }else r.x0=*value;
        const auto target=move(1,1);
        if(!target)return Status::invalidEntry;
        r.r[1]=*target;break;
    }
    case 0x52f4d:startLoop=1;break;
    case 0x52f5b:startLoop=3;break;
    case 0x52f4f:
    case 0x52f5d: {
        const bool packed=at==0x52f4f;
        if(!stage(mem::Area::x,r.r[0],packed?r.x1:r.x0)||
           (packed&&!stage(mem::Area::y,r.r[0],r.x0)))return Status::portRejected;
        const auto target=move(0,r.n[0]);
        if(!target)return Status::invalidEntry;
        r.r[0]=*target;cycles=2;break;
    }
    case 0x52f50:case 0x52f51:case 0x52f52:case 0x52f5e:case 0x52f5f:case 0x52f60:break;
    case 0x52f53:r.r[1]=scalarBase;next.pc=0x52f55;cycles=3;break;
    case 0x52f55:r.n[1]=scalarWords;break;
    case 0x52f56:r.n[0]=r.n[1];break;
    case 0x52f57:startLoop=2;break;
    case 0x52f61:r.r[0]=voiceBase;break;
    case 0x52f62:r.n[0]=voiceWords;break;
    case 0x52f63:r.r[2]=scalarBase;next.pc=0x52f65;cycles=3;break;
    case 0x52f65:r.n[2]=scalarWords;break;
    case 0x52f66:startLoop=4;break;
    case 0x52f68:case 0x52f6a: {
        const bool linkVoice=at==0x52f68;
        const auto base=linkVoice?r.r[0]:r.r[2];
        const auto pointer=linkVoice?r.r[2]:r.r[0];
        if(!stage(mem::Area::x,base+(linkVoice?0x2b:0x32),mem::Word(pointer)))return Status::portRejected;
        next.pc=at+2;cycles=3;break;
    }
    case 0x52f6c:case 0x52f6d: {
        const unsigned reg=at==0x52f6c?0u:2u;
        const auto target=move(reg,r.n[reg]);
        if(!target)return Status::invalidEntry;
        r.r[reg]=*target;break;
    }
    case 0x52f6e:
        if(context.depth)return Status::invalidEntry;
        next.pc=next.stack.top[0];
        stack::detail::pop(next.stack);
        next.callSavedStatus=updated.catalogSavedStatus;
        updated.catalogSavedStatus.reset();
        cycles=3;break;
    default:return Status::invalidEntry;
    }

    if(startLoop){
        const auto& shape=loops[*startLoop];
        if(context.depth!=shape.depth)return Status::invalidEntry;
        stack::detail::push(next.stack,context.loopAddress());
        stack::detail::push(next.stack,shape.begin);
        updated.active[updated.depth++]={*startLoop,shape.count,sr,*cursor.callSavedStatus};
        next.callSavedStatus=sr;
        sr=(sr&~stack::detail::loopFlags)|stack::detail::countedLoop;
        next.pc=shape.begin;cycles=5;
    }else if(context.depth&&at==context.loopAddress()){
        auto& active=updated.active[updated.depth-1];
        if(--active.remaining)next.pc=next.stack.top[0];
        else{
            sr=(sr&~stack::detail::loopFlags)|(active.savedStatus&stack::detail::loopFlags);
            next.callSavedStatus=active.savedStackStatus;
            stack::detail::pop(next.stack);
            stack::detail::pop(next.stack);
            --updated.depth;
        }
    }
    if(!role::detail::advance(next.cpu.counters,1,cycles))return Status::clockOverflow;
    if(stores.size()&&ram.publish(stores)!=mem::Status::applied)return Status::portRejected;
    cursor=next;
    context=updated;
    return Status::applied;
}
} // namespace virion::ti2::canonical_cold_prototype
