// Virion fixture only. DSP Lab compiles immutable/current sources, compares
// complete stdout bytes and owns generated PCM/binaries/temporary storage.
#include <virion/engine.hpp>
#include <virion/virus_import.hpp>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>

namespace {
std::string context="resource setup";
void checked(bool value,int line){if(!value){std::fprintf(stderr,"fixture failed line%d: %s\n",line,context.c_str());std::abort();}}
#define require(value) checked(bool(value),__LINE__)
template<class T>void emit(const T& value){require(std::fwrite(&value,sizeof(value),1,stdout)==1);}
template<class T,class Load>void resource(const std::string& root,const char* file,T& value,Load load) {
    std::ifstream input(root+"/"+file,std::ios::binary);std::string error;
    require(bool(input));require(load(input,value,&error));
}
void render(virion::Engine& engine,unsigned frames,unsigned block) {
    std::array<float,128> left{},right{};
    for(unsigned at=0;at<frames;) {
        const auto count=std::min(block,frames-at);engine.render(left.data(),right.data(),count);
        for(unsigned i=0;i<count;++i){require(std::isfinite(left[i])&&std::isfinite(right[i]));emit(left[i]);emit(right[i]);}
        at+=count;
    }
    emit(std::uint64_t(engine.activePolyphonicNotes()));emit(std::uint64_t(engine.activeSynthesisVoices()));
}
}
int main(int argc,char** argv) {
    using namespace virion;
    require(argc==2);const std::string root=argv[1];
    ArpPatternLibrary arp;WavetableLibrary waves;ClassicWaveLibrary classic;
    ti2::EnvelopeTables envelopes;ti2::FilterTables filters;ti2::OscillatorTables oscillators;ti2::WaveLibrary original;
    resource(root,"ti2-arpeggiator.patterns",arp,loadArpPatterns);
    resource(root,"ti-wavetables.vwt",waves,loadWavetables);
    resource(root,"classic-waveforms.vcw",classic,loadClassicWaveforms);
    resource(root,"ti2-envelope.tables",envelopes,ti2::loadEnvelopeTables);
    resource(root,"ti2-filter.tables",filters,ti2::loadFilterTables);
    resource(root,"ti2-oscillators.tables",oscillators,ti2::loadOscillatorTables);
    resource(root,"ti2-waves.t2w",original,ti2::loadWaveLibrary);
    std::array<VirusBank,2> banks;
    for(unsigned bank=0;bank<2;++bank) {
        std::ifstream input(root+"/Presets/EDM-Soundbank-"+std::to_string(bank+1)+".mid",std::ios::binary);
        std::string error;require(loadVirusBank(input,banks[bank],&error));require(banks[bank].patches.size()==128);
    }
    // Recovered oscillator resources require48kHz; the SDK cohort separately
    // covers44.1kHz through the production native-output SRC.
    for(double rate:{48000.}) {
        auto engine=std::make_unique<Engine>(rate);
        require(engine->setArpPatterns(&arp)&&engine->setWavetables(&waves)&&engine->setClassicWaveforms(&classic));
        require(engine->setTI2EnvelopeTables(envelopes)&&engine->setTI2FilterTables(filters));
        require(engine->setTI2OscillatorTables(oscillators)&&engine->setTI2Waves(original));
        require(engine->setAdaptivePolyphony(false));require(engine->setSharedUnisonFilter(true));
        engine->prepare(rate);
        for(const auto& bank:banks)for(const auto& source:bank.patches)for(unsigned lanes:{0u,2u,4u,8u}) {
            context=source.name()+" rate"+std::to_string(rate)+" lanes"+std::to_string(lanes);
            const auto imported=importVirusSingle(source);auto patch=imported.patch;
            if(lanes)patch.unison=UnisonCount(lanes);
            engine->panic();require(engine->setPatch(patch));engine->setTempo(imported.tempo);
            for(int note:{60,64,67,71})engine->noteOn(note,96);
            render(*engine,1536,128);
            engine->pitchBend(.25);engine->modWheel(.375);
            render(*engine,768,37);
            for(int note:{60,64,67,71})engine->noteOff(note);
            render(*engine,512,128);
            engine->panic();engine->pitchBend(0);engine->modWheel(0);engine->noteOn(69,100);
            render(*engine,96,32);
        }
    }
}
