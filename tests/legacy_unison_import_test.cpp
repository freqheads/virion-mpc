#include "virion/virus_import.hpp"
#include "virion/preset_io.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
namespace {
void check(bool okay,const char* message){if(!okay){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
virion::VirusSingle fixture(unsigned version,unsigned mode){
    virion::VirusSingle source;source.parameters[0]=version;source.parameters[97]=mode;
    source.parameters[98]=(mode*17)%128;source.parameters[99]=127-mode*11;source.parameters[100]=13+mode*9;
    source.parameters[504]=5;source.parameters[505]=73;source.parameters[506]=31;source.parameters[507]=95;return source;
}

void checkRingModLayout(unsigned version, std::size_t parameterCount,
                        unsigned legacyRaw, unsigned modernRaw, std::size_t expectedOffset,
                        unsigned saturation = 0) {
    using namespace virion;
    auto source = fixture(version, 2);
    source.parameterCount = parameterCount;
    source.parameters[38] = legacyRaw;
    source.parameters[50] = modernRaw;
    source.parameters[49] = saturation;
    const auto imported = importVirusSingle(source);

    const double expectedLevel = source.parameters[expectedOffset] / 127.0;
    check(imported.patch.ringModLevel == expectedLevel,"Ring Mod reads the field for the stored layout, including zero");
    const std::size_t unusedOffset = expectedOffset == 38 ? 50 : 38;
    const auto& unmapped = imported.unmappedParameters;
    check(std::find(unmapped.begin(),unmapped.end(),expectedOffset)==unmapped.end(),"used Ring Mod field marked mapped");
    check(std::find(unmapped.begin(),unmapped.end(),unusedOffset)!=unmapped.end(),"unused Ring Mod field remains unmapped");

    std::vector<std::uint8_t> originalBytes, exportedBytes;
    check(encodeVirusSingle(source,originalBytes) && encodeVirusSingle(imported.source,exportedBytes) &&
          originalBytes==exportedBytes,"Ring Mod import preserves original SysEx bytes and version");
    std::stringstream preset;
    Patch loaded;
    check(savePreset(preset,imported.patch) && loadPreset(preset,loaded) &&
          loaded.ringModLevel==expectedLevel,"native presets store the mapped Ring Mod level directly");
}
}
int main(int argc,char** argv){
    using namespace virion;
    for(unsigned version:{9u,10u})for(unsigned mode=0;mode<8;++mode){
        const auto source=fixture(version,mode);const auto result=importVirusSingle(source);const auto& p=result.patch;
        check(unsigned(p.unison)==std::min(mode,5u)+1,"legacy mode uses old field instead of conflicting extended field");
        check(p.ti2UnisonDetuneRaw==source.parameters[98],"legacy detune coordinate retained");
        check(p.ti2UnisonSpreadRaw==source.parameters[99],"legacy stereo spread coordinate retained");
        check(std::abs(p.unisonDetuneCents-100.*source.parameters[98]/127.)<1e-12,"legacy detune adapter mapped");
        check(std::abs(p.unisonStereoSpread-source.parameters[99]/127.)<1e-12,"legacy spread adapter mapped");
        const auto view=unisonParameterView(source);
        for(unsigned i=0;i<4;++i)check(view.parameters[504+i]==source.parameters[97+i],"four canonical fields match original firmware relocation");
        check(view.parameters[0]==version,"partial view does not falsely upgrade whole program version");
        check(result.source.parameters==source.parameters,"original legacy payload preserved losslessly");
        for(unsigned i:{97u,98u,99u})check(std::find(result.unmappedParameters.begin(),result.unmappedParameters.end(),i)==result.unmappedParameters.end(),"used legacy field marked mapped");
        check(std::find(result.unmappedParameters.begin(),result.unmappedParameters.end(),100)!=result.unmappedParameters.end(),"unsupported legacy LFO phase remains reported");
    }
    for(unsigned version:{0u,11u,12u,127u}){
        const auto source=fixture(version,2);const auto p=importVirusSingle(source).patch;
        check(p.unison==UnisonCount::six&&p.ti2UnisonDetuneRaw==73&&p.ti2UnisonSpreadRaw==31,"other layouts keep modern fields and precedence");
    }
    auto old=fixture(9,3);old.parameterCount=256;check(importVirusSingle(old).patch.unison==UnisonCount::one,"256-byte non-TI layout unchanged");
    for(unsigned version:{9u,10u}) {
        checkRingModLayout(version,512,13,101,38);
        checkRingModLayout(version,512,0,101,38);
        checkRingModLayout(version,512,13,101,50,2);
        checkRingModLayout(version,256,13,101,50);
    }
    for(unsigned version:{0u,11u,12u,127u}) {
        checkRingModLayout(version,512,101,13,50);
        checkRingModLayout(version,512,101,0,50);
    }
    if(argc==2){
        unsigned patches=0,words=0,changedRingPrograms=0,supportedRingPrograms=0;
        for(unsigned bank=1;bank<=2;++bank){
            std::ifstream input("presets/ti-edm/EDM-Soundbank-"+std::to_string(bank)+".mid",std::ios::binary);VirusBank original;
            check(loadVirusBank(input,original)&&original.patches.size()==128,"original EDM bank parses");
            for(unsigned index=0;index<128;++index){
                char id[40];std::snprintf(id,sizeof(id),"bank%02u-patch%03u",bank,index);
                std::ifstream readback(std::string(argv[1])+"/"+id+"/matched.syx",std::ios::binary);VirusBank current;
                check(loadVirusBank(readback,current)&&current.patches.size()==1,"actual firmware program readback parses");
                const auto& source=original.patches[index];
                const auto view=unisonParameterView(source);
                for(unsigned i=0;i<4;++i){check(view.parameters[504+i]==current.patches[0].parameters[504+i],"native canonical view matches actual firmware upgraded unison field");++words;}
                const unsigned canonicalRing=current.patches[0].parameters[50];
                const auto patch=importVirusSingle(source).patch;
                const bool useRecoveredRing=independentTI2RingMix(patch);
                check(patch.ringModLevel==(useRecoveredRing?canonicalRing:source.parameters[50])/127.0,
                      "native factory Ring Mod level follows the supported mixer scope");
                if(canonicalRing!=source.parameters[50]) {
                    ++changedRingPrograms;
                    if(useRecoveredRing)++supportedRingPrograms;
                }
                ++patches;
            }
        }
        check(patches==256&&words==1024&&changedRingPrograms==35&&
              supportedRingPrograms>0&&supportedRingPrograms<changedRingPrograms,
              "entire EDM layout and narrowed Ring Mod scope covered");
        std::cout<<"PASS: 256 actual firmware readbacks, 1024 Unison values, and "
                 <<supportedRingPrograms<<" of 35 relocated Ring Mod values in scope\n";
    } else check(argc==1,"optional argument is actual readback directory");
    std::cout<<"PASS: legacy v9/v10 Unison and Ring Mod, modern precedence, source export and native preset state\n";
}
