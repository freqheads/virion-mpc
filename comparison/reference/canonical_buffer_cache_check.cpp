#include <virion/ti2_canonical_buffer_cache.hpp>
#include <virion/ti2_canonical_program_supervisor.hpp>
#include <virion/ti2_canonical_startup.hpp>
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::canonical_buffer_cache;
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
    std::mt19937 random(150122);const auto word=[&](){return s::rc::pointer(random()&0xffffffu);};
    const std::array<unsigned,3> parts{{0x70000,0x72000,0x74000}};
    auto writes=std::make_unique<c::Journal>();std::uint64_t checked=0;unsigned copied=0,maximumWrites=0;
    for(unsigned scene=0;scene<128;++scene) {
        // Independently authored setup in both banks. No post-visit original
        // data ever repairs or seeds the retained native owner.
        for(unsigned at=0x78000;at<0x89000;++at)fixture(cm::Area::x,at,word());
        for(unsigned at=0x1000;at<0x1c02;++at)fixture(cm::Area::y,at,word());
        const unsigned count=scene%4,loaded=scene%5?parts[(scene/5)%3]:0,cached=scene%3?parts[0]:0;
        for(unsigned id=0;id<3;++id) {
            std::array<int,63> frame{};frame[1]=id+1<count?int(parts[id+1]):0;
            frame[6]=10+int(id*20);frame[0x18]=int(0x78000+id*0x4000);frame[0x19]=frame[0x18]+0x1000;
            if(scene%7==0&&id==0)frame[6]=48;
            if(scene%11==0&&id==0)frame[6]=47;
            for(unsigned i=0;i<frame.size();++i){fixture(cm::Area::x,parts[id]+i,frame[i]);if(parts[id]==loaded)fixture(cm::Area::x,0x1f38+i,frame[i]);}
        }
        if(!loaded)for(unsigned i=0;i<63;++i)fixture(cm::Area::x,0x1f38+i,0);
        fixture(cm::Area::x,0x54131,count?int(parts[0]):0);fixture(cm::Area::x,0x54132,word());fixture(cm::Area::x,0x54133,int(loaded));
        fixture(cm::Area::x,0x5cc3e,int(cached));fixture(cm::Area::x,0x5cc3f,word());
        fixture(cm::Area::x,0x5cc40,scene%9?0x88000:0x80001);fixture(cm::Area::x,0x5cc41,scene%9?0x87000:0x81001);
        fixture(cm::Area::y,0x34,word());fixture(cm::Area::y,0x35,word());
        fixture(cm::Area::x,0x55248,std::array<int,4>{{-1,0x3fffff,0x400000,0x400001}}[(scene/4)%4]);
        c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=scene&8?0x12ffff:0xffffff;}
        initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();
        initial.a=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);initial.b=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);
        wr(Reg_SR,0);wr(Reg_SP,0);if(!dsp.writeReg(Reg_SC,TReg5(0)))return 2;
        for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_M0+i),initial.m[i]);wr(EReg(Reg_N0+i),initial.n[i]);}
        for(unsigned i=0;i<4;++i)wr(EReg(Reg_X0+i),unsigned(std::array<int,4>{{initial.x0,initial.x1,initial.y0,initial.y1}}[i]));
        dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
        original.set(MemArea_P,0x1ef0,0xbf080);original.set(MemArea_P,0x1ef1,0x5cc42);original.set(MemArea_P,0x1ef2,0xc1ef2);dsp.setPC(0x1ef0);
        unsigned steps=0;while(unsigned(dsp.getPC().var)!=0x1ef2&&steps++<100000)dsp.execInterpreter();
        if(unsigned(dsp.getPC().var)!=0x1ef2)throw std::runtime_error("original watchdog");
        auto result=initial;writes->clear();const auto read=[&](c::Space area,unsigned at){return native.read(area,at);};
        const auto status=c::process(result,read,*writes);if(status!=c::Status::applied){std::cerr<<"native scene="<<scene<<" status="<<unsigned(status)<<'\n';return 1;}
        // The supervisor must dispatch to this native owner, without consulting
        // an external callback for P5CC42. Compare its complete transaction.
        auto composed=initial;auto composedWrites=std::make_unique<c::Journal>();
        virion::ti2::canonical_program_supervisor::Reject dependencies;
        const auto composedStatus=virion::ti2::canonical_program_supervisor::process(0x5cc42,composed,read,*composedWrites,dependencies);
        if(!composedStatus||composed.r!=result.r||composed.n!=result.n||composed.m!=result.m||
           composed.a!=result.a||composed.b!=result.b||composed.x0!=result.x0||composed.x1!=result.x1||
           composed.y0!=result.y0||composed.y1!=result.y1||composedWrites->size()!=writes->size())throw std::runtime_error("supervisor dispatch");
        for(std::size_t i=0;i<writes->size();++i)if(writes->at(i)->address!=composedWrites->at(i)->address||writes->at(i)->value!=composedWrites->at(i)->value)throw std::runtime_error("supervisor journal");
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
    std::cout<<"PASS original uncut P5CC42 native cache arbitration/bank swap scenarios=128 copied="<<copied<<" fullStatePhysicalChecks="<<checked<<" maximumWrites="<<maximumWrites<<" maxError=0; retained independent RAM, actual prefetch and loaded/detached contexts; no ordinary activation claim\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}return 0;}
