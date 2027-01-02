#pragma once

#include "ti2_canonical_cold_part_defaults.hpp"

namespace virion::ti2::canonical_cold_catalog_entry {
namespace mem=canonical_memory;
namespace role=canonical_cold_role;
namespace stack=canonical_cold_x_tail;
using canonical_cold_x_serial::Cursor;
using canonical_cold_x_serial::Status;

inline constexpr unsigned entry=canonical_cold_part_defaults::terminal;
inline constexpr unsigned secondCall=0x4f109,catalogPointerRead=0x4f10b;
inline constexpr unsigned catalogEntry=0x52f34,afterCatalog=0x4f110;
inline constexpr unsigned catalogReturn=0x52f45;
inline constexpr unsigned catalogPointer=0x55fd7;

// P50BAC and P5147E complete the cold control defaults. The P52F34
// owner receives the real outer dispatcher frame and its own return frame
// when there is no retained catalog. The nonzero pointer takes the branch
// fallthrough with the earlier frame intact.
inline Status step(Cursor& cursor,std::optional<unsigned>& outerSavedStatus,mem::Owner& ram,
                   bool ordinaryAdmitted)noexcept {
    if(!canonical_cold_serial_call::entered(cursor)||!cursor.callSavedStatus||
       *cursor.callSavedStatus>0xffffffu||outerSavedStatus.value_or(0)>0xffffffu)
        return Status::invalidEntry;
    const auto at=cursor.pc;
    const bool dispatcher=at==entry||at==secondCall||at==catalogPointerRead||at==0x4f10d||at==0x4f10e;
    const unsigned returnedTo=at>=0x50bac&&at<=0x50bb0?secondCall:catalogPointerRead;
    if(dispatcher){
        if(outerSavedStatus||cursor.stack.size!=1||cursor.stack.top[0]!=0x51ffe)
            return Status::invalidEntry;
    }else if(!outerSavedStatus||cursor.stack.size!=2||cursor.stack.top[0]!=returnedTo||
             cursor.stack.top[1]!=0x51ffe)
        return Status::invalidEntry;
    if(!ordinaryAdmitted)return Status::unavailable;

    auto next=cursor;
    auto nextSaved=outerSavedStatus;
    auto& r=next.cpu.registers;
    auto& sr=next.cpu.status;
    const auto& words=boot_ram::lateControlDefaultStores;
    const mem::Seed* store=nullptr;
    next.pc=at+1;
    unsigned cycles=1;
    const auto longMove=[&]{next.pc=at+2;cycles=3;};
    const auto publish=[&](unsigned index){store=&words[index];longMove();};
    constexpr auto unit=canonical_cold_part_address::unit;

    switch(at){
    case entry:
    case secondCall:
        nextSaved=cursor.callSavedStatus;
        stack::detail::push(next.stack,at==entry?secondCall:catalogPointerRead);
        next.callSavedStatus=sr;
        next.pc=at==entry?0x50bac:0x5147e;
        cycles=4;break;
    case 0x50bac:r.x0=words[0].value;longMove();break;
    case 0x50bae:publish(0);break;
    case 0x5147e:r.x0=words[1].value;break;
    case 0x5147f:case 0x51481:case 0x51483:case 0x51485:case 0x51487:case 0x51489:
        publish(1+(at-0x5147f)/2);break;
    case 0x50bb0:
    case 0x5148b:
        stack::detail::pop(next.stack);
        next.callSavedStatus=nextSaved;
        nextSaved.reset();
        next.pc=returnedTo;cycles=3;break;
    case catalogPointerRead: {
        const auto pointer=ram.read(mem::Area::y,catalogPointer);
        if(!pointer)return Status::unavailable;
        if(*pointer<0||unsigned(*pointer)>=mem::Owner::end)return Status::invalidEntry;
        r.a=*pointer*unit;longMove();break;
    }
    case 0x4f10d:
        if(r.a<0||r.a>=mem::Owner::end*unit||r.a%unit)return Status::invalidEntry;
        sr=(sr&~0x3eu)|(r.a?0x10u:0x14u);
        break;
    case 0x4f10e:
        if(bool(sr&4u)!=(r.a==0))return Status::invalidEntry;
        next.pc=afterCatalog;cycles=4;
        if(!r.a){
            nextSaved=cursor.callSavedStatus;
            stack::detail::push(next.stack,afterCatalog);
            next.callSavedStatus=sr;
            next.pc=catalogEntry;
        }
        break;
    default:return Status::invalidEntry;
    }

    if(!role::detail::advance(next.cpu.counters,1,cycles))return Status::clockOverflow;
    if(store&&ram.write(store->area,store->address,r.x0)!=mem::Status::applied)
        return Status::portRejected;
    cursor=next;
    outerSavedStatus=nextSaved;
    return Status::applied;
}

// The final prototype leaves the catalog's return frame intact. Return to
// the cold dispatcher with the older frame's own saved status word.
inline Status returnFromCatalog(Cursor& cursor,std::optional<unsigned>& outerSavedStatus,
                                bool ordinaryAdmitted) noexcept {
    if(!canonical_cold_serial_call::entered(cursor)||cursor.pc!=catalogReturn||
       cursor.stack.size!=2||cursor.stack.top[0]!=afterCatalog||cursor.stack.top[1]!=0x51ffe||
       !outerSavedStatus||*outerSavedStatus>0xffffffu)
        return Status::invalidEntry;
    if(!ordinaryAdmitted)return Status::unavailable;
    auto next=cursor;
    if(!role::detail::advance(next.cpu.counters,1,3))return Status::clockOverflow;
    stack::detail::pop(next.stack);
    next.callSavedStatus=outerSavedStatus;
    next.pc=afterCatalog;
    cursor=next;
    outerSavedStatus.reset();
    return Status::applied;
}
} // namespace virion::ti2::canonical_cold_catalog_entry
