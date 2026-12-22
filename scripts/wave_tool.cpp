#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include <fstream>
#include <iostream>
#include <string>

int main(int argc,char** argv){
    try{
        if(argc==3&&std::string(argv[1])=="inspect"){
            std::ifstream input(argv[2],std::ios::binary);char magic[8]{};
            if(!input.read(magic,8)) {
                throw std::runtime_error("Cannot read wave resource");
            }
            input.seekg(0);
            std::string error;std::size_t frames=0;
            if(std::memcmp(magic,"VirionWT",8)==0){
                virion::WavetableLibrary library;if(!virion::loadWavetables(input,library,&error))throw std::runtime_error(error);
                for(const auto& table:library.tables)frames+=table.frameCount();
                std::cout<<"100 native wavetables, "<<frames<<" frames; source/DSP sound equivalence is not established\n";
            }else if(std::memcmp(magic,"VirionCW",8)==0){
                virion::ClassicWaveLibrary library;if(!virion::loadClassicWaveforms(input,library,&error))throw std::runtime_error(error);
                for(const auto& table:library.tables)frames+=table.frameCount();
                std::cout<<"64 native classic waveforms, "<<frames<<" frames\n";
            }else throw std::runtime_error("Unknown wave resource");
            return 0;
        }
        if(argc==6&&std::string(argv[1])=="preset"){
            const std::string kind(argv[2]),identity(argv[3]);
            if(identity.empty()||identity.find_first_not_of("0123456789")!=std::string::npos)throw std::runtime_error("Expected unsigned wave ID");
            const auto id=std::stoul(identity);
            if((kind=="wavetable"&&id>99)||(kind=="classic"&&id>63)||(kind!="wavetable"&&kind!="classic"))throw std::runtime_error("Invalid wave type/ID");
            std::size_t used=0;const std::string argument(argv[4]);const double position=std::stod(argument,&used);
            if(used!=argument.size()||!std::isfinite(position)||position<0||position>1)throw std::runtime_error("Position/shape must be 0..1");
            virion::Patch patch;patch.oscillator1=kind=="wavetable"?virion::Waveform::wavetable:virion::Waveform::classic;
            patch.oscillatorMix=0;patch.wavetableIds[0]=static_cast<std::uint8_t>(id);patch.classicWaveIds[0]=static_cast<std::uint8_t>(kind=="classic"?id:0);
            patch.wavetablePositions[0]=position;patch.classicShapes[0]=position;
            patch.filter1Mode=patch.filter2Mode=virion::FilterMode::bypass;patch.amplitude={.005,.1,1,.1};patch.gain=.12;
            std::ofstream output(argv[5]);if(!virion::saveSparsePreset(output,patch))throw std::runtime_error("Cannot save wave probe");
            output.close();if(!output)throw std::runtime_error("Wave probe write failed");return 0;
        }
        throw std::runtime_error("Usage: wave-tool inspect RESOURCE | preset wavetable|classic ID POSITION_OR_SHAPE OUTPUT.virion");
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
