// Offline original-instruction selector verification; never linked to audio.
#include "dsp56kEmu/dsp.h"
#include "virion/ti2_effect_presets.hpp"
#include <fstream>
#include <iostream>
using namespace dsp56k;
int main(int argc,char**argv) {
    if(argc!=3)return 2;
    virion::ti2::EffectPresets presets;std::ifstream tables(argv[2]);std::string error;
    if(!virion::ti2::loadEffectPresets(tables,presets,&error)){std::cerr<<error;return 3;}
    DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
    Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
    std::ifstream image(argv[1]);char area;unsigned address,word;
    while(image>>area>>std::hex>>address>>word) {
        const auto target=area=='P'||area=='E'?MemArea_P:area=='X'?MemArea_X:MemArea_Y;
        memory.set(target,address,word);
    }
    const auto wr=[&](EReg r,unsigned value){dsp.writeReg(r,TReg24(value));};
    unsigned cases=0;
    for(unsigned kind=0;kind<3;++kind)for(unsigned raw=0;raw<128;++raw) {
        wr(Reg_SR,0);for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);
        wr(Reg_R1,0x74000);wr(Reg_R4,0x74400);wr(Reg_Y0,raw<<16);
        dsp.writeReg(Reg_A,TReg56(std::uint64_t(raw)<<40));
        memory.set(MemArea_X,0x74064,0);memory.set(MemArea_Y,0x74464,0x80000);
        memory.set(MemArea_X,0x74071,64<<16);memory.set(MemArea_Y,0x74472,20<<16);
        memory.set(MemArea_Y,0x74471,0x46e01);memory.set(MemArea_Y,0x74470,0x46ddd);
        dsp.setPC(kind==0?0x510fe:kind==1?0x50e06:0x50e00);
        const unsigned stop=kind==0?0x51115:0x50e3c;
        unsigned steps=0;
        while(dsp.getPC().var!=stop&&dsp.getPC().var!=0x101&&steps++<3000)dsp.execInterpreter();
        if(steps>=3000){std::cerr<<"No selector stop "<<kind<<' '<<raw<<' '<<std::hex<<dsp.getPC().var;return 4;}
        if(kind==0) {
            const auto index=virion::ti2::reverbProfileIndex(raw);
            if(memory.get(MemArea_Y,0x74471)!=0x46e01+43*index||memory.get(MemArea_Y,0x74470)!=0x46ddd+9*index)return 5;
            if(memory.get(MemArea_X,0x74073)!=unsigned(presets.reverb[index].geometry[42])<<9)return 6;
        } else {
            const unsigned index=kind==1?virion::ti2::classicDelayIndex(raw):virion::ti2::sharedReverbModeIndex(raw);
            if(index==0) {if(memory.get(MemArea_X,0x74064)!=0)return 7;}
            else {
                const auto& row=presets.sharedDelayRecords[index];
                if(memory.get(MemArea_X,0x7406b)!=(row[0]<0?0u:unsigned(row[0]))||
                   memory.get(MemArea_Y,0x7446b)!=(unsigned(row[1])&0xffffff)) {
                    std::cerr<<"Record mismatch "<<kind<<' '<<raw<<' '<<index;return 8;
                }
            }
        }
        ++cases;
    }
    std::cout<<"PASS: "<<cases<<" original reverb-type/delay-mode/reverb-mode selector cases\n";
}
