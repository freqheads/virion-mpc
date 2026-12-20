// Offline original-instruction checker; never linked to native audio processing.
#include "virion/ti2_section_gain.hpp"
#include "dsp56kEmu/dsp.h"
#include <fstream>
#include <iostream>
using namespace dsp56k;
int main(int argc,char** argv) {
    if(argc!=3){std::cerr<<"Usage: ti2-section-gain-check envelope.tables capture-prefix\n";return 2;}
    std::ifstream resource(argv[1]);virion::ti2::EnvelopeTables tables;
    if(!virion::ti2::loadEnvelopeTables(resource,tables))return 2;
    DefaultMemoryValidator validator;Peripherals56362 px;Peripherals56367 py;
    Memory memory(validator,0x100000,0x100000,0x20000);DSP dsp(memory,&px,&py);
    std::ifstream program(std::string(argv[2])+"-p.bin",std::ios::binary);
    for(const auto range:{std::pair<unsigned,unsigned>{0x1a8,0x1bd},{0x244,0x24c},{0x4fc9a,0x4fc9f}}){
        program.seekg(range.first*4);
        for(unsigned address=range.first;address<range.second;++address){
            unsigned word=0;
            for(unsigned byte=0;byte<4;++byte){const int value=program.get();if(value<0)return 2;word|=unsigned(value)<<(8*byte);}
            memory.set(MemArea_P,address,word&0xffffff);
        }
    }
    for(unsigned i=0;i<tables.sustain.size();++i)memory.set(MemArea_Y,0x46d05+i,unsigned(tables.sustain[i]));
    const auto wr=[&](EReg reg,unsigned word){dsp.writeReg(reg,TReg24(word));};
    for(unsigned raw=0;raw<128;++raw){
        wr(Reg_SR,0);wr(Reg_SP,0);
        for(unsigned i=0;i<8;++i)wr(EReg(Reg_M0+i),0xffffff);
        wr(Reg_R1,0x74000);wr(Reg_R4,0x74169);
        dsp.writeReg(Reg_A,TReg56(uint64_t(raw)*65536*(uint64_t{1}<<24)));dsp.setPC(0x4fc9a);
        unsigned steps=0;
        while(dsp.getPC().var!=0x4fc9f&&steps++<200)dsp.execInterpreter();
        if(dsp.getPC().var!=0x4fc9f)return 2;
        if(unsigned(virion::ti2::oscillatorSectionCoefficient(tables,raw))!=memory.get(MemArea_X,0x73fff)){
            std::cerr<<"Section coefficient mismatch at raw="<<raw<<'\n';return 1;
        }
    }
    std::cout<<"PASS: 128 exact original section coefficient setters\n";
}
