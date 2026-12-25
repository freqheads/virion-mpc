#include "virion/engine.hpp"
#include "virion/preset_io.hpp"
#include "virion/virus_import.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string_view>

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
    for(const unsigned version:{9u,10u,11u,12u}) {
        auto original=source();original.parameterCount=512;original.parameters[0]=std::uint8_t(version);
        original.parameters[103]=0;original.parameters[105]=63;
        const auto result=importVirusSingle(original);
        check(result.patch.effects.chorusType==(version<11?1:0),"legacy Classic chorus upgrades without turning modern Off on");
        check(result.patch.effects.chorusMix==63./127 && result.source.parameters[103]==0,"chorus upgrade preserves wet amount and original export bytes");
    }
    {
        auto original=source();original.parameterCount=512;
        original.parameters[112]=original.parameters[228]=original.parameters[257]=0;
        original.parameters[113]=101;original.parameters[229]=83;
        original.parameters[258]=99;original.parameters[328]=87;
        original.parameters[220]=original.parameters[223]=original.parameters[224]=64;
        const auto fx=importVirusSingle(original).patch.effects;
        check(fx.delayMode==0&&fx.distortionType==0&&fx.reverbMode==0,"actual Off selectors survive import");
        check(fx.delayMix==101./127&&fx.distortionMix==87./127&&fx.reverbMix==99./127,
              "disabled effects retain their original Send and Mix controls");
        check(fx.drive==1+19*(83./127),"disabled distortion retains its Drive control");
        Effects effect;effect.prepare(48000);effect.setSettings(fx,120,true,true);
        const auto out=effect.process({.125,-.0625});
        check(out.left==.125&&out.right==-.0625,"imported Off effects remain dry with retained settings");
    }
    const auto checkPerformance = [] {
        auto original = source();
        for (const auto offset : {74, 75, 76, 88, 89, 90}) original.parameters[offset] = 64;
        original.parameters[76] = 86; // One separate LFO route precedes the matrix.
        original.parameters[179] = 12;
        original.parameters[190] = 42;
        original.parameters[191] = 89;
        original.parameters[284] = 3;

        constexpr std::array<unsigned, 6> sources{{192, 195, 200, 231, 234, 237}};
        constexpr std::array<unsigned, 6> sourceCodes{{3, 19, 20, 21, 22, 24}};
        constexpr std::array<std::array<unsigned, 3>, 6> destinations{{
            {{193, 346, 348}}, {{196, 198, 350}}, {{201, 203, 205}},
            {{232, 352, 354}}, {{235, 356, 358}}, {{238, 360, 362}},
        }};
        constexpr std::array<std::array<int, 3>, 6> nativeRoutes{{
            {{1, 10, 11}}, {{2, 3, 12}}, {{4, 5, 6}}, {{7, 13, 14}},
            {{8, 15, 16}}, {{9, 17, 18}},
        }};
        for (std::size_t slot = 0; slot < sources.size(); ++slot) {
            original.parameters[sources[slot]] = static_cast<std::uint8_t>(sourceCodes[slot]);
            const auto code = slot < 3 ? 24 : 4;
            for (const auto destination : destinations[slot]) {
                original.parameters[destination] = static_cast<std::uint8_t>(code);
                original.parameters[destination + 1] = 80;
            }
        }

        const auto imported = importVirusSingle(original);
        check(imported.performance.present && imported.performance.nativeRouteCount == 19,
              "TI matrix metadata tracks the unchanged implicit/native route order");
        const auto& knobs = imported.performance.softKnobs;
        check(std::string_view(virusSoftKnobLabel(knobs[0])) == "Cutoff" && knobs[0].destination == 42,
              "first Soft Knob uses the stored name and target");
        check(std::string_view(virusSoftKnobLabel(knobs[1])) == "Osc 3 Volume"
              && std::string_view(virusSoftKnobLabel(knobs[2])) == "Control 03",
              "second and third Soft Knobs use their stored assignment labels");
        for (std::size_t slot = 0; slot < sources.size(); ++slot) {
            const auto& performanceSlot = imported.performance.matrix[slot];
            check(performanceSlot.source == sourceCodes[slot], "TI matrix keeps each stored source code");
            for (std::size_t leg = 0; leg < nativeRoutes[slot].size(); ++leg) {
                const auto& metadata = performanceSlot.legs[leg];
                const auto route = nativeRoutes[slot][leg];
                check(metadata.nativeRoute == route && metadata.amount == 80
                      && metadata.destination == (slot < 3 ? 24 : 4),
                      "TI matrix keeps all eighteen source-grouped destinations and original amounts");
                const auto& canonical = imported.patch.tiModulation.slots[slot];
                check(canonical.source == sourceCodes[slot] && canonical.amounts[leg] == 16
                      && canonical.destinations[leg] == (slot < 3 ? 24 : 4),
                      "TI matrix uses the canonical source and all signed destination depths");
            }
        }

        check(imported.patch.tiModulation.enabled &&
              std::none_of(imported.patch.modulation.begin(), imported.patch.modulation.end(),
                           [](const auto& slot){ return slot.source != ModSource::none; }),
              "new TI routes avoid double-applying the legacy matrix");
        original.parameters[346] = 26; // Original target missing from the legacy projection.
        original.parameters[349] = 64; // A mapped target with neutral amounts is retained too.
        const auto partial = importVirusSingle(original).performance;
        check(partial.matrix[0].legs[1].destination == 26 && partial.matrix[0].legs[1].nativeRoute == -1
              && partial.matrix[0].legs[2].destination == 24 && partial.matrix[0].legs[2].amount == 64
              && partial.matrix[0].legs[2].nativeRoute == -1 && !partial.routesFullyMapped(3),
              "legacy projection metadata retains its original limitations");
        check(importVirusSingle(original).patch.tiModulation.slots[0].destinations[1] == 26,
              "original resonance destination is present in the playback state");
        original.parameters[74] = 73; original.parameters[75] = 91;
        original.parameters[207] = 24; original.parameters[208] = 90;
        original.parameters[149] = 17; original.parameters[140] = 127;
        const auto lfos = importVirusSingle(original).patch.tiModulation;
        check(lfos.lfo1Depths[0] == 9 && lfos.lfo1Depths[1] == 27 &&
              lfos.lfos[0].destination == 24 && lfos.lfos[0].amount == 26 &&
              lfos.lfo3Sync && lfos.lfo3Beats == 4 && lfos.lfos[2].amount == 127,
              "independent LFO pitch, assigned destination, and LFO 3 amount/clock survive import");
        original.parameterCount = 256;
        check(!importVirusSingle(original).performance.present, "legacy layouts keep native fallback metadata");
    };
    checkPerformance();

    // Measure the audible control relationship while leaving the note held.
    const auto renderModulation = [](Patch patch, bool cc, unsigned block) {
        Engine engine; engine.prepare(48000);
        check(engine.setPatch(patch), "modulation test patch loads");
        engine.panic();
        engine.noteOn(57,127);
        std::array<float,4800> left{},right{};
        for (unsigned offset=0; offset<left.size();) {
            if (cc && offset==2400) engine.midiController(14,1.);
            const auto end=offset<2400?2400u:unsigned(left.size());
            const auto count=std::min(block,end-offset);
            engine.render(left.data()+offset,right.data()+offset,count);
            offset+=count;
        }
        return left;
    };
    Patch test;
    test.oscillator1=test.oscillator2=Waveform::sine;
    test.filter1Mode=test.filter2Mode=FilterMode::bypass;
    test.amplitude={0.,0.,1.,.2};
    test.gain=.25;
    test.oscillatorMix=0.;
    test.tiModulation.enabled=true;
    const auto dry=renderModulation(test,false,64);
    test.tiModulation.slots[0]={13,{{1,0,0}},{{-64,0,0}}};
    const auto controlled=renderModulation(test,true,64);
    check(std::equal(controlled.begin(),controlled.begin()+2400,dry.begin()) &&
          std::all_of(controlled.begin()+2432,controlled.end(),[](float value){return value==0.f;}),
          "CC14 changes held audio through its original matrix source and amount");
    check(controlled==renderModulation(test,true,37),"TI controller playback is independent of host block size");
    test.tiModulation.slots[0]={};
    test.lfos[0].rateHz=3;
    test.tiModulation.lfo1Depths[0]=25;
    const auto firstLfo=renderModulation(test,false,64);
    check(firstLfo!=dry, "dedicated LFO1 pitch moves oscillator 1 independently");
    test.oscillatorMix=1.;
    const auto secondDry=renderModulation(test,false,64);
    test.tiModulation.lfo1Depths[1]=-20;
    check(renderModulation(test,false,64)!=secondDry, "a distinct LFO1 pitch depth also moves oscillator 2");

    test.tiModulation.lfo1Depths = {};
    test.tiModulation.classicFmSource = 1;
    test.tiModulation.softDestinations[0] = 39;
    const auto baseFm = renderModulation(test,false,64);
    test.tiModulation.filterFmDepth = 48;
    check(renderModulation(test,false,64)!=baseFm,"filter envelope drives the Classic triangle FM carrier");
    test.tiModulation.filterFmDepth = 0;
    test.tiModulation.softDestinations[0] = 65;
    test.tiModulation.velocityFmDepth = 48;
    check(renderModulation(test,false,64)!=baseFm,"note velocity drives the independent Classic FM depth");

    test.tiModulation.velocityFmDepth = 0;
    test.tiModulation.softDestinations[0] = 81;
    const auto shortAttack = renderModulation(test,false,64);
    test.tiModulation.punch = 127;
    const auto punched = renderModulation(test,false,64);
    check(punched!=shortAttack && std::equal(punched.begin()+384,punched.end(),shortAttack.begin()+384),
          "Punch changes only the short note onset");
    test.amplitude.attack = .2;
    const auto punchedLong = renderModulation(test,false,64);
    test.tiModulation.punch = 0;
    check(punchedLong==renderModulation(test,false,64),"Punch leaves a long amplifier attack unchanged");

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
    const auto saturatedParallel=importVirusSingle(parallelProfile);
    check(saturatedParallel.patch.ti2ParallelMix && !saturatedParallel.patch.ti2ClassicFilters,
          "ordinary parallel import retains independent F2 marker while F1 saturation uses fallback");
    check(saturatedParallel.source.parameters==parallelProfile.parameters,"parallel marker preserves original raw controls");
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
        // The actual original sine fixture also neutralizes all three EQ
        // bands; zero raw gain is -16 dB rather than an inactive equalizer.
        for(unsigned offset:{10u,46u,47u,48u,74u,75u,76u,88u,89u,90u,220u,223u,224u})probe.parameters[offset]=64;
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
    raw=source();raw.parameters[0]=9;raw.parameters[129]=3;raw.parameters[143]=0;raw.parameters[130]=0;
    raw.parameters[131]=3;raw.parameters[132]=1;raw.parameters[133]=37;raw.parameters[134]=61;
    raw.parameters[145]=17;raw.parameters[144]=80;raw.parameters[383]=15;
    for(unsigned i=0;i<32;++i) {
        raw.parameters[384+3*i]=static_cast<std::uint8_t>(i+16);
        raw.parameters[385+3*i]=static_cast<std::uint8_t>(i+70);
        raw.parameters[386+3*i]=static_cast<std::uint8_t>(i%2);
    }
    imported=importVirusSingle(raw);const auto& arp=imported.patch.arpeggiator;
    check(arp.mode==ArpMode::upDown && arp.pattern==0 && arp.octaves==4 && arp.hold,"stored arp mode uses B:1");
    raw.parameters[0]=12;raw.parameters[143]=6;
    check(importVirusSingle(raw).patch.arpeggiator.mode==ArpMode::chord,
          "modern TI files play B:15 when both stored mode fields are present");
    raw.parameters[0]=11;
    raw.parameters[129]=0;
    auto userArp=importVirusSingle(raw).patch.arpeggiator;
    check(userArp.mode==ArpMode::chord && userArp.pattern==0 && userArp.steps[1].enabled,
          "the modern TI mode plays the authored User pattern");
    raw.parameters[130]=46;
    const auto factoryArp=importVirusSingle(raw).patch.arpeggiator;
    check(factoryArp.mode==ArpMode::chord && factoryArp.pattern==46,
          "the modern TI mode preserves the selected factory pattern");
    raw.parameters[0]=10;
    check(importVirusSingle(raw).patch.arpeggiator.mode==ArpMode::off,
          "legacy TI files use only their stored mode field");
    raw.parameters[0]=12;raw.parameters[129]=3;raw.parameters[143]=0;
    check(importVirusSingle(raw).patch.arpeggiator.mode==ArpMode::off,
          "modern TI Off overrides a stale B:1 mode and a retained pattern");
    raw.parameterCount=256;
    check(importVirusSingle(raw).patch.arpeggiator.mode==ArpMode::upDown,
          "short dumps retain their B:1 mode");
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
    constexpr std::array<unsigned,6> matrixSources{{192,195,200,231,234,237}};
    constexpr std::array<std::array<unsigned,3>,6> matrixTargets{{
        {{193,346,348}},{{196,198,350}},{{201,203,205}},
        {{232,352,354}},{{235,356,358}},{{238,360,362}}
    }};
    unsigned count=0, activeRoutes=0, modernArps=0, legacyArps=0;std::array<float,512> left{},right{};
    for(const auto* path: {"presets/ti-edm/EDM-Soundbank-1.mid","presets/ti-edm/EDM-Soundbank-2.mid"}) {
        std::ifstream input(path,std::ios::binary);VirusBank bank;
        check(loadVirusBank(input,bank),"default bank parses for import integration");
        for(const auto& patch:bank.patches) {
            const auto converted=importVirusSingle(patch);
            check(converted.source.parameters==patch.parameters,"source parameters retained unchanged");
            check(converted.patch.ti2Amplitude && converted.patch.ti2FilterEnvelope,
                  "fresh SysEx conversion selects both recovered envelopes");
            std::ostringstream document;check(savePreset(document,converted.patch),"imported patch serializes");
            std::istringstream serialized(document.str());Patch loaded;check(loadPreset(serialized,loaded),"imported patch reloads");
            std::ostringstream compact;check(saveSparsePreset(compact,converted.patch),"imported patch saves in the sparse format");
            std::istringstream sparseInput(compact.str());Patch sparse;
            check(loadPreset(sparseInput,sparse) && samePatch(loaded,sparse),"sparse import preserves the full converted patch");
            check(unsigned(loaded.keyMode)==patch.parameters[94] && loaded.tiModulation.portamento==patch.parameters[5],
                  "all factory key modes and glide values survive SysEx import and preset reload");
            check(loaded.arpeggiator.pattern==patch.parameters[130],"factory Arp pattern survives state reload");
            if (patch.parameters[0]>=11) {
                check(unsigned(loaded.arpeggiator.mode)==patch.parameters[143],"modern factory Arp restores its B:15 mode");
                modernArps+=loaded.arpeggiator.mode!=ArpMode::off;
            } else {
                check(unsigned(loaded.arpeggiator.mode)==patch.parameters[129],"legacy factory Arp restores its B:1 mode");
                legacyArps+=loaded.arpeggiator.mode!=ArpMode::off;
            }
            check(loaded.tiModulation.enabled,"factory patch uses its original TI matrix");
            for (unsigned row=0; row<matrixSources.size(); ++row) {
                const auto& slot=loaded.tiModulation.slots[row];
                check(slot.source==patch.parameters[matrixSources[row]],"factory matrix source preserves its SysEx ordinal");
                for (unsigned leg=0; leg<slot.destinations.size(); ++leg) {
                    const auto offset=matrixTargets[row][leg];
                    check(slot.destinations[leg]==patch.parameters[offset] &&
                          slot.amounts[leg]==int(patch.parameters[offset+1])-64,
                          "factory matrix target and its signed amount survive state reload");
                    activeRoutes+=slot.source && slot.destinations[leg] && slot.amounts[leg];
                }
            }
            engine.panic();check(engine.setPatch(loaded),"all 256 imported patches bind resources");
            engine.prepare(48000);engine.setTempo(converted.tempo);engine.noteOn(60,100);engine.render(left.data(),right.data(),left.size());
            for(unsigned i=0;i<left.size();++i) check(std::isfinite(left[i])&&std::isfinite(right[i]),"imported bank patch renders finite audio");
            ++count;
        }
    }
    check(count==256 && activeRoutes==1550,"all factory patches and their 1550 active matrix legs are covered");
    check(modernArps==45 && legacyArps==26,"all 71 factory presets with an active Arp mode are covered");
    std::cout << "PASS: TI wave/arp/unison/sync/ring/third/sub mappings and all 256 native imports; sound parity not established\n";
}
