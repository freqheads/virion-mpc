#include "virion/ti2_canonical_cold_serial_call.hpp"
#include "virion/ti2_canonical_audio_peripherals.hpp"
#include "virion/ti2_canonical_cold_host_setup.hpp"
#include "virion/ti2_canonical_cold_control_clear.hpp"
#include "virion/ti2_canonical_cold_matrix_setup.hpp"
#include "virion/ti2_canonical_cold_control_defaults.hpp"
#include "virion/ti2_canonical_cold_part_defaults.hpp"
#include "virion/ti2_canonical_cold_catalog_entry.hpp"
#include "virion/ti2_canonical_cold_prototype.hpp"
#include "virion/ti2_canonical_cold_receiver_catalog.hpp"
#include "virion/ti2_canonical_ordinary32_controls.hpp"
#include "virion/ti2_canonical_board_prelude.hpp"
#include "virion/ti2_canonical_hdi_interrupt.hpp"
#include "dsp56kEmu/dsp.h"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <unistd.h>

namespace ti=virion::ti2;
namespace call=ti::canonical_cold_serial_call;
namespace audio=ti::canonical_audio_peripherals;
namespace clocking=ti::canonical_esai_clock;
namespace irq=ti::canonical_irq_arbitration;
namespace mem=ti::canonical_memory;
namespace hostSetup=ti::canonical_cold_host_setup;
namespace controlClear=ti::canonical_cold_control_clear;
namespace matrix=ti::canonical_cold_matrix_setup;
namespace defaults=ti::canonical_cold_control_defaults;
namespace partDefaults=ti::canonical_cold_part_defaults;
namespace catalog=ti::canonical_cold_catalog_entry;
namespace prototype=ti::canonical_cold_prototype;
namespace receivers=ti::canonical_cold_receiver_catalog;
namespace hdi=ti::canonical_hdi08;
namespace hostIRQ=ti::canonical_hdi_interrupt;
namespace boardPrelude=ti::canonical_board_prelude;
using namespace dsp56k;

namespace {
using Word=ti::wave_cache::Word;
using Writes=dsp_lab::runtime::FixedWriteJournal<Word,unsigned,256>;

Word signedWord(unsigned value){return Word(dsp_lab::sign_extend(value&0xffffffu,24));}

void equal(std::uint64_t native,std::uint64_t original,const char* message){
    if(native==original)return;
    std::cerr<<message<<" native=0x"<<std::hex<<native<<" original=0x"<<original<<std::dec<<'\n';
    throw std::runtime_error(message);
}

unsigned readReg(DSP& dsp,EReg reg){
    TReg24 value;
    if(!dsp.readReg(reg,value))throw std::runtime_error("Original register read");
    return unsigned(value.var);
}

void writeReg(DSP& dsp,EReg reg,unsigned value){
    if(!dsp.writeReg(reg,TReg24(value)))throw std::runtime_error("Original register write");
}

std::uint64_t readAccumulator(DSP& dsp,EReg high,EReg middle,EReg low){
    TReg8 extension;
    if(!dsp.readReg(high,extension))throw std::runtime_error("Original accumulator extension");
    return (std::uint64_t(unsigned(extension.var)&255u)<<48)|(std::uint64_t(readReg(dsp,middle))<<24)|readReg(dsp,low);
}

enum class ReceiverRun {off,actualPrefix,shortTables,firstWave,oscillators,oscillatorControls,mixer,mixerControls,amplitude,amplitudeAuthored,amplitudeReturn,amplitudeMatched,sectionVolume,sectionLinked,noise,noiseAuthored};

void check(const std::vector<mem::Seed>& seed,bool slave,bool runHost=false,bool queueHost=false,bool runClear=false,bool runMatrix=false,bool runDefaults=false,bool runParts=false,
           bool runCatalog=false,bool retainCatalog=false,bool runPrototype=false,bool stampDestinations=false,
           ReceiverRun receiverRun=ReceiverRun::off,unsigned authoredBalance=64,
           const std::array<unsigned,5>& sectionBytes={},const std::array<unsigned,2>& noiseBytes={}){
    DefaultMemoryValidator validator;
    Peripherals56367 y;
    Peripherals56362 x(&y);
    Memory memory(validator,0x100000,0x100000,0x20000);
    DSP dsp(memory,&x,&y);
    mem::Owner ram;
    if(ram.prepare(seed.data(),seed.size())!=mem::Status::applied)throw std::runtime_error("Native loader");
    for(const auto& item:seed){
        const auto area=std::array<EMemArea,3>{MemArea_X,MemArea_Y,MemArea_P}[unsigned(item.area)];
        memory.set(area,item.address,unsigned(item.value)&0xffffffu);
    }

    // Match the cold ring initialization preceding P51FA3. Render the real
    // serial wait from the published P51FF6 boundary with controlled clocks.
    constexpr unsigned ring=0x4a000;
    for(unsigned i=0;i<0x2000;++i){
        memory.set(MemArea_Y,ring+i,0);
        if(ram.write(mem::Area::y,ring+i,0)!=mem::Status::applied)throw std::runtime_error("Native cold ring");
    }
    const auto publish=[&](mem::Area area,unsigned at,Word value){
        const auto original=std::array<EMemArea,3>{MemArea_X,MemArea_Y,MemArea_P}[unsigned(area)];
        memory.set(original,at,unsigned(value)&0xffffffu);
        if(ram.write(area,at,value)!=mem::Status::applied)throw std::runtime_error("Native cold state");
    };
    publish(mem::Area::y,0x55247,ring);
    publish(mem::Area::x,0x17,ring);
    constexpr unsigned loopLA=0x41300,loopLC=13;
    if(runClear){
        for(unsigned i=0;i<=ti::canonical_startup::controlClearWords+1;++i){
            const unsigned address=ti::canonical_startup::controlClearBase-1+i;
            publish(mem::Area::y,address,0x80+Word(i));
        }
        writeReg(dsp,Reg_LA,loopLA);
        writeReg(dsp,Reg_LC,loopLC);
    }
    if(runMatrix){
        publish(mem::Area::y,2,0x51);
        for(unsigned i=0;i<22;++i)publish(mem::Area::x,0x481aa+i,0x80+Word(i));
        for(unsigned i=0;i<96;++i)for(auto area:{mem::Area::x,mem::Area::y})
            publish(area,0xcf2+i,0x300+Word(i));
    }
    if(runDefaults)for(const auto& store:ti::boot_ram::controlDefaultStores)
        publish(store.area,store.address,0x23);
    const std::array<mem::Seed,8> partWords{{
        {mem::Area::x,0xcd6,0x712},{mem::Area::x,0xcd7,0xce1},{mem::Area::x,0xcd8,0x718},
        {mem::Area::y,0xcd7,0xce1},{mem::Area::x,0xcda,0},{mem::Area::y,0xb47,0x31},
        {mem::Area::y,0xb48,0x400},{mem::Area::y,0xb49,0x39}
    }};
    if(runParts)for(std::size_t i=0;i<partWords.size();++i){
        const auto& word=partWords[i];
        publish(word.area,word.address,(i==1||i==3||i==4||i==6)?0x23:word.value);
    }
    constexpr unsigned installedCatalog=0x55d05;
    if(runCatalog){
        for(const auto& store:ti::boot_ram::lateControlDefaultStores)
            publish(store.area,store.address,0x51);
        if(retainCatalog)publish(mem::Area::y,catalog::catalogPointer,installedCatalog);
    }
    if(slave)publish(mem::Area::p,0x7e,0x0d0d3f);
    writeReg(dsp,Reg_SR,0);
    writeReg(dsp,Reg_SP,0);
    writeReg(dsp,Reg_R7,ring);
    writeReg(dsp,Reg_N7,16);
    writeReg(dsp,Reg_M7,0x1fff);
    writeReg(dsp,Reg_X0,0x2000);
    x.disableTimers(true);
    x.getHDI08().writePortControlRegister(1);
    x.getHDI08().writeHDR(slave?0x8000:0);
    x.getHDI08().setTransmitDataAlwaysEmpty(true);
    for(unsigned i=0;i<6;++i)equal(x.getDMA().getDCR(i),0,"Cold DMA inactive");

    auto& actualClock=x.getEsaiClock();
    actualClock.setEnabled(false);
    actualClock.setExternalClockFrequency(12288000);
    actualClock.setPCTL(0xf02000);
    constexpr unsigned period=96;
    actualClock.setCyclesPerSample(period);
    actualClock.setClockSource(EsxiClock::ClockSource::Instructions);
    actualClock.setEsaiDivider(&x.getEsai(),2);
    actualClock.setEsaiDivider(&y.getEsai(),0);
    actualClock.setEsaiCounter(&x.getEsai(),0);
    actualClock.setEsaiCounter(&y.getEsai(),0);

    boardPrelude::State<> device;
    auto& board=device.audio;
    device.dmaClock.reset(0);
    if(!device.dma0.prepareActualDisabled(0,0,0,0,false))
        throw std::runtime_error("Native dormant DMA");
    if(device.host.prepareActual({0,2,1,0,slave?0x8000:0,{},0,0,false,true},
                                 nullptr,0,nullptr,0)!=hdi::Status::applied)
        throw std::runtime_error("Native cold HDI state");
    audio::Input input;
    input.serialInput.dma.prepared=true;
    input.serialInput.output={{{true,true},{true,true}}};
    input.digitalOutput={true,true};
    const audio::port::RxFrame silentPeer;
    input.serialInput.receive={&silentPeer,&silentPeer};
    if(board.dax.prepareActualConstruction()!=audio::digital::Status::applied)throw std::runtime_error("Native DAX setup");
    if(board.dax.clocks(actualClock.getSpeedInHz(),12288000)!=audio::digital::Status::applied)throw std::runtime_error("Native DAX clocks");
    if(!slave)for(auto pair:{std::pair<unsigned,Word>{0xffffd0,8},{0xffffd6,3},{0xffffd7,3}}){
        x.write(pair.first,unsigned(pair.second));
        if(board.dax.write(pair.first,pair.second,0)!=audio::digital::Status::applied)
            throw std::runtime_error("Native role DAX control");
    }
    std::vector<unsigned> originalFrames;
    for(unsigned bank=0;bank<2;++bank){
        auto& port=board.ports[bank];
        auto& actual=bank?y.getEsai():x.getEsai();
        const auto geometry=bank?(slave?0x800508u:0xa00508u):0x040200u;
        if(port.prepareActualReset(bank?audio::port::Bank::y:audio::port::Bank::x,false,true,true)!=audio::port::Status::applied)
            throw std::runtime_error("Native reset serial interface");
        actual.setWriteTxCallback([&,bank](std::uint64_t&,const Esai::TxFrame&){originalFrames.push_back(bank);});
        // Explicit cold-silent peer frames keep the stock input FIFO
        // supplying each real slot without replacing its receive callback.
        actual.writeEmptyAudioIn(receiverRun==ReceiverRun::off?32:1024);
        actual.writeTransmitClockControlRegister(geometry);
        actual.writeReceiveClockControlRegister(geometry);
        actual.writeReceiveControlRegister(bank?0x517903:0x007d01);
        if(port.writeTCCR(signedWord(geometry))!=audio::port::Status::applied||
           port.writeRCCR(signedWord(geometry))!=audio::port::Status::applied||
           port.writeRCR(signedWord(bank?0x517903:0x007d01)).status!=audio::port::Status::applied)
            throw std::runtime_error("Native serial port geometry");
    }
    actualClock.setEnabled(true);
    std::array<irq::Pending,2> pending{};
    unsigned pendingCount=0;
    for(unsigned bank=0;bank<2;++bank){
        auto& actual=bank?y.getEsai():x.getEsai();
        const unsigned control=bank?0xd17903:0x007d1c;
        actual.writeTransmitControlRegister(control);
        const auto set=board.ports[bank].writeTCR(signedWord(control),true,input.serialInput.dma,input.serialInput.output[bank]);
        if(set.status!=audio::port::Status::applied)throw std::runtime_error("Native cold TX enable");
        for(unsigned j=0;j<set.effects.requestCount;++j){
            pending[pendingCount++]={set.effects.requests[j],0};
            equal(dsp.hasPendingInterrupt(set.effects.requests[j]),true,"Original cold IRQ pending");
        }
    }
    equal(pendingCount,1,"Initial Y transmit exception population");
    actualClock.restartClock();
    x.resetDelayCycles(0,period);
    dsp.setPC(call::entry);
    call::Cursor cursor;
    cursor.cpu.stage=ti::canonical_cold_role::Stage::complete;
    cursor.cpu.counters={0,0,true,true};
    cursor.cpu.registers.m.fill(0xffffff);
    cursor.cpu.registers.m[7]=0x1fff;
    cursor.cpu.registers.r[7]=ring;
    cursor.cpu.registers.n[7]=16;
    cursor.cpu.registers.x0=0x2000;
    cursor.pc=call::entry;

    clocking::Snapshot configuration;
    configuration.source=clocking::Source::instructions;
    configuration.externalHz=12288000;
    configuration.speedHz=actualClock.getSpeedInHz();
    configuration.pctl=0xf02000;
    configuration.fixedPeriod=period;
    configuration.speedPercent=100;
    configuration.interfaceCount=2;
    configuration.interfaces[0].tx.divider=2;
    configuration.interfaces[0].rx.divider=2;
    for(auto& interface:configuration.interfaces)interface.transmit=interface.receive=true;
    configuration.enabled=configuration.prepared=configuration.phaseKnown=true;
    if(board.serialClock.prepareActualRestart(configuration,cursor.cpu.counters)!=clocking::Status::ready)
        throw std::runtime_error("Native clock phase");
    ti::canonical_serial_sync::Mode mode;
    mode.mask=0;
    if(board.interrupts.prepareActual({0,mode,true,true},pending.data(),pendingCount,true)!=irq::Status::ready)
        throw std::runtime_error("Native initial IRQ facts");

    const auto read=[&](ti::wave_cache::Space area,unsigned at){return ram.read(area,at);};
    const auto code=[&](unsigned at){return ram.read(mem::Area::p,at);};
    const auto pc=[&](){return unsigned(dsp.getPC().var);};
    auto sync=call::Sync<Writes>{};
    Writes writes;
    ti::canonical_bus::Peripherals prototypeEffects;
    if(runPrototype&&prototypeEffects.prepareActual(nullptr,0)!=ti::canonical_bus::Status::applied)
        throw std::runtime_error("Cold prototype IRQ publication owner");
    const auto retireWrites=[&]{
        if(ti::canonical_bus::publish(ram,prototypeEffects,writes)!=ti::canonical_bus::Status::applied)
            throw std::runtime_error("Cold prototype IRQ store publication");
        writes.clear();
    };
    bool inSync=false,enteredHost=false,enteredClear=false,enteredMatrix=false,enteredDefaults=false;
    std::optional<unsigned> defaultsSavedStatus;
    unsigned defaultsInterrupts=0,defaultsWords=0;
    bool enteredParts=false;
    partDefaults::Context partContext;
    unsigned partWordsChecked=0,partInterrupts=0;
    bool enteredCatalog=false;
    std::optional<unsigned> catalogSavedStatus;
    unsigned catalogWords=0,catalogInterrupts=0;
    bool enteredPrototype=false;
    prototype::Context prototypeContext;
    unsigned prototypeInterrupts=0;
    bool enteredReceivers=false,enteredLastPrototype=false;
    receivers::Context receiverContext;
    unsigned receiverInterrupts=0,receiverSteps=0,receiverCalls=0,sentinelReturns=0;
    constexpr unsigned shortenedFirstRows=10,shortenedSecondRows=12;
    const unsigned firstReceiverBoundary=0x504ed;
    const auto insidePrototype=[&]{return enteredPrototype&&(!enteredReceivers||enteredLastPrototype);};
    using PrototypePoint=std::array<std::uint64_t,15>;
    using PrototypeWords=std::array<unsigned,2*prototype::voiceWords*prototype::voices+prototype::scalarWords*prototype::voices>;
    struct PrototypeObservation {PrototypePoint point;PrototypeWords words;};
    std::vector<PrototypeObservation> nativePrototype,originalPrototype;
    const auto forPrototypeWords=[](const auto& visit){
        for(auto area:{mem::Area::x,mem::Area::y})
            for(unsigned i=0;i<prototype::voiceWords*prototype::voices;++i)visit(area,prototype::voiceBase+i);
        for(unsigned i=0;i<prototype::scalarWords*prototype::voices;++i)visit(mem::Area::x,prototype::scalarBase+i);
    };
    const auto prototypeWords=[&](const auto& readWord){
        PrototypeWords values;
        unsigned index=0;
        forPrototypeWords([&](mem::Area area,unsigned at){values[index++]=readWord(area,at);});
        return values;
    };
    const auto originalPrototypeWords=[&]{
        return prototypeWords([&](mem::Area area,unsigned at){return memory.get(area==mem::Area::x?MemArea_X:MemArea_Y,at);});
    };
    const auto nativePrototypeWords=[&]{
        return prototypeWords([&](mem::Area area,unsigned at){
            // Fresh original physical RAM is zero before any loader or live store.
            // Runtime native reads still reject absent source words.
            return unsigned(ram.read(area,at).value_or(0))&0xffffffu;
        });
    };
    hostSetup::Context hostContext;
    controlClear::Context clearContext;
    matrix::Context matrixContext;
    if(runClear)clearContext.loop={loopLA,loopLC,{}};
    using LoopPoint=std::array<std::uint64_t,5>;
    std::vector<LoopPoint> nativeLoop,originalLoop;
    using MatrixPoint=std::array<std::uint64_t,10>;
    using MatrixWords=std::array<unsigned,215>;
    struct MatrixObservation {MatrixPoint point;MatrixWords words;};
    std::vector<MatrixObservation> nativeMatrix,originalMatrix;
    const auto matrixWords=[](const auto& readWord){
        MatrixWords values;
        unsigned index=0;
        values[index++]=readWord(mem::Area::y,2);
        for(unsigned i=0;i<22;++i)values[index++]=readWord(mem::Area::x,0x481aa+i);
        for(unsigned i=0;i<96;++i)for(auto area:{mem::Area::x,mem::Area::y})
            values[index++]=readWord(area,0xcf2+i);
        return values;
    };
    const auto originalMatrixWords=[&]{
        return matrixWords([&](mem::Area area,unsigned at){return memory.get(area==mem::Area::x?MemArea_X:MemArea_Y,at);});
    };
    const auto nativeMatrixWords=[&]{
        return matrixWords([&](mem::Area area,unsigned at){return unsigned(ram.read(area,at).value())&0xffffffu;});
    };
    unsigned loopInterrupts=0,matrixInterrupts=0;
    const auto matrixLoopPoint=[](unsigned address,unsigned status){
        return address>=0x51dc9&&address<0x51e09&&(status&0x8000u);
    };
    const auto prototypeLoopPoint=[](unsigned address,unsigned status){
        return address>=0x52f46&&address<0x52f6e&&(status&0x8000u);
    };
    if(runClear)x.setExecCallback([&](){
        if(pc()==controlClear::loopBody)
            originalLoop.push_back({dsp.getInstructionCounter(),readReg(dsp,Reg_R5),
                                    readReg(dsp,Reg_LA),readReg(dsp,Reg_LC),readReg(dsp,Reg_SSH)});
        if(runMatrix&&matrixLoopPoint(pc(),readReg(dsp,Reg_SR)))
            originalMatrix.push_back({{dsp.getInstructionCounter(),dsp.getCycles(),pc(),readReg(dsp,Reg_R0),
                readReg(dsp,Reg_R1),readReg(dsp,Reg_R4),readReg(dsp,Reg_SR),readReg(dsp,Reg_LA),
                readReg(dsp,Reg_LC),readReg(dsp,Reg_SSH)},originalMatrixWords()});
        if(runPrototype&&prototypeLoopPoint(pc(),readReg(dsp,Reg_SR)))
            originalPrototype.push_back({{dsp.getInstructionCounter(),dsp.getCycles(),pc(),readReg(dsp,Reg_R0),
                readReg(dsp,Reg_R1),readReg(dsp,Reg_R2),readReg(dsp,Reg_SR),readReg(dsp,Reg_LA),
                readReg(dsp,Reg_LC),readReg(dsp,Reg_SP),readReg(dsp,Reg_SSH),readReg(dsp,Reg_SSL),
                readReg(dsp,Reg_X0),readReg(dsp,Reg_X1),x.getTargetClock()},originalPrototypeWords()});
        return IPeripherals::MaxDelayCycles;
    });
    hostSetup::Effects hostEffects;
    unsigned hostIRQs=0,hostWakes=0,hostRAM=0;
    std::uint64_t nextHostPrelude=0;
    const auto applyWake=[&](std::optional<std::uint64_t> wake){
        if(wake)nextHostPrelude=std::min(nextHostPrelude,*wake);
    };
    Word queuedWord=0;
    unsigned pointerBefore=0,ringPointer=slave?0x27:0x25;
    const bool matchedVoice=receiverRun==ReceiverRun::amplitudeMatched;
    const bool amplitudeReturn=receiverRun==ReceiverRun::amplitudeReturn||matchedVoice;
    const bool linkedSection=receiverRun==ReceiverRun::sectionLinked;
    const bool directedNoise=receiverRun==ReceiverRun::noiseAuthored;
    const bool noiseRun=directedNoise||receiverRun==ReceiverRun::noise;
    const bool sectionRun=noiseRun||linkedSection||receiverRun==ReceiverRun::sectionVolume;
    const bool amplitudeRun=sectionRun||amplitudeReturn||receiverRun==ReceiverRun::amplitude||receiverRun==ReceiverRun::amplitudeAuthored;
    const bool authoredAmplitude=receiverRun==ReceiverRun::amplitudeAuthored||matchedVoice;
    const bool mixerRun=amplitudeRun||receiverRun==ReceiverRun::mixer||receiverRun==ReceiverRun::mixerControls;
    const bool oscillatorRun=mixerRun||receiverRun==ReceiverRun::oscillators||receiverRun==ReceiverRun::oscillatorControls;
    const bool directedOsc=receiverRun==ReceiverRun::oscillatorControls||receiverRun==ReceiverRun::mixerControls;
    const auto stop=noiseRun?0x4fec3:
        sectionRun?0x4fe8d:
        amplitudeReturn?0x4fcc1:
        amplitudeRun?receivers::voiceUpdateLoop:
        mixerRun?0x4fca2:
        oscillatorRun?0x4fb9b:
        receiverRun==ReceiverRun::firstWave?0x4fbea:
        receiverRun==ReceiverRun::actualPrefix?firstReceiverBoundary:
        receiverRun==ReceiverRun::shortTables?catalog::afterCatalog:
        runPrototype?prototype::terminal:runCatalog?(retainCatalog?catalog::afterCatalog:catalog::catalogEntry):
        runParts?partDefaults::terminal:runDefaults?defaults::terminal:runMatrix?matrix::terminal:
        runClear?controlClear::terminal:runHost?hostSetup::terminal:call::terminal;
    unsigned longReturns=0,fastReturns=0,ordinary=0,ticks=0;
    std::vector<unsigned> nativeFrames;
    const auto ensure=[&](std::uint64_t native,std::uint64_t expected,const char* message){
        if(native!=expected)std::cerr<<"role="<<slave<<" pc=0x"<<std::hex<<pc()
                                     <<" at="<<dsp.getInstructionCounter()<<std::dec<<'\n';
        equal(native,expected,message);
    };
    const auto advanceNative=[&](){
        const auto before=cursor.cpu.counters;
        const auto oldPC=cursor.pc;
        if(runCatalog&&oldPC==catalog::entry)enteredCatalog=true;
        if(runPrototype&&oldPC==prototype::entry&&!enteredPrototype){
            prototypeContext.inheritedLA=partContext.loop.address;
            prototypeContext.inheritedLC=partContext.loop.count;
            enteredPrototype=true;
            retireWrites();
            if(stampDestinations)forPrototypeWords([&](mem::Area area,unsigned at){
                const auto first=at>=prototype::scalarBase?prototype::scalarBase+prototype::scalarWords:
                                                          prototype::voiceBase+prototype::voiceWords;
                if(at>=first)publish(area,at,Word(0x321000+(at&0xfff)+unsigned(area)));
            });
        }
        if(receiverRun!=ReceiverRun::off&&oldPC==receivers::entry&&!enteredReceivers){
            enteredReceivers=true;
            receiverContext.inheritedLA=prototypeContext.loopAddress();
            receiverContext.inheritedLC=prototypeContext.loopCount();
            if(receiverRun==ReceiverRun::shortTables){
                // Directed controls use the authentic sentinel on each table.
                // The unmodified catalog prefix runs separately with its own data.
                publish(mem::Area::x,receivers::firstTable+2*shortenedFirstRows+1,receivers::sentinel);
                publish(mem::Area::x,receivers::secondTable+2*shortenedSecondRows+1,receivers::sentinel);
                publish(mem::Area::x,receivers::firstTable+2,0x260000);
                publish(mem::Area::x,receivers::firstTable+2*5,0x218000);
                publish(mem::Area::x,receivers::secondTable+1,0x101);
                publish(mem::Area::x,0xc6e,0x400000);
            }
            if(authoredAmplitude){
                const auto sourceRow=receivers::firstTable+33*2;
                ensure(unsigned(ram.read(mem::Area::x,sourceRow+1).value()),0x4fca2,
                       "Authored balance receiver descriptor");
                publish(mem::Area::x,sourceRow,Word(authoredBalance<<16));
            }
            if(linkedSection){
                for(unsigned row=0;row<4;++row)
                    publish(mem::Area::x,receivers::firstTable+2*(33+row),Word(sectionBytes[row]<<16));
                // P5040F reads this four-word descriptor. Supply the original
                // link and curve from its actual table for the directed case.
                const auto descriptor=0x453e0+4*sectionBytes[4];
                const auto link=ram.read(mem::Area::y,descriptor);
                const auto curve=ram.read(mem::Area::y,descriptor+3);
                if(!link||!*link||!curve||*curve<0x4541c)
                    throw std::runtime_error("Missing active section filter descriptor");
                const auto part=ti::canonical_cold_part_address::singlePart;
                publish(mem::Area::x,part+0x25,*link);
                publish(mem::Area::y,part+0x24,*curve);
            }
            if(directedNoise){
                constexpr std::array<unsigned,2> indices{{37,39}};
                constexpr std::array<unsigned,2> targets{{0x4fe8d,0x4fe92}};
                for(unsigned i=0;i<indices.size();++i){
                    const auto row=receivers::firstTable+2*indices[i];
                    ensure(unsigned(ram.read(mem::Area::x,row+1).value()),targets[i],"Authored noise receiver descriptor");
                    publish(mem::Area::x,row,Word(noiseBytes[i]<<16));
                }
            }
            if(directedOsc){
                const auto setValue=[&](unsigned row,Word value){
                    publish(mem::Area::x,receivers::firstTable+row*2,value);
                };
                // Preserve the live descriptors. Exercise a flagged pan word,
                // both pitch normalization directions and a fractional wave selector.
                publish(mem::Area::y,0xc6b,1);
                setValue(10,0x7f0000);
                setValue(19,0x7f0000);
                setValue(20,0x68aaaa);
                setValue(21,0x7f0000);
                setValue(24,0x028000);
                setValue(25,0x187777);
                if(mixerRun){
                    setValue(26,0x455500);
                    setValue(27,0x401234);
                    setValue(28,0x125400);
                    setValue(29,0x500001);
                    setValue(30,0x3ac000);
                    setValue(31,0x280000);
                }
            }
        }
        if(matchedVoice&&oldPC==receivers::voiceUpdateLoop&&
           cursor.cpu.registers.r[2]==0x7c&&
           ram.read(mem::Area::x,0x7c)!=cursor.cpu.registers.x0){
            publish(mem::Area::x,0x7c,cursor.cpu.registers.x0);
        }
        if(enteredReceivers&&oldPC==prototype::lastCall)enteredLastPrototype=true;
        if(runDefaults&&oldPC==defaults::entry)enteredDefaults=true;
        if(runParts&&oldPC==partDefaults::entry&&!enteredParts){
            partContext.loop=matrixContext.loop;
            enteredParts=true;
        }
        hostEffects={};
        if(runClear&&oldPC==controlClear::entry)enteredClear=true;
        if(runMatrix&&oldPC==matrix::entry&&!enteredMatrix){
            matrixContext.loop=clearContext.loop;
            enteredMatrix=true;
        }
        if(runHost&&oldPC==hostSetup::entry&&!enteredHost){
            enteredHost=true;
            nextHostPrelude=x.getTargetClock();
            if(queueHost){
                queuedWord=slave?0x35c400:0x35c480;
                const TWord word=unsigned(queuedWord);
                pointerBefore=memory.get(MemArea_X,ringPointer);
                x.getHDI08().writeRX(&word,1);
                const auto queued=device.host.enqueueRX(before.instructions,&word,1);
                ensure(unsigned(queued.status),unsigned(hdi::Status::applied),"Cold HDI explicitly queued word");
                applyWake(queued.wakeAt);
            }
        }
        irq::Context context{before.instructions,mode,true,true};
        const auto decision=board.interrupts.before(context);
        bool ordinaryHere=true,fast=false;
        if(decision.status==irq::Status::admit&&clearContext.loop.saved)++loopInterrupts;
        if(decision.status==irq::Status::admit&&matrixContext.loop.saved)++matrixInterrupts;
        if(decision.status==irq::Status::admit&&enteredDefaults&&!enteredParts)++defaultsInterrupts;
        if(decision.status==irq::Status::admit&&enteredParts&&!enteredCatalog)++partInterrupts;
        if(decision.status==irq::Status::admit&&enteredCatalog&&!enteredPrototype)++catalogInterrupts;
        if(decision.status==irq::Status::admit&&insidePrototype())++prototypeInterrupts;
        if(decision.status==irq::Status::admit&&enteredReceivers&&!enteredLastPrototype)++receiverInterrupts;
        if(decision.status==irq::Status::admit&&
           (decision.vector==hdi::rxVector||decision.vector==hdi::txVector)){
            if(!enteredHost||inSync)throw std::runtime_error("HDI IRQ outside the declared host setup");
            const auto result=hostIRQ::dispatch(cursor.cpu.registers,device.host,board.interrupts,before,context,
                {cursor.pc,cursor.cpu.status,true,true,true,true,true},read,code,writes,64);
            if(result.status!=hostIRQ::DispatchStatus::applied){
                std::cerr<<"HDI vector=0x"<<std::hex<<decision.vector<<std::dec
                         <<" status="<<unsigned(result.status)<<" body="<<unsigned(result.handler.status)<<'\n';
                throw std::runtime_error("Cold host IRQ");
            }
            ensure(cursor.pc,0x523ca,"Cold HDI IRQ arrives before first TX pointer store");
            ensure(result.handler.returnedPC,cursor.pc,"Cold HDI actual continuation");
            ensure(result.handler.returnedStatus,cursor.cpu.status,"Cold HDI restored SR");
            ensure(decision.vector,hdi::rxVector,"Cold HDI receive only");
            ensure(unsigned(result.handler.kind),unsigned(slave?hostIRQ::Kind::receiveLong:hostIRQ::Kind::receiveShort),
                   "Cold HDI receive ring");
            cursor.cpu.counters=result.counters;
            mode=result.context.mode;
            ordinaryHere=false;
            applyWake(result.earliestWake);
            ++hostIRQs;
        }else if(decision.status==irq::Status::admit){
            if(inSync)writes=sync.session().provisionalWrites();
            auto returned=cursor.cpu.registers;
            const auto result=audio::interrupt(board,returned,before,context,
                {cursor.pc,cursor.cpu.status,true,true,true,true},read,code,writes,64);
            if(result.status!=ti::canonical_esai_irq_dispatch::Status::applied){
                std::cerr<<"IRQ 0x"<<std::hex<<decision.vector<<std::dec<<" status="<<unsigned(result.status)
                         <<" handler="<<unsigned(result.handler.status)<<'\n';
                throw std::runtime_error("Cold wait IRQ body");
            }
            if(inSync){
                ensure(unsigned(sync.acceptInterrupt(cursor,result,writes,returned,board.ports[0],true)),
                       unsigned(call::SyncStatus::waiting),"Native serial accepted IRQ return");
            }else{
                cursor.cpu.registers=returned;
                cursor.cpu.counters=result.counters;
            }
            if(enteredPrototype)retireWrites();
            mode=result.context.mode;
            fast=result.handler.fast;
            ordinaryHere=fast;
            fastReturns+=fast;
            longReturns+=!fast;
        }else if(decision.executePeripherals&&(enteredHost?nextHostPrelude:x.getTargetClock())<=before.instructions){
            audio::Result result;
            if(enteredHost){
                if(enteredPrototype&&prototypeLoopPoint(oldPC,cursor.cpu.status)){
                    const auto& r=cursor.cpu.registers;
                    nativePrototype.push_back({{before.instructions,before.cycles,oldPC,r.r[0],r.r[1],r.r[2],
                        cursor.cpu.status,prototypeContext.loopAddress(),prototypeContext.loopCount(),
                        cursor.stack.size,cursor.stack.top[0],cursor.callSavedStatus.value(),
                        unsigned(r.x0)&0xffffffu,unsigned(r.x1)&0xffffffu,nextHostPrelude},nativePrototypeWords()});
                }
                const auto prelude=boardPrelude::service(device,before,context,input,writes);
                if(!prelude)throw std::runtime_error("Native cold host prelude");
                result=prelude.audio;
                nextHostPrelude=prelude.nextVisitAt;
                if(clearContext.loop.saved)
                    nativeLoop.push_back({before.instructions,cursor.cpu.registers.r[5],
                                          clearContext.loop.address,clearContext.loop.count,cursor.stack.top[0]});
                if(enteredMatrix&&matrixLoopPoint(oldPC,cursor.cpu.status))
                    nativeMatrix.push_back({{before.instructions,before.cycles,oldPC,cursor.cpu.registers.r[0],
                        cursor.cpu.registers.r[1],cursor.cpu.registers.r[4],cursor.cpu.status,
                        matrixContext.loop.address,matrixContext.loop.count,cursor.stack.top[0]},nativeMatrixWords()});
            }else{
                result=audio::service(board,before,context,input);
                if(!result)throw std::runtime_error("Native cold audio prelude");
            }
            ticks+=result.serialResult.clockResult.tick;
            for(unsigned j=0;j<result.serialResult.publicationCount;++j)
                if(result.serialResult.publications[j].transmit)nativeFrames.push_back(result.serialResult.publications[j].bank);
        }

        if(ordinaryHere){
            ++ordinary;
            if(inSync){
                const auto serialStatus=sync.step(cursor,board.ports[0],board.dax,input.serialInput.dma,
                                      input.serialInput.output[0],true,true,read);
                if(serialStatus!=call::SyncStatus::waiting&&serialStatus!=call::SyncStatus::returned){
                    std::cerr<<"Native serial step status="<<unsigned(serialStatus)<<" at PC=0x"<<std::hex<<oldPC<<std::dec<<'\n';
                    throw std::runtime_error("Native P52000 body");
                }
                mode=sync.session().mode();
                if(fast){
                    const irq::Context after{cursor.cpu.counters.instructions,mode,true,true};
                    if(board.interrupts.completeFastOrdinary(after)!=irq::Status::ready||!sync.finishFastOrdinary(after))
                        throw std::runtime_error("Native fast IRQ ordinary instruction");
                }
                if(serialStatus==call::SyncStatus::returned)inSync=false;
            }else if(oldPC==call::entry){
                ensure(unsigned(call::enter(cursor,false)),unsigned(call::Status::unavailable),"Cold prelude rejection");
                ensure(unsigned(call::enter(cursor,true)),unsigned(call::Status::applied),"Cold serial BSR");
                mode.prevented=fast;
                ensure(unsigned(sync.begin(cursor,writes,mode)),unsigned(call::SyncStatus::ready),"Native serial entry");
                inSync=true;
                if(fast&&board.interrupts.completeFastOrdinary({cursor.cpu.counters.instructions,mode,true,true})!=irq::Status::ready)
                    throw std::runtime_error("Native BSR after fast IRQ");
            }else{
                if(enteredLastPrototype&&oldPC==catalog::catalogReturn){
                    ensure(unsigned(catalog::returnFromCatalog(cursor,catalogSavedStatus,true)),
                           unsigned(catalog::Status::applied),"Cold catalog final return");
                }else if(insidePrototype()){
                    ensure(unsigned(prototype::step(cursor,prototypeContext,ram,false)),
                           unsigned(prototype::Status::unavailable),"Cold prototype prelude rejection");
                    ensure(unsigned(prototype::step(cursor,prototypeContext,ram,true)),
                           unsigned(prototype::Status::applied),"Cold prototype continuation");
                }else if(enteredReceivers){
                    ensure(unsigned(receivers::step(cursor,receiverContext,ram,false)),
                           unsigned(receivers::Status::unavailable),"Cold receiver prelude rejection");
                    ensure(unsigned(receivers::step(cursor,receiverContext,ram,true)),
                           unsigned(receivers::Status::applied),"Cold receiver continuation");
                    ++receiverSteps;
                    receiverCalls+=oldPC==receivers::rowDispatch;
                    sentinelReturns+=oldPC==0x101&&
                        (cursor.pc==0x52f3f||cursor.pc==prototype::lastCall);
                }else if(enteredCatalog){
                    ensure(unsigned(catalog::step(cursor,catalogSavedStatus,ram,false)),
                           unsigned(catalog::Status::unavailable),"Cold catalog prelude rejection");
                    ensure(unsigned(catalog::step(cursor,catalogSavedStatus,ram,true)),
                           unsigned(catalog::Status::applied),"Cold catalog continuation");
                }else if(enteredParts){
                    ensure(unsigned(partDefaults::step(cursor,partContext,ram,false)),
                           unsigned(partDefaults::Status::unavailable),"Cold part defaults prelude rejection");
                    ensure(unsigned(partDefaults::step(cursor,partContext,ram,true)),
                           unsigned(partDefaults::Status::applied),"Cold part defaults continuation");
                }else if(enteredDefaults){
                    ensure(unsigned(defaults::step(cursor,defaultsSavedStatus,ram,false)),
                           unsigned(defaults::Status::unavailable),"Cold defaults prelude rejection");
                    ensure(unsigned(defaults::step(cursor,defaultsSavedStatus,ram,true)),
                           unsigned(defaults::Status::applied),"Cold defaults continuation");
                }else if(enteredMatrix){
                    ensure(unsigned(matrix::step(cursor,matrixContext,ram,false)),
                           unsigned(matrix::Status::unavailable),"Cold matrix prelude rejection");
                    ensure(unsigned(matrix::step(cursor,matrixContext,ram,true)),
                           unsigned(matrix::Status::applied),"Cold matrix continuation");
                }else if(enteredClear){
                    ensure(unsigned(controlClear::step(cursor,clearContext,ram,false)),
                           unsigned(controlClear::Status::unavailable),"Cold control clear prelude rejection");
                    ensure(unsigned(controlClear::step(cursor,clearContext,ram,true)),
                           unsigned(controlClear::Status::applied),"Cold control clear continuation");
                }else if(enteredHost){
                    ensure(unsigned(hostSetup::step(cursor,hostContext,device.host,ram,false,hostEffects)),
                           unsigned(hostSetup::Status::unavailable),"Cold host prelude rejection");
                    ensure(unsigned(hostSetup::step(cursor,hostContext,device.host,ram,true,hostEffects)),
                           unsigned(hostSetup::Status::applied),"Cold host continuation");
                    if(hostEffects.hdiAccess)applyWake(hostEffects.hdiAccess->wakeAt);
                }else
                    ensure(unsigned(call::continueToSetup(cursor,ram,true)),unsigned(call::Status::applied),"Cold setup continuation");
                mode.prevented=fast;
                if(fast&&board.interrupts.completeFastOrdinary({cursor.cpu.counters.instructions,mode,true,true})!=irq::Status::ready)
                    throw std::runtime_error("Native continuation after fast IRQ");
            }
        }
    };

    const unsigned maxBoundaries=receiverRun==ReceiverRun::firstWave||oscillatorRun?3000u:1700u;
    const auto reachedStop=[&]{return cursor.pc==stop&&(!amplitudeReturn||receiverCalls==35);};
    ti::program_context::Journal sectionAggregate;
    bool sectionAggregatePending=false;
    unsigned sectionAggregateCalls=0,sectionAggregateWords=0;
    for(unsigned boundary=0;!reachedStop()&&boundary<maxBoundaries;++boundary){
        const bool noiseReceiver=noiseRun&&(cursor.pc==0x4fe8d||cursor.pc==0x4fe92);
        if(sectionRun&&!sectionAggregatePending&&
           (cursor.pc==0x4fcb8||cursor.pc==0x4fc9a||noiseReceiver)&&cursor.stack.top[0]==receivers::rowReturn){
            auto state=cursor.cpu.registers;
            const auto read=[&](ti::wave_cache::Space area,unsigned at){return ram.read(area,at);};
            sectionAggregate={};
            const auto candidate=ti::canonical_ordinary32_controls::process(cursor.pc,state,read,sectionAggregate);
            if(candidate!=ti::canonical_ordinary32_controls::Status::applied||!sectionAggregate.size())
                throw std::runtime_error("Native section aggregate did not produce writes");
            sectionAggregatePending=true;
        }
        const bool originalCountedLoop=(runClear&&cursor.pc==controlClear::loopEntry)||
            (enteredMatrix&&matrix::detail::loopStartingAt(cursor.pc))||
            (enteredParts&&cursor.pc==partDefaults::partLoopStart-2)||
            (insidePrototype()&&prototype::beginsOuterLoop(cursor.pc))||
            (enteredReceivers&&cursor.pc==receivers::voiceUpdateLoop);
        const auto before=cursor.cpu.counters;
        advanceNative();
        for(unsigned retired=0;dsp.getInstructionCounter()<cursor.cpu.counters.instructions;++retired){
            if(retired>=64)throw std::runtime_error("Original native owner did not return");
            dsp.execInterpreter();
        }
        if(originalCountedLoop){
            // The unchanged interpreter executes DO's body within its call.
            // Its physical board callbacks and completed loop epoch are
            // independently recorded; the native cursor still takes each
            // actual admitted ordinary instruction or IRQ separately.
            for(unsigned remaining=0;cursor.cpu.counters.instructions<dsp.getInstructionCounter();++remaining){
                if(remaining>(enteredPrototype?5000u:400u))throw std::runtime_error("Native cold DO not retired");
                advanceNative();
            }
        }
        ensure(cursor.pc,pc(),"Cold serial PC");
        if(sectionAggregatePending&&cursor.pc==receivers::rowReturn){
            for(std::size_t i=0;i<sectionAggregate.size();++i){
                const auto& word=*sectionAggregate.at(i);
                const auto latest=*sectionAggregate.latest(word.address);
                const auto bank=word.address>>24?MemArea_Y:MemArea_X;
                const auto original=memory.get(bank,word.address&0xffffffu);
                ensure(unsigned(latest)&0xffffffu,original,"Section aggregate original final word");
                ensure(unsigned(ram.readKey(word.address).value())&0xffffffu,original,
                       "Section timed original final word");
                ++sectionAggregateWords;
            }
            ++sectionAggregateCalls;
            sectionAggregatePending=false;
        }
        ensure(cursor.cpu.counters.instructions,dsp.getInstructionCounter(),"Cold serial instruction count");
        ensure(cursor.cpu.counters.cycles,dsp.getCycles(),"Cold serial cycle count");
        ensure(cursor.cpu.status,readReg(dsp,Reg_SR),"Cold serial SR");
        ensure(cursor.stack.size,readReg(dsp,Reg_SP),"Cold serial SP");
        if(cursor.stack.size){
            ensure(cursor.stack.top[0],readReg(dsp,Reg_SSH),"Cold serial SSH");
            ensure(*cursor.callSavedStatus,readReg(dsp,Reg_SSL),"Cold serial SSL");
        }
        ensure(cursor.cpu.registers.r[7],readReg(dsp,Reg_R7),"Cold serial R7");
        ensure(unsigned(cursor.cpu.registers.x0)&0xffffffu,readReg(dsp,Reg_X0),"Cold serial X0");
        for(unsigned bank=0;bank<2;++bank){
            const auto& actual=bank?y.getEsai():x.getEsai();
            const auto& port=board.ports[bank].snapshot();
            ensure(unsigned(port.tcr)&0xffffffu,actual.readTransmitControlRegister(),"Cold serial TCR");
            ensure(unsigned(port.status)&0xffffffu,actual.readStatusRegister(),"Cold serial status");
        }
        if(enteredClear){
            const auto& loop=enteredParts?partContext.loop:enteredMatrix?matrixContext.loop:clearContext.loop;
            ensure(enteredReceivers&&!enteredLastPrototype?receiverContext.loopAddress():enteredPrototype?prototypeContext.loopAddress():loop.address,readReg(dsp,Reg_LA),"Cold live loop LA");
            ensure(enteredReceivers&&!enteredLastPrototype?receiverContext.loopCount():enteredPrototype?prototypeContext.loopCount():loop.count,readReg(dsp,Reg_LC),"Cold live loop LC");
            ensure(cursor.cpu.registers.r[5],readReg(dsp,Reg_R5),"Cold control clear R5");
        }
        if(enteredMatrix){
            const auto& r=cursor.cpu.registers;
            ensure(r.r[0],readReg(dsp,Reg_R0),"Cold matrix R0");
            ensure(r.r[1],readReg(dsp,Reg_R1),"Cold matrix R1");
            ensure(r.r[4],readReg(dsp,Reg_R4),"Cold matrix R4");
            ensure(r.n[4],readReg(dsp,Reg_N4),"Cold matrix N4");
            ensure(unsigned(r.x1)&0xffffffu,readReg(dsp,Reg_X1),"Cold matrix X1");
            const auto bits=[](auto value){return std::uint64_t(value)&0xffffffffffffffull;};
            ensure(bits(r.a),readAccumulator(dsp,Reg_A2,Reg_A1,Reg_A0),"Cold matrix A");
            ensure(bits(r.b),readAccumulator(dsp,Reg_B2,Reg_B1,Reg_B0),"Cold matrix B");
        }
        if(enteredParts&&!enteredCatalog){
            for(const auto& word:partWords){
                const auto area=word.area==mem::Area::x?MemArea_X:MemArea_Y;
                const auto native=unsigned(ram.read(word.area,word.address).value())&0xffffffu;
                ensure(native,memory.get(area,word.address),"Cold part store boundary");
                ++partWordsChecked;
            }
            ensure(cursor.cpu.registers.n[1],readReg(dsp,Reg_N1),"Cold part N1");
            ensure(unsigned(cursor.cpu.registers.y1)&0xffffffu,readReg(dsp,Reg_Y1),"Cold part Y1");
        }
        if(enteredDefaults&&!enteredParts)for(const auto& store:ti::boot_ram::controlDefaultStores){
            const auto area=store.area==mem::Area::x?MemArea_X:MemArea_Y;
            const auto native=unsigned(ram.read(store.area,store.address).value())&0xffffffu;
            ensure(native,memory.get(area,store.address),"Cold default store boundary");
            ++defaultsWords;
        }
        if(enteredPrototype){
            ensure(cursor.cpu.registers.r[2],readReg(dsp,Reg_R2),"Cold prototype R2");
            for(unsigned reg=0;reg<3;++reg)
                ensure(cursor.cpu.registers.n[reg],readReg(dsp,EReg(Reg_N0+reg)),"Cold prototype N");
        }
        if(enteredReceivers&&!enteredLastPrototype){
            const auto& r=cursor.cpu.registers;
            for(unsigned reg=0;reg<8;++reg){
                ensure(r.r[reg],readReg(dsp,EReg(Reg_R0+reg)),"Cold receiver R");
                ensure(r.n[reg],readReg(dsp,EReg(Reg_N0+reg)),"Cold receiver N");
                ensure(r.m[reg],readReg(dsp,EReg(Reg_M0+reg)),"Cold receiver M");
            }
            ensure(unsigned(r.x1)&0xffffffu,readReg(dsp,Reg_X1),"Cold receiver X1");
            ensure(unsigned(r.y0)&0xffffffu,readReg(dsp,Reg_Y0),"Cold receiver Y0");
            ensure(unsigned(r.y1)&0xffffffu,readReg(dsp,Reg_Y1),"Cold receiver Y1");
            ensure(std::uint64_t(r.a)&0xffffffffffffffULL,readAccumulator(dsp,Reg_A2,Reg_A1,Reg_A0),"Cold receiver A");
            ensure(std::uint64_t(r.b)&0xffffffffffffffULL,readAccumulator(dsp,Reg_B2,Reg_B1,Reg_B0),"Cold receiver B");
            const auto liveWord=[&](mem::Area area,unsigned address){
                const auto originalArea=area==mem::Area::x?MemArea_X:MemArea_Y;
                ensure(unsigned(ram.read(area,address).value_or(0))&0xffffffu,
                       memory.get(originalArea,address),"Cold receiver live store");
            };
            for(unsigned address:{0x48479u,0x4847au,0x482e6u,0x481a6u,0x481a8u,0xc69u})
                liveWord(mem::Area::y,address);
            for(unsigned address:{0x482c6u,0xc34u,0xc68u,0xc6bu,0xc74u})liveWord(mem::Area::x,address);
            if(receiverRun==ReceiverRun::firstWave||oscillatorRun){
                for(unsigned offset:{1u,4u,5u,6u,0x11u,0x29u})
                    liveWord(mem::Area::x,0xc40+offset);
                liveWord(mem::Area::y,0xc6b);
            }
            if(oscillatorRun){
                for(unsigned offset:{1u,4u,5u,6u,0x11u})liveWord(mem::Area::y,0xc40+offset);
                for(unsigned address:{0xc3cu,0xc3du}){
                    liveWord(mem::Area::x,address);
                    liveWord(mem::Area::y,address);
                }
            }
            if(mixerRun){
                for(unsigned address:{0xc3eu,0xc34u,0xc36u,0xc42u,0xc4au})liveWord(mem::Area::y,address);
                for(unsigned address:{0xc4au,0xc50u})liveWord(mem::Area::x,address);
            }
            if(amplitudeRun){
                for(unsigned address:{0xc3fu,0xc40u,0xc4cu}){
                    liveWord(mem::Area::x,address);
                    liveWord(mem::Area::y,address);
                }
            }
            if(sectionRun){
                for(unsigned offset:{0x25u,0x26u,0x27u})liveWord(mem::Area::x,0xc40+offset);
                for(unsigned offset:{0xdu,0x24u,0x26u})liveWord(mem::Area::y,0xc40+offset);
            }
            if(noiseRun){
                liveWord(mem::Area::x,0xc53);
                liveWord(mem::Area::y,0xc53);
            }
            if(amplitudeReturn||sectionRun){
                liveWord(mem::Area::x,0x55fe4);
                liveWord(mem::Area::x,0x7c);
                liveWord(mem::Area::y,0x73);
            }
            for(unsigned row=0;row<shortenedFirstRows;++row)liveWord(mem::Area::x,receivers::firstTable+row*2);
        }
        if(enteredCatalog&&!enteredPrototype)for(const auto& store:ti::boot_ram::lateControlDefaultStores){
            const auto native=unsigned(ram.read(store.area,store.address).value())&0xffffffu;
            ensure(native,memory.get(MemArea_X,store.address),"Cold late default store boundary");
            ++catalogWords;
        }
        if(enteredHost){
            ensure(nextHostPrelude,x.getTargetClock(),"Cold host absolute peripheral deadline");
            ensure(unsigned(device.host.snapshot().portControl),x.read(hdi::hpcr,Nop),"Cold HPCR state");
            ensure(unsigned(device.host.snapshot().control),x.read(hdi::hcr,Nop),"Cold HCR state");
            ensure(unsigned(device.host.snapshot().data),x.read(hdi::hdr,Nop),"Cold HDI role latch retained");
            if(hostEffects.hdiAccess){
                ++hostWakes;
                ensure(hostEffects.hdiAccess->wakeAt.value(),before.instructions,"Cold host wake epoch");
                ensure(hostEffects.writeAt->cycles,before.cycles,"Cold host write model cycle");
                ensure(hostEffects.writeAt->instructions,before.instructions,"Cold host write instruction");
                ensure(x.getTargetClock()<=dsp.getInstructionCounter(),true,"Original host write wakes board");
            }
            if(hostEffects.memoryWrite){
                ++hostRAM;
                const auto& store=*hostEffects.memoryWrite;
                ensure(unsigned(store.value)&0xffffffu,memory.get(MemArea_X,store.address),"Cold host RAM write");
                ensure(unsigned(ram.read(store.area,store.address).value())&0xffffffu,
                       unsigned(store.value)&0xffffffu,"Cold native host RAM write");
            }
        }
        ensure(unsigned(board.dax.snapshot().portControl),x.read(0xffffd7,Nop),"Cold serial DAX port");
        if(nativeFrames!=originalFrames)throw std::runtime_error("Cold serial transmit callback order");
    }
    ensure(cursor.pc,stop,"Cold serial returned to real setup boundary");
    const bool finishedCatalog=receiverRun==ReceiverRun::shortTables;
    const auto outerFrame=[&]{
        return receiverRun==ReceiverRun::off?unsigned(runCatalog&&!retainCatalog):cursor.stack.size-1;
    };
    ensure(unsigned(ram.read(mem::Area::x,0x52033).value()),memory.get(MemArea_X,0x52033),"Cold setup vector publication");
    if(!longReturns||!fastReturns||!ticks||nativeFrames.empty())throw std::runtime_error("Vacant live serial control");
    if(runHost){
        ensure(hostWakes,3,"Cold setup HDI wake count");
        ensure(hostRAM,4,"Cold setup RAM count");
        ensure(hostIRQs,queueHost?1u:0u,"Cold setup RX IRQ count");
        ensure(device.host.rxCount(),0,"Cold native queue consumed");
        if(queueHost){
            const auto native=runPrototype?ram.read(mem::Area::x,pointerBefore):
                writes.latest(*ti::canonical_bus::key(ti::wave_cache::Space::x,pointerBefore));
            ensure(unsigned(native.value()),unsigned(queuedWord),"Actual queued word published by native handler");
            ensure(memory.get(MemArea_X,pointerBefore),unsigned(queuedWord),"Actual original queued word publication");
        }
    }
    if(runClear){
        if(!loopInterrupts||nativeLoop.empty()||nativeLoop!=originalLoop)
            throw std::runtime_error("Cold counted loop live prelude trace");
        for(unsigned i=0;i<=ti::canonical_startup::controlClearWords+1;++i){
            const unsigned address=ti::canonical_startup::controlClearBase-1+i;
            const unsigned expected=(i==0||i>ti::canonical_startup::controlClearWords)?0x80+i:0;
            ensure(unsigned(ram.read(mem::Area::y,address).value()),expected,"Cold native Y clear footprint");
            ensure(memory.get(MemArea_Y,address),expected,"Cold original Y clear footprint");
        }
        const auto outer=outerFrame();
        ensure(cursor.stack.size,outer+1,"Cold clear outer frame retained");
        ensure(cursor.stack.top[outer],0x51ffe,"Cold clear outer return address");
    }
    if(runMatrix){
        if(!matrixInterrupts||nativeMatrix.empty())
            throw std::runtime_error("Vacant cold matrix board coverage");
        ensure(nativeMatrix.size(),originalMatrix.size(),"Cold matrix live prelude count");
        for(std::size_t i=0;i<nativeMatrix.size();++i){
            const auto& native=nativeMatrix[i];
            const auto& original=originalMatrix[i];
            for(std::size_t j=0;j<native.point.size();++j)
                ensure(native.point[j],original.point[j],"Cold matrix live loop context");
            for(std::size_t j=0;j<native.words.size();++j)
                ensure(native.words[j],original.words[j],"Cold matrix RAM during live prelude");
        }
        const auto word=[&](mem::Area area,unsigned address){
            const auto original=memory.get(area==mem::Area::x?MemArea_X:MemArea_Y,address);
            ensure(unsigned(ram.read(area,address).value())&0xffffffu,original,"Cold matrix RAM footprint");
            return original;
        };
        ensure(word(mem::Area::y,2),0xff0000,"Matrix initialized");
        for(unsigned i=0;i<22;++i){
            const auto observed=word(mem::Area::x,0x481aa+i);
            ensure(observed,(i==0||i==21)?0x80+i:0u,"Cold source table clear and guards");
        }
        for(unsigned i=0;i<96;++i)for(auto area:{mem::Area::x,mem::Area::y}){
            const auto observed=word(area,0xcf2+i);
            if(i==0||i==95)ensure(observed,0x300+i,"Cold matrix adjacent guard");
        }
        const auto outer=outerFrame();
        ensure(cursor.stack.size,outer+1,"Cold matrix outer frame retained");
        ensure(cursor.stack.top[outer],0x51ffe,"Cold matrix outer return address");
    }
    if(runDefaults){
        ensure(defaultsInterrupts,slave?0u:3u,"Cold defaults IRQ coverage");
        const auto outer=outerFrame();
        ensure(cursor.stack.size,outer+1,"Cold defaults outer frame retained");
        ensure(cursor.stack.top[outer],0x51ffe,"Cold defaults outer return address");
        for(const auto& store:ti::boot_ram::controlDefaultStores){
            const auto got=unsigned(ram.read(store.area,store.address).value())&0xffffffu;
            // The directed matching-owner control replaces only the first
            // voice's sentinel after the real cold seed was installed.
            const auto expected=matchedVoice&&store.area==mem::Area::x&&store.address==0x7c?
                ti::canonical_cold_part_address::singlePart:unsigned(store.value)&0xffffffu;
            ensure(got,expected,"Cold default final value");
        }
    }
    if(runParts){
        const auto outer=outerFrame();
        ensure(cursor.stack.size,outer+1,"Cold part outer frame retained");
        ensure(cursor.stack.top[outer],0x51ffe,"Cold part outer return address");
        for(const auto& word:partWords){
            const auto native=unsigned(ram.read(word.area,word.address).value())&0xffffffu;
            ensure(native,unsigned(word.value)&0xffffffu,"Cold part default and adjacent guard");
        }
    }
    if(runCatalog){
        ensure(unsigned(ram.read(mem::Area::y,catalog::catalogPointer).value()),
               retainCatalog?installedCatalog:0u,"Cold catalog pointer retained");
        if(!retainCatalog&&!finishedCatalog)
            ensure(cursor.stack.top[outerFrame()-1],catalog::afterCatalog,"Cold catalog caller return");
        for(const auto& store:ti::boot_ram::lateControlDefaultStores){
            const auto native=unsigned(ram.read(store.area,store.address).value())&0xffffffu;
            ensure(native,unsigned(store.value)&0xffffffu,"Cold late default final value");
        }
    }
    if(runPrototype){
        if(!prototypeInterrupts||nativePrototype.empty())throw std::runtime_error("Vacant prototype board coverage");
        ensure(nativePrototype.size(),originalPrototype.size(),"Cold prototype live prelude count");
        for(std::size_t row=0;row<nativePrototype.size();++row){
            const auto& native=nativePrototype[row];
            const auto& original=originalPrototype[row];
            for(std::size_t column=0;column<native.point.size();++column){
                if(native.point[column]!=original.point[column])
                    std::cerr<<"prototype prelude row="<<row<<" column="<<column<<'\n';
                ensure(native.point[column],original.point[column],"Cold prototype live loop context");
            }
            for(std::size_t column=0;column<native.words.size();++column)
                ensure(native.words[column],original.words[column],"Cold prototype live RAM");
        }
        forPrototypeWords([&](mem::Area area,unsigned at){
            const auto original=memory.get(area==mem::Area::x?MemArea_X:MemArea_Y,at);
            ensure(unsigned(ram.read(area,at).value())&0xffffffu,original,"Cold prototype final RAM");
        });
        if(receiverRun==ReceiverRun::off)ensure(cursor.stack.size,2,"Cold prototype catalog caller and outer frames");
        if(!finishedCatalog)ensure(cursor.stack.top[outerFrame()-1],0x4f110,"Cold prototype catalog return address");
        ensure(cursor.stack.top[outerFrame()],0x51ffe,"Cold prototype outer return address");
    }
    if(receiverRun!=ReceiverRun::off){
        if(!receiverSteps||!receiverInterrupts)throw std::runtime_error("Vacant live receiver coverage");
        if(finishedCatalog){
            ensure(cursor.stack.size,1,"Cold catalog dispatcher frame");
            ensure(receiverCalls,shortenedFirstRows+shortenedSecondRows,"Directed native receiver call count");
            ensure(sentinelReturns,2,"Directed native sentinel returns");
            ensure(unsigned(ram.read(mem::Area::x,receivers::firstTable+2).value()),0x260000,
                   "Nonzero live receiver value retained");
        }else{
            ensure(cursor.stack.size,4,"First unsupported receiver reached with actual frames");
            ensure(cursor.stack.top[0],receivers::rowReturn,"First unsupported receiver caller");
            ensure(receiverCalls,noiseRun?41u:sectionRun?38u:amplitudeReturn?35u:mixerRun?34u:oscillatorRun?27u:receiverRun==ReceiverRun::firstWave?21u:11u,"Actual first catalog receiver selection count");
            if(sectionRun){
                ensure(sectionAggregateCalls,noiseRun?4u:2u,"Aggregate source-control calls");
                if(!sectionAggregateWords||sectionAggregatePending)
                    throw std::runtime_error("Incomplete section aggregate comparison");
                const auto first=unsigned(ram.read(mem::Area::x,0xc66).value());
                const auto second=unsigned(ram.read(mem::Area::x,0xc67).value());
                ensure(first==0x7fffff&&second==0x7fffff,!linkedSection,"Section filter link coefficient control");
                ensure(unsigned(ram.read(mem::Area::x,0x55fe4).value()),0x804,"Four source update markers");
            }
            if(noiseRun){
                const auto color=unsigned(ram.read(mem::Area::y,0xc53).value())&0xffffffu;
                const auto level=unsigned(ram.read(mem::Area::x,0xc53).value())&0xffffffu;
                ensure(color,directedNoise?noiseBytes[1]<<16:0x400000u,"Noise color receiver word");
                ensure(level!=0,directedNoise,"Noise level receiver non-neutrality");
            }
            if(amplitudeReturn){
                ensure(unsigned(ram.read(mem::Area::x,0x55fe4).value()),0x201,"Closed amplitude loop update marker");
                ensure(unsigned(ram.read(mem::Area::y,0x73).value()),matchedVoice?1u:0u,"Closed amplitude loop match control");
            }
        }
    }
    std::cout<<"PASS cold role "<<(slave?"slave":"master")<<" ordinary="<<ordinary
             <<" long="<<longReturns<<" fast="<<fastReturns<<" ticks="<<ticks
             <<" frames="<<nativeFrames.size();
    if(runHost)std::cout<<" wakes="<<hostWakes<<" host_ram="<<hostRAM<<" host_irq="<<hostIRQs;
    if(runClear)std::cout<<" clear_size="<<ti::canonical_startup::controlClearWords
                         <<" loop_preludes="<<nativeLoop.size()<<" loop_irqs="<<loopInterrupts;
    if(runMatrix)std::cout<<" matrix_preludes="<<nativeMatrix.size()<<" matrix_irqs="<<matrixInterrupts<<" matrix_ram=215"<<" matrix_prelude_words="<<nativeMatrix.size()*215;
    if(runDefaults)std::cout<<" defaults_words="<<defaultsWords<<" defaults_irqs="<<defaultsInterrupts;
    if(runParts)std::cout<<" part_words="<<partWordsChecked<<" part_irqs="<<partInterrupts;
    if(runCatalog)std::cout<<" catalog_words="<<catalogWords<<" catalog_irqs="<<catalogInterrupts
                           <<" catalog_retained="<<retainCatalog;
    if(runPrototype)std::cout<<" prototype_preludes="<<nativePrototype.size()
                            <<" prototype_irqs="<<prototypeInterrupts
                            <<" prototype_words="<<PrototypeWords{}.size()*(1+nativePrototype.size())
                            <<" prototype_canary="<<stampDestinations;
    if(receiverRun!=ReceiverRun::off)
        std::cout<<" receiver_steps="<<receiverSteps<<" receiver_irqs="<<receiverInterrupts
                 <<" receiver_calls="<<receiverCalls<<" receiver_sentinels="<<sentinelReturns
                 <<" receiver_short_tables="<<finishedCatalog
                 <<" receiver_directed_osc="<<directedOsc
                 <<" receiver_authored_balance="<<(authoredAmplitude?int(authoredBalance):-1)
                 <<" receiver_matched_voice="<<matchedVoice;
    if(sectionRun)
        std::cout<<" section_linked="<<linkedSection
                 <<" section_aggregate_calls="<<sectionAggregateCalls
                 <<" section_aggregate_words="<<sectionAggregateWords
                 <<" section_filter_1="<<std::hex<<(unsigned(ram.read(mem::Area::x,0xc66).value())&0xffffffu)
                 <<" section_filter_2="<<(unsigned(ram.read(mem::Area::x,0xc67).value())&0xffffffu)
                 <<" section_sub="<<(unsigned(ram.read(mem::Area::y,0xc4c).value())&0xffffffu)<<std::dec;
    if(noiseRun)
        std::cout<<" noise_authored="<<directedNoise
                 <<" noise_level="<<std::hex<<(unsigned(ram.read(mem::Area::x,0xc53).value())&0xffffffu)
                 <<" noise_color="<<(unsigned(ram.read(mem::Area::y,0xc53).value())&0xffffffu)<<std::dec;
    std::cout<<'\n';
}
}

int main(int argc,char** argv) try {
    alarm(25);
    const bool hostSetup=argc==3&&std::string(argv[2])=="--cold-host-setup";
    const bool controlClear=argc==3&&std::string(argv[2])=="--cold-control-clear";
    const bool matrixSetup=argc==3&&std::string(argv[2])=="--cold-matrix-setup";
    const bool controlDefaults=argc==3&&std::string(argv[2])=="--cold-control-defaults";
    const bool partSetup=argc==3&&std::string(argv[2])=="--cold-part-defaults";
    const bool catalogSetup=argc==3&&std::string(argv[2])=="--cold-catalog-entry";
    const bool prototypeSetup=argc==3&&std::string(argv[2])=="--cold-prototype";
    const bool receiverSetup=argc==3&&std::string(argv[2])=="--cold-receiver-dispatch";
    const bool receiverWave=argc==3&&std::string(argv[2])=="--cold-receiver-first-wave";
    const bool receiverOsc=argc==3&&std::string(argv[2])=="--cold-receiver-oscillators";
    const bool receiverMixer=argc==3&&std::string(argv[2])=="--cold-receiver-source-mixer";
    const bool receiverAmplitude=argc==4&&std::string(argv[2])=="--cold-receiver-amplitude";
    const bool receiverAmplitudeReturn=argc==4&&std::string(argv[2])=="--cold-receiver-amplitude-return";
    const bool receiverSection=argc==8&&std::string(argv[2])=="--cold-receiver-section-volume";
    const bool receiverNoise=argc==5&&std::string(argv[2])=="--cold-receiver-noise";
    std::array<unsigned,2> noiseBytes{};
    if(receiverNoise){
        for(unsigned i=0;i<noiseBytes.size();++i){
            const auto byte=std::stoul(argv[i+3]);
            if(byte>127)throw std::runtime_error("Authored noise byte");
            noiseBytes[i]=unsigned(byte);
        }
    }
    const auto authoredBalance=receiverAmplitude||receiverAmplitudeReturn?std::stoul(argv[3]):64ul;
    std::array<unsigned,5> sectionBytes{};
    if(receiverSection){
        for(unsigned i=0;i<sectionBytes.size();++i){
            const auto byte=std::stoul(argv[i+3]);
            if(byte>(i==4?14u:127u))throw std::runtime_error("Authored section byte");
            sectionBytes[i]=unsigned(byte);
        }
    }
    if(authoredBalance>127)throw std::runtime_error("Authored balance byte");
    if((argc!=2&&!hostSetup&&!controlClear&&!matrixSetup&&!controlDefaults&&!partSetup&&!catalogSetup&&!prototypeSetup&&!receiverSetup&&!receiverWave&&!receiverOsc&&!receiverMixer&&!receiverAmplitude&&!receiverAmplitudeReturn&&!receiverSection&&!receiverNoise)||g_useJIT)throw std::runtime_error("Use authenticated loader and matching interpreter");
    std::ifstream in(argv[1]);
    std::vector<mem::Seed> seed;
    for(unsigned area,at,value;in>>std::hex>>area>>at>>value;){
        const auto mapped=std::array<mem::Area,3>{mem::Area::p,mem::Area::x,mem::Area::y};
        if(area>=mapped.size())throw std::runtime_error("Original memory space");
        seed.push_back({mapped[area],at,signedWord(value)});
    }
    if(!in.eof()||seed.empty())throw std::runtime_error("Original loader contents");
    for(bool slave:{false,true}){
        const bool catalogRun=catalogSetup||prototypeSetup||receiverSetup||receiverWave||receiverOsc||receiverMixer||receiverAmplitude||receiverAmplitudeReturn||receiverSection||receiverNoise;
        const bool extended=controlClear||matrixSetup||controlDefaults||partSetup||catalogRun;
        check(seed,slave,hostSetup||extended,extended&&slave,extended,
              matrixSetup||controlDefaults||partSetup||catalogRun,controlDefaults||partSetup||catalogRun,
              partSetup||catalogRun,catalogRun,false,prototypeSetup||receiverSetup||receiverWave||receiverOsc||receiverMixer||receiverAmplitude||receiverAmplitudeReturn||receiverSection||receiverNoise,false,
              receiverNoise?ReceiverRun::noise:receiverSection?ReceiverRun::sectionVolume:receiverAmplitudeReturn?ReceiverRun::amplitudeReturn:receiverAmplitude?ReceiverRun::amplitude:receiverMixer?ReceiverRun::mixer:receiverOsc?ReceiverRun::oscillators:receiverWave?ReceiverRun::firstWave:receiverSetup?ReceiverRun::actualPrefix:ReceiverRun::off);
        if(catalogSetup)check(seed,slave,true,slave,true,true,true,true,true,true);
        if(prototypeSetup)check(seed,slave,true,slave,true,true,true,true,true,false,true,true);
        if(receiverSetup)check(seed,slave,true,slave,true,true,true,true,true,false,true,true,ReceiverRun::shortTables);
        if(receiverOsc)check(seed,slave,true,slave,true,true,true,true,true,false,true,false,ReceiverRun::oscillatorControls);
        if(receiverMixer)check(seed,slave,true,slave,true,true,true,true,true,false,true,false,ReceiverRun::mixerControls);
        if(receiverAmplitude)check(seed,slave,true,slave,true,true,true,true,true,false,true,false,
                                   ReceiverRun::amplitudeAuthored,unsigned(authoredBalance));
        if(receiverAmplitudeReturn)check(seed,slave,true,slave,true,true,true,true,true,false,true,false,
                                         ReceiverRun::amplitudeMatched,unsigned(authoredBalance));
        if(receiverSection)check(seed,slave,true,slave,true,true,true,true,true,false,true,false,
                                 ReceiverRun::sectionLinked,64,sectionBytes);
        if(receiverNoise)check(seed,slave,true,slave,true,true,true,true,true,false,true,false,
                               ReceiverRun::noiseAuthored,64,{},noiseBytes);
        if(hostSetup)check(seed,slave,true,true);
    }
    return 0;
}catch(const std::exception& error){
    std::cerr<<error.what()<<'\n';
    return 1;
}
