// Virion-specific preset recipes. The VST3 SDK owns the preset-file format.
#include "virion/preset_io.hpp"
#include "virion/ti2_distortion_parameters.hpp"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/vstpresetfile.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

int main(int argc,char** argv) {
    if(argc!=2)return 1;
    const std::filesystem::path directory=argv[1];
    if(!std::filesystem::is_directory(directory)||!std::filesystem::is_empty(directory))return 2;
    // This is the published Virion processor class ID, not a new plugin ID.
    const Steinberg::FUID processor(0x46685156,0x4b992788,0x0e1949ea,0xa8f24005);
    unsigned written=0;
    for(unsigned selector=0;selector<=25;++selector)if(selector!=4)
        for(bool expanded:{false,true})for(bool retained:{false,true}) {
            virion::Patch patch;
            patch.oscillator1=patch.oscillator2=virion::Waveform::sine;
            patch.oscillatorMix=0;patch.gain=.08;
            patch.filter1Mode=patch.filter2Mode=virion::FilterMode::bypass;
            patch.amplitude={0,0,1,.025};
            patch.effects.expanded=expanded;
            patch.effects.distortionType=std::uint8_t(selector);
            if(!virion::ti2::distortion_parameters::setParameters(patch.effects,64,96,32,100,64,64))return 3;
            patch.effects.distortionEnabled=retained;
            patch.effects.chorusEnabled=patch.effects.phaserEnabled=patch.effects.delayEnabled=false;
            patch.effects.reverbEnabled=patch.effects.characterEnabled=patch.effects.eqEnabled=false;
            patch.effects.filterBankEnabled=patch.effects.atomizerEnabled=false;
            std::ostringstream text;
            text<<"VirionVST3State 1\n0\n";
            if(!virion::saveSparsePreset(text,patch))return 4;
            auto bytes=text.str();
            std::istringstream check(bytes);std::string line;
            std::getline(check,line);std::getline(check,line);
            virion::Patch decoded;
            if(!virion::loadPreset(check,decoded) || !decoded.effects.ti2DistortionRawValid ||
               decoded.effects.ti2DistortionDriveRaw!=64 || decoded.effects.ti2DistortionMixRaw!=96 ||
               decoded.effects.distortionEnabled!=retained)return 7;
            Steinberg::MemoryStream component(bytes.data(),Steinberg::TSize(bytes.size()));
            Steinberg::MemoryStream preset;
            // Virion's controller derives parameters from component state and
            // does not implement a separate controller-state payload.
            if(!Steinberg::Vst::PresetFile::savePreset(&preset,processor,&component))return 5;
            const auto name="native-"+std::to_string(selector)+"-"+std::to_string(expanded)+"-"+std::to_string(retained)+".vstpreset";
            std::ofstream output(directory/name,std::ios::binary);
            output.write(preset.getData(),std::streamsize(preset.getSize()));
            if(!output)return 6;
            ++written;
        }
    std::cout<<"Wrote "<<written<<" Virion native distortion state fixtures; Hard4 remains unqualified\n";
}
