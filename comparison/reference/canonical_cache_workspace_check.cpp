#include <virion/ti2_canonical_cache_workspace.hpp>
#include <virion/ti2_canonical_startup.hpp>
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <vector>
using namespace dsp56k;
namespace c=virion::ti2::canonical_cache_workspace;
namespace rc=virion::ti2::resource_completion;
namespace bus=virion::ti2::canonical_bus;
namespace cm=virion::ti2::canonical_memory;
namespace s=virion::ti2::canonical_startup;
static_assert(!g_useJIT,"Matching interpreter reference required");
struct ReferenceCore {
    Peripherals56367 py;Peripherals56362 px{&py};DSP dsp;
    explicit ReferenceCore(Memory& memory):dsp(memory,&px,&py){}
};
int main(int argc,char** argv){try {
    if(argc!=2)return 2;
    DefaultMemoryValidator validator;Memory original(validator,0x100000,0x100000,0x20000);
    auto core=std::make_unique<ReferenceCore>(original);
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
    const auto wr=[&](EReg reg,unsigned value){core->dsp.writeReg(reg,TReg24(value&0xffffffu));};
    const auto reg=[&](EReg which){TReg24 value;core->dsp.readReg(which,value);return unsigned(value.var);};
    const auto acc=[&](EReg which){TReg56 value;core->dsp.readReg(which,value);return dsp_lab::sign_extend(std::uint64_t(value.var)&0xffffffffffffffULL,56);};
    std::mt19937 random(530015);const auto word=[&](){return s::rc::pointer(random()&0xffffffu);};
    std::array<int,0x300> actualTwiddles{};
    for(unsigned i=0;i<actualTwiddles.size();++i){const auto value=native.read(cm::Area::x,0x5f786+i);if(!value)throw std::runtime_error("initial twiddle word");actualTwiddles[i]=*value;}
    auto writes=std::make_unique<c::Journal>();std::uint64_t checked=0;unsigned copied=0,maximumWrites=0,smallReleases=0,issuedDma=0;
    auto resources=std::make_unique<virion::ti2::wave_cache::Plan>();
    for(unsigned scene=0;scene<384;++scene) {
        const bool aging=scene>=128,dma=scene>=256,managed=dma||scene<128;
        // Peripherals::reset does not reset its DMA channels. Recreate the
        // reference core on retained physical RAM for an independently authored
        // hardware/queue scene. Native RAM is never repaired from the original.
        core.reset();core=std::make_unique<ReferenceCore>(original);
        for(unsigned at=0x200;at<0xa00;++at){fixture(cm::Area::x,at,word());fixture(cm::Area::y,at,word());}
        for(unsigned i=0;i<actualTwiddles.size();++i)fixture(cm::Area::y,0x5f786+i,scene%2?word():actualTwiddles[i]);
        if(managed){
            for(unsigned i=0;i<192;++i){fixture(cm::Area::x,0x53983+2*i,0);fixture(cm::Area::x,0x53984+2*i,0);}
            fixture(cm::Area::x,0x53981,0);fixture(cm::Area::x,0x53982,0);fixture(cm::Area::x,0x53b05,0x53b03);
            fixture(cm::Area::x,0x53b07,0x75678);fixture(cm::Area::x,0x53b08,0);fixture(cm::Area::x,0x53b0d,0x7abcd);
            for(unsigned i=0;i<4;++i)fixture(cm::Area::x,0x53b09+i,0);
        }
        for(unsigned i=0;i<4;++i)fixture(cm::Area::x,0x53b09+i,0); // Independently authored idle queue before each scene.
        const int count=0xe00+int(scene%0x100);
        fixture(cm::Area::x,0x53b03,0x53983);fixture(cm::Area::x,0x53b04,scene%3?0x53985:0x53987);
        fixture(cm::Area::x,0x53b06,scene%3?count:count+0x200);
        fixture(cm::Area::x,0x53983,0x88000);fixture(cm::Area::x,0x53984,scene%3?count:0x200);
        fixture(cm::Area::x,0x53985,0x90000);fixture(cm::Area::x,0x53986,count);
        if(aging){
            fixture(cm::Area::x,0x53b03,0x53983);fixture(cm::Area::x,0x53b04,0x53985);
            fixture(cm::Area::x,0x53b05,0x53b03);fixture(cm::Area::x,0x53b06,0x8000);
            fixture(cm::Area::x,0x53983,0x90000);fixture(cm::Area::x,0x53984,0x8000);
            fixture(cm::Area::y,0x4d,word());
            fixture(cm::Area::y,0x5fbd1,std::array<int,8>{{1,2,0,-1,-8388608,0x7fffff,24,3}}[scene%8]);
            constexpr std::array<int,11> ages{{-8388608,-1,0,1,47,48,49,0x15f8ff,0x15f900,0x15f901,0x7fffff}};
            for(unsigned row=0;row<100;++row){
                const unsigned ptr=row>=8||row%5==0?0:row%5==1?0x5fb90:0x88000+row*64;
                fixture(cm::Area::x,0x5ff2c+2*row,int(ptr));
                if(ptr&&ptr!=0x5fb90){fixture(cm::Area::x,ptr,ages[(scene+row)%ages.size()]);fixture(cm::Area::x,ptr+1,std::array<int,3>{{2,16,32}}[row%3]);}
            }
        }
        if(dma){
            const int count=std::array<int,4>{{33,64,512,3584}}[scene%4];
            for(unsigned i=0;i<192;++i){fixture(cm::Area::x,0x53983+2*i,0);fixture(cm::Area::x,0x53984+2*i,0);}
            fixture(cm::Area::x,0x53981,0);fixture(cm::Area::x,0x53982,0);
            fixture(cm::Area::x,0x53b03,0x53983);fixture(cm::Area::x,0x53b04,0x53985);fixture(cm::Area::x,0x53b05,0x53b03);
            fixture(cm::Area::x,0x53b06,0x10000);fixture(cm::Area::x,0x53983,0xa0000);fixture(cm::Area::x,0x53984,0x10000);
            fixture(cm::Area::x,0x53b07,0x75678);fixture(cm::Area::x,0x53b08,0);fixture(cm::Area::x,0x53b0d,0x7abcd);
            const bool queued=scene%3!=0,active=scene%3==1;
            for(unsigned i=0;i<4;++i)fixture(cm::Area::x,0x53b09+i,i==0||i==1?(queued?0x96000:0):i==2?(active?0x96000:0):0);
            const auto fill=native.read(cm::Area::y,0x4d);if(!fill)throw std::runtime_error("fill fixture");
            fixture(cm::Area::x,0x96000,0x4000);fixture(cm::Area::x,0x96001,0);
            for(unsigned i=2;i<0x4000;++i)fixture(cm::Area::x,0x96000+i,*fill);
            if(active){core->px.getDMA().setDSR(0,0x4d);core->px.getDMA().setDDR(0,0x96002);core->px.getDMA().setDCO(0,0x3ffd);core->px.getDMA().setDCR(0,0xd802c1);}
            fixture(cm::Area::y,0x5fbd1,1);
            for(unsigned row=0;row<100;++row)fixture(cm::Area::x,0x5ff2c+row*2,row==0?0x88000:0);
            fixture(cm::Area::x,0x88000,0);fixture(cm::Area::x,0x88001,count);
        }
        bus::Peripherals ports;
        const std::array<bus::Seed,4> actualPorts{{{c::Space::x,0xffffef,rc::pointer(core->px.getDMA().getDSR(0))},{c::Space::x,0xffffee,rc::pointer(core->px.getDMA().getDDR(0))},{c::Space::x,0xffffed,rc::pointer(core->px.getDMA().getDCO(0))},{c::Space::x,0xffffec,rc::pointer(core->px.getDMA().getDCR(0))}}};
        if(ports.prepareActual(actualPorts.data(),actualPorts.size())!=bus::Status::applied)throw std::runtime_error("actual peripheral fixture");
        rc::State manager;
        if(managed){
            manager.configured=true;manager.heap={native.initializedSpan(cm::Area::x,0x6f8bd,0x50743),0x6f8bd,0x50743};
            const auto current=[&](c::Space area,unsigned at){return native.read(area,at);};
            if(virion::ti2::canonical_resources::gatherManager(current,manager)!=virion::ti2::wave_cache::Status::applied)throw std::runtime_error("manager fixture");
            manager.dma.source=core->px.getDMA().getDSR(0);manager.dma.destination=core->px.getDMA().getDDR(0);manager.dma.counter=rc::pointer(core->px.getDMA().getDCO(0));manager.dma.control=core->px.getDMA().getDCR(0);
            manager.dma.pendingBlock=dma&&scene%3==1?0x96000:0;manager.dma.issue=dma&&scene%3==1?1:0;
        }
        c::Registers initial;for(unsigned i=0;i<8;++i){initial.r[i]=random()&0xffffffu;initial.n[i]=random()&0xffffffu;initial.m[i]=scene&8?0x12ffff:0xffffff;}
        initial.x0=word();initial.x1=word();initial.y0=word();initial.y1=word();
        initial.a=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);initial.b=dsp_lab::sign_extend((std::uint64_t(random())<<24)^random(),56);
        wr(Reg_SR,0x300);wr(Reg_SP,0);if(!core->dsp.writeReg(Reg_SC,TReg5(0)))return 2;
        for(unsigned i=0;i<8;++i){wr(EReg(Reg_R0+i),initial.r[i]);wr(EReg(Reg_M0+i),initial.m[i]);wr(EReg(Reg_N0+i),initial.n[i]);}
        for(unsigned i=0;i<4;++i)wr(EReg(Reg_X0+i),unsigned(std::array<int,4>{{initial.x0,initial.x1,initial.y0,initial.y1}}[i]));
        core->dsp.writeReg(Reg_A,TReg56(std::uint64_t(initial.a)&0xffffffffffffffULL));core->dsp.writeReg(Reg_B,TReg56(std::uint64_t(initial.b)&0xffffffffffffffULL));
        for(unsigned phase=0;phase<(scene<128?2u:1u);++phase){
        const bool restoring=phase==1;
        if(restoring)for(unsigned at=0x200;at<0xa00;++at){fixture(cm::Area::x,at,word());fixture(cm::Area::y,at,word());}
        original.set(MemArea_P,0x1ef0,0xbf080);original.set(MemArea_P,0x1ef1,restoring?0x5fe2e:aging?0x5fbd2:0x5fdfb);original.set(MemArea_P,0x1ef2,0xc1ef2);core->dsp.setPC(0x1ef0);
        unsigned steps=0;while(unsigned(core->dsp.getPC().var)!=0x1ef2&&steps++<100000)core->dsp.execInterpreter();
        if(unsigned(core->dsp.getPC().var)!=0x1ef2)throw std::runtime_error("original watchdog");
        auto result=initial;writes->clear();const auto read=[&](c::Space area,unsigned at){return native.read(area,at);};
        const auto beforeIssue=manager.dma.issue;const auto status=managed?c::process(result,read,*writes,manager,*resources,restoring?0x5fe2e:aging?0x5fbd2:0x5fdfb):c::process(result,read,*writes,aging?0x5fbd2:0x5fdfb);if(status!=c::Status::applied){std::cerr<<"native scene="<<scene<<" status="<<unsigned(status)<<'\n';return 1;}
        if(aging)for(unsigned row=0;row<100;++row)if(writes->latest(0x5ff2c+2*row)==0)++smallReleases;
        if(!managed)for(std::size_t i=0;i<writes->size();++i)if((writes->at(i)->address&0xffffffu)>=0xffff80)throw std::runtime_error("unexpected DMA command in CPU-only cohort");
        if(writes->size()>100)++copied;maximumWrites=std::max(maximumWrites,unsigned(writes->size()));
        if(bus::publish(native,ports,*writes)!=bus::Status::applied)throw std::runtime_error("publication");
        if(managed){
            issuedDma+=unsigned(manager.dma.issue-beforeIssue);
            const std::array<unsigned,4> expected{{manager.dma.source,manager.dma.destination,unsigned(manager.dma.counter)&0xffffffu,manager.dma.control&0x7fffffu}};
            const std::array<unsigned,4> actual{{core->px.getDMA().getDSR(0),core->px.getDMA().getDDR(0),core->px.getDMA().getDCO(0),core->px.getDMA().getDCR(0)&0x7fffffu}};
            for(unsigned i=0;i<expected.size();++i){++checked;if(expected[i]!=actual[i]){std::cerr<<"DMA scene="<<scene<<" index="<<i<<" native="<<std::hex<<expected[i]<<" original="<<actual[i]<<'\n';return 1;}}
        }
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
        initial=result;
        }
    }
    if(!issuedDma)throw std::runtime_error("no genuine DMA issue positive control");
    if(!smallReleases)throw std::runtime_error("no expired-resource positive control");
    if(!copied)throw std::runtime_error("no copy positive control");
    std::cout<<"PASS original uncut P5FDFB native cache workspace save scenarios=512 (128 save+128 restore+128 CPU age+128 resource-owner age) savesOrAges="<<copied<<" fullStatePhysicalChecks="<<checked<<" agedReleases="<<smallReleases<<" newDmaIssues="<<issuedDma<<" maximumWrites="<<maximumWrites<<" maxError=0; retained independent RAM, actual loader/synthetic twiddles and fragmented/exact-capacity allocation and countdown/null/static/timestamp/small-release aging; complete State/physical RAM plus real DMA register/payload issue with native resource owner; no inferred completion/IRQ, no ordinary activation claim\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}return 0;}
