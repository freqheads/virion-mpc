#include <virion/ti2_canonical_source_clock_frame.hpp>
#include <virion/ti2_canonical_retained_midi_queue.hpp>
#include <virion/ti2_canonical_tempo_frame.hpp>
#include "allocation_probe.hpp"

#include <cassert>
#include <iostream>
#include <map>
#include <memory>

namespace frame=virion::ti2::canonical_source_clock_frame;
namespace v=virion::ti2;

static bool same(const frame::Registers& a,const frame::Registers& b){
    return a.r==b.r&&a.m==b.m&&a.n==b.n&&a.x0==b.x0&&a.x1==b.x1&&
           a.y0==b.y0&&a.y1==b.y1&&a.a==b.a&&a.b==b.b;
}

static void checkTempoRetirement(){
    namespace tempo=v::canonical_tempo_frame;
    using Status=tempo::Status;
    using Writes=dsp_lab::runtime::FixedWriteJournal<int,unsigned,1>;
    const auto read=[](tempo::Space space,unsigned at)->std::optional<int>{
        if(space==tempo::Space::y&&at==0x16)return 1;
        return {};
    };
    Writes writes;
    tempo::Cursor cursor;
    cursor.counters={100,200,true,false};
    cursor.status=0x15;
    cursor.returns.size=1;
    cursor.returns.top[0]=0x1ef2;
    assert(tempo::step(cursor,read,writes,true)==Status::applied);
    assert(cursor.pc==0x53105&&cursor.returns.top[0]==0x53844&&cursor.outerStatus==0x15);
    assert(tempo::step(cursor,read,writes,true)==Status::applied);
    assert(cursor.pc==0x53ed0&&cursor.returns.top[0]==0x53107&&cursor.tempoStatus==0x15);
    assert(tempo::step(cursor,read,writes,true)==Status::missingWord);
    assert(cursor.pc==0x53ed0&&cursor.counters.instructions==102&&cursor.counters.cycles==208);

    // Captured divide entry. A masked/unserviced board boundary leaves the
    // complete group unretired, and a deadline within the group is seen at
    // the following NOP rather than a hypothetical intermediate DIV step.
    cursor.pc=0x53f32;
    cursor.registers.a=0x8000000000;
    cursor.counters={158,325,true,false};
    cursor.status=0x10;
    const auto before=cursor;
    assert(tempo::step(cursor,read,writes,false)==Status::eventBoundary);
    assert(cursor.pc==before.pc&&cursor.counters.instructions==158&&same(cursor.registers,before.registers));
    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    const auto repeat=tempo::step(cursor,read,writes,true);
    allocation_probe::trackAllocations=false;
    assert(repeat==Status::applied&&!allocation_probe::allocations);
    assert(cursor.pc==0x53f34&&cursor.counters.instructions==183&&cursor.counters.cycles==354&&
           cursor.registers.a==0x7fff7f&&cursor.status==0x51);
    assert(tempo::step(cursor,read,writes,false)==Status::eventBoundary);
    assert(tempo::step(cursor,read,writes,true)==Status::applied&&cursor.pc==0x53f35);
    assert(writes.stage(1,7));
    assert(tempo::step(cursor,read,writes,true)==Status::capacity);
    assert(cursor.pc==0x53f35&&cursor.counters.instructions==184&&writes.latest(1)==7);
    writes.clear();
    assert(tempo::step(cursor,read,writes,true)==Status::applied&&cursor.pc==0x53f37);
    assert(writes.latest(v::wave_cache::key(tempo::Space::y,0x53ec4))==0x7fff7f);
    assert(tempo::step(cursor,read,writes,true)==Status::complete);
    assert(cursor.returns.size==2&&cursor.returns.top[0]==0x53844&&cursor.outerStatus==0x15&&
           !cursor.tempoStatus&&cursor.counters.instructions==186&&cursor.counters.cycles==361);

    // The dual-space transport phase store either retires both words or
    // neither. A short journal and a deferred peripheral cut must leave the
    // exact retry state, even though this instruction also tests B.
    cursor.pc=0x53156;
    cursor.tempoStatus=cursor.status;
    cursor.returns.size=3;
    cursor.returns.top[0]=0x5310d;
    cursor.returns.top[1]=0x53844;
    cursor.returns.top[2]=0x1ef2;
    cursor.registers.a=3*0x1000000LL;
    cursor.registers.b=-0x1000000LL;
    const auto phase=cursor;
    writes.clear();
    assert(tempo::step(cursor,read,writes,false,tempo::End::clock)==Status::eventBoundary);
    assert(tempo::step(cursor,read,writes,true,tempo::End::clock)==Status::capacity);
    assert(!writes.size()&&cursor.pc==phase.pc&&cursor.status==phase.status&&
           cursor.counters.instructions==phase.counters.instructions&&same(cursor.registers,phase.registers));
    dsp_lab::runtime::FixedWriteJournal<int,unsigned,2> phaseWrites;
    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    const auto phaseStore=tempo::step(cursor,read,phaseWrites,true,tempo::End::clock);
    allocation_probe::trackAllocations=false;
    assert(phaseStore==Status::applied&&!allocation_probe::allocations);
    assert(cursor.pc==0x53158&&cursor.counters.instructions==phase.counters.instructions+1&&
           cursor.counters.cycles==phase.counters.cycles+2&&phaseWrites.size()==2&&
           phaseWrites.latest(v::wave_cache::key(tempo::Space::x,0xb57))==3&&
           phaseWrites.latest(v::wave_cache::key(tempo::Space::y,0xb57))==-1);
}

static void checkPopulatedShortReceive(){
    namespace queue=v::canonical_retained_midi_queue;
    using Status=queue::Status;
    dsp_lab::runtime::FixedWriteJournal<int,unsigned,32> writes;
    const std::map<unsigned,int> state{
        {0x25,0x82},{0x26,0xff},{0xff,-0x6e0001},{0x80,60<<16},{0x81,100<<16},
        {0x482c2,0x522be},{0x482c9,0},{0x482c8,0x1234},
        {0x5586a,0},{0x482be,1},{0x55866,0},
        {0x482c0,0x101},{0x48157,0},{0x54f9f,0x53337}
    };
    const auto read=[&](queue::Space area,unsigned at)->std::optional<int> {
        if(area==queue::Space::y&&at==0x16)return 1;
        if(area!=queue::Space::x)return {};
        const auto found=state.find(at);
        return found==state.end()?std::nullopt:std::optional<int>(found->second);
    };
    queue::Cursor cursor;
    cursor.pc=queue::panelTerminal;
    cursor.counters={100,200,true,false};
    cursor.status=0x391;
    cursor.registers.m.fill(0xffffff);
    for(unsigned i=0;i<24 && cursor.pc!=queue::shortByteEntry;++i)
        assert(queue::step(cursor,read,writes,true)==Status::applied);
    assert(cursor.pc==queue::shortByteEntry && cursor.registers.y0==-0x6f0000);
    assert(cursor.registers.m[0]==0xffffff && cursor.returns.size==2);
    assert(cursor.returns.top[0]==queue::shortByteReturn && cursor.returns.top[1]==queue::receiveTerminal);
    assert(writes.size()==2 && writes.latest(0x482c8)==0 && writes.latest(0x26)==0x80);
    const auto before=cursor.counters;
    assert(queue::step(cursor,read,writes,false)==Status::eventBoundary);
    assert(cursor.counters.instructions==before.instructions && cursor.counters.cycles==before.cycles && writes.size()==2);
    for(unsigned i=0;i<4;++i)
        assert(queue::step(cursor,read,writes,true)==Status::applied);
    assert(cursor.pc==queue::shortImmediateEntry && writes.size()==2);
    const auto missing=[](queue::Space,unsigned)->std::optional<int>{return {};};
    const auto immediate=cursor;
    assert(queue::step(cursor,missing,writes,true)==Status::missingWord);
    assert(cursor.pc==immediate.pc&&same(cursor.registers,immediate.registers)&&writes.size()==2);
    assert(queue::step(cursor,read,writes,true)==Status::applied&&cursor.pc==0x522e0);
    dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> full;
    assert(full.stage(1,7));
    const auto store=cursor;
    assert(queue::step(cursor,read,full,true)==Status::capacity&&full.latest(1)==7);
    assert(cursor.pc==store.pc&&cursor.status==store.status&&same(cursor.registers,store.registers)&&
           cursor.counters.instructions==store.counters.instructions);
    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    for(unsigned i=0;i<120&&cursor.pc!=queue::channelMessageEntry;++i)
        assert(queue::step(cursor,read,writes,true)==Status::applied);
    allocation_probe::trackAllocations=false;
    assert(!allocation_probe::allocations&&cursor.pc==queue::channelMessageEntry&&
           cursor.nestedCount==1&&cursor.returns.top[0]==0x522e3&&
           cursor.registers.y0==100<<16&&cursor.registers.y1==60<<16&&
           cursor.registers.b==-0x6f0000LL*0x1000000&&writes.latest(0x482c0)==0x52303);
    auto malformed=cursor;
    malformed.returns.top[0]=v::canonical_tempo_frame::midiSystemReturn;
    assert(queue::step(malformed,read,writes,true)==Status::invalidContext);
    allocation_probe::trackAllocations=true;
    for(unsigned i=0;i<32&&cursor.pc!=0x54fc1;++i)
        assert(queue::step(cursor,read,writes,true)==Status::applied);
    assert(cursor.pc==0x54fc1&&cursor.registers.r[2]==0x54f9f);
    const auto lookup=cursor;
    assert(queue::step(cursor,missing,writes,true)==Status::missingWord&&cursor.pc==lookup.pc&&
           cursor.counters.instructions==lookup.counters.instructions&&same(cursor.registers,lookup.registers));
    assert(queue::step(cursor,read,writes,true)==Status::applied&&cursor.registers.r[5]==0x53337);
    assert(queue::step(cursor,read,writes,true)==Status::applied&&cursor.pc==queue::channelFanout&&
           cursor.nestedCount==3&&cursor.returns.top[0]==0x54fc4);
    allocation_probe::trackAllocations=false;
    assert(!allocation_probe::allocations);
    const auto dispatch=cursor;
    assert(queue::step(cursor,read,writes,true)==Status::eventBoundary);
    assert(cursor.counters.instructions==dispatch.counters.instructions&&
           cursor.counters.cycles==dispatch.counters.cycles&&same(cursor.registers,dispatch.registers));
}

static void checkDeferredShortReceive(){
    namespace queue=v::canonical_retained_midi_queue;
    using Status=queue::Status;
    constexpr unsigned start=0x5a000,end=start+0x7fd;
    dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> writes;
    bool hasPointer=false;
    const auto read=[&](queue::Space space,unsigned at)->std::optional<int>{
        if(hasPointer&&space==queue::Space::x&&at==0x55863)return end;
        return {};
    };
    queue::Cursor cursor;
    cursor.pc=queue::shortDeferredEntry;
    cursor.counters={100,200,true,false};
    cursor.status=0x391;
    cursor.outerStatus=0x380;
    cursor.tempoStatus=0x390;
    cursor.returns.size=2;
    cursor.returns.top[0]=queue::shortByteReturn;
    cursor.returns.top[1]=queue::receiveTerminal;
    cursor.registers.m.fill(0xffffff);
    cursor.registers.m[1]=0x7f;
    cursor.registers.y0=-0x700000;
    const auto checkUnchanged=[&](const queue::Cursor& before,unsigned writeCount){
        assert(cursor.pc==before.pc&&cursor.status==before.status&&
               cursor.outerStatus==before.outerStatus&&cursor.tempoStatus==before.tempoStatus&&
               cursor.returns.size==before.returns.size&&cursor.returns.top==before.returns.top&&
               cursor.counters.instructions==before.counters.instructions&&
               cursor.counters.cycles==before.counters.cycles&&
               same(cursor.registers,before.registers)&&writes.size()==writeCount);
    };
    auto before=cursor;
    assert(queue::step(cursor,read,writes,true)==Status::missingWord);
    checkUnchanged(before,0);
    hasPointer=true;
    for(unsigned step=0;step<5;++step)
        assert(queue::step(cursor,read,writes,true)==Status::applied);
    assert(cursor.pc==0x55934&&cursor.registers.r[0]==end&&cursor.registers.m[0]==0x7fd);

    before=cursor;
    assert(queue::step(cursor,read,writes,false)==Status::eventBoundary);
    checkUnchanged(before,0);
    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    const auto stored=queue::step(cursor,read,writes,true);
    allocation_probe::trackAllocations=false;
    assert(stored==Status::applied&&!allocation_probe::allocations&&cursor.pc==0x55935&&
           cursor.registers.r[0]==start&&writes.latest(end)==-0x700000);
    before=cursor;
    assert(queue::step(cursor,read,writes,true)==Status::capacity);
    checkUnchanged(before,1);
    assert(writes.latest(end)==-0x700000&&!writes.latest(0x55863));
    writes.clear(); // The board has consumed the first store before resuming.
    assert(queue::step(cursor,read,writes,true)==Status::applied&&writes.latest(0x55863)==start);
    assert(queue::step(cursor,read,writes,true)==Status::applied&&cursor.registers.m[0]==0x7f);
    assert(queue::step(cursor,read,writes,true)==Status::applied&&cursor.pc==queue::shortByteReturn&&
           cursor.returns.size==1&&cursor.returns.top[0]==queue::receiveTerminal&&
           cursor.outerStatus==0x380&&!cursor.tempoStatus);
    assert(queue::step(cursor,read,writes,true)==Status::applied&&cursor.pc==0x522be);
}

static void checkMidiEchoHcr(){
    namespace queue=v::canonical_retained_midi_queue;
    using Status=queue::Status;
    using Writes=dsp_lab::runtime::FixedWriteJournal<int,unsigned,1>;
    Writes writes;
    bool known=false;
    const auto read=[&](queue::Space area,unsigned at)->std::optional<int>{
        if(known&&area==queue::Space::x&&at==0xffffc2)return 0;
        return {};
    };
    queue::Cursor cursor;
    cursor.pc=0x523c1;
    cursor.counters={100,200,true,false};
    cursor.status=0x391;
    cursor.outerStatus=0x380;
    cursor.tempoStatus=0x390;
    cursor.nestedCount=1;
    cursor.nestedStatus[0]=0x384;
    cursor.returns.size=3;
    cursor.returns.top[0]=0x523e1;
    cursor.returns.top[1]=queue::shortByteReturn;
    cursor.returns.top[2]=queue::receiveTerminal;
    const auto before=cursor;
    const auto checkUnchanged=[&](const queue::Cursor& state){
        assert(state.pc==before.pc&&state.status==before.status&&
               same(state.registers,before.registers)&&state.returns.top==before.returns.top&&
               state.nestedCount==before.nestedCount&&state.counters.instructions==100&&state.counters.cycles==200);
    };
    auto wrong=cursor;
    wrong.returns.top[0]=0x53111;
    assert(queue::step(wrong,read,writes,true)==Status::invalidContext&&!writes.size());
    assert(queue::step(cursor,read,writes,false)==Status::eventBoundary&&!writes.size());
    checkUnchanged(cursor);
    assert(queue::step(cursor,read,writes,true)==Status::missingWord&&!writes.size());
    checkUnchanged(cursor);
    known=true;
    assert(writes.stage(1,7));
    assert(queue::step(cursor,read,writes,true)==Status::capacity&&writes.latest(1)==7);
    checkUnchanged(cursor);
    writes.clear();
    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    const auto next=queue::step(cursor,read,writes,true);
    allocation_probe::trackAllocations=false;
    assert(next==Status::applied&&!allocation_probe::allocations&&writes.latest(0xffffc2)==2&&
           cursor.pc==0x523c2&&cursor.status==0x390&&
           cursor.counters.instructions==101&&cursor.counters.cycles==202);
    assert(queue::step(cursor,read,writes,true)==Status::applied&&cursor.pc==0x523e1&&
           cursor.returns.size==2&&cursor.savedStatus()==0x390);
}

static void checkTimedSystemDispatch(){
    namespace queue=v::canonical_retained_midi_queue;
    using queue::Status;
    dsp_lab::runtime::FixedWriteJournal<int,unsigned,4> writes;
    queue::Cursor cursor;
    cursor.pc=queue::systemMessageEntry;
    cursor.counters={100,200,true,false};
    cursor.status=0x390;
    cursor.outerStatus=0x380;
    cursor.tempoStatus=0x390;
    cursor.nestedCount=1;
    cursor.nestedStatus[0]=0x394;
    cursor.returns.size=3;
    cursor.returns.top[0]=0x522e7;
    cursor.returns.top[1]=queue::shortByteReturn;
    cursor.returns.top[2]=queue::receiveTerminal;
    cursor.registers.a=-0x20000LL*0x1000000; // FE active sense.
    int tableTarget=0x52377;
    const auto read=[&](queue::Space space,unsigned at)->std::optional<int>{
        if(space==queue::Space::y&&at==0x482df&&tableTarget)return tableTarget;
        return {};
    };
    const auto samePosition=[&](const queue::Cursor& before){
        return cursor.pc==before.pc&&cursor.status==before.status&&
               cursor.counters.instructions==before.counters.instructions&&
               cursor.counters.cycles==before.counters.cycles&&cursor.returns.top==before.returns.top&&
               same(cursor.registers,before.registers);
    };
    const auto initial=cursor;
    assert(queue::step(cursor,read,writes,false)==Status::eventBoundary&&samePosition(initial));
    auto malformed=cursor;
    malformed.returns.top[0]=queue::echoEntry;
    assert(queue::step(malformed,read,writes,true)==Status::invalidContext);
    for(unsigned i=0;i<16&&cursor.pc!=0x52372;++i)
        assert(queue::step(cursor,read,writes,true)==Status::applied);
    assert(cursor.pc==0x52372&&cursor.registers.r[2]==0x482df&&writes.size()==0);
    const auto lookup=cursor;
    tableTarget=0;
    assert(queue::step(cursor,read,writes,true)==Status::missingWord&&samePosition(lookup));
    tableTarget=0x76543;
    while(cursor.pc!=0x52376)assert(queue::step(cursor,read,writes,true)==Status::applied);
    const auto jump=cursor;
    assert(queue::step(cursor,read,writes,true)==Status::unsupportedSelector&&samePosition(jump));
    assert(writes.stage(0x482df,0x52377));
    cursor=lookup;
    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    for(unsigned i=0;i<16&&cursor.pc!=0x52378;++i)
        assert(queue::step(cursor,read,writes,true)==Status::applied);
    assert(cursor.pc==0x52378&&cursor.registers.x0==0x10000);
    dsp_lab::runtime::FixedWriteJournal<int,unsigned,1> full;
    assert(full.stage(9,7));
    const auto pendingSense=cursor;
    assert(queue::step(cursor,read,full,true)==Status::capacity&&samePosition(pendingSense)&&full.latest(9)==7);
    for(unsigned i=0;i<4&&cursor.pc!=0x522e7;++i)
        assert(queue::step(cursor,read,writes,true)==Status::applied);
    allocation_probe::trackAllocations=false;
    assert(cursor.pc==0x522e7&&cursor.returns.size==2&&cursor.nestedCount==0&&
           writes.latest(0x482c9)==0x10000&&writes.latest(0x482c8)==0&&!allocation_probe::allocations);

    cursor=initial;
    cursor.pc=queue::tempoProgramReturn;
    cursor.nestedStatus[1]=0x380;
    cursor.nestedCount=2;
    cursor.returns.size=4;
    cursor.returns.top[0]=0x5408c;
    cursor.returns.top[1]=0x522e7;
    cursor.returns.top[2]=queue::shortByteReturn;
    cursor.returns.top[3]=queue::receiveTerminal;
    const auto hook=cursor;
    const auto hookCode=[](unsigned)->std::optional<int>{return 0;};
    assert(queue::step(cursor,read,writes,true)==Status::missingWord&&samePosition(hook));
    assert(queue::step(cursor,read,writes,true,hookCode)==Status::unsupportedSelector&&samePosition(hook));
    namespace memory=v::canonical_memory;
    const auto hookKey=memory::Owner::key(memory::Area::p,queue::tempoProgramReturn);
    assert(hookKey&&writes.stage(*hookKey,0xc));
    assert(queue::step(cursor,read,writes,false,hookCode)==Status::eventBoundary&&samePosition(hook));
    assert(queue::step(cursor,read,writes,true,hookCode)==Status::applied);
    assert(cursor.pc==0x5408c&&cursor.returns.size==3&&cursor.nestedCount==1&&
           cursor.savedStatus()==initial.nestedStatus[0]&&cursor.counters.cycles==203);
    assert(queue::step(cursor,read,writes,true,hookCode)==Status::applied&&
           cursor.pc==v::canonical_tempo_frame::secondaryPhaseEntry&&cursor.counters.cycles==207);
    const auto phaseEntry=cursor;
    assert(queue::step(cursor,read,writes,true,hookCode)==Status::missingWord&&samePosition(phaseEntry));
    const auto phaseRead=[](queue::Space space,unsigned at)->std::optional<int>{
        if(at==0xb57||(space==queue::Space::x&&at==0x53eba))return 0;
        return {};
    };
    for(unsigned i=0;i<8&&cursor.pc!=v::canonical_tempo_frame::midiSystemReturn;++i)
        assert(queue::step(cursor,phaseRead,writes,true,hookCode)==Status::applied);
    assert(cursor.pc==v::canonical_tempo_frame::midiSystemReturn&&cursor.nestedCount==0&&
           cursor.returns.size==2&&cursor.returns.top[0]==queue::shortByteReturn);
}

int main(){
    checkTempoRetirement();
    checkPopulatedShortReceive();
    checkDeferredShortReceive();
    checkMidiEchoHcr();
    checkTimedSystemDispatch();
    std::map<unsigned,int> memory;
    const auto x=[&](unsigned at,int word){memory[*v::canonical_bus::key(frame::Space::x,at)]=word;};
    const auto y=[&](unsigned at,int word){memory[*v::canonical_bus::key(frame::Space::y,at)]=word;};
    const auto keyY=[](unsigned at){return *v::canonical_bus::key(frame::Space::y,at);};
    const auto read=[&](frame::Space space,unsigned at)->std::optional<int>{
        const auto key=v::canonical_bus::key(space,at);
        if(!key)return {};
        const auto found=memory.find(*key);
        return found==memory.end()?std::nullopt:std::optional<int>{found->second};
    };

    for(unsigned at:{0x5f158u,0x53ebau,0xb57u,0x48293u,0x5412eu,0x55867u,0x55865u,
                    0x55868u,0x483d7u,0x482c9u,0x482c8u})x(at,0);
    for(unsigned at:{0x53eb7u,0x53eb8u,0x53eb5u,0x53eb6u,0x53ebfu,0x53ebbu,0x53ec1u,
                    0x53ebau,0x48574u,0xb57u,0x4a00bu})y(at,0);
    x(0x5f22f,0x500);x(0x5f54d,0xc);x(0x48572,0x140000);
    x(0x5586b,0x300);x(0x5413b,0x800);x(0x5595e,0x101);
    x(0x482c2,0x101);y(0x53ecc,0x101);y(0x53eb2,1);
    y(0x16,1);y(0x2a,0x200);y(0x4a,1);y(0x4b,3);
    frame::Registers initial;
    initial.m.fill(0xffffff);
    auto registers=initial;
    auto writes=std::make_unique<frame::Journal>();

    using Timing=v::canonical_wait_epoch::BridgeStatus;
    const frame::InputCaller inputCaller{0x340,1,true};
    const v::canonical_wait_epoch::BridgeInterval quiet{13,true,false};
    assert(writes->stage(9,7));
    for(const auto limit:{v::canonical_wait_epoch::BridgeInterval{12,true,false},
                         v::canonical_wait_epoch::BridgeInterval{13,true,true},
                         v::canonical_wait_epoch::BridgeInterval{13,false,false}}){
        assert(frame::stepQuietInput(registers,read,*writes,inputCaller,limit).timing.status==Timing::eventBoundary);
        assert(same(registers,initial)&&writes->size()==1&&writes->latest(9)==7);
    }
    assert(frame::stepQuietInput(registers,read,*writes,{0x340,14,true},quiet).timing.status==Timing::invalidInput);
    assert(frame::stepQuietInput(registers,read,*writes,{0x340,1,false},quiet).timing.status==Timing::invalidInput);
    assert(same(registers,initial)&&writes->size()==1&&writes->latest(9)==7);
    assert(writes->stage(0x5f54d,0));
    assert(frame::stepQuietInput(registers,read,*writes,inputCaller,quiet).timing.status==Timing::unknownTiming);
    assert(same(registers,initial)&&writes->size()==2&&writes->latest(0x5f54d)==0);
    writes->clear();
    assert(writes->stage(0x5f158,1));
    assert(frame::stepQuietInput(registers,read,*writes,inputCaller,quiet).timing.status==Timing::unknownTiming);
    assert(same(registers,initial)&&writes->size()==1&&writes->latest(0x5f158)==1);
    writes->clear();

    assert(writes->stage(0x5f22f,0x260));
    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    const auto inputStep=frame::stepQuietInput(registers,read,*writes,inputCaller,quiet);
    allocation_probe::trackAllocations=false;
    assert(inputStep&&inputStep.timing.continuation==0x53842&&inputStep.timing.instructions==13&&
           inputStep.timing.cycles==34&&inputStep.status==0x355&&!allocation_probe::allocations);
    assert(writes->latest(0x5f22f)==0&&registers.a==0&&registers.x0==0x261);
    assert(memory[0x5f22f]==0x500);
    writes->clear();registers=initial;

    v::canonical_registers::ReturnStack stack;
    stack.size=1;
    stack.top[0]=0x1ef2;
    const frame::InputCaller unmasked{0x40,1,true};
    frame::InputTail tail;
    assert(frame::stepInputToReturn(registers,read,*writes,unmasked,{11,true,false},stack,tail).timing.status==
           Timing::eventBoundary);
    assert(same(registers,initial)&&!writes->size()&&!tail.prepared);
    const auto split=frame::stepInputToReturn(registers,read,*writes,unmasked,{12,true,false},stack,tail);
    assert(split&&split.timing.continuation==0x101&&split.timing.instructions==12&&split.timing.cycles==31);
    assert(tail.prepared&&tail.status==0x54&&tail.returns.size==2&&tail.returns.top[0]==0x53842&&
           tail.returns.top[1]==0x1ef2&&writes->latest(0x5f22f)==0x29f);

    v::canonical_audio_peripherals::State<> audio;
    const v::canonical_esai_clock::Counters counts{100,200,true,false};
    const v::canonical_irq_arbitration::Context epoch{100,{0,0,v::canonical_serial_sync::Processing::ordinary,false},true,true};
    const v::canonical_irq_arbitration::Pending pending{0x7e,100};
    assert(audio.interrupts.prepareActual(epoch,&pending,1,true)==v::canonical_irq_arbitration::Status::ready);
    const auto blocked=frame::stepInputReturn(tail,audio,counts,{},100,true);
    assert(!blocked&&blocked.returned.timing.status==Timing::eventBoundary&&blocked.blockingVector==0x7e);
    assert(audio.interrupts.pendingCount()==1&&tail.prepared&&tail.returns.size==2);

    assert(audio.interrupts.prepareActual(epoch,nullptr,0,true)==v::canonical_irq_arbitration::Status::ready);
    const auto completed=frame::stepInputReturn(tail,audio,counts,{},101,true);
    assert(completed&&!completed.servicedAudio&&completed.returned.timing.continuation==0x53842&&
           completed.returned.timing.instructions==1&&completed.returned.timing.cycles==3);
    assert(!tail.prepared&&tail.returns.size==1&&tail.returns.top[0]==0x1ef2&&tail.status==0x54);
    assert(!frame::stepInputReturn(tail,audio,counts,{},101,true));
    writes->clear();registers=initial;

    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    const auto ready=frame::prepare(registers,read,*writes);
    allocation_probe::trackAllocations=false;
    if(!ready)std::cerr<<"endpoint "<<std::hex<<ready.endpoint<<" status "<<ready.dependencyStatus<<"\n";
    assert(ready&&ready.continuation==0x5630a&&!allocation_probe::allocations);
    assert(writes->latest(keyY(0x4a))==4&&writes->latest(keyY(0x4b))==5);
    assert(writes->latest(0x5f22f)==0x500-0x261&&writes->latest(0x5586b)==0x310);
    assert(writes->latest(0x55865)==0x10000&&writes->latest(0x5586c)==0x3ff);
    assert(memory[keyY(0x4a)]==1&&memory[keyY(0x4b)]==3);
    unsigned clockIndex=0,scaleIndex=0;
    for(unsigned i=0;i<writes->size();++i){
        if(writes->at(i)->address==keyY(0x4a))clockIndex=i+1;
        if(writes->at(i)->address==0x5586b)scaleIndex=i+1;
    }
    assert(clockIndex&&scaleIndex>clockIndex);
    const auto needed=writes->size();
    const auto publish=[&]{for(unsigned i=0;i<writes->size();++i)memory[writes->at(i)->address]=writes->at(i)->value;writes->clear();};
    publish();
    assert(frame::prepare(registers,read,*writes));
    assert(writes->latest(keyY(0x4a))==9&&writes->latest(keyY(0x4b))==11);
    writes->clear();registers=initial;

    // Provisional clock words from an earlier boundary are visible, even
    // when the current bank still holds the previous note's phase seed.
    assert(writes->stage(keyY(0x4a),-8)&&writes->stage(keyY(0x4b),3));
    assert(frame::prepare(registers,read,*writes));
    assert(writes->latest(keyY(0x4a))==-5&&writes->latest(keyY(0x4b))==-4);
    writes->clear();registers=initial;

    // A late unknown MIDI action rejects the entire frame prefix, including
    // its otherwise valid random advance and all prior stores.
    x(0x482c2,0x77777);
    assert(writes->stage(0x5f22f,1234));
    const auto late=frame::prepare(registers,read,*writes);
    assert(!late&&late.endpoint==0xd8f&&late.continuation==0&&same(registers,initial));
    assert(writes->size()==1&&writes->latest(0x5f22f)==1234&&!writes->latest(keyY(0x4a)));
    writes->clear();x(0x482c2,0x101);

    // Capacity errors after successful subcalls may not leak partial state.
    while(writes->size()<writes->capacity()-needed+1)assert(writes->stage(9,7));
    const auto retained=writes->size();
    const auto capacity=frame::prepare(registers,read,*writes);
    assert(!capacity&&writes->size()==retained&&same(registers,initial)&&writes->latest(9)==7);
    writes->clear();

    // An unavailable external-input body is reported before the clock.
    x(0x5f158,1);x(0x55248,0);
    const auto input=frame::prepare(registers,read,*writes);
    assert(!input&&input.status==frame::Status::rejectedInput&&input.endpoint==0x5f25b);
    assert(same(registers,initial)&&!writes->size());
    std::cout<<"PASS native source clock frame order, retained random state, journal forwarding, rollback and zero allocations\n"
             <<"PASS clocked input countdown, callback and event boundary admission, caller status and zero allocations\n"
             <<"PASS resumable input return stack, pending vector preservation and one-time RTS\n";
}
