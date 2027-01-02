#include <virion/ti2_canonical_tempo_frame.hpp>
#include <virion/ti2_canonical_retained_midi_queue.hpp>
#include <virion/ti2_canonical_hdi08.hpp>
#include "dsp56kEmu/dsp.h"

#include <array>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <stdexcept>

using namespace dsp56k;
namespace tempo=virion::ti2::canonical_tempo_frame;
static_assert(!g_useJIT,"Use matching FORCE_INTERPRETER archives");

int main(int argc,char** argv){
    try{
        if(argc!=2)return 2;
        DefaultMemoryValidator validator;
        auto py=std::make_unique<Peripherals56367>();
        auto px=std::make_unique<Peripherals56362>(py.get());
        Memory memory(validator,0x100000,0x100000,0x20000);
        auto original=std::make_unique<DSP>(memory,px.get(),py.get());
        std::ifstream input(argv[1]);
        unsigned area,address,value;
        while(input>>std::hex>>area>>address>>value)memory.set(EMemArea(area),address,value);
        if(!input.eof()||!memory.get(MemArea_P,tempo::entry))return 2;

        const auto wr=[&](EReg which,unsigned word){
            if(!original->writeReg(which,TReg24(word&0xffffffu)))throw std::runtime_error("register write");
        };
        const auto reg=[&](EReg which){
            TReg24 word;
            if(!original->readReg(which,word))throw std::runtime_error("register read");
            return unsigned(word.var);
        };
        const auto acc=[&](EReg which){
            TReg56 word;
            if(!original->readReg(which,word))throw std::runtime_error("accumulator read");
            return dsp_lab::sign_extend(std::uint64_t(word.var)&0xffffffffffffffULL,56);
        };
        std::mt19937 rng(0x53ed0);
        std::mt19937 randomHistory(0x53111);
        std::array<unsigned,4> paths{};
        std::array<unsigned,4> secondaryPaths{};
        unsigned compares=0,limited=0,pulses=0,quiet=0,randomPairs=0;
        for(unsigned scene=0;scene<448;++scene){
            const unsigned family=scene%4;
            const bool extreme=scene>=384;
            const int nominal=extreme?0x700000:0x10000+int(rng()%0x50000);
            std::map<unsigned,int> words{{0x53ec1,family==1?nominal+0x20000:nominal-int(rng()%0x10000)},
                {0x53ec2,int(rng()%0x10000)},{0x53ec3,nominal-0x8000},{0x53ebd,int(rng()%0x200)},
                {0x53ebf,nominal},{0x53ecc,family==0?0x101:family==3?0x53f1a:0x53f00},
                {0x53eb5,int(rng()%0x80)},{0x53eb7,int(rng()%0x80)},
                {0x53eb6,int(rng()%0x200000)-0x100000},{0x53eb8,int(rng()%0x200000)-0x100000},
                {0x53ebb,scene&1?0x7fffff:int(rng()%0x10000)},{0x16,1},
                {0x5586b,0x200+int(rng()%0x200)},{0x48574,scene&1?-128:0x100}};
            std::map<unsigned,int> xWords;
            for(const auto& word:words)memory.set(MemArea_Y,word.first,unsigned(word.second)&0xffffffu);
            const auto read=[&](tempo::Space space,unsigned at)->std::optional<int>{
                const auto& bank=space==tempo::Space::y?words:xWords;
                const auto it=bank.find(at);
                return it!=bank.end()?std::optional<int>{it->second}:std::nullopt;
            };
            dsp_lab::runtime::FixedWriteJournal<int,unsigned,64> writes;
            tempo::Cursor cursor;
            auto& r=cursor.registers;
            r.m.fill(0xffffffu);
            for(unsigned i=0;i<8;++i){
                r.r[i]=rng()&0xffffffu;
                r.n[i]=rng()&0xffffffu;
                wr(EReg(Reg_R0+i),r.r[i]);wr(EReg(Reg_M0+i),r.m[i]);wr(EReg(Reg_N0+i),r.n[i]);
            }
            r.a=0;r.b=0;r.x0=0;r.x1=0;r.y0=0;r.y1=0;
            for(const auto which:{Reg_X0,Reg_X1,Reg_Y0,Reg_Y1})wr(which,0);
            original->writeReg(Reg_A,TReg56(0));original->writeReg(Reg_B,TReg56(0));
            cursor.status=0x300u|(scene&0xffu);
            wr(Reg_SR,cursor.status);wr(Reg_SP,0);wr(Reg_LA,0x103);wr(Reg_LC,0);
            original->writeReg(Reg_SC,TReg5(0));
            original->setPC(tempo::entry);
            cursor.counters={original->getInstructionCounter(),original->getCycles(),true,false};
            bool repeat=false,reset=false,noClock=false;
            const auto compareSpan=[&](unsigned terminal,tempo::End end=tempo::End::pulse){
                for(unsigned step=0;cursor.pc!=terminal&&step<100;++step){
                    const auto pc=cursor.pc;
                    const auto require=[&](const char* label,auto actual,auto expected){
                        if(actual!=expected){
                            std::cerr<<"scene="<<scene<<" pc="<<std::hex<<pc<<' '<<label
                                     <<" native="<<actual<<" original="<<expected<<std::dec<<'\n';
                            throw std::runtime_error("tempo comparison mismatch");
                        }
                        ++compares;
                    };
                    repeat|=pc==0x53f32; reset|=pc==0x53f0b; noClock|=pc==0x101;
                    const auto before=writes.size();
                    // Clear L immediately before a directed high-rate transfer,
                    // so this case measures its own limiting instead of an older flag.
                    if(extreme&&pc==0x53ee0){
                        cursor.status&=~0x40u;
                        wr(Reg_SR,cursor.status);
                    }
                    const auto admission=tempo::step(cursor,read,writes,true,end);
                    if(admission!=tempo::Status::applied&&admission!=tempo::Status::complete)
                        throw std::runtime_error("native tempo step rejected");
                    original->execInterpreter();
                    require("PC",cursor.pc,unsigned(original->getPC().var));
                    require("SR",cursor.status,reg(Reg_SR));
                    require("SP",cursor.returns.size,reg(Reg_SP));
                    if(cursor.returns.size){
                        require("SSH",cursor.returns.top[0],reg(Reg_SSH));
                        require("SSL",cursor.savedStatus().value_or(0),reg(Reg_SSL));
                    }
                    require("retired",cursor.counters.instructions,original->getInstructionCounter());
                    require("cycles",cursor.counters.cycles,original->getCycles());
                    require("X0",unsigned(r.x0)&0xffffff,reg(Reg_X0));require("X1",unsigned(r.x1)&0xffffff,reg(Reg_X1));
                    require("Y0",unsigned(r.y0)&0xffffff,reg(Reg_Y0));require("Y1",unsigned(r.y1)&0xffffff,reg(Reg_Y1));
                    require("A",r.a,acc(Reg_A));require("B",r.b,acc(Reg_B));
                    if(extreme&&pc==0x53ee0&&(cursor.status&0x40u))++limited;
                    for(unsigned i=0;i<8;++i){
                        require("R",r.r[i],reg(EReg(Reg_R0+i)));require("N",r.n[i],reg(EReg(Reg_N0+i)));
                        require("M",r.m[i],reg(EReg(Reg_M0+i)));
                    }
                    for(unsigned i=before;i<writes.size();++i){
                        const auto& word=*writes.at(i);
                        const auto writeArea=word.address>>24?MemArea_Y:MemArea_X;
                        require("RAM",unsigned(word.value)&0xffffff,memory.get(writeArea,word.address&0xffffff));
                    }
                }
                return cursor.pc==terminal&&!original->hasPendingInterrupts();
            };
            if(!compareSpan(tempo::terminal)||noClock!=(family==0)||reset!=(family==1)||repeat!=(family>=2))return 2;
            ++paths[family];
            // Alternate the retained running tempo with a stationary pulse
            // control at the same history coordinate. The pulse owns these
            // RAM inputs independently of P5311C's data-register clobbers.
            if(!(scene&1))for(const auto at:{0x53eb7u,0x53eb8u,0x53ec0u,0x48574u}){
                memory.set(MemArea_Y,at,0);
                if(!writes.stage(virion::ti2::wave_cache::key(tempo::Space::y,at),0))return 2;
            }
            original->setPC(tempo::pulseEntry);
            cursor.pc=tempo::pulseEntry;
            if(!compareSpan(tempo::pulseTerminal))return 2;
            const auto output=writes.latest(0xb54);
            if(output==1)++pulses;
            else if(output==0)++quiet;
            else{
                std::cerr<<"missing or invalid pulse output in scene "<<scene<<'\n';
                return 2;
            }
            const auto set=[&](tempo::Space space,unsigned at,int value){
                auto& bank=space==tempo::Space::y?words:xWords;
                bank[at]=value;
                memory.set(space==tempo::Space::y?MemArea_Y:MemArea_X,at,unsigned(value)&0xffffffu);
            };
            // The secondary clock sees the actual phase/rate retained by the
            // original tempo and pulse spans. Its four control histories are
            // idle, positive pending reset, negative pending reset and stop.
            set(tempo::Space::x,0xb57,0);
            set(tempo::Space::y,0xb57,family==1?0x10000:family==2?-0x10000:0);
            set(tempo::Space::x,0x53eba,family==3?-0x10000:0);
            if(!compareSpan(0x5310d,tempo::End::clock))return 2;
            ++secondaryPaths[family];

            // Isolate the final in-line clock recurrence after its actual
            // outer frame has already been pushed. The complete fixture
            // separately traverses the intervening indicator/MIDI branches.
            set(tempo::Space::y,0x4a,int(dsp_lab::sign_extend(randomHistory()&0xffffffu,24)));
            set(tempo::Space::y,0x4b,int(dsp_lab::sign_extend(randomHistory()&0xffffffu,24)));
            original->setPC(0x53111);
            cursor.pc=0x53111;
            if(!compareSpan(tempo::clockTerminal,tempo::End::clock))return 2;
            ++randomPairs;
        }
        if(!limited||!pulses||!quiet){
            std::cerr<<"tempo control coverage limited="<<limited<<" pulses="<<pulses<<" quiet="<<quiet<<'\n';
            return 2;
        }
        std::cout<<"PASS tempo selector retirements; literal_return="<<paths[0]
                 <<" reset="<<paths[1]<<" first_smooth="<<paths[2]<<" continued_smooth="<<paths[3]
                 <<" limited_transfers="<<limited<<" pulses="<<pulses<<" quiet="<<quiet
                 <<" exact_checks="<<compares<<'\n';
        std::cout<<"PASS secondary clock and Y4A/Y4B with exact status and timing; idle="<<secondaryPaths[0]
                 <<" reset_pending="<<secondaryPaths[1]<<" alignment_pending="<<secondaryPaths[2]
                 <<" transport_stop="<<secondaryPaths[3]<<" random_pairs="<<randomPairs<<'\n';

        namespace midi=virion::ti2::canonical_retained_midi_queue;
        namespace hdi=virion::ti2::canonical_hdi08;
        auto nativeHdi=std::make_unique<hdi::Port>();
        unsigned receiveChecks=0, deferred=0, wrapped=0, immediate=0;
        unsigned parserChecks=0,noteMessages=0,programMessages=0,systemMessages=0,echoes=0;
        unsigned returned=0,echoWrites=0,echoWakeups=0,txRequests=0,echoWraps=0;
        unsigned systemChecks=0,systemReturned=0,systemBoundaries=0;
        unsigned transportVisits=0,transportResetPublications=0;
        unsigned panelChecks=0,panelReturned=0,panelTimeouts=0;
        unsigned channelChecks=0,channelMessages=0;
        constexpr unsigned firstSystem=273, extraClockScene=369, firstPanel=370, firstChannel=firstPanel+16;
        for(unsigned scene=0;scene<firstChannel+8;++scene) {
            constexpr unsigned ring=0x5a000, wrapEnd=ring+0x7fd;
            const bool parser=scene>=128;
            const bool nestedEcho=scene>=256&&scene<272;
            const bool liveHdi=scene==272;
            const bool channel=scene>=firstChannel;
            const bool activePanel=scene>=firstPanel&&!channel;
            const bool system=scene>=firstSystem&&scene<firstPanel;
            const bool extraClock=scene==extraClockScene;
            const auto family=channel?(scene-firstChannel)%4:system?4u:nestedEcho?3u:liveHdi?5u:scene%8;
            const bool echo=parser&&(nestedEcho||family==5);
            const bool direct=!parser&&scene%4==0;
            const auto destination=scene%2?wrapEnd:ring+0x31;
            constexpr unsigned txRing=0x4c800, txWrapEnd=txRing+0x27f;
            const unsigned txOffset=(scene/8)%2?txWrapEnd:txRing+0x31;
            const unsigned initialControl=liveHdi?0:(scene/16)%2?2:0;
            if(liveHdi||scene==firstSystem) {
                // Start the IRQ contrast and the following independent system
                // cohort with fresh peripheral FIFO and latch state.
                original.reset();
                px.reset();
                py=std::make_unique<Peripherals56367>();
                px=std::make_unique<Peripherals56362>(py.get());
                original=std::make_unique<DSP>(memory,px.get(),py.get());
                if(liveHdi)px->write(hdi::hpcr,0x40);
            }
            px->write(hdi::hcr,initialControl);
            hdi::Snapshot port;
            port.prepared=true;
            port.control=px->getHDI08().readControlRegister();
            port.portControl=px->read(hdi::hpcr,Nop);
            port.status=px->read(hdi::hsr,Nop);
            if(nativeHdi->prepareActual(port,nullptr,0,nullptr,0)!=hdi::Status::applied)return 2;
            const unsigned byte=direct?0xf5u:0x90u+(scene%64);
            std::map<unsigned,int> inputWords{
                {0x25,0x80},{0x26,0xff},
                {0xff,int(dsp_lab::sign_extend((byte<<16)|0x1234,24))},
                {0x482c2,0x522be},{0x482c9,0},{0x482c8,0x10000},
                {0x5586a,1},{0x482be,1},{0x55866,scene%3+1},
                {0x55863,destination},{destination,0x123456}
            };
            std::map<unsigned,int> systemWords;
            unsigned systemCode=0,systemTarget=0,transportEnabled=0,timingTarget=0;
            if(parser) {
                const std::array<std::array<unsigned,3>,8> bytes{{
                    {0x90,60,100},{0x82,72,47},{0xc1,23,0},{64,96,0},
                    {0xf8,0,0},{0x95,0,0},{0x90,60,0},{17,0,0}
                }};
                const std::array<unsigned,8> counts{3,3,2,2,1,1,2,1};
                unsigned pointer=0xff;
                for(unsigned i=0;i<counts[family];++i) {
                    const int value=int(dsp_lab::sign_extend(bytes[family][i]<<16,24));
                    inputWords[pointer]=value|0x1234;
                    pointer=0x80|((pointer+1)&0x7f);
                }
                inputWords[0x25]=pointer;
                inputWords[0x55866]=0;
                inputWords[0x5586a]=0;
                inputWords[0x482be]=family==3?0x52303:1;
                inputWords[0x482c0]=family==3?0x52303:0x101;
                inputWords[0x482b9]=int(dsp_lab::sign_extend(0x900000,24));
                inputWords[0x482ba]=0x10000;
                inputWords[0x48157]=echo?0x10000:0;
                inputWords[0x29]=txOffset;
                inputWords[txOffset]=0x123456;
            }
            if(system) {
                const auto ordinal=extraClock?0x18u:scene-firstSystem;
                systemCode=0xf0+(ordinal&15);
                const auto tableAddress=0x482d1+(ordinal&15);
                systemTarget=memory.get(MemArea_Y,tableAddress);
                transportEnabled=(ordinal>>4)&1u;
                const int clockNow=ordinal&32?0x56321:0x23654;
                constexpr int clockReference=0x38000;
                const int phaseContinuation=ordinal&64?0x54075:0x54011;
                const auto phaseHistory=ordinal/32;
                const int clockTolerance=extraClock?0:(systemCode==0xf8||(ordinal&32)?0x200000:0x10000);
                timingTarget=clockNow<clockReference?unsigned(phaseContinuation):0x54056u;
                systemWords={{tableAddress,int(systemTarget)},{0x53eb2,int(transportEnabled)},
                             {0x53eb9,0x54321},{0x53eba,0x65432},{0x53ec6,clockTolerance},
                             {0x53ec7,0x23456},{0x55868,clockNow},{0x55865,clockReference},
                             {0x53ecf,phaseContinuation},{0x53eb7,ordinal&64?-0x34567:0x23456},
                             {0x53eb8,0x654321},{0x53ec0,0x34567},{0x53ec1,ordinal&32?0x718000:0x45678},
                             {0x53ebb,extraClock?0:0x158},{0x53ebf,0x3456},{0x53ecd,0x7f1000},{0x53ece,0x3357},
                             {0x4a,0x1337},
                             {0xb57,phaseHistory==0?0:phaseHistory==1?0x10000:-0x10000},{0x5586b,0x180}};
                inputWords[0xff]=int(dsp_lab::sign_extend(systemCode<<16,24))|0x1234;
                inputWords[0x27]=inputWords[0x28]=0x180;
                inputWords[0xb57]=0;
                inputWords[0x53eba]=systemWords.at(0x53eba);
                for(const auto& word:systemWords)memory.set(MemArea_Y,word.first,unsigned(word.second)&0xffffffu);
            }
            if(activePanel) {
                constexpr std::array<int,8> elapsed{0,1,0x2ec,0x2ed,0x2ee,0x2ef,0x7ffffe,0x7fffff};
                inputWords[0x482c9]=0x10000;
                inputWords[0x482c8]=elapsed[(scene-firstPanel)%elapsed.size()];
                inputWords[0x482c2]=scene-firstPanel>=elapsed.size()?midi::returnBody:0x522be;
                inputWords[0x482be]=0;
                inputWords[0x25]=inputWords[0x26]=0xff;
                inputWords[0x27]=inputWords[0x28]=0x180;
            }
            const bool zeroVelocity=channel&&scene==firstChannel+4;
            if(channel) {
                if(zeroVelocity)inputWords[0x81]=0x1234;
                systemWords[0x16]=memory.get(MemArea_Y,0x16);
                if(systemWords[0x16]!=1)return 2;
                for(unsigned handler:{0x54f9eu,0x54f9fu,0x54fa2u})
                    inputWords[handler]=int(memory.get(MemArea_X,handler));
            }
            for(const auto& [where,word]:inputWords)
                memory.set(MemArea_X,where,unsigned(word)&0xffffffu);
            const auto read=[&](midi::Space space,unsigned where)->std::optional<int>{
                if(space==midi::Space::x&&where==hdi::hcr)return nativeHdi->snapshot().control;
                const auto& words=space==midi::Space::y?systemWords:inputWords;
                const auto known=words.find(where);
                return known!=words.end()?std::optional<int>(known->second):std::nullopt;
            };
            const auto program=[&](unsigned where)->std::optional<int>{
                if(where!=midi::tempoProgramReturn)return {};
                return int(dsp_lab::sign_extend(memory.get(MemArea_P,where),24));
            };
            dsp_lab::runtime::FixedWriteJournal<int,unsigned,64> journal;
            midi::Cursor cursor;
            cursor.pc=midi::panelTerminal;
            cursor.status=0x300u|(rng()&0xffu);
            cursor.counters={original->getInstructionCounter(),original->getCycles(),true,false};
            auto& r=cursor.registers;
            r.m.fill(0xffffffu);
            r.m[1]=scene%2&&!channel?0x7f:0xffffffu;
            for(unsigned i=0;i<8;++i) {
                r.r[i]=rng()&0xffffffu;r.n[i]=rng()&0xffffffu;
                wr(EReg(Reg_R0+i),r.r[i]);wr(EReg(Reg_M0+i),r.m[i]);wr(EReg(Reg_N0+i),r.n[i]);
            }
            for(const auto which:{Reg_X0,Reg_X1,Reg_Y0,Reg_Y1})wr(which,0);
            original->writeReg(Reg_A,TReg56(0));original->writeReg(Reg_B,TReg56(0));
            wr(Reg_SR,cursor.status);wr(Reg_SP,0);wr(Reg_LA,0x103);wr(Reg_LC,0);
            original->writeReg(Reg_SC,TReg5(0));
            original->setPC(cursor.pc);
            const auto boundary=[&]{
                const auto pc=cursor.pc;
                return pc==midi::receiveTerminal||
                       pc==(channel?midi::channelFanout:midi::channelMessageEntry)||
                       pc==midi::panelTimeoutCall||
                       (!system&&pc==midi::systemMessageEntry)||midi::systemReceiverBoundary(pc)||
                       (!parser&&pc==midi::shortImmediateEntry);
            };
            for(unsigned visit=0;!boundary();++visit) {
                const auto pc=cursor.pc;
                transportVisits+=pc==tempo::secondaryPhaseEntry;
                transportResetPublications+=pc==0x5314d;
                const auto require=[&](const char* label,auto actual,auto expected){
                    if(actual!=expected) {
                        std::cerr<<"receive scene="<<scene<<" pc="<<std::hex<<pc<<' '<<label
                                 <<" native="<<actual<<" original="<<expected<<std::dec<<'\n';
                        throw std::runtime_error("short receive comparison mismatch");
                    }
                    if(channel)++channelChecks;
                    else if(activePanel)++panelChecks;
                    else if(system)++systemChecks;else if(parser)++parserChecks;else ++receiveChecks;
                };
                require("visit bound",visit<(parser?240u:80u),true);
                const auto before=journal.size();
                const auto count=cursor.counters;
                const auto deadline=px->getTargetClock();
                require("event",unsigned(midi::step(cursor,read,journal,false,program)),unsigned(midi::Status::eventBoundary));
                require("held PC",cursor.pc,pc);
                require("held retires",cursor.counters.instructions,count.instructions);
                require("held cycles",cursor.counters.cycles,count.cycles);
                require("held stores",journal.size(),before);
                require("step",unsigned(midi::step(cursor,read,journal,true,program)),unsigned(midi::Status::applied));
                original->execInterpreter();
                require("PC",cursor.pc,unsigned(original->getPC().var));
                require("SR",cursor.status,reg(Reg_SR));
                require("SP",cursor.returns.size,reg(Reg_SP));
                if(cursor.returns.size) {
                    require("SSH",cursor.returns.top[0],reg(Reg_SSH));
                    require("SSL",cursor.savedStatus().value_or(0),reg(Reg_SSL));
                }
                require("retired",cursor.counters.instructions,original->getInstructionCounter());
                require("cycles",cursor.counters.cycles,original->getCycles());
                require("X0",unsigned(r.x0)&0xffffff,reg(Reg_X0));require("X1",unsigned(r.x1)&0xffffff,reg(Reg_X1));
                require("Y0",unsigned(r.y0)&0xffffff,reg(Reg_Y0));require("Y1",unsigned(r.y1)&0xffffff,reg(Reg_Y1));
                require("A",r.a,acc(Reg_A));require("B",r.b,acc(Reg_B));
                for(unsigned i=0;i<8;++i) {
                    require("R",r.r[i],reg(EReg(Reg_R0+i)));require("N",r.n[i],reg(EReg(Reg_N0+i)));
                    require("M",r.m[i],reg(EReg(Reg_M0+i)));
                }
                for(unsigned i=before;i<journal.size();++i) {
                    const auto& word=*journal.at(i);
                    if(word.address==hdi::hcr) {
                        const auto write=nativeHdi->write(hdi::Space::x,hdi::hcr,word.value,count.instructions);
                        require("HCR touched",write.hostStateChanged,true);
                        require("HCR wake",write.wakeAt.value_or(0),count.instructions);
                        require("HCR value",unsigned(word.value)&0xffffff,px->getHDI08().readControlRegister());
                        require("HCR board deadline",px->getTargetClock(),std::min(deadline,count.instructions));
                        if(liveHdi)require("TX request not yet serviced",original->hasPendingInterrupts(),false);
                        ++echoWakeups;
                    } else {
                        const auto area=word.address>>24?MemArea_Y:MemArea_X;
                        require("RAM",unsigned(word.value)&0xffffff,memory.get(area,word.address&0xffffffu));
                    }
                }
                if(liveHdi&&pc==tempo::detail::transmitReturn) {
                    const auto tick=nativeHdi->exec(count.instructions,hdi::DMA{{},true});
                    require("HDI service",unsigned(tick.status),unsigned(hdi::Status::applied));
                    require("TX request",tick.vector.value_or(0),hdi::txVector);
                    require("TX pending",original->hasPendingInterrupt(hdi::txVector),true);
                    ++txRequests;
                }
            }
            if(original->hasPendingInterrupts()!=liveHdi) {
                std::cerr<<"unexpected pending interrupt in scene "<<scene<<'\n';
                return 2;
            }
            if(channel) {
                constexpr std::array<unsigned,4> encoded{0x90,0x82,0xc1,0x90};
                constexpr std::array<unsigned,4> first{60,72,1,64},second{100,47,23,96};
                const auto event=encoded[family];
                const auto tableAt=0x54f96+(event>>4)-unsigned(zeroVelocity);
                const auto value2=zeroVelocity?0:second[family];
                if(cursor.pc!=midi::channelFanout||cursor.nestedCount!=3||
                   cursor.returns.top[0]!=0x54fc4||cursor.returns.top[1]!=0x52325||
                   r.r[2]!=tableAt||r.r[5]!=unsigned(inputWords.at(tableAt))||
                   r.b!=tempo::I(event&15)*0x1000000||
                   journal.latest(0x54ec5)!=int(first[family]<<16)||
                   journal.latest(0x54ec6)!=int(value2<<16)||
                   midi::step(cursor,read,journal,true,program)!=midi::Status::eventBoundary)return 2;
                ++channelMessages;
            } else if(activePanel) {
                const int elapsed=inputWords.at(0x482c8);
                const bool timeout=elapsed==0x2ed;
                const int count=std::min(elapsed+1,0x7fffff);
                if(journal.latest(0x482c8)!=count||
                   journal.latest(0x482c9)!=(timeout?std::optional<int>(0):std::nullopt))return 2;
                if(timeout) {
                    if(cursor.pc!=midi::panelTimeoutCall||cursor.returns.size!=1||
                       cursor.returns.top[0]!=midi::receiveTerminal||
                       midi::step(cursor,read,journal,true,program)!=midi::Status::eventBoundary)return 2;
                    ++panelTimeouts;
                } else {
                    if(cursor.pc!=midi::receiveTerminal||cursor.returns.size||cursor.outerStatus)return 2;
                    ++panelReturned;
                }
            } else if(system) {
                unsigned expected=midi::receiveTerminal;
                if(midi::systemReceiverBoundary(systemTarget))expected=systemTarget;
                if(transportEnabled&&systemCode==0xf8) {
                    expected=timingTarget==0x54075?midi::clockPrimeCall:midi::clockPhaseReconcile;
                    if(timingTarget==0x54075) {
                        if(journal.latest(0x53ecf)!=0x54011||journal.latest(0x53ec6)!=0x10000)return 2;
                    } else if(timingTarget==0x54056) {
                        if(journal.latest(0x53ecf)!=0x54075||journal.latest(0x53ecc)!=0x53f00)return 2;
                    } else if(journal.latest(0x53ecd)!=0x1337||
                              journal.latest(0x53ecc)!=(extraClock?0x53f00:0x101)||
                              (extraClock&&journal.latest(0x53ebc)!=0))return 2;
                }
                if(cursor.pc!=expected) {
                    std::cerr<<"system scene "<<scene<<" continuation "<<std::hex<<cursor.pc
                             <<" expected "<<expected<<std::dec<<'\n';
                    return 2;
                }
                if(expected==midi::receiveTerminal) {
                    if(cursor.returns.size||cursor.nestedCount||cursor.outerStatus||cursor.tempoStatus)return 2;
                    ++systemReturned;
                } else {
                    if(midi::step(cursor,read,journal,true)!=midi::Status::eventBoundary)return 2;
                    ++systemBoundaries;
                }
                if(systemCode==0xfe&&(journal.latest(0x482c9)!=0x10000||journal.latest(0x482c8)!=0))return 2;
                if((systemCode==0xf1||systemCode==0xf3)&&
                   (journal.latest(0x482c0)!=0x101||journal.latest(0x482be)!=0))return 2;
                if((systemTarget==0x540a6||systemTarget==0x558e2)&&
                   (journal.latest(0x482c0)!=int(systemTarget+7)||
                    journal.latest(0x482be)!=int(systemTarget+7)))return 2;
            } else if(parser) {
                if(family<=3) {
                    constexpr std::array<unsigned,4> status{0x90,0x82,0xc1,0x90};
                    constexpr std::array<unsigned,4> first{60,72,1,64},second{100,47,23,96};
                    if(cursor.pc!=midi::channelMessageEntry||cursor.nestedCount!=1||
                       cursor.returns.top[0]!=0x522e3||r.b!=tempo::I(dsp_lab::sign_extend(status[family]<<16,24))*0x1000000||
                       r.y1!=int(first[family]<<16)||r.y0!=int(second[family]<<16)||
                       journal.latest(0x482c0)!=(family==2?0x5230e:0x52303)||
                       journal.latest(0x482be)!=0)return 2;
                    if(family==2)++programMessages;else ++noteMessages;
                }else if(family==4) {
                    if(cursor.pc!=midi::systemMessageEntry||cursor.nestedCount!=1||
                       cursor.returns.top[0]!=0x522e7||r.y0!=-0x80000)return 2;
                    ++systemMessages;
                }else if(family==5) {
                    if(cursor.pc!=midi::receiveTerminal||cursor.nestedCount||
                       cursor.returns.size||r.y0!=-0x6b0000)return 2;
                }else {
                    if(cursor.pc!=midi::receiveTerminal||cursor.returns.size||cursor.nestedCount||
                       cursor.outerStatus||cursor.tempoStatus||
                       journal.latest(0x482c0).value_or(0x101)!=(family==6?0x52313:0x101))return 2;
                    ++returned;
                }
                if(echo) {
                    const auto afterFirst=txOffset==txWrapEnd?txRing:txOffset+1;
                    const int first=nestedEcho?-0x700000:-0x6b0000;
                    if(journal.latest(txOffset)!=first||
                       journal.latest(0x29)!=int(nestedEcho?afterFirst+1:afterFirst)||
                       (nestedEcho&&journal.latest(afterFirst)!=(64<<16))){
                        std::cerr<<"echo scene="<<scene<<" tx="<<std::hex<<txOffset
                                 <<" first="<<journal.latest(txOffset).value_or(0)
                                 <<" second="<<journal.latest(afterFirst).value_or(0)
                                 <<" pointer="<<journal.latest(0x29).value_or(0)<<std::dec<<'\n';
                        return 2;
                    }
                    echoWrites+=nestedEcho?2:1;
                    echoWraps+=txOffset==txWrapEnd;
                    ++echoes;
                }
            }else if(direct) {
                if(cursor.pc!=midi::shortImmediateEntry||journal.latest(0x55866)!=0||
                   journal.latest(destination)||journal.latest(0x55863))return 2;
                ++immediate;
            } else {
                const auto next=destination==wrapEnd?ring:destination+1;
                if(cursor.pc!=midi::receiveTerminal||reg(Reg_SP)||cursor.outerStatus||cursor.tempoStatus||
                   journal.latest(destination)!=int(dsp_lab::sign_extend(byte<<16,24))||
                   journal.latest(0x55863)!=int(next))return 2;
                ++deferred;
                wrapped+=destination==wrapEnd;
            }
        }
        std::cout<<"PASS retained deferred MIDI receive per-instruction; queued="<<deferred
                 <<" wrapped="<<wrapped<<" immediate_boundaries="<<immediate
                 <<" exact_checks="<<receiveChecks<<'\n';
        std::cout<<"PASS retained immediate MIDI parser per-instruction; note_messages="<<noteMessages
                 <<" program_messages="<<programMessages<<" system_boundaries="<<systemMessages
                 <<" returned="<<returned<<" exact_checks="<<parserChecks<<'\n';
        std::cout<<"PASS retained MIDI system dispatch; returned="<<systemReturned
                 <<" receiver_boundaries="<<systemBoundaries<<" exact_checks="<<systemChecks<<'\n';
        std::cout<<"PASS retained MIDI Active Sense panel countdown; returned="<<panelReturned
                 <<" timeout_boundaries="<<panelTimeouts<<" exact_checks="<<panelChecks<<'\n';
        if(channelMessages!=8)return 2;
        std::cout<<"PASS retained MIDI channel receiver to program fan-out; messages="<<channelMessages
                 <<" exact_checks="<<channelChecks<<'\n';
        if(transportVisits!=6||transportResetPublications!=6) {
            std::cerr<<"Start/Continue coverage visits="<<transportVisits
                     <<" reset_publications="<<transportResetPublications<<'\n';
            return 2;
        }
        std::cout<<"PASS retained MIDI Start/Continue through secondary phase history; visits="<<transportVisits
                 <<" reset_publications="<<transportResetPublications<<'\n';
        std::cout<<"PASS retained MIDI echo through native HDI event; scenes="<<echoes<<" words="<<echoWrites
                 <<" wraps="<<echoWraps<<" wakes="<<echoWakeups<<" tx_pending="<<txRequests<<'\n';
        return 0;
    }catch(const std::exception& error){
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
