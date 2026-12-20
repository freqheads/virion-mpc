#include "virion/ti2_waves.hpp"
#include "virion/ti2_oscillator_controls.hpp"
#include <fstream>
#include <sstream>
#include <iostream>

int main(int argc,char** argv) {
    if(argc!=8){std::cerr<<"Usage: verify-wavetable resource id trace source-base-hex raw-position raw-sharpness check-controls\n";return 2;}
    std::ifstream resource(argv[1]);virion::ti2::WaveLibrary library;std::string error;
    if(!virion::ti2::loadWaveLibrary(resource,library,&error)){std::cerr<<error<<'\n';return 2;}
    const auto id=unsigned(std::stoul(argv[2])),base=unsigned(std::stoul(argv[4],nullptr,16));
    if(!library.has(id))return 2;
    const auto& wave=library.waves[id];std::ifstream input(argv[3]);std::string line;std::getline(input,line);unsigned count=0,blocks=0;
    while(std::getline(input,line)) {
        std::istringstream row(line);row>>std::hex;uint32_t sr=0;row>>sr;uint32_t values[6]{};
        for(auto& v:values)row>>v;
        std::array<uint32_t,64> phases{},output{};for(auto& v:phases)row>>v;for(auto& v:output)row>>v;
        if(!row)return 2;
        virion::ti2::WaveControls c{int32_t(values[0]),int32_t(values[3]),int32_t(values[4]),values[1]-base};
        if(std::stoi(argv[7])) {
            const auto increment=int32_t((phases[1]-phases[0])&0xffffff);
            const auto position=virion::ti2::expandOscillatorControl(unsigned(std::stoul(argv[5])));
            const auto sharp=virion::ti2::waveIndexSharpness(library,unsigned(std::stoul(argv[6])));
            const auto prepared=virion::ti2::waveControls(wave,increment,position,sharp);
            if(prepared.scale!=c.scale||prepared.center!=c.center||prepared.blend!=c.blend||prepared.ratio!=c.ratio){
                std::cerr<<"Selector mismatch block "<<blocks<<" prepared "<<std::hex<<prepared.center<<' '<<prepared.scale<<' '<<prepared.blend<<" actual "<<c.center<<' '<<c.scale<<' '<<c.blend<<'\n';return 1;
            }
        }
        for(unsigned i=0;i<64;++i) {
            const auto bits=phases[i];const auto phase=bits&0x800000?int32_t(bits)-0x1000000:int32_t(bits);
            const auto actual=virion::ti2::waveSample(wave,phase,c);
            if((uint32_t(actual)&0xffffff)!=output[i]){std::cerr<<"Sample mismatch "<<count<<'\n';return 1;}
            ++count;
        }
        ++blocks;
    }
    if(!count||input.bad())return 2;
    std::cout<<"PASS: "<<count<<" exact live TI2 wavetable samples and "<<blocks<<" selector blocks\n";
}
