#include <virion/ti2_canonical_quality.hpp>
#include <virion/ti2_canonical_startup.hpp>
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::canonical_quality;
namespace cm=virion::ti2::canonical_memory;
namespace s=virion::ti2::canonical_startup;
static_assert(!g_useJIT,"Matching interpreter reference required");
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
    std::mt19937 random(410042);const auto word=[&](){return s::rc::pointer(random()&0xffffffu);};
    auto writes=std::make_unique<c::Journal>();std::uint64_t checked=0;unsigned copied=0,maximumWrites=0;
    constexpr std::array<unsigned,8> entries{{0x54a35,0x54a39,0x54ab6,0x54b1e,0x56268,0x56274,0x4f8e2,0x4f8bb}};
    for(unsigned scene=0;scene<4096;++scene) {
        const unsigned entry=entries[scene%entries.size()];
        fixture(cm::Area::x,0x54a2f,scene%11?0:word());
        fixture(cm::Area::x,0x54a2c,word());fixture(cm::Area::x,0x54a2d,word());
        fixture(cm::Area::x,0x54ab5,scene%3?word():0);fixture(cm::Area::x,0x5412e,word());
        fixture(cm::Area::x,0x545fd,scene%5?0:word());
        fixture(cm::Area::x,0x54144,scene%3?0:word());fixture(cm::Area::x,0x54143,word());
        fixture(cm::Area::y,0x2b,int(6+(scene/8)%4));fixture(cm::Area::y,0x2a,1<<(6+(scene/8)%4));
        fixture(cm::Area::y,0x16,1);fixture(cm::Area::y,0x545fd,scene%5?0:word());
        fixture(cm::Area::y,0x46a5a,word());fixture(cm::Area::y,0x46a5b,word());
        fixture(cm::Area::y,0x46a5c,word());fixture(cm::Area::y,0x46a5d,std::array<int,3>{{1,64,word()}}[(scene/8)%3]);
        fixture(cm::Area::y,0x46a5e,word());fixture(cm::Area::x,0x49236,int((scene/8)%56));
        for(unsigned id=0;id<55;++id)for(unsigned off:{0x15u,0x16u,0x18u,0x23u,0x26u}){
            fixture(cm::Area::x,0x50+id*0x32+off,word());fixture(cm::Area::y,0x50+id*0x32+off,word());
        }
        c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=scene&8?0x12ffff:0xffffff;}
        initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();
        initial.a=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);initial.b=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);
        constexpr std::array<int,15> edges{{-8388608,-1,0,1,0xffff,0x10000,0x1ffff,0x20000,0x40000,0x100000,0x120000,0x1d0000,0x280000,0x400000,0x7fffff}};
        initial.a=c::I(scene/8<edges.size()?edges[scene/8]:word())*0x1000000;
        if(scene/8>=edges.size()&&scene%7==0)initial.a+=random()&0xffffffu;
        if(entry==0x4f8bb)initial.a=c::I(scene&8?0x10000:0)*0x1000000;
        if(scene%17==0)fixture(cm::Area::x,0x54a2d,int(initial.a/0x1000000));
        wr(Reg_SR,0);wr(Reg_SP,0);if(!dsp.writeReg(Reg_SC,TReg5(0)))return 2;
        for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_M0+i),initial.m[i]);wr(EReg(Reg_N0+i),initial.n[i]);}
        for(unsigned i=0;i<4;++i)wr(EReg(Reg_X0+i),unsigned(std::array<int,4>{{initial.x0,initial.x1,initial.y0,initial.y1}}[i]));
        dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
        original.set(MemArea_P,0x1ef0,0xbf080);original.set(MemArea_P,0x1ef1,entry);original.set(MemArea_P,0x1ef2,0xc1ef2);dsp.setPC(0x1ef0);
        unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1ef2&&steps++<100000)dsp.execInterpreter();
        if(unsigned(dsp.getPC().var)!=0x1ef2)throw std::runtime_error("original watchdog");
        auto result=initial;writes->clear();const auto read=[&](c::Space area,unsigned at){return native.read(area,at);};
        const auto status=c::process(entry,result,read,*writes);if(status!=c::Status::applied){std::cerr<<"native scene="<<scene<<" entry="<<std::hex<<entry<<" status="<<unsigned(status)<<'\n';return 1;}
        if(writes->size()>100)++copied;maximumWrites=std::max(maximumWrites,unsigned(writes->size()));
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
    if(!copied)throw std::runtime_error("no copy positive control");
    std::cout<<"PASS original quality context eight uncut entries scenarios=4096 largeTransactions="<<copied<<" fullStatePhysicalChecks="<<checked<<" maximumWrites="<<maximumWrites<<" maxError=0; retained independent RAM and complete registers, live external tables and on-chip P patches, modifiers FFFFFF/12FFFF; no ordinary activation claim\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}return 0;}
