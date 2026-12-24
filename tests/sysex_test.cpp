#include "virion/virus_import.hpp"
#include "virion/engine.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>

namespace {
using Bytes = std::vector<std::uint8_t>;
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
Bytes fixture(bool ti) {
    // Hand-constructed interoperability vectors, not vendor presets.
    // 0x10 device + 0x10 command + bank 1 + program 2 = 0x23.
    Bytes result{0xf0,0,0x20,0x33,1,0x10,0x10,1,2};
    result.resize(265,0); result.push_back(0x23);
    if (ti) {
        result.resize(522,0); result[521] = 7;
        result.push_back(0x4d); // Previous sum 0x23 + first checksum 0x23 + extension 7.
    }
    result.push_back(0xf7); return result;
}
void number(Bytes& result, std::uint32_t value, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) result.push_back(static_cast<std::uint8_t>(value >> (8*i)));
}
void vlq(Bytes& result, std::size_t value) {
    std::array<std::uint8_t, 4> encoded{};
    std::size_t count = 0;
    do { encoded[count++] = static_cast<std::uint8_t>(value & 127); value >>= 7; } while (value);
    while (count) { --count; result.push_back(static_cast<std::uint8_t>(encoded[count] | (count ? 128 : 0))); }
}
Bytes midi(const Bytes& message, bool fragmented = false) {
    Bytes track{0,0x90,60,100,0,61,100}; // Channel running status precedes SysEx.
    track.insert(track.end(), {0,0xff,1,1,'X'});
    track.insert(track.end(), {0,0xf0});
    if (fragmented) {
        vlq(track,100); track.insert(track.end(),message.begin()+1,message.begin()+101);
        track.insert(track.end(),{0,0xf7}); vlq(track,message.size()-101);
        track.insert(track.end(),message.begin()+101,message.end());
    } else {
        vlq(track,message.size()-1); track.insert(track.end(),message.begin()+1,message.end());
    }
    track.insert(track.end(),{0,0xff,0x2f,0});
    Bytes file{'M','T','h','d',0,0,0,6,0,0,0,1,1,0xe0,'M','T','r','k'};
    number(file,static_cast<std::uint32_t>(track.size()),4); file.insert(file.end(),track.begin(),track.end()); return file;
}
bool load(const Bytes& input, virion::VirusBank& bank) {
    std::string text(input.begin(),input.end()); std::istringstream stream(text);
    return virion::loadVirusBank(stream,bank);
}
void reject(const Bytes& bytes) {
    virion::VirusBank bank; bank.patches.resize(1); bank.patches[0].program = 99;
    check(!load(bytes,bank) && bank.patches.size()==1 && bank.patches[0].program==99,"bad bank rejected atomically");
}
}

int main() {
    using namespace virion;
    for (const bool ti : {false,true}) {
        const auto bytes = fixture(ti); VirusSingle patch; std::string error;
        check(decodeVirusSingle(bytes,patch,&error) && error.empty(),"known checksum vector accepted");
        check(patch.parameterCount==(ti?512U:256U) && patch.bank==1 && patch.program==2,"metadata and payload size decoded");
        if (ti) check(patch.parameters[511]==7 && patch.parameters[256]==0,"embedded checksum excluded from TI parameters");
        Bytes encoded; check(encodeVirusSingle(patch,encoded) && encoded==bytes,"byte-exact native SysEx round trip");
        for (std::size_t n=0;n<bytes.size();++n) {
            Bytes truncated(bytes.begin(),bytes.begin()+n); VirusSingle target; target.program=99;
            check(!decodeVirusSingle(truncated,target) && target.program==99,"every truncated single rejected atomically");
        }
        auto corrupt=bytes; corrupt[265]^=1;
        if (ti) corrupt[522]=virus_detail::checksum(corrupt,522);
        check(!decodeVirusSingle(corrupt,patch),"first checksum validated independently");
        corrupt=bytes; corrupt[corrupt.size()-2]^=1; check(!decodeVirusSingle(corrupt,patch),"final checksum validated");
        corrupt=bytes; corrupt[30]=128; check(!decodeVirusSingle(corrupt,patch),"non-7-bit data rejected");
        corrupt=bytes; corrupt[6]=0x11; check(!decodeVirusSingle(corrupt,patch),"multi is not a single");
        for (const bool fragmented : {false,true}) {
            VirusBank bank; check(load(midi(bytes,fragmented),bank) && bank.patches.size()==1,"SMF SysEx and F7 continuations load");
            check(encodeVirusSingle(bank.patches[0],encoded) && encoded==bytes,"MIDI extraction preserves all SysEx bytes");
        }
    }
    auto bytes=fixture(true); VirusBank bank;
    const auto classic=fixture(false); bytes.insert(bytes.end(),classic.begin(),classic.end());
    bytes.insert(bytes.begin()+50,0xf8); bytes.insert(bytes.end(),{0xf0,0x7d,1,0xf7});
    check(load(bytes,bank) && bank.patches.size()==2 && bank.ignoredMessages==1,"concatenated mixed banks and realtime bytes");
    reject({}); reject({0x90,60,100}); reject({0xf0,0,0xf0}); reject({0xf7}); reject({0xf0,0x7d,1});
    auto damaged=fixture(true); damaged.back()=0; reject(damaged);
    damaged=midi(fixture(true)); damaged[18]=0xff; reject(damaged); // Track length exceeds file.
    damaged=midi(fixture(true)); damaged[9]=2; reject(damaged); // SMF format 2.
    damaged=midi(fixture(true)); damaged[22]=0xff; damaged.insert(damaged.begin()+23,{0xff,0xff,0xff,0}); reject(damaged);
    damaged=midi(fixture(true)); damaged.pop_back(); reject(damaged);
    damaged=fixture(true); damaged[265]^=1; bytes=classic; bytes.insert(bytes.end(),damaged.begin(),damaged.end()); reject(bytes);

    VirusSingle patch; patch.parameters.fill(0);
    patch.parameters[17]=64; patch.parameters[22]=127; patch.parameters[20]=76; patch.parameters[25]=64;
    patch.parameters[93]=64; patch.parameters[18]=0; patch.parameters[23]=64; patch.parameters[33]=64;
    patch.parameters[40]=90; patch.parameters[41]=70; patch.parameters[42]=20; patch.parameters[43]=20;
    patch.parameters[46]=patch.parameters[47]=64; patch.parameters[48]=64; patch.parameters[53]=2;
    patch.parameters[44]=50; patch.parameters[45]=20; patch.parameters[158]=patch.parameters[159]=1;
    patch.parameters[55]=50; patch.parameters[58]=60; patch.parameters[59]=10; patch.parameters[60]=70;
    patch.parameters[61]=100; patch.parameters[63]=40; patch.parameters[91]=100; patch.parameters[10]=64;
    patch.parameters[74]=patch.parameters[75]=patch.parameters[76]=64;
    patch.parameters[88]=patch.parameters[89]=patch.parameters[90]=64; patch.parameters[144]=57;
    patch.parameters[161]=60;for(int index:{182,183,184,185})patch.parameters[size_t(index)]=64;
    patch.parameters[192]=3; patch.parameters[193]=24; patch.parameters[194]=80;
    patch.parameters[346]=3; patch.parameters[347]=32;
    patch.parameters[348]=4; patch.parameters[349]=64;
    patch.parameters[257]=1; patch.parameters[258]=20;
    const std::string name="VIRIONTEST";
    std::copy(name.begin(),name.end(),patch.parameters.begin()+240);
    check(patch.name()==name,"patch name position correct");
    auto converted=importVirusSingle(patch);
    check(converted.source.parameters==patch.parameters && converted.tempo==120,"original source and patch tempo retained");
    check(converted.patch.oscillator1==Waveform::saw && converted.patch.oscillator2==Waveform::pulse,"classic waveform anchors mapped");
    check(converted.patch.oscillator1Semitones==12 && converted.patch.oscillator2Semitones==0,"independent oscillator tuning mapped");
    check(converted.patch.pulseWidth==0.5 && converted.patch.pulseWidth2>0&&converted.patch.pulseWidth2<0.3,"independent TI2 pulse widths narrow in the positive controller direction");
    check(converted.patch.filterRouting==FilterRouting::parallel && converted.patch.effects.reverbMix>0,"filters and TI effects mapped");
    check(converted.patch.tiModulation.enabled && converted.patch.tiModulation.slots[0].source==3 &&
          converted.patch.tiModulation.slots[0].destinations[0]==24,
          "original Mod Wheel to Cutoff route is retained independently of the dedicated filter controls");
    check(converted.patch.tiModulation.slots[0].destinations==std::array<std::uint8_t,3>{{24,3,4}} &&
          converted.patch.tiModulation.slots[0].amounts==std::array<std::int8_t,3>{{16,-32,0}} &&
          converted.patch.modulationMatrix[0].source==ModSource::none,
          "TI2 extended targets preserve signed depths without adding duplicate native routes");
    auto oldPatch=patch;oldPatch.parameterCount=256;
    const auto oldConverted=importVirusSingle(oldPatch);
    const auto& matrixSlot=oldConverted.patch.modulationMatrix[0];
    check(!oldConverted.patch.tiModulation.enabled && matrixSlot.source==ModSource::modWheel &&
          matrixSlot.targets[0].destination==ModDestination::cutoff1 && matrixSlot.targets[0].amount==2.0 &&
          matrixSlot.targets[1].destination==ModDestination::none && matrixSlot.targets[2].destination==ModDestination::none,
          "older SysEx keeps the native primary route and leaves TI-only targets off");
    check(!converted.warnings.empty() && !converted.unmappedParameters.empty(),"approximation and unmapped parameters reported");
    Engine engine; engine.setPatch(converted.patch); engine.setTempo(converted.tempo); engine.noteOn(60,100);
    std::array<float,4096> left{},right{}; engine.render(left.data(),right.data(),left.size());
    double energy=0; for (const auto sample:left) { check(std::isfinite(sample),"imported patch renders finite audio"); energy+=sample*sample; }
    check(energy>0.001,"imported native SysEx patch is audible");
    patch.parameters[286]=1; patch.parameters[504]=4; patch.parameters[192]=23;
    converted=importVirusSingle(patch);
    check(converted.patch.oscillator1==Waveform::saw && converted.warnings.size()>4,"HyperSaw resource and unison approximation warnings retained");
    std::cout << "PASS: Virus checksums, exact round trips, banks, MIDI, corruption, conversion, rendering\n";
}
