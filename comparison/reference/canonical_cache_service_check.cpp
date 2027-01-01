#include <virion/ti2_canonical_cache_service.hpp>
#include <virion/ti2_canonical_startup.hpp>
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::canonical_cache_service;
namespace wb=virion::ti2::canonical_cache_workspace;
namespace cm=virion::ti2::canonical_memory;
namespace rc=virion::ti2::resource_completion;
namespace cr=virion::ti2::canonical_resources;
namespace bus=virion::ti2::canonical_bus;
namespace startup=virion::ti2::canonical_startup;
using Words=dsp_lab::runtime::IndexedWriteJournal<int,unsigned,65536>;
static_assert(!g_useJIT,"Matching interpreter required");
struct Core {Peripherals56367 py;Peripherals56362 px{&py};DSP dsp;explicit Core(Memory& memory):dsp(memory,&px,&py){}};
int main(int argc,char** argv){try{
    if(argc!=2&&argc!=3)return 2;
    DefaultMemoryValidator validator;Memory original(validator,0x100000,0x100000,0x20000);
    auto core=std::make_unique<Core>(original);cm::Owner native;
    {
        startup::Owner initial;if(initial.freshOsTirusAllocation()!=startup::Status::applied)return 2;
        std::vector<cm::Seed> seeds;std::ifstream input(argv[1]);unsigned area,at,value;
        while(input>>std::hex>>area>>at>>value){original.set(EMemArea(area),at,value);seeds.push_back({area==0?cm::Area::p:area==1?cm::Area::x:cm::Area::y,at,rc::pointer(value)});}
        if(!input.eof()||initial.load(seeds.data(),seeds.size())!=startup::Status::applied)return 2;
        native=initial.memory();
    }
    const auto fixture=[&](cm::Area area,unsigned at,int value){
        original.set(area==cm::Area::x?MemArea_X:area==cm::Area::y?MemArea_Y:MemArea_P,at,unsigned(value)&0xffffffu);
        if(native.write(area,at,value)!=cm::Status::applied)throw std::runtime_error("fixture");
    };
    const auto wr=[&](EReg reg,unsigned value){core->dsp.writeReg(reg,TReg24(value&0xffffffu));};
    const auto reg=[&](EReg which){TReg24 value;core->dsp.readReg(which,value);return unsigned(value.var);};
    const auto accumulator=[&](EReg which){TReg56 value;core->dsp.readReg(which,value);return dsp_lab::sign_extend(std::uint64_t(value.var)&0xffffffffffffffULL,56);};
    std::mt19937 random(530016);const auto word=[&](){return rc::pointer(random()&0xffffffu);};
    auto writes=std::make_unique<Words>();auto resources=std::make_unique<virion::ti2::wave_cache::Plan>();
    std::uint64_t checked=0;unsigned visits=0,frames=0,maximumWrites=0,pauses=0,dmaIssues=0,readerAdvances=0,irqs=0;
    auto scratch=std::make_unique<c::Scratch>();
    for(unsigned scene=argc==3?100:0;scene<108;++scene){
        const unsigned source=scene<100?scene:0;
        core.reset();core=std::make_unique<Core>(original);
        // Independently authored contexts, retaining both physical banks. Real
        // ROM headers/packed data are never copied from a post-visit original.
        for(unsigned i=0;i<192;++i){fixture(cm::Area::x,0x53983+2*i,0);fixture(cm::Area::x,0x53984+2*i,0);}
        fixture(cm::Area::x,0x53981,0);fixture(cm::Area::x,0x53982,0);
        fixture(cm::Area::x,0x53b03,0x53983);fixture(cm::Area::x,0x53b04,0x53985);fixture(cm::Area::x,0x53b05,0x53b03);
        fixture(cm::Area::x,0x53b06,0x48000);fixture(cm::Area::x,0x53983,0x78000);fixture(cm::Area::x,0x53984,0x48000);
        fixture(cm::Area::x,0x53b07,0x75678);fixture(cm::Area::x,0x53b08,0);fixture(cm::Area::x,0x53b0d,0x7abcd);
        for(unsigned i=0;i<4;++i)fixture(cm::Area::x,0x53b09+i,0);
        fixture(cm::Area::y,0x4d,0);fixture(cm::Area::y,0x4c,-1);fixture(cm::Area::y,0x16,1);
        for(unsigned i=0;i<100;++i)fixture(cm::Area::x,0x5ff2c+2*i,0);
        if(source)fixture(cm::Area::x,0x5ff2c+2*source,0x5fb90);
        fixture(cm::Area::y,0x5fba8,0);fixture(cm::Area::y,0x5fba9,source?1:0);
        fixture(cm::Area::y,0x5fbd1,scene%2?1:24);
        fixture(cm::Area::y,0x55247,0x4a000);fixture(cm::Area::x,0x5524a,0);fixture(cm::Area::x,0x55249,0);
        for(unsigned at=0x200;at<0xa00;++at){fixture(cm::Area::x,at,word());fixture(cm::Area::y,at,word());}
        // Separately declared retained-resource cases qualify bounded aging
        // up to the largest real definition size. These are authored resource
        // fixtures, not extra ROM-source or audio-parity cases.
        if(scene>=100){
            fixture(cm::Area::x,0x53983,0x90000);fixture(cm::Area::x,0x53984,0x30000);fixture(cm::Area::x,0x53b06,0x30000);
            fixture(cm::Area::y,0x5fbd1,1);
            fixture(cm::Area::x,0x5ff2c,0x78000);fixture(cm::Area::x,0x78000,0);
            fixture(cm::Area::x,0x78001,std::array<int,4>{{33,3584,32768,52537}}[(scene-100)%4]);
            fixture(cm::Area::x,0x5ff2e,0x88000);fixture(cm::Area::x,0x88000,0);
            fixture(cm::Area::x,0x88001,std::array<int,4>{{2,32,33,32768}}[(scene-100)/2%4]);
        }
        bus::Peripherals ports;
        const std::array<bus::Seed,4> quiescent{{{wb::Space::x,0xffffef,rc::pointer(core->px.getDMA().getDSR(0))},{wb::Space::x,0xffffee,rc::pointer(core->px.getDMA().getDDR(0))},{wb::Space::x,0xffffed,rc::pointer(core->px.getDMA().getDCO(0))},{wb::Space::x,0xffffec,rc::pointer(core->px.getDMA().getDCR(0))}}};
        if(ports.prepareActual(quiescent.data(),quiescent.size())!=bus::Status::applied)throw std::runtime_error("quiescent ports");
        rc::State manager;manager.configured=true;
        manager.heap={native.initializedSpan(cm::Area::x,0x6f8bd,0x50743),0x6f8bd,0x50743};
        const auto read=[&](wb::Space area,unsigned at){return native.read(area,at);};
        if(cr::gatherManager(read,manager)!=virion::ti2::wave_cache::Status::applied)throw std::runtime_error("manager fixture");
        manager.dma={0,0,0,0,0,0}; // Explicit freshly constructed reference DMA.
        c::Registers actual;
        for(unsigned i=0;i<8;++i){actual.r[i]=random()&0xffffffu;actual.n[i]=random()&0xffffffu;actual.m[i]=0xffffff;}
        actual.x0=word();actual.x1=word();actual.y0=word();actual.y1=word();
        actual.a=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);actual.b=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);
        actual.r[7]=0x4a800;
        for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),actual.r[i]);wr(EReg(Reg_N0+i),actual.n[i]);wr(EReg(Reg_M0+i),actual.m[i]);}
        for(unsigned i=0;i<4;++i)wr(EReg(Reg_X0+i),unsigned(std::array<int,4>{{actual.x0,actual.x1,actual.y0,actual.y1}}[i]));
        core->dsp.writeReg(Reg_A,TReg56(std::uint64_t(actual.a)&0xffffffffffffffULL));core->dsp.writeReg(Reg_B,TReg56(std::uint64_t(actual.b)&0xffffffffffffffULL));
        const auto run=[&](unsigned stop){unsigned steps=0;do{core->dsp.execInterpreter();if(++steps==4000000)throw std::runtime_error("original watchdog");}while(unsigned(core->dsp.getPC().var)!=stop);};
        const auto start=[&](unsigned entry){wr(Reg_SR,0x300);wr(Reg_SP,0);if(!core->dsp.writeReg(Reg_SC,TReg5(0)))throw std::runtime_error("SC");original.set(MemArea_P,0x1ef0,0xbf080);original.set(MemArea_P,0x1ef1,entry);original.set(MemArea_P,0x1ef2,0xc1ef2);core->dsp.setPC(0x1ef0);};
        auto cursor=*c::begin(actual,0x300);start(0x5fbab);
        unsigned invocationFrames=0,invocations=1;bool reader=false,finished=false;
        std::optional<virion::ti2::wave_cache::service::Transfer> transfer;
        for(unsigned step=0;!finished&&step<10000;++step){
            if(!reader&&cursor.phase==c::Phase::frameBudget&&invocationFrames==2){const auto ring=native.read(cm::Area::y,0x55247);if(!ring)return 2;const unsigned producer=0x4a000+((unsigned(*ring)-0x4a000+0x800+3840)&0x1fff);cursor.registers.r[7]=producer;wr(Reg_R7,producer);}
            writes->clear();const auto beforeIssue=manager.dma.issue;
            c::Registers result;unsigned phase=unsigned(cursor.phase);
            const bool irq=manager.dma.token().has_value()&&(scene>=100||cursor.phase==c::Phase::done);
            if(irq){
                if(!transfer)throw std::runtime_error("missing transfer token");
                auto& dsp=core->dsp;auto& dma=core->px.getDMA();
                // Large physical definitions can exceed one65536-clock
                // reference wait. Admit only a real observed pending event.
                for(unsigned wait=0;wait<16&&!dsp.hasPendingInterrupt(0x18);++wait){dsp.fastForward(0x10000,0x10000);dma.exec();}
                if(!dsp.hasPendingInterrupt(0x18)||(dma.getDCR(0)&0x800000u))throw std::runtime_error("missing genuine IRQ scene="+std::to_string(scene));
                const auto savedPC=unsigned(dsp.getPC().var);
                for(unsigned at=0x1e80;at<0x1ea0;++at)fixture(cm::Area::p,at,0);
                dsp.setPC(0x1e80);wr(Reg_SR,reg(Reg_SR)&~0x300u);
                for(unsigned i=0;unsigned(dsp.getPC().var)!=0xdb5&&unsigned(dsp.getPC().var)!=0xdb7;++i){if(i==1000)throw std::runtime_error("IRQ entry watchdog");dsp.execInterpreter();}
                virion::ti2::wave_cache::service::DmaEvent event;event.token=transfer->token;event.vector=0x18;
                event.source=dma.getDSR(0);event.destination=dma.getDDR(0);event.counter=int(dma.getDCO(0));event.control=dma.getDCR(0);
                event.context={reg(Reg_R6),reg(Reg_M6),accumulator(Reg_A)};
                const auto previous=manager;
                if(virion::ti2::wave_cache::service::completeDma(read,manager,*transfer,event,*resources)!=virion::ti2::wave_cache::service::Status::applied)throw std::runtime_error("native IRQ admission");
                for(unsigned i=0;i<resources->writes.size();++i){const auto* w=resources->writes.at(i);if(!writes->stage(w->address,w->value))throw std::runtime_error("IRQ journal");}
                manager=resources->manager;transfer=virion::ti2::wave_cache::service::issued(previous,manager);
                bool returned=false;for(unsigned i=0;i<1000;++i){const auto before=unsigned(dsp.getPC().var);dsp.execInterpreter();if(before==0xddd){returned=true;break;}}
                if(!returned)throw std::runtime_error("IRQ return watchdog");
                dsp.setPC(savedPC);result=cursor.registers;++irqs;
            }else if(reader){
                result=cursor.registers;start(0x55284);run(0x1ef2);
                if(virion::ti2::canonical_budget::process(virion::ti2::canonical_budget::Entry::ringAdvance55284,result,read,*writes)!=virion::ti2::canonical_budget::Status::applied)throw std::runtime_error("reader advance");
                manager.originalR3=result.r[3];++readerAdvances;
            }else{
                const auto previous=cursor.phase;const auto previousManager=manager;
                const auto status=c::step(cursor,read,*writes,manager,*scratch);
                if(status!=c::Status::applied){std::cerr<<"native source="<<source<<" phase="<<phase<<" status="<<unsigned(status)<<'\n';return 1;}
                unsigned stop=0;
                switch(previous){
                case c::Phase::ageBegin:case c::Phase::ageRow:stop=cursor.phase==c::Phase::ageRow?0x5fbde:0x5fbac;break;
                case c::Phase::entryBudget:stop=cursor.phase==c::Phase::done?0x1ef2:cursor.phase==c::Phase::selectPending?0x5fc2a:0x5fbb8;break;
                case c::Phase::selectPending:stop=cursor.phase==c::Phase::done?0x1ef2:0x5fc4b;break;
                case c::Phase::savePending:stop=0x5fc4d;break;
                case c::Phase::decode:stop=0x5fc4f;break;
                case c::Phase::metadata:stop=cursor.phase==c::Phase::done?0x1ef2:0x5fca1;break;
                case c::Phase::frameBudget:stop=cursor.phase==c::Phase::frame?0x5fca2:0x5fbc2;break;
                case c::Phase::frame:stop=cursor.phase==c::Phase::frameBudget?0x5fca1:0x5fd06;++frames;++invocationFrames;break;
                case c::Phase::saveResume:stop=0x5fca2;break;
                case c::Phase::restorePause:stop=0x1ef2;++pauses;break;
                case c::Phase::restoreFinish:stop=0x5fd08;break;
                case c::Phase::releaseSpectrum:stop=0x5fd09;break;
                case c::Phase::clearActive:stop=0x5fc2a;break;
                case c::Phase::done:throw std::runtime_error("done input");
                }
                if(const auto issued=virion::ti2::wave_cache::service::issued(previousManager,manager))transfer=issued;
                run(stop);result=cursor.registers;
            }
            maximumWrites=std::max(maximumWrites,unsigned(writes->size()));
            if(bus::publish(native,ports,*writes)!=bus::Status::applied)throw std::runtime_error("publication");
            dmaIssues+=unsigned(manager.dma.issue-beforeIssue);
            const std::array<unsigned,4> expectedDma{{manager.dma.source,manager.dma.destination,unsigned(manager.dma.counter)&0xffffffu,manager.dma.control&0x7fffffu}};
            const std::array<unsigned,4> actualDma{{core->px.getDMA().getDSR(0),core->px.getDMA().getDDR(0),core->px.getDMA().getDCO(0),core->px.getDMA().getDCR(0)&0x7fffffu}};
            for(unsigned i=0;i<4;++i){++checked;if(expectedDma[i]!=actualDma[i]){std::cerr<<"DMA source="<<source<<" phase="<<phase<<" index="<<i<<" invocation="<<invocations<<" frame="<<invocationFrames<<" issues="<<manager.dma.issue<<" native="<<std::hex<<expectedDma[i]<<" original="<<actualDma[i]<<std::dec<<'\n';return 1;}}
            for(unsigned i=0;i<8;++i)for(unsigned bank=0;bank<3;++bank){
                const auto expected=bank==0?result.r[i]:bank==1?result.m[i]:result.n[i];const auto observed=reg(EReg((bank==0?Reg_R0:bank==1?Reg_M0:Reg_N0)+i));++checked;
                if(expected!=observed){std::cerr<<"register source="<<source<<" phase="<<phase<<" bank="<<bank<<" index="<<i<<" native="<<std::hex<<expected<<" original="<<observed<<'\n';return 1;}
            }
            for(unsigned i=0;i<4;++i){const auto expected=std::array<int,4>{{result.x0,result.x1,result.y0,result.y1}}[i],observed=rc::pointer(reg(EReg(Reg_X0+i)));++checked;if(expected!=observed){std::cerr<<"data source="<<source<<" phase="<<phase<<" index="<<i<<" native="<<std::hex<<expected<<" original="<<observed<<'\n';return 1;}}
            for(unsigned i=0;i<2;++i){const auto expected=i?result.b:result.a,observed=accumulator(i?Reg_B:Reg_A);++checked;if(expected!=observed){std::cerr<<"acc source="<<source<<" phase="<<phase<<" index="<<i<<" native="<<std::hex<<expected<<" original="<<observed<<'\n';return 1;}}
            for(auto area:{cm::Area::x,cm::Area::y,cm::Area::p})for(unsigned at=0;at<(area==cm::Area::x?cm::Owner::end:cm::Owner::externalBegin);++at){
                if(area==cm::Area::p&&at>=0x1ef0&&at<=0x1ef2)continue;
                const auto expected=native.read(area,at);const auto observed=rc::pointer(original.get(area==cm::Area::x?MemArea_X:area==cm::Area::y?MemArea_Y:MemArea_P,at));++checked;
                if(!expected||*expected!=observed){std::cerr<<"memory source="<<source<<" phase="<<phase<<" area="<<unsigned(area)<<" at="<<std::hex<<at<<" native="<<(expected?*expected:0)<<" original="<<observed<<'\n';return 1;}
            }
            actual=result;++visits;
            if(irq){if(!manager.dma.token()&&cursor.completion==c::Completion::idle)finished=true;continue;}
            if(reader){
                // Explicit matched producer observation after the genuine
                // native reader-advance processor; no elapsed-host estimate.
                const auto readerWord=native.read(cm::Area::y,0x55247);if(!readerWord)return 2;
                actual.r[7]=0x4a000+((unsigned(*readerWord)-0x4a000+0x800)&0x1fff);wr(Reg_R7,actual.r[7]);
                cursor=*c::begin(actual,0x300);invocationFrames=0;reader=false;start(0x5fbab);++invocations;
            }else if(cursor.phase==c::Phase::done){
                if(cursor.completion==c::Completion::budget){reader=true;if(invocations>256)throw std::runtime_error("invocation watchdog");}
                else if(!manager.dma.token())finished=true;
            }
        }
    }
    if((argc==2&&(!pauses||!readerAdvances||!frames))||!dmaIssues)throw std::runtime_error("missing full service coverage");
    std::cout<<"PASS complete-context native cache service romSourceScenes="<<(argc==2?100:0)<<" expiredResourceScenes=8 visits="<<visits<<" frames="<<frames<<" pauses="<<pauses<<" readerAdvances="<<readerAdvances<<" genuineIrqs="<<irqs<<" dmaIssues="<<dmaIssues<<" maximumWrites="<<maximumWrites<<" fullStatePhysicalChecks="<<checked<<" maxError=0; retained independent native RAM, actual ROM headers and original uninterrupted service stack between published prefixes; no inferred IRQ/completion or ordinary-renderer activation claim\n";
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}return 0;}
