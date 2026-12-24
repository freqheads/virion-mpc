#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "virion/virus_import.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {
void check(bool value,const char* message) {
    if(!value) { std::cerr << "FAIL: " << message << '\n';std::exit(1); }
}
virion::VirusSingle source() {
    virion::VirusSingle patch;patch.parameters[36]=64;
    patch.parameters[17]=patch.parameters[22]=64;
    patch.parameters[20]=patch.parameters[25]=patch.parameters[93]=64;
    patch.parameters[130]=1;patch.parameters[133]=64;
    patch.parameters[145]=4;patch.parameters[144]=57;patch.parameters[383]=31;
    return patch;
}
}
int main() {
    using namespace virion;
    // Independent OsTIrus NumEqInDB descriptor anchors, including its expanded
    // upper endpoint. These controls must not be treated as +/-24 dB knobs.
    for(const auto anchor:{std::pair<unsigned,double>{0,-16},{1,-15.75},{32,-8},
                           {63,-.25},{64,0},{65,.25},{96,8},{126,15.5},{127,16}}) {
        auto eq=source();
        for(unsigned offset:{220u,223u,224u})eq.parameters[offset]=static_cast<std::uint8_t>(anchor.first);
        const auto converted=importVirusSingle(eq);
        check(converted.patch.effects.eqLowGainDb==anchor.second &&
              converted.patch.effects.eqMidGainDb==anchor.second &&
              converted.patch.effects.eqHighGainDb==anchor.second,"TI EQ gains preserve quarter-dB units and the +16 dB endpoint");
        check(converted.source.parameters==eq.parameters,"EQ conversion retains original SysEx controls");
    }
    EffectsSettings nativeEq;nativeEq.eqLowGainDb=-24;nativeEq.eqMidGainDb=24;
    check(sanitized(nativeEq).eqLowGainDb==-24 && sanitized(nativeEq).eqMidGainDb==24,
          "TI EQ conversion does not reduce native-authored EQ range");
    auto volume=source();volume.parameters[36]=0;check(importVirusSingle(volume).patch.oscillatorSectionGain==0,"osc volume zero mutes the complete section");
    volume.parameters[36]=64;check(importVirusSingle(volume).patch.oscillatorSectionGain==1,"osc volume 64 is neutral");
    auto parallelProfile=source();parallelProfile.parameters[53]=2;
    check(importVirusSingle(parallelProfile).patch.ti2ParallelMix,"unsaturated classic parallel profile retained");
    parallelProfile.parameters[51]=4;check(!importVirusSingle(parallelProfile).patch.ti2ParallelMix,"analog mixer excluded from classic gain adapter");
    parallelProfile.parameters[51]=0;parallelProfile.parameters[49]=1;
    check(!importVirusSingle(parallelProfile).patch.ti2ParallelMix,"saturation mixer excluded from classic gain adapter");
    auto profile=source();profile.parameters[53]=1;
    check(importVirusSingle(profile).patch.ti2ClassicFilters && importVirusSingle(profile).patch.ti2Serial6,"classic Serial 6 profile retained");
    profile.parameters[51]=4;check(importVirusSingle(profile).patch.filter1Mode==FilterMode::analog1,"Analog 1 Pole preserved without lowpass aliasing");
    for(unsigned mode=4;mode<8;++mode){profile.parameters[51]=uint8_t(mode);
        check(importVirusSingle(profile).patch.filter1Mode==FilterMode(unsigned(FilterMode::analog1)+mode-4),"all analog pole modes retained");}
    profile.parameters[51]=0;profile.parameters[53]=3;check(!importVirusSingle(profile).patch.ti2ClassicFilters,"split routing excluded from classic profile");
    profile.parameters[53]=1;profile.parameters[49]=1;check(!importVirusSingle(profile).patch.ti2ClassicFilters,"unrecovered saturation excluded from classic profile");
    for(unsigned mode=4;mode<8;++mode)for(unsigned routing=0;routing<3;++routing) {
        auto analog=source();analog.parameters[51]=uint8_t(mode);analog.parameters[52]=3;
        analog.parameters[53]=uint8_t(routing);analog.parameters[36]=82;
        for(unsigned saturation:{0u,1u,7u,14u}) {
            analog.parameters[49]=uint8_t(saturation);
            const auto p=importVirusSingle(analog).patch;
            check(p.ti2ClassicFilters,"ignored Analog saturation selector preserves recovered Filter2");
            check(!p.ti2ParallelMix,"Analog selector bypass does not enable classic parallel gain adapter");
            check(p.filterSaturation==saturation && p.analogDriveRaw==82,
                  "stored saturation and independent ladder drive remain intact");
        }
    }
    for(unsigned unsupported=0;unsupported<3;++unsupported) {
        auto analog=source();analog.parameters[51]=4;analog.parameters[49]=7;
        if(unsupported==0)analog.parameters[51]=8;
        if(unsupported==1)analog.parameters[52]=4;
        if(unsupported==2)analog.parameters[53]=3;
        check(!importVirusSingle(analog).patch.ti2ClassicFilters,
              "Analog saturation bypass cannot admit unsupported filter modes or split routing");
    }
    auto raw=source();raw.parameters[286]=2;raw.parameters[19]=99;raw.parameters[17]=100;
    raw.parameters[27]=77;raw.parameters[162]=1;raw.parameters[163]=65;
    raw.parameters[300]=127;raw.parameters[291]=2;raw.parameters[24]=58;raw.parameters[320]=0;
    auto imported=importVirusSingle(raw);
    check(imported.patch.oscillator1==Waveform::wavetable && imported.patch.oscillator2==Waveform::wavetable,"both TI wavetable modes mapped");
    check(imported.patch.wavetableIds[0]==99 && imported.patch.wavetableIds[1]==58 && imported.patch.wavetablePositions[0]==100.0/127,
        "independent table identity and position preserved");
    check(!imported.patch.wavetableInterpolation[0] && imported.patch.wavetableInterpolation[1],"TI sharpness endpoints map to stepped and linear playback");
    check(imported.patch.ti2ClassicPulseWidth&&imported.patch.ti2WaveBootstrap&&imported.patch.ti2OutputHighpass&&imported.patch.ti2OscillatorMix&&imported.patch.ti2ClassicSourceGain&&imported.patch.ti2AmplitudeVelocity&&imported.patch.ti2AmplitudeVelocityDepth==raw.parameters[188]&&imported.patch.ti2LevelCalibration&&imported.patch.ti2WavePhase&&imported.patch.ti2WaveFmAmount==77&&imported.patch.ti2WaveFmMode==1&&imported.patch.ti2OscInitPhase==65,"TI2 wavetable FM mode, amount and initial phase retained");
    auto narrowSource=source();narrowSource.parameters[18]=127;narrowSource.parameters[23]=0;
    const auto narrowImported=importVirusSingle(narrowSource).patch;
    check(narrowImported.ti2ClassicPulseWidth&&narrowImported.pulseWidth==1.0/4194304&&narrowImported.pulseWidth2==.5,"TI2 pulse duty preserves near-zero endpoint and half-cycle default");
    auto oldWidth=Patch{};oldWidth.pulseWidth=.001;check(sanitized(oldWidth,48000).pulseWidth==.05,"older native pulse-width limits are retained");
    auto pwm=source();pwm.parameters[286]=pwm.parameters[291]=3;pwm.parameters[18]=32;pwm.parameters[23]=96;pwm.parameters[299]=17;pwm.parameters[319]=99;pwm.parameters[169]=1;
    const auto pwmImported=importVirusSingle(pwm);
    check(pwmImported.patch.oscillator1==Waveform::wavetable&&pwmImported.patch.oscillator2==Waveform::wavetable&&pwmImported.patch.ti2WavePhase&&pwmImported.patch.ti2WavePWM[0]&&pwmImported.patch.ti2WavePWM[1],"Wave PWM imports both oscillators without saw fallback");
    check(pwmImported.patch.ti2WavePWMWidth[0]==32&&pwmImported.patch.ti2WavePWMWidth[1]==96&&pwmImported.patch.ti2WavePWMDetune[0]==17&&pwmImported.patch.ti2WavePWMDetune[1]==99,"Wave PWM width and internal detune offsets retained independently");
    check(pwmImported.patch.ti2WavePWM[2]&&pwmImported.patch.ti2WavePWMWidth[2]==96&&pwmImported.patch.ti2WavePWMDetune[2]==99,"oscillator 3 slave retains Wave PWM controls");
    for(unsigned mode=4;mode<=7;++mode) {
        auto grain=source();grain.parameters[286]=grain.parameters[291]=uint8_t(mode);grain.parameters[293]=12;grain.parameters[313]=97;grain.parameters[298]=21;grain.parameters[318]=111;grain.parameters[299]=31;grain.parameters[319]=101;grain.parameters[169]=1;
        const auto native=importVirusSingle(grain);
        check(native.patch.oscillator1==Waveform::wavetable&&native.patch.oscillator2==Waveform::wavetable&&native.patch.ti2WavePhase&&native.patch.ti2GrainMode[0]==mode&&native.patch.ti2GrainMode[1]==mode,"all grain/formant modes retain their native mode instead of saw fallback");
        check(native.patch.ti2GrainSpread[0]==12&&native.patch.ti2GrainSpread[1]==97&&native.patch.ti2GrainShift[0]==21&&native.patch.ti2GrainShift[1]==111&&native.patch.ti2GrainDetune[0]==31&&native.patch.ti2GrainDetune[1]==101,"grain spread/shift/detune offsets map independently");
        check(native.patch.ti2GrainMode[2]==mode&&native.patch.ti2GrainShift[2]==111,"grain oscillator-3 slave metadata survives import");
    }
    auto hs=source();hs.parameters[291]=1;hs.parameters[27]=91;const auto hsImported=importVirusSingle(hs);
    check(hsImported.patch.ti2HyperSaw[1]&&hsImported.patch.hyperSync[1]==91&&hsImported.patch.hyperSync[0]==0,"HyperSaw CrossSyncFreq maps independently to oscillator 2");
    raw=source();raw.parameters[17]=20;raw.parameters[19]=63;
    imported=importVirusSingle(raw);
    check(imported.patch.oscillator1==Waveform::classic && imported.patch.classicWaveIds[0]==63 &&
        imported.patch.classicShapes[0]==20.0/127,"classic spectral wave and continuous morph retained");
    for(unsigned shape=0;shape<2;++shape) {
        raw.parameters[35]=static_cast<std::uint8_t>(shape);
        check(importVirusSingle(raw).patch.subWaveform==(shape?SubWaveform::triangle:SubWaveform::square),"Virus sub shapes mapped");
    }
    // Independent anchors from separate reference renders, not the swept table.
    // Compare output amplitude with the hardware velocity sensitivity disabled.
    for(const auto anchor: {std::pair<unsigned,double>{32,.009717}, {64,.046467}, {100,.132075}, {127,.288741}}) {
        auto probe=source();probe.parameters[17]=probe.parameters[22]=0;
        // Match the original volume-probe fixture's neutral keyboard tracking.
        probe.parameters[21]=probe.parameters[31]=96;
        for(unsigned offset:{10u,46u,47u,48u,74u,75u,76u,88u,89u,90u})probe.parameters[offset]=64;
        probe.parameters[40]=probe.parameters[41]=127;probe.parameters[53]=2;probe.parameters[61]=127;
        probe.parameters[188]=64;probe.parameters[91]=static_cast<std::uint8_t>(anchor.first);
        const auto converted=importVirusSingle(probe);
        check(converted.patch.amplitudeVelocityAmount==0,"center amp-velocity depth disables velocity loudness response");
        double first=0;
        for(int velocity:{64,100,127}) {
            Engine synth;check(synth.setPatch(converted.patch),"calibration probe loads");synth.prepare(48000);synth.noteOn(69,velocity);
            std::vector<float> left(48000),right(48000);synth.render(left.data(),right.data(),left.size());
            double real=0,imaginary=0;
            for(unsigned i=24000;i<48000;++i) {
                real+=left[i]*std::cos(2*pi*440*i/48000);imaginary+=left[i]*std::sin(2*pi*440*i/48000);
            }
            const double peak=2*std::hypot(real,imaginary)/24000;
            check(std::abs(peak/anchor.second-1)<.005,"native neutral-sine output agrees with independent TI2 volume probes within 0.5 percent");
            if(velocity==64)first=peak;else check(peak==first,"disabled amp-velocity gives identical levels across velocities");
        }
    }
    raw=source();raw.parameters[129]=3;raw.parameters[143]=0;raw.parameters[130]=0;
    raw.parameters[131]=3;raw.parameters[132]=1;raw.parameters[133]=37;raw.parameters[134]=61;
    raw.parameters[145]=17;raw.parameters[144]=80;raw.parameters[383]=15;
    for(unsigned i=0;i<32;++i) {
        raw.parameters[384+3*i]=static_cast<std::uint8_t>(i+16);
        raw.parameters[385+3*i]=static_cast<std::uint8_t>(i+70);
        raw.parameters[386+3*i]=static_cast<std::uint8_t>(i%2);
    }
    imported=importVirusSingle(raw);const auto& arp=imported.patch.arpeggiator;
    check(arp.mode==ArpMode::upDown && arp.pattern==0 && arp.octaves==4 && arp.hold,"stored arp mode uses B:1");
    check(arp.clock==17 && arp.noteLength==37 && arp.swing==61 && arp.tempo==143 && !arp.tempoSync && arp.userLength==16,"arp timing mapped");
    for(unsigned i=0;i<32;++i) check(arp.steps[i].length==i+16 && arp.steps[i].velocity==i+70 && arp.steps[i].enabled==(i%2!=0),"user steps retained");
    raw=source();raw.parameters[504]=7;raw.parameters[505]=64;raw.parameters[506]=127;raw.parameters[28]=1;raw.parameters[50]=83;
    imported=importVirusSingle(raw);
    check(imported.patch.unison==UnisonCount::six && imported.patch.unisonStereoSpread==1 &&
        imported.patch.oscillatorSync && imported.patch.ringModLevel==83.0/127,"unison/sync/ring activate native paths");
    for(unsigned rawMode=5;rawMode<8;++rawMode) {
        raw.parameters[504]=static_cast<std::uint8_t>(rawMode);
        check(importVirusSingle(raw).patch.unison==UnisonCount::six,"TI2 OS 5.1.7 upper unison settings share six-lane reference path");
    }
    for(unsigned mode=1;mode<=67;++mode) {
        raw.parameters[169]=static_cast<std::uint8_t>(mode);raw.parameters[170]=90;raw.parameters[171]=76;raw.parameters[172]=32;
        imported=importVirusSingle(raw);
        check(imported.patch.oscillator3Level==90.0/127 && imported.patch.oscillator3Semitones==12,"third oscillator level/tuning mapped");
        if(mode>=6) check(imported.patch.oscillator3==Waveform::classic && imported.patch.classicWaveIds[2]==mode-4,"third spectral-wave identities mapped");
    }
    // Mathematical placeholder resources exercise plumbing, not sound parity.
    WavetableLibrary waves;ClassicWaveLibrary classic;ArpPatternLibrary patterns;
    std::vector<float> sine(64);
    for(unsigned i=0;i<64;++i) sine[i]=static_cast<float>(std::sin(2*pi*i/64));
    for(auto& table:waves.tables) check(table.prepare({sine}),"synthetic wavetable prepares");
    for(auto& table:classic.tables) check(table.prepare({sine}),"synthetic classic wave prepares");
    for(unsigned i=1;i<64;++i) patterns.patterns[i].push_back({32768,65536,100});
    ti2::FilterTables filterTables;filterTables.hasAnalog=true;filterTables.exponential.fill(0x7fffff);
    Engine engine;check(engine.setTI2FilterTables(filterTables),"synthetic analog resources install for bank integration");engine.setWavetables(&waves);engine.setClassicWaveforms(&classic);engine.setArpPatterns(&patterns);
    unsigned count=0;std::array<float,512> left{},right{};
    for(const auto* path: {"presets/ti-edm/EDM-Soundbank-1.mid","presets/ti-edm/EDM-Soundbank-2.mid"}) {
        std::ifstream input(path,std::ios::binary);VirusBank bank;
        check(loadVirusBank(input,bank),"default bank parses for import integration");
        for(const auto& patch:bank.patches) {
            const auto converted=importVirusSingle(patch);
            check(converted.source.parameters==patch.parameters,"source parameters retained unchanged");
            std::ostringstream document;check(savePreset(document,converted.patch),"imported patch serializes");
            std::istringstream serialized(document.str());Patch loaded;check(loadPreset(serialized,loaded),"imported patch reloads");
            std::ostringstream compact;check(saveSparsePreset(compact,converted.patch),"imported patch saves in the sparse format");
            std::istringstream sparseInput(compact.str());Patch sparse;
            check(loadPreset(sparseInput,sparse) && samePatch(loaded,sparse),"sparse import preserves the full converted patch");
            engine.panic();check(engine.setPatch(loaded),"all 256 imported patches bind resources");
            engine.prepare(48000);engine.setTempo(converted.tempo);engine.noteOn(60,100);engine.render(left.data(),right.data(),left.size());
            for(unsigned i=0;i<left.size();++i) check(std::isfinite(left[i])&&std::isfinite(right[i]),"imported bank patch renders finite audio");
            ++count;
        }
    }
    check(count==256,"all default patches covered");
    std::cout << "PASS: TI wave/arp/unison/sync/ring/third/sub mappings and all 256 native imports; sound parity not established\n";
}
