#include "virion/ti2_filter.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
#include <random>
using namespace dsp56k;
int main(int argc,char** argv) {
    if(argc!=3)return 2;
    std::ifstream tablesInput(argv[1]),program(argv[2]);virion::ti2::FilterTables tables;
    if(!virion::ti2::loadFilterTables(tablesInput,tables)||!tables.hasParallelMix||!program)return 2;
    DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
    Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
    unsigned address,word;while(program>>std::hex>>address>>word)memory.set(MemArea_P,address,word);
    for(unsigned i=0;i<9;++i)memory.set(MemArea_Y,0x48486+i,unsigned(tables.balanceCurve[i])&0xffffff);
    for(unsigned i=0;i<3;++i) {
        memory.set(MemArea_X,0xb3d+i,unsigned(tables.parallelProfile[2*i])&0xffffff);
        memory.set(MemArea_Y,0xb3d+i,unsigned(tables.parallelProfile[2*i+1])&0xffffff);
    }
    const auto wr=[&](EReg reg,unsigned v){dsp.writeReg(reg,TReg24(v));};
    std::mt19937 random(488);unsigned checked=0;
    for(unsigned test=0;test<4224;++test) {
        const auto raw=test<128?test<<16:random()%0x7f0001;
        wr(Reg_SR,0);wr(Reg_SP,0);for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);
        dsp.writeReg(Reg_A,TReg56(uint64_t(raw)<<24));dsp.setPC(0x1c7);
        unsigned steps=0;while(dsp.getPC().var!=0x1b3&&++steps<100)dsp.execInterpreter();
        TReg24 a;dsp.readReg(Reg_A1,a);
        const auto control=virion::ti2::filterBalanceCoordinate(tables,int32_t(raw));
        if(dsp.getPC().var!=0x1b3||(unsigned(control)&0xffffff)!=a.var) {
            std::cerr<<"Balance curve mismatch raw="<<raw<<" native="<<std::hex<<(unsigned(control)&0xffffff)<<" firmware="<<a.var<<'\n';return 1;
        }
        wr(Reg_SR,0);wr(Reg_R1,0x74000);wr(Reg_R5,0xb3d);
        memory.set(MemArea_X,0x7401e,a.var);memory.set(MemArea_Y,0xe,0);
        dsp.setPC(0x9c3);steps=0;while(dsp.getPC().var!=0x9cf&&++steps<50)dsp.execInterpreter();
        TReg24 b;dsp.readReg(Reg_Y0,b);
        const auto expected=virion::ti2::parallelMixControls(tables,control);
        if(dsp.getPC().var!=0x9cf || (unsigned(expected[0])&0xffffff)!=memory.get(MemArea_Y,0x46ace) || (unsigned(expected[1])&0xffffff)!=b.var) {
            std::cerr<<"Parallel mixer control mismatch case="<<test<<'\n';return 1;
        }
        ++checked;
    }
    std::cout<<"PASS: "<<checked<<" nonlinear balance/profile cases, "<<checked*3<<" exact firmware/native words\n";
}
