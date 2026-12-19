// Optional research-only memory snapshots. Never linked to the native engine.
// Requires the documented temporary accessor in the pinned private reference.
#include "virusLib/device.h"
#include "dsp56kEmu/dsp.h"
#include "virion/virus_sysex.hpp"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

#ifndef VIRION_TRACE_RATE
#define VIRION_TRACE_RATE 48000
#endif

int main(int argc,char** argv) {
    try {
        if(argc<4||argc>6)throw std::runtime_error("Usage: ti2-oscillator-trace firmware.bin patch.syx output-prefix [note [asset]]");
        synthLib::DeviceCreateParams params;params.romName=argv[1];
        std::ifstream firmware(argv[1],std::ios::binary);
        if(!firmware)throw std::runtime_error("Cannot read firmware");
        params.romData.assign(std::istreambuf_iterator<char>(firmware),{});
        constexpr unsigned traceRate=VIRION_TRACE_RATE;
        params.hostSamplerate=params.preferredSamplerate=traceRate;
        params.customData=static_cast<uint32_t>(virusLib::DeviceModel::TI2);
        std::ifstream input(argv[2],std::ios::binary);std::vector<uint8_t> sysex{std::istreambuf_iterator<char>(input),{}};
        virion::VirusSingle patch;std::string error;
        if(!virion::decodeVirusSingle(sysex,patch,&error))throw std::runtime_error(error);
        std::vector<uint8_t> staged;patch.bank=0;patch.program=0x40;
        if(!virion::encodeVirusSingle(patch,staged,&error))throw std::runtime_error(error);
        virusLib::Device device(params,false);device.setNonRealtime(true);
        if(!device.setSamplerate(traceRate))throw std::runtime_error("Sample-rate initialization failed");
        std::array<float,256> left{},right{},zero{};
        synthLib::TAudioInputs in{};in.fill(zero.data());synthLib::TAudioOutputs out{};out[0]=left.data();out[1]=right.data();
        std::vector<synthLib::SMidiEvent> events,response;
        const auto render=[&](unsigned frames) {
            for(unsigned f=0;f<frames;) {
                const auto count=std::min(256U,frames-f);response.clear();device.process(in,out,count,events,response);events.clear();f+=count;
            }
        };
        const auto prefix=std::filesystem::path(argv[3]);
        if(!prefix.parent_path().empty())std::filesystem::create_directories(prefix.parent_path());
        render(48000);synthLib::SMidiEvent load(synthLib::MidiEventSource::Host);load.sysex.assign(staged.begin(),staged.end());events.push_back(load);render(48000);

        if(dsp56k::g_useJIT)throw std::runtime_error("Oscillator trace requires interpreter build");
        const int note=argc>=5?std::stoi(argv[4]):69;
        const bool assetOnly=argc>=6&&std::string(argv[5])=="asset";
        if(note<0||note>127)throw std::runtime_error("Invalid note");
        events.emplace_back(synthLib::MidiEventSource::Host,0x90,note,100);render(4800);
        auto& wrapper=device.virionResearchDsp();auto& core=wrapper.getDSP();auto& memory=wrapper.getMemory();
        std::ofstream rows(prefix.string()+"-nodes.tsv");
        rows<<"pc sr r[8] n[8] m[8] a b x y args[20] dereferenced_X[20] constants_Y18_to43\n";
        std::ofstream samples(prefix.string()+"-wavetable.tsv");samples<<"sr coefficients_Y34_to39 phase[64] output[64]\n";
        std::ofstream phases(prefix.string()+"-phase.tsv");phases<<"frames flag phaseControl amount increment mode phase previous rngA rngB input[64] output[64] afterPhase afterAmount afterFlag afterRngA afterRngB\n";
        std::ofstream pwm(prefix.string()+"-pwm.tsv");pwm<<"# D drift; W width; S phase shift; all DSP words and lengths hexadecimal\n";
        std::ofstream pwmOutput(prefix.string()+"-pwm-output.tsv");pwmOutput<<"# frames primary[frames] secondary[frames] output[frames], hexadecimal\n";
        std::ofstream grain(prefix.string()+"-grain.tsv");grain<<"# R ratio; S scaled phase; H half phase; M window mix; F literal fill; hexadecimal\n";
        bool assetSaved=false;bool definitionSaved=false;bool started=false;unsigned boundaries=0,nodes=0;std::atomic<bool> done{false};
        wrapper.runOnDspThread([&]{
            for(unsigned i=0;i<2000000;++i){
                const unsigned pc=core.getPC().var;
                if(pc==0x566c6) {
                    if(++boundaries==(assetOnly?128u:4u))break;
                    if(!started){
                        started=true;
                        for(auto area:{dsp56k::MemArea_P,dsp56k::MemArea_X,dsp56k::MemArea_Y}) {
                            if(assetOnly)continue;
                            std::ofstream dump(prefix.string()+(area==dsp56k::MemArea_P?"-p.bin":area==dsp56k::MemArea_X?"-x.bin":"-y.bin"),std::ios::binary);
                            for(unsigned a=0;a<0x100000;++a){auto w=memory.get(area,a);for(unsigned b=0;b<4;++b)dump.put(char(w>>(8*b)));}
                        }
                    }
                }
                if(started && pc==0x1862 && !definitionSaved) {
                    auto regs=core.readRegs();
                    const auto identity=memory.get(dsp56k::MemArea_X,0x566b5)>>16;
                    if(assetOnly&&identity&& (regs.r[0].var==0x5fb87||regs.r[0].var==0x5fb90)){core.execInterpreter();continue;}
                    std::ofstream def(prefix.string()+"-wave-definition.words");
                    for(unsigned i=0;i<128;++i)def<<std::hex<<regs.r[0].var+i<<' '<<memory.get(dsp56k::MemArea_X,regs.r[0].var+i)<<'\n';
                    definitionSaved=true;
                    if(assetOnly){
                        std::ofstream dump(prefix.string()+"-x.bin",std::ios::binary);
                        for(unsigned a=0;a<0x100000;++a){auto w=memory.get(dsp56k::MemArea_X,a);for(unsigned b=0;b<4;++b)dump.put(char(w>>(8*b)));}
                        assetSaved=true;break;
                    }
                }
                if(started&&(pc==0x1963||pc==0x1947||pc==0x58ff0||pc==0x591ec||pc==0x5af00)) {
                    const auto regs=core.readRegs();const unsigned args=regs.r[3].var;
                    const auto get=[&](unsigned a){return memory.get(dsp56k::MemArea_X,a);};
                    const unsigned frames=memory.get(dsp56k::MemArea_Y,0x22),offset=memory.get(dsp56k::MemArea_Y,0x27);
                    unsigned next=0,output=0;grain<<std::hex;
                    if(pc==0x1963) {grain<<"R "<<get(get(args))<<' '<<get(get(args+1))<<' '<<get(args+3);next=get(args+5);output=get(args+2);}
                    else if(pc==0x1947) {
                        grain<<"S "<<frames<<' '<<get(get(args))<<' '<<get(args+3)<<' '<<get(args+4);next=get(args+5);output=get(args+2);
                        for(unsigned j=0;j<frames;++j)grain<<' '<<get(get(args+1)+offset+j);
                    } else if(pc==0x58ff0) {
                        grain<<"H "<<frames<<' '<<get(get(args))<<' '<<get(get(args+1))<<' '<<memory.get(dsp56k::MemArea_Y,0x58ee9);next=get(args+4);output=get(args+3);
                        for(unsigned j=0;j<frames;++j)grain<<' '<<get(get(args+2)+offset+j);
                    } else if(pc==0x591ec) {
                        grain<<"M "<<frames;next=get(args+4);output=get(args+3);
                        for(unsigned index=0;index<3;++index)for(unsigned j=0;j<frames;++j)grain<<' '<<get(get(args+index)+offset+j);
                    } else {grain<<"F "<<frames<<' '<<get(args);next=get(args+2);output=get(args+1);}
                    unsigned steps=0;do{core.execInterpreter();}while(core.getPC().var!=next&&++steps<20000);
                    if(core.getPC().var!=next)throw std::runtime_error("Unexpected grain/formant kernel path");
                    if(pc==0x1963)grain<<' '<<get(output)<<' '<<get(get(args+4));
                    else {for(unsigned j=0;j<frames;++j)grain<<' '<<get(output+offset+j);if(pc==0x1947)grain<<' '<<get(args+3);}
                    grain<<'\n';continue;
                }
                if(started&&pc==0x12c9) {
                    const auto regs=core.readRegs();const unsigned args=regs.r[3].var;
                    const auto get=[&](unsigned a){return memory.get(dsp56k::MemArea_X,a);};
                    if(get(get(args))==0x800000&&get(args+4)==0x800000&&get(args+5)==0x12a4&&
                       get(get(args+6))==0x5a827a&&get(args+9)==0x5a827a) {
                        const auto frames=memory.get(dsp56k::MemArea_Y,0x22),offset=memory.get(dsp56k::MemArea_Y,0x27);
                        pwmOutput<<std::hex<<frames;
                        for(unsigned index:{2u,1u})for(unsigned j=0;j<frames;++j)pwmOutput<<' '<<get(get(args+index)+offset+j);
                        unsigned steps=0;do{core.execInterpreter();}while(core.getPC().var!=0x12a4&&++steps<10000);
                        if(core.getPC().var!=0x12a4)throw std::runtime_error("Unexpected PWM subtract path");
                        const auto next=get(args+10),output=get(args+8);steps=0;
                        do{core.execInterpreter();}while(core.getPC().var!=next&&++steps<10000);
                        if(core.getPC().var!=next)throw std::runtime_error("Unexpected PWM mixer path");
                        for(unsigned j=0;j<frames;++j)pwmOutput<<' '<<get(output+offset+j);
                        pwmOutput<<'\n';continue;
                    }
                }
                if(started&&(pc==0x59058||pc==0x59094||pc==0x59029)) {
                    const auto regs=core.readRegs();const unsigned args=regs.r[3].var;
                    const auto get=[&](unsigned a){return memory.get(dsp56k::MemArea_X,a);};
                    const unsigned frames=memory.get(dsp56k::MemArea_Y,0x22),offset=memory.get(dsp56k::MemArea_Y,0x27);
                    unsigned next=0,output=0;
                    if(pc==0x59058) {
                        next=get(args+5);output=get(args+2);
                        pwm<<"D "<<std::hex<<frames<<' '<<get(get(args))<<' '<<get(get(args+1))<<' '<<(get(args+3)==get(0x54146))<<' '<<get(args+4)<<' '<<memory.get(dsp56k::MemArea_Y,0x4a)<<' '<<memory.get(dsp56k::MemArea_Y,0x4b);
                    } else if(pc==0x59094) {
                        next=get(args+3);output=get(args+2);
                        pwm<<"W "<<std::hex<<get(get(args))<<' '<<get(get(args+1));
                    } else {
                        next=get(args+4);output=get(args+2);
                        pwm<<"S "<<std::hex<<frames<<' '<<get(get(args))<<' '<<get(args+3);
                        for(unsigned j=0;j<frames;++j)pwm<<' '<<get(get(args+1)+offset+j);
                    }
                    unsigned steps=0;do{core.execInterpreter();}while(core.getPC().var!=next&&++steps<10000);
                    if(core.getPC().var!=next)throw std::runtime_error("Unexpected Wave PWM path");
                    if(pc==0x59058)pwm<<' '<<get(output)<<' '<<get(args+4)<<' '<<memory.get(dsp56k::MemArea_Y,0x4a)<<' '<<memory.get(dsp56k::MemArea_Y,0x4b);
                    else if(pc==0x59094)pwm<<' '<<get(output);
                    else {for(unsigned j=0;j<frames;++j)pwm<<' '<<get(output+offset+j);pwm<<' '<<get(args+3);}
                    pwm<<'\n';continue;
                }
                if(started&&pc==0x17db) {
                    const auto r=core.readRegs();const unsigned args=r.r[3].var;
                    const auto get=[&](unsigned a){return memory.get(dsp56k::MemArea_X,a);};
                    const unsigned fm=get(args+5),output=get(args+6),next=get(args+9),offset=memory.get(dsp56k::MemArea_Y,0x27);
                    const unsigned frames=memory.get(dsp56k::MemArea_Y,0x22);
                    phases<<std::hex<<frames<<' '<<get(args);for(unsigned j=1;j<5;++j)phases<<' '<<get(get(args+j));
                    phases<<' '<<get(args+7)<<' '<<get(args+8)<<' '<<memory.get(dsp56k::MemArea_Y,0x4a)<<' '<<memory.get(dsp56k::MemArea_Y,0x4b);
                    for(unsigned j=0;j<frames;++j)phases<<' '<<get(fm+offset+j);
                    unsigned steps=0;do{core.execInterpreter();}while(core.getPC().var!=next&&++steps<10000);
                    if(core.getPC().var!=next)throw std::runtime_error("Unexpected phase-generator path");
                    for(unsigned j=0;j<frames;++j)phases<<' '<<get(output+offset+j);
                    phases<<' '<<get(args+7)<<' '<<get(args+8)<<' '<<get(args)<<' '<<memory.get(dsp56k::MemArea_Y,0x4a)<<' '<<memory.get(dsp56k::MemArea_Y,0x4b)<<'\n';continue;
                }
                if(started && pc==0x18a1) {
                    auto regs=core.readRegs();const auto arguments=regs.r[3].var;
                    const auto input=memory.get(dsp56k::MemArea_X,arguments),output=memory.get(dsp56k::MemArea_X,arguments+1),next=memory.get(dsp56k::MemArea_X,arguments+2);
                    const auto offset=memory.get(dsp56k::MemArea_Y,0x27),frames=memory.get(dsp56k::MemArea_Y,0x22);
                    if(frames!=64){core.execInterpreter();continue;}
                    samples<<std::hex<<regs.sr.var;
                    for(unsigned j=0x34;j<=0x39;++j)samples<<' '<<memory.get(dsp56k::MemArea_Y,j);
                    for(unsigned j=0;j<frames;++j)samples<<' '<<memory.get(dsp56k::MemArea_X,input+offset+j);
                    unsigned steps=0;do{core.execInterpreter();}while(core.getPC().var!=next && ++steps<20000);
                    if(core.getPC().var!=next)throw std::runtime_error("Unexpected wavetable sample path");
                    for(unsigned j=0;j<frames;++j)samples<<' '<<memory.get(dsp56k::MemArea_X,output+offset+j);
                    samples<<'\n';continue;
                }
                if(started && pc>=0x1000 && pc<0x1f00 && memory.get(dsp56k::MemArea_P,pc-1)==0x200 && nodes<2048){
                    const auto r=core.readRegs();rows<<std::hex<<pc<<' '<<r.sr.var;
                    for(auto v:r.r)rows<<' '<<v.var;for(auto v:r.n)rows<<' '<<v.var;for(auto v:r.m)rows<<' '<<v.var;
                    rows<<' '<<r.a.var<<' '<<r.b.var<<' '<<r.x.var<<' '<<r.y.var;
                    for(unsigned j=0;j<20;++j)rows<<' '<<memory.get(dsp56k::MemArea_X,r.r[3].var+j);
                    for(unsigned j=0;j<20;++j){auto a=memory.get(dsp56k::MemArea_X,r.r[3].var+j);rows<<' '<<(a<0x100000?memory.get(dsp56k::MemArea_X,a):0);}
                    for(unsigned j=0x18;j<0x44;++j)rows<<' '<<memory.get(dsp56k::MemArea_Y,j);
                    rows<<'\n';++nodes;
                }
                core.execInterpreter();
            }
            done.store(true,std::memory_order_release);
        });
        unsigned pump=0;while(!done.load(std::memory_order_acquire)&&pump++<4096)render(256);
        if(!done.load()||(assetOnly?!assetSaved:(boundaries!=4||!nodes)))throw std::runtime_error("Incomplete oscillator graph trace");
        std::cout<<"TRACED nodes="<<nodes<<" boundaries="<<boundaries<<'\n';return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
