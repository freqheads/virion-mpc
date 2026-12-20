// Before/after PCM regression runner; no firmware/emulator is linked here.
#include "virion/engine.hpp"
#include "virion/virus_import.hpp"
#include <fstream>
#include <iostream>
int main(int argc,char**argv){
    if(argc!=4){std::cerr<<"repository-root output.pcm frames-per-patch\n";return 2;}
    const std::string root=argv[1],content=root+"/mpc/Virion/Content/";
    const unsigned frames=unsigned(std::stoul(argv[3]));if(frames<1024||frames>96000)return 2;
    virion::Engine engine;engine.prepare(48000);virion::WavetableLibrary waves;virion::ClassicWaveLibrary classic;virion::ArpPatternLibrary arp;
    {std::ifstream in(content+"ti-wavetables.vwt",std::ios::binary);if(!virion::loadWavetables(in,waves)||!engine.setWavetables(&waves))return 3;}
    {std::ifstream in(content+"classic-waveforms.vcw",std::ios::binary);if(!virion::loadClassicWaveforms(in,classic)||!engine.setClassicWaveforms(&classic))return 4;}
    {std::ifstream in(content+"ti2-arpeggiator.patterns");if(!virion::loadArpPatterns(in,arp)||!engine.setArpPatterns(&arp))return 5;}
    {std::ifstream in(content+"ti2-envelope.tables");virion::ti2::EnvelopeTables tables;if(!virion::ti2::loadEnvelopeTables(in,tables)||!engine.setTI2EnvelopeTables(tables))return 6;}
    {std::ifstream in(content+"ti2-filter.tables");virion::ti2::FilterTables tables;if(!virion::ti2::loadFilterTables(in,tables)||!engine.setTI2FilterTables(tables))return 7;}
    std::ofstream out(argv[2],std::ios::binary);if(!out)return 8;
    std::vector<float> left(frames),right(frames);
    for(unsigned bank=1;bank<=2;++bank){
        virion::VirusBank patches;std::ifstream in(root+"/presets/ti-edm/EDM-Soundbank-"+std::to_string(bank)+".mid",std::ios::binary);
        if(!virion::loadVirusBank(in,patches)||patches.patches.size()!=128)return 9;
        unsigned patchIndex=0;
        for(const auto& raw:patches.patches){
            engine.panic();auto converted=virion::importVirusSingle(raw);
            if(!engine.setPatch(converted.patch))return 10;
            engine.prepare(48000);engine.setTempo(converted.tempo);engine.noteOn(60,100);
            engine.render(left.data(),right.data(),frames/2);engine.noteOff(60);
            engine.render(left.data()+frames/2,right.data()+frames/2,frames-frames/2);
            out.write(reinterpret_cast<const char*>(left.data()),std::streamsize(frames*sizeof(float)));
            out.write(reinterpret_cast<const char*>(right.data()),std::streamsize(frames*sizeof(float)));
            ++patchIndex;if(patchIndex%32==0)std::cout<<bank<<':'<<patchIndex<<'\n'<<std::flush;
        }
    }
    return out?0:11;
}
