#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include "virion/preset_io.hpp"
#include <cstdlib>
#include <iostream>
#include <new>
#include <sstream>
#include <vector>

namespace {
void check(bool ok,const char* message){if(!ok){std::cerr<<message<<'\n';std::exit(1);}}
void little(std::ostream& out,std::uint32_t value,unsigned bytes){for(unsigned i=0;i<bytes;++i)out.put(static_cast<char>((value>>(8*i))&255));}
double magnitude(const std::vector<double>& audio,double frequency){double a=0,b=0;for(std::size_t i=0;i<audio.size();++i){const double phase=2*virion::pi*frequency*i/48000;a+=audio[i]*std::cos(phase);b+=audio[i]*std::sin(phase);}return 2*std::hypot(a,b)/audio.size();}
}
int main(){
    constexpr std::size_t size=256;
    std::vector<float> sine(size),cosine(size),harmonics(size);
    for(std::size_t i=0;i<size;++i){const double phase=2*virion::pi*i/size;sine[i]=static_cast<float>(std::sin(phase));cosine[i]=static_cast<float>(std::cos(phase));harmonics[i]=static_cast<float>(std::sin(phase)+.5*std::sin(7*phase)+.25*std::sin(15*phase));}
    virion::Wavetable table;check(table.prepare({sine,cosine}),"Frame preparation");
    check(std::abs(table.sample(.25,0,.5)-.5)<1e-6,"Frame interpolation");
    check(std::abs(table.sample(.25,0,.5,false)-1)<1e-6,"Stepped frame selection");
    check(std::abs(table.sample(-.125,0,0)-table.sample(.875,0,0))<1e-10,"Phase wrapping");
    check(!table.prepare({{0,1,2}})&&table.ready(),"Malformed preparation leaves prior table intact");
    check(table.prepare({harmonics}),"Harmonic table preparation");
    std::vector<double> audio(48000);
    double phase=0;for(auto& value:audio){value=table.sample(phase,.14,0);phase+=.14;phase-=std::floor(phase);}
    check(magnitude(audio,6720)>.99,"Fundamental survives high-pitch level selection");
    check(magnitude(audio,960)<1e-4&&magnitude(audio,4800)<1e-4,"Out-of-band harmonics removed before they alias");
    std::ostringstream resource(std::ios::binary);resource.write("VirionWT",8);little(resource,1,4);little(resource,size,4);little(resource,100,4);
    for(unsigned id=0;id<100;++id){little(resource,id,2);little(resource,2,2);for(unsigned frame=0;frame<2;++frame)for(auto sample:sine){sample*=static_cast<float>((id+1)*(frame+1)/100.0);std::uint32_t bits;std::memcpy(&bits,&sample,4);little(resource,bits,4);}}
    virion::WavetableLibrary library;std::istringstream input(resource.str(),std::ios::binary);std::string error;
    check(virion::loadWavetables(input,library,&error)&&library.complete(),"All 100 resource identities load");
    for(unsigned id=0;id<100;++id)check(std::abs(library.tables[id].sample(.25,0,0)-(id+1)/100.0)<1e-6,"Every table ID selects its actual data");
    std::istringstream truncated(resource.str().substr(0,resource.str().size()-1),std::ios::binary);
    check(!virion::loadWavetables(truncated,library)&&library.complete(),"Truncated load is atomic");
    virion::Engine engine;virion::Patch patch;patch.oscillator1=virion::Waveform::wavetable;patch.oscillatorMix=0;patch.wavetableIds[0]=99;
    check(!engine.setPatch(patch)&&engine.patch().oscillator1==virion::Waveform::saw,"Missing table never substitutes sine");
    check(engine.setWavetables(&library)&&engine.setPatch(patch),"Native engine binds table resources");engine.prepare(48000);
    std::vector<float> left(8192),right(8192);allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    engine.noteOn(60,100);engine.render(left.data(),right.data(),left.size());engine.panic();allocation_probe::trackAllocations=false;
    check(allocation_probe::allocations==0,"Wavetable note/render/panic allocate no memory");
    double energy=0;for(auto value:left)energy+=value*value;check(energy>1,"Native wavetable is audible");
    std::ostringstream saved;check(virion::savePreset(saved,patch),"Wavetable preset persists");
    std::istringstream savedInput(saved.str());virion::Patch loaded;check(virion::loadPreset(savedInput,loaded)&&loaded.wavetableIds[0]==99&&loaded.oscillator1==virion::Waveform::wavetable,"Wavetable selection round trip");
    virion::Patch classic=patch;classic.oscillator1=virion::Waveform::classic;classic.classicWaveIds[0]=2;
    check(!engine.setPatch(classic),"Missing classic spectral wave rejects patch");
    virion::ClassicWaveLibrary classicLibrary;check(classicLibrary.tables[2].prepare({sine}),"Classic spectral data prepares");
    check(engine.setClassicWaveforms(&classicLibrary)&&engine.setPatch(classic),"Classic spectral wave binds independently");
    engine.prepare(48000);engine.noteOn(60,100);engine.render(left.data(),right.data(),left.size());
    double classicEnergy=0;for(auto value:left)classicEnergy+=value*value;check(classicEnergy>1,"Classic spectral oscillator renders");
    classic.modulation[31]={virion::ModSource::modWheel,virion::ModDestination::classicShape1,1};
    check(engine.setPatch(classic),"Last of 32 modulation routes accepts classic-shape destination");
    engine.modWheel(1);engine.render(left.data(),right.data(),left.size());
    check(engine.patch().modulation[31].destination==virion::ModDestination::classicShape1,"Extended route retained");
    std::cout<<"PASS: 100-slot resources, frame/mip interpolation, harmonic limits, atomic parsing and zero-allocation native rendering\n";
}
