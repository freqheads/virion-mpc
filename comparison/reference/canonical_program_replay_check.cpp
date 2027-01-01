#include <virion/ti2_canonical_program_supervisor.hpp>
#include <virion/ti2_canonical_startup.hpp>
#include <virion/ti2_canonical_retirement.hpp>
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::canonical_program_supervisor;
namespace cm=virion::ti2::canonical_memory;
namespace s=virion::ti2::canonical_startup;
static_assert(!g_useJIT,"Matching interpreter reference required");
using NativeCalls=virion::ti2::canonical_program_supervisor::Reject;
int main(int argc,char** argv){try {
    if(argc!=2)return 2;
    DefaultMemoryValidator validator;Peripherals56367 py;Peripherals56362 px(&py);
    Memory original(validator,0x100000,0x100000,0x20000);
    auto dspOwner=std::make_unique<DSP>(original,&px,&py);auto& dsp=*dspOwner;
    cm::Owner native;
    {
        s::Owner initial;if(initial.freshOsTirusAllocation()!=s::Status::applied)return 2;
        std::vector<cm::Seed> seeds;std::ifstream input(argv[1]);unsigned area,address,value;
        while(input>>std::hex>>area>>address>>value) {
            original.set(EMemArea(area),address,value);
            seeds.push_back({area==0?cm::Area::p:area==1?cm::Area::x:cm::Area::y,address,s::rc::pointer(value)});
        }
        if(!input.eof()||initial.load(seeds.data(),seeds.size())!=s::Status::applied)return 2;
        native=initial.memory();
    }
    const auto fixture=[&](cm::Area area,unsigned address,int value){
        original.set(area==cm::Area::x?MemArea_X:area==cm::Area::y?MemArea_Y:MemArea_P,address,unsigned(value)&0xffffffu);
        if(native.write(area,address,value)!=cm::Status::applied)throw std::runtime_error("fixture");
    };
    const auto wr=[&](EReg reg,unsigned value){dsp.writeReg(reg,TReg24(value&0xffffffu));};
    const auto reg=[&](EReg which){TReg24 value;dsp.readReg(which,value);return unsigned(value.var);};
    const auto acc=[&](EReg which){TReg56 value;dsp.readReg(which,value);return dsp_lab::sign_extend(std::uint64_t(value.var)&0xffffffffffffffULL,56);};
    std::mt19937 random(150122);const auto word=[&](){return s::rc::pointer(random()&0xffffffu);};
    const std::array<unsigned,2> parts{{0x70000,0x74000}};
    auto writes=std::make_unique<c::Journal>();std::uint64_t checked=0;unsigned copied=0,maximumWrites=0,totalExtraWork=0;
    for(unsigned scene=0;scene<512;++scene) {
        const bool initialize=scene>=256;
        const unsigned loaded=scene%3?parts[scene%2]:0;
        for(unsigned id=0;id<parts.size();++id) {
            std::array<int,63> frame{};
            frame[1]=id?0:int(parts[1]);
            frame[3]=std::array<int,8>{{-1,0x10000,0x50000,0x5ffff,0x60000,0x7ffff,0x80000,0x90000}}[(scene/4+id)%8];
            frame[0x17]=word();frame[0x23]=0x10000;
            const unsigned work=0x78000+id*0x4000;frame[0xd]=int(work);frame[2]=0x80000;
            for(unsigned i=0;i<0x15;++i)fixture(cm::Area::x,work+i,0);
            fixture(cm::Area::x,work,int(parts[id]));fixture(cm::Area::x,work+7,0x40000);
            fixture(cm::Area::x,work+8,0x40000);fixture(cm::Area::x,work+0x11,0x79000);
            frame[0x2c]=0x71000;frame[0x32]=0x73000;frame[0x37]=scene%4==2?0:1;
            frame[0x3a]=word();frame[0x3b]=word();frame[0x3c]=word();
            for(unsigned i=0;i<frame.size();++i){fixture(cm::Area::x,parts[id]+i,frame[i]);if(parts[id]==loaded)fixture(cm::Area::x,0x1f38+i,frame[i]);}
        }
        if(!loaded)for(unsigned i=0;i<63;++i)fixture(cm::Area::x,0x1f38+i,0);
        fixture(cm::Area::x,0x54131,scene%13?int(parts[0]):0);
        fixture(cm::Area::x,0x54132,word());fixture(cm::Area::x,0x54133,int(loaded));
        fixture(cm::Area::x,0x545fb,std::array<int,4>{{-1,0,int(parts[0]),int(parts[1])}}[scene%4]);
        fixture(cm::Area::x,0x545fc,word());fixture(cm::Area::x,0x54147,1);
        fixture(cm::Area::x,0x71000,0xe1e);fixture(cm::Area::x,0x73000,0xe85);
        fixture(cm::Area::y,0x29,int(scene%64));fixture(cm::Area::y,0x16,1);
        fixture(cm::Area::x,0x548de,int(scene*43));
        fixture(cm::Area::x,0x5412e,scene%2?1:0);fixture(cm::Area::x,0x54144,scene%4==2?0:int(scene%3));
        fixture(cm::Area::x,0x55249,0);fixture(cm::Area::x,0x5524a,0);fixture(cm::Area::y,0x55247,0x4a000);
        fixture(cm::Area::x,0x55c5e,word());fixture(cm::Area::x,0x53c5d,0);
        fixture(cm::Area::x,0x548d4,int(scene%64)*0x10000);fixture(cm::Area::x,0x548d2,word());
        fixture(cm::Area::x,0x548d3,word());fixture(cm::Area::x,0x548dd,word());
        fixture(cm::Area::x,0x79000,0xf60);fixture(cm::Area::x,0x548d6,0x400000);
        fixture(cm::Area::x,0x54143,0);fixture(cm::Area::x,0x5413c,0);fixture(cm::Area::x,0x5413d,0);
        fixture(cm::Area::x,0x54ab3,0);fixture(cm::Area::x,0x54ab4,0);fixture(cm::Area::x,0x54ab5,0);
        fixture(cm::Area::x,0x54a2f,0);fixture(cm::Area::x,0x54a2d,0);fixture(cm::Area::x,0x54a2c,0);
        fixture(cm::Area::x,0x49236,0);fixture(cm::Area::x,0x54b6f,0);fixture(cm::Area::y,0x28,64);
        fixture(cm::Area::y,0x2b,int(6+scene%4));fixture(cm::Area::y,0x2a,1<<(6+scene%4));
        if(initialize){
            for(unsigned i=0;i<0x15;++i)fixture(cm::Area::x,0x1f77+i,word());
            fixture(cm::Area::x,0x53b03,0x53983);fixture(cm::Area::x,0x53b04,scene&1?0x53987:0x53985);
            const int count=64+int(scene%57);fixture(cm::Area::x,0x53b06,count);
            fixture(cm::Area::x,0x53983,0x88000);fixture(cm::Area::x,0x53984,scene&1?10:count);
            if(scene&1){fixture(cm::Area::x,0x53985,0x89000);fixture(cm::Area::x,0x53986,count-10);}
        }
        c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=scene&8?0x12ffff:0xffffff;}
        initial.r[7]=0x4a800+scene%512;initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();
        initial.a=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);initial.b=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);
        wr(Reg_SR,0);wr(Reg_SP,0);if(!dsp.writeReg(Reg_SC,TReg5(0)))return 2;
        for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_M0+i),initial.m[i]);wr(EReg(Reg_N0+i),initial.n[i]);}
        for(unsigned i=0;i<4;++i)wr(EReg(Reg_X0+i),unsigned(std::array<int,4>{{initial.x0,initial.x1,initial.y0,initial.y1}}[i]));
        dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
        const unsigned stop=initialize?0x1ef2:0x5385f;
        if(initialize){original.set(MemArea_P,0x1ef0,0xbf080);original.set(MemArea_P,0x1ef1,0x5442f);original.set(MemArea_P,0x1ef2,0xc1ef2);dsp.setPC(0x1ef0);}
        else dsp.setPC(0x545fe);
        unsigned steps=0,originalLoads=0,originalSaves=0;
        while(unsigned(dsp.getPC().var)!=stop&&steps++<100000){
            if(unsigned(dsp.getPC().var)==0x5441b)++originalLoads;
            if(unsigned(dsp.getPC().var)==0x54426)++originalSaves;
            dsp.execInterpreter();
        }
        if(unsigned(dsp.getPC().var)!=stop)throw std::runtime_error("original watchdog");
        auto result=initial;writes->clear();const auto read=[&](c::Space area,unsigned at){return native.read(area,at);};
        NativeCalls dependencies;
        const auto status=c::process(initialize?0x5442f:0x545fe,result,read,*writes,dependencies);
        if(!status){std::cerr<<"native scene="<<scene<<" status="<<unsigned(status.status)<<" endpoint="<<std::hex<<status.endpoint<<'\n';return 1;}
        if(originalLoads!=originalSaves)throw std::runtime_error("actual extra-work save/load pair");
        totalExtraWork+=originalLoads;
        if(writes->size()>3)++copied;maximumWrites=std::max(maximumWrites,unsigned(writes->size()));
        if(native.publish(*writes)!=cm::Status::applied)throw std::runtime_error("publication");
        for(unsigned i=0;i<8;++i)for(unsigned bank=0;bank<3;++bank){
            const auto expected=bank==0?result.r[i]:bank==1?result.m[i]:result.n[i];const auto actual=reg(EReg((bank==0?Reg_R0:bank==1?Reg_M0:Reg_N0)+i));++checked;
            if(expected!=actual){std::cerr<<"register scene="<<scene<<" bank="<<bank<<" index="<<i<<" native="<<std::hex<<expected<<" original="<<actual<<'\n';return 1;}
        }
        for(unsigned i=0;i<4;++i){const auto expected=std::array<int,4>{{result.x0,result.x1,result.y0,result.y1}}[i],actual=s::rc::pointer(reg(EReg(Reg_X0+i)));++checked;if(expected!=actual){std::cerr<<"data scene="<<scene<<" index="<<i<<" native="<<std::hex<<expected<<" original="<<actual<<'\n';return 1;}}
        for(unsigned i=0;i<2;++i){const auto expected=i?result.b:result.a,actual=acc(i?Reg_B:Reg_A);++checked;if(expected!=actual){std::cerr<<"accumulator scene="<<scene<<" index="<<i<<" native="<<std::hex<<expected<<" original="<<actual<<'\n';return 1;}}
        for(auto area:{cm::Area::x,cm::Area::y,cm::Area::p})for(unsigned at=0;at<(area==cm::Area::x?cm::Owner::end:cm::Owner::externalBegin);++at){
            if(area==cm::Area::p&&at>=0x1ef0&&at<=0x1ef2)continue;
            const auto expected=native.read(area,at);const auto actual=s::rc::pointer(original.get(area==cm::Area::x?MemArea_X:area==cm::Area::y?MemArea_Y:MemArea_P,at));++checked;
            if(!expected||*expected!=actual){std::cerr<<"memory scene="<<scene<<" area="<<unsigned(area)<<" address="<<std::hex<<at<<" native="<<(expected?*expected:0)<<" original="<<actual<<'\n';return 1;}
        }
    }
    if(!totalExtraWork)throw std::runtime_error("no actual extra-work positive control");
    if(!copied)throw std::runtime_error("no program replay positive control");
    std::cout<<"PASS original P545FE to P5385F native program replay scenarios=512 (256 replay +256 allocation) activeTransactions="<<copied<<" fullStatePhysicalChecks="<<checked<<" extraWorkVisits="<<totalExtraWork<<" maximumWrites="<<maximumWrites<<" maxError=0; retained independent RAM, actual empty graphs, idle/disabled voice and retained extra-work visits, loaded/detached/null contexts; fresh work allocation separately uncut; new-work graph rebuild remains unsupported\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}return 0;}
