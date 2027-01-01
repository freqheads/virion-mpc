#include <virion/ti2_canonical_cache_workspace.hpp>
#include <virion/ti2_canonical_startup.hpp>
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::canonical_cache_workspace;
namespace cm=virion::ti2::canonical_memory;
namespace rc=virion::ti2::resource_completion;
namespace cr=virion::ti2::canonical_resources;
namespace bus=virion::ti2::canonical_bus;
namespace startup=virion::ti2::canonical_startup;
using Words=dsp_lab::runtime::IndexedWriteJournal<int,unsigned,16384>;
static_assert(!g_useJIT,"Matching interpreter required");
struct Core {Peripherals56367 py;Peripherals56362 px{&py};DSP dsp;explicit Core(Memory& memory):dsp(memory,&px,&py){}};
int main(int argc,char** argv){try{
    if(argc!=2)return 2;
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
    std::uint64_t checked=0;unsigned visits=0,decoded=0,maximumWrites=0,maximumSpectrum=0,pressureCleanups=0,dmaIssues=0;
    for(unsigned scene=0;scene<128;++scene){
        const bool pressure=scene>=99&&scene<115;
        const unsigned source=scene<99?scene+1:pressure?scene-98:0;
        core.reset();core=std::make_unique<Core>(original);
        // Independently authored contexts, retaining both physical banks. Real
        // ROM headers/packed data are never copied from a post-visit original.
        for(unsigned i=0;i<192;++i){fixture(cm::Area::x,0x53983+2*i,0);fixture(cm::Area::x,0x53984+2*i,0);}
        fixture(cm::Area::x,0x53981,0);fixture(cm::Area::x,0x53982,0);
        fixture(cm::Area::x,0x53b03,0x53983);fixture(cm::Area::x,0x53b04,0x53985);fixture(cm::Area::x,0x53b05,0x53b03);
        fixture(cm::Area::x,0x53b06,0x48000);fixture(cm::Area::x,0x53983,0x78000);fixture(cm::Area::x,0x53984,0x48000);
        fixture(cm::Area::x,0x53b07,0x75678);fixture(cm::Area::x,0x53b08,0);fixture(cm::Area::x,0x53b0d,0x7abcd);
        for(unsigned i=0;i<4;++i)fixture(cm::Area::x,0x53b09+i,0);
        fixture(cm::Area::y,0x4d,0);fixture(cm::Area::y,0x16,1);
        for(unsigned i=0;i<100;++i)fixture(cm::Area::x,0x5ff2c+2*i,0);
        if(source)fixture(cm::Area::x,0x5ff2c+2*source,0x5fb90);
        fixture(cm::Area::y,0x5fba8,0);fixture(cm::Area::y,0x5fba9,word());
        for(unsigned at=0x200;at<0xa00;++at){fixture(cm::Area::x,at,word());fixture(cm::Area::y,at,word());}
        bus::Peripherals ports;
        const std::array<bus::Seed,4> quiescent{{{c::Space::x,0xffffef,rc::pointer(core->px.getDMA().getDSR(0))},{c::Space::x,0xffffee,rc::pointer(core->px.getDMA().getDDR(0))},{c::Space::x,0xffffed,rc::pointer(core->px.getDMA().getDCO(0))},{c::Space::x,0xffffec,rc::pointer(core->px.getDMA().getDCR(0))}}};
        if(ports.prepareActual(quiescent.data(),quiescent.size())!=bus::Status::applied)throw std::runtime_error("quiescent ports");
        rc::State manager;manager.configured=true;
        manager.heap={native.initializedSpan(cm::Area::x,0x6f8bd,0x50743),0x6f8bd,0x50743};
        const auto read=[&](c::Space area,unsigned at){return native.read(area,at);};
        if(cr::gatherManager(read,manager)!=virion::ti2::wave_cache::Status::applied)throw std::runtime_error("manager fixture");
        manager.dma={0,0,0,0,0,0}; // Explicit freshly constructed reference DMA.
        c::Registers actual;
        for(unsigned i=0;i<8;++i){actual.r[i]=random()&0xffffffu;actual.n[i]=random()&0xffffffu;actual.m[i]=scene&1?0x12ffff:0xffffff;}
        actual.x0=word();actual.x1=word();actual.y0=word();actual.y1=word();
        actual.a=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);actual.b=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);
        for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),actual.r[i]);wr(EReg(Reg_N0+i),actual.n[i]);wr(EReg(Reg_M0+i),actual.m[i]);}
        for(unsigned i=0;i<4;++i)wr(EReg(Reg_X0+i),unsigned(std::array<int,4>{{actual.x0,actual.x1,actual.y0,actual.y1}}[i]));
        core->dsp.writeReg(Reg_A,TReg56(std::uint64_t(actual.a)&0xffffffffffffffULL));core->dsp.writeReg(Reg_B,TReg56(std::uint64_t(actual.b)&0xffffffffffffffULL));
        for(unsigned phase=0;phase<(source?4u:1u);++phase){
            const unsigned entry=std::array<unsigned,4>{{0x5fc2a,0x5fdfb,0x5fdb1,0x5fc4f}}[phase];
            const unsigned continuation=phase==0&&source?0x5fc4b:phase==3&&!pressure?0x5fca1:0;
            if(phase==3&&pressure){
                const auto exponent=native.read(cm::Area::y,0x5fb9e),frames=native.read(cm::Area::y,0x5fba4),first=native.read(cm::Area::y,0x5fdaf),count=native.read(cm::Area::y,0x5fdb0);
                if(!exponent||!frames||!first||!count)throw std::runtime_error("pressure boundary");
                const auto index=unsigned(std::max(0,std::min(9,*exponent+1)-6));
                const auto row=native.read(cm::Area::x,0x5fe51+index);if(!row)return 2;
                const auto stride=native.read(cm::Area::x,rc::address(*row));if(!stride)return 2;
                const unsigned needed=unsigned(*frames)*unsigned(*stride)+45,freeFirst=rc::address(*first)+unsigned(*count);
                if(scene%2){fixture(cm::Area::x,0x53b04,0x53983);fixture(cm::Area::x,0x53b06,0);}
                else{
                    if(std::uint64_t(freeFirst)+3*needed>0xc0000)throw std::runtime_error("fragmented fixture aperture");
                    fixture(cm::Area::x,0x53b04,0x53987);fixture(cm::Area::x,0x53b06,int(2*(needed-1)));
                    fixture(cm::Area::x,0x53983,int(freeFirst));fixture(cm::Area::x,0x53984,int(needed-1));
                    fixture(cm::Area::x,0x53985,int(freeFirst+2*needed));fixture(cm::Area::x,0x53986,int(needed-1));
                }
            }
            const unsigned stop=continuation?continuation:0x1ef2;
            wr(Reg_SR,0x300);wr(Reg_SP,0);if(!core->dsp.writeReg(Reg_SC,TReg5(0)))return 2;
            original.set(MemArea_P,0x1ef0,0xbf080);original.set(MemArea_P,0x1ef1,entry);original.set(MemArea_P,0x1ef2,0xc1ef2);core->dsp.setPC(0x1ef0);
            unsigned steps=0;while(unsigned(core->dsp.getPC().var)!=stop&&steps++<1000000)core->dsp.execInterpreter();
            if(unsigned(core->dsp.getPC().var)!=stop)throw std::runtime_error("original watchdog");
            writes->clear();unsigned next=0xdead;auto result=actual;
            const auto beforeIssue=manager.dma.issue;
            const auto status=c::process(result,read,*writes,manager,*resources,entry,&next);
            if(status!=c::Status::applied||next!=continuation){std::cerr<<"native source="<<source<<" phase="<<phase<<" status="<<unsigned(status)<<" next="<<std::hex<<next<<'\n';return 1;}
            maximumWrites=std::max(maximumWrites,unsigned(writes->size()));
            if(bus::publish(native,ports,*writes)!=bus::Status::applied)throw std::runtime_error("publication");
            if(phase==2){if(!pressure)++decoded;const auto count=native.read(cm::Area::y,0x5fdb0);if(!count)return 2;maximumSpectrum=std::max(maximumSpectrum,unsigned(*count));}
            dmaIssues+=unsigned(manager.dma.issue-beforeIssue);if(phase==3&&pressure)++pressureCleanups;
            const std::array<unsigned,4> expectedDma{{manager.dma.source,manager.dma.destination,unsigned(manager.dma.counter)&0xffffffu,manager.dma.control&0x7fffffu}};
            const std::array<unsigned,4> actualDma{{core->px.getDMA().getDSR(0),core->px.getDMA().getDDR(0),core->px.getDMA().getDCO(0),core->px.getDMA().getDCR(0)&0x7fffffu}};
            for(unsigned i=0;i<4;++i){++checked;if(expectedDma[i]!=actualDma[i]){std::cerr<<"DMA source="<<source<<" phase="<<phase<<" index="<<i<<'\n';return 1;}}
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
        }
    }
    if(pressureCleanups!=16||dmaIssues!=16)throw std::runtime_error("missing authentic pressure cleanup/DMA");
    if(decoded!=99)throw std::runtime_error("missing actual ROM source");
    std::cout<<"PASS native pending/select/spectrum/metadata source contexts actualRomSources="<<decoded<<" pressureCleanups="<<pressureCleanups<<" dmaIssues="<<dmaIssues<<" visits="<<visits<<" completeStatePhysicalChecks="<<checked<<" maximumWrites="<<maximumWrites<<" maximumSpectrumWords="<<maximumSpectrum<<" maxError=0; independent retained native RAM, real ROM input, no original feedback; declared source-service segments and authentic empty/fragmented-heap cleanup; no FFT/ordinary activation claim\n";
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}return 0;}
