#include "virion/engine.hpp"
#include "ti2_phaser_fixture.hpp"
#include "ti2_equalizer_fixture.hpp"
#include "ti2_character_fixture.hpp"
#include "ti2_distortion_common_fixture.hpp"
#include "ti2_distortion_rate_fixture.hpp"
#include "ti2_distortion_legacy_rate_fixture.hpp"
#include "ti2_distortion_legacy_common_fixture.hpp"
#include "ti2_distortion_wave_fixture.hpp"
#include "ti2_distortion_spice_fixture.hpp"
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
    patch.parameters[29]=patch.parameters[30]=patch.parameters[177]=patch.parameters[178]=64;
    patch.parameters[130]=1;patch.parameters[133]=64;
    patch.parameters[145]=4;patch.parameters[144]=57;patch.parameters[383]=31;
    return patch;
}
void originalReducerQualityState() {
    using namespace virion;
    for(unsigned raw=0;raw<128;++raw) {
        auto original=source();original.parameters[228]=19;original.parameters[329]=raw;
        auto imported=importVirusSingle(original).patch;
        check(imported.effects.ti2DistortionQualityValid && imported.effects.ti2DistortionQualityRaw==raw,
              "all original reducer Quality values survive import without four-level collapse");
        std::stringstream state;savePreset(state,imported);Patch restored;
        check(imported.ti2FilterEnvelopeControls[3]==imported.filterEnvelopeSlope,"import keeps the filter slope mirror canonical");
        std::string error;check(loadPreset(state,restored,&error),error.c_str());
        check(samePatch(imported,restored),"reducer Quality round trips in native state");
    }
    Patch native;std::stringstream dense;savePreset(dense,native);
    std::string line,legacy,partial;
    while(std::getline(dense,line)) {
        if(line.rfind("effects.ti2Distortion",0)!=0)legacy+=line+'\n';
        if(line.rfind("effects.ti2DistortionQualityRaw ",0)!=0)partial+=line+'\n';
    }
    Patch restored;std::stringstream old(legacy),incomplete(partial);
    check(loadPreset(old,restored) && !restored.effects.ti2DistortionQualityValid,"old native presets keep their previous reducer policy");
    check(!loadPreset(incomplete,restored),"partial original Quality metadata is rejected");
}

void freeClassicLfo12Rate() {
    using namespace virion;
    ti2::EnvelopeTables tables;tables.hasSustainSlope=true;
    tables.attack.fill(16384);tables.decay.fill(8192);
    for(unsigned i=0;i<tables.sustain.size();++i)tables.sustain[i]=int(i*200000);
    const auto render=[&](const Patch& patch,double rate,bool resource,bool late,int note=69) {
        auto engine=std::make_unique<Engine>(rate);
        if(resource&&!late)check(engine->setTI2EnvelopeTables(tables),"early LFO rate curve installs");
        check(engine->setPatch(patch),"LFO rate test patch loads");
        if(resource&&late)check(engine->setTI2EnvelopeTables(tables),"late LFO rate curve installs");
        std::vector<float> left(16384),right(left.size());
        for(unsigned warm=0;warm<8;++warm)engine->render(left.data(),right.data(),4096); // settle carriers before triggered onset
        engine->noteOn(note,100);engine->render(left.data(),right.data(),left.size());return left;
    };
    for(const auto rate:{44100.,48000.})for(unsigned index=0;index<2;++index) {
        Patch patch;patch.oscillator1=patch.oscillator2=Waveform::sine;patch.detuneCents=0.;
        patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;patch.amplitude={0.,0.,1.,0.};
        patch.tiModulation.enabled=true;patch.ti2PitchControls=true;
        patch.tiModulation.slots[0].source=21+index;
        patch.tiModulation.slots[0].destinations[0]=3;patch.tiModulation.slots[0].amounts[0]=32;
        patch.tiModulation.lfos[index].trigger=1;
        constexpr unsigned raw=94;patch.lfos[index].rateHz=.01*std::pow(4000.,raw/127.);
        auto expected=patch;expected.lfos[index].rateHz=std::min(2.*ti2::classicChorusRateHz(tables.decay,raw,rate),rate/512.);
        const auto matched=render(expected,rate,false,false);
        check(render(patch,rate,false,false)!=matched,"without the resource the old free LFO clock stays distinct");
        check(render(patch,rate,true,false)==matched && render(patch,rate,true,true)==matched,
              "both free LFOs use the recovered clock with either resource load order");
        auto envelope=patch;envelope.tiModulation.lfos[index].envelope=true;
        check(render(envelope,rate,true,false)==render(envelope,rate,false,false),
              "unqualified LFO envelope clocks retain their existing policy");
        auto synced=patch;synced.lfos[index].tempoSync=true;synced.lfos[index].beatsPerCycle=.75;
        check(render(synced,rate,true,false)==render(synced,rate,false,false),"host-synced LFOs ignore the free clock curve");
        auto manual=patch;manual.lfos[index].rateHz=.37;
        check(render(manual,rate,true,false)==render(manual,rate,false,false),"continuous manual rates retain their native units");
        auto authored=patch;authored.ti2PitchControls=false;authored.lfos[index].rateHz=.01;
        check(render(authored,rate,true,false)==render(authored,rate,false,false),
              "native-authored Hz controls keep their clock even at a TI grid endpoint");
        tables.hasLfoKeyfollow=true;
        for(unsigned i=0;i<25;++i)tables.lfoKeyfollow[i]=524288+(int(i)-16)*16384;
        for(const auto transpose:{52u,64u,76u}) {
            auto keyed=patch;keyed.ti2PitchControls=true;keyed.ti2TransposeRaw=std::uint8_t(transpose);
            keyed.tiModulation.lfos[index].keyFollow=48;
            auto reference=keyed;reference.tiModulation.lfos[index].keyFollow=0;
            const auto carrier=.01*std::pow(4000.,raw/127.);
            const double ratio=transpose==52?512000./524288.:transpose==76?536575./524288.:1.;
            reference.lfos[index].rateHz=std::min((carrier*(expected.lfos[index].rateHz/carrier))*ratio,rate/512.);
            const auto exact=render(reference,rate,false,false,60);
            check(render(keyed,rate,true,false,60)==exact && render(keyed,rate,true,true,60)==exact,
                  "resource-backed poly free key-follow uses transpose with either resource load order");
        }
        tables.hasLfoKeyfollow=false;

    }
}

void freeClassicLfo3Rate() {
    using namespace virion;
    ti2::EnvelopeTables tables;
    tables.hasSustainSlope=true;
    tables.attack.fill(16384);
    tables.decay.fill(8192);
    for(unsigned i=0;i<tables.sustain.size();++i)tables.sustain[i]=int(i*200000);

    Patch patch;
    patch.oscillator1=patch.oscillator2=Waveform::sine;
    patch.detuneCents=0.;
    patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
    patch.amplitude={0.,0.,1.,0.};
    patch.ti2PitchControls=true;
    patch.tiModulation.enabled=true;
    patch.tiModulation.lfo3Wave=unsigned(LfoWave::triangle);
    patch.tiModulation.lfos[2].destination=0;
    patch.tiModulation.lfos[2].amount=64;
    const auto render = [&](const Patch& settings, double sampleRate, bool loadCurve, bool lateResource) {
        auto engine=std::make_unique<Engine>(sampleRate);
        if(loadCurve && !lateResource)check(engine->setTI2EnvelopeTables(tables),"LFO 3 rate curve installs");
        check(engine->setPatch(settings),"Classic LFO 3 rate patch loads");
        if(loadCurve && lateResource)check(engine->setTI2EnvelopeTables(tables),"late LFO 3 rate curve installs");
        engine->noteOn(69,100);
        std::vector<float> left(16384),right(left.size());
        engine->render(left.data(),right.data(),left.size());
        return left;
    };

    for(const auto rate : {44100.,48000.}) {
        constexpr unsigned raw=94;
        patch.tiModulation.lfo3Rate=.01*std::pow(4000.,raw/127.);
        auto expected=patch;
        expected.tiModulation.lfo3Rate=2.*ti2::classicChorusRateHz(tables.decay,raw,rate);
        const auto matched=render(expected,rate,false,false);
        const auto withoutCurve=render(patch,rate,false,false);
        check(withoutCurve!=matched,"a missing curve preserves the distinct portable LFO rate");
        check(render(patch,rate,true,false)==matched && render(patch,rate,true,true)==matched,
              "an imported free pitch LFO uses the prepared rate with either resource load order");
        check(render(expected,rate,true,false)==matched,
              "a continuous LFO rate outside the imported steps is preserved with resources");
        auto clocked=patch;
        clocked.tiModulation.lfo3Sync=true;
        clocked.tiModulation.lfo3Beats=.375;
        check(render(clocked,rate,true,false)==render(clocked,rate,false,false),
              "tempo-synced LFO 3 is independent of the free rate curve");
    }
}
}
int main() {
    using namespace virion;
    for(unsigned version:{9u,10u,11u,12u}) {
        auto original=source();original.parameterCount=512;
        original.parameters[0]=std::uint8_t(version);
        original.parameters[339]=17;original.parameters[344]=114;
        const auto imported=importVirusSingle(original);
        const auto expected=version==12?std::array<std::uint8_t,2>{{17,114}}:
                                        std::array<std::uint8_t,2>{{64,64}};
        check(imported.patch.modulationEnvelopeSlopes==expected && imported.source.parameters==original.parameters,
              "TI2 envelope slopes import independently after the original version upgrade");
    }
    originalReducerQualityState();
    freeClassicLfo12Rate();
    freeClassicLfo3Rate();
    for (const auto parameterCount : {256u,512u}) {
        auto original = source();
        original.parameterCount = parameterCount;
        original.parameters[27] = 45;
        original.parameters[162] = 2;
        for (const auto raw : {0,40,64,96,127}) {
            for (const unsigned offset : {29u,30u,177u,178u}) original.parameters[offset]=std::uint8_t(raw);
            const auto imported=importVirusSingle(original);
            const auto& modulation=imported.patch.tiModulation;
            check(modulation.filterOsc2PitchDepth==raw-64 && modulation.pulseWidthVelocity==raw-64 &&
                  modulation.filterFmDepth==raw-64 && modulation.velocityFmDepth==raw-64 &&
                  modulation.classicFmSource==2 && modulation.classicFmAmount==45,
                  "legacy and TI SysEx preserve fixed OSC depths, FM source and amount");
            check(imported.source.parameters==original.parameters,"fixed OSC controls leave the original SysEx bytes intact");
        }
    }
    check(tiFilterOsc2PitchSemitones(-64)==-64. && tiFilterOsc2PitchSemitones(0)==0. &&
          tiFilterOsc2PitchSemitones(16)==.625 && tiFilterOsc2PitchSemitones(32)==4. &&
          tiFilterOsc2PitchSemitones(52)==24. && tiFilterOsc2PitchSemitones(63)==64.,
          "OSC2 Filter Envelope depth preserves the measured bipolar response anchors");
    check(tiLfo3TrianglePitchSemitones(0)==0. && tiLfo3TrianglePitchSemitones(16)==192./8192. &&
          tiLfo3TrianglePitchSemitones(31)==612./8192. && tiLfo3TrianglePitchSemitones(64)==.5 &&
          tiLfo3TrianglePitchSemitones(96)==2. && tiLfo3TrianglePitchSemitones(126)==65535./8192. &&
          tiLfo3TrianglePitchSemitones(127)==65535./8192.,
          "LFO 3 fixed pitch depth uses the original nonlinear curve and top endpoint");
    check(tiLfo3TriangleWord(0)==4194303 && tiLfo3TriangleWord(6122145)==-1927842 &&
          tiLfo3TriangleWord(-8388608)==-4194305 && tiLfo3TriangleWord(-4194304)==-16385,
          "LFO 3 triangle peaks at zero phase and preserves the signed-half correction");
    {
        Patch patch;
        patch.ti2PitchControls=true;
        patch.tiModulation.enabled=true;
        patch.tiModulation.lfo3Wave=unsigned(LfoWave::triangle);
        patch.tiModulation.lfo3Rate=1.;
        patch.tiModulation.lfos[2].destination=2;
        patch.tiModulation.lfos[2].amount=31;
        patch.tiModulation.slots[0]={7,{{53,0,0}},{{32,0,0}}};
        patch.oscillator1=patch.oscillator2=Waveform::sine;
        patch.oscillatorMix=1.;
        patch.detuneCents=0.;
        patch.ti2FineRaw=0;
        patch.filter1Mode=patch.filter2Mode=FilterMode::bypass;
        patch.amplitude={0.,0.,1.,.2};
        auto engine=std::make_unique<Engine>();
        check(engine->setPatch(patch),"imported Classic triangle pitch fixture loads");
        engine->prepare(48000);
        engine->noteOn(69,100);
        std::vector<float> left(48000),right(left.size());
        engine->render(left.data(),right.data(),left.size());
        double previous=0.,minimum=0.,maximum=0.;
        unsigned count=0;
        for(std::size_t i=512;i<left.size();++i) {
            if(left[i-1]>=0 || left[i]<0)continue;
            const auto crossing=double(i-1)-left[i-1]/double(left[i]-left[i-1]);
            if(previous!=0.) {
                const auto cents=1200.*std::log2((48000./(crossing-previous))/440.);
                minimum=std::min(minimum,cents);
                maximum=std::max(maximum,cents);
                ++count;
            }
            previous=crossing;
        }
        const bool calibrated=count>400 && minimum<-6. && minimum>-9. && maximum>6. && maximum<9.;
        if(!calibrated)std::cerr<<"LFO 3 excursion in cents: "<<minimum<<" to "<<maximum<<" over "<<count<<" periods\n";
        check(calibrated,"Classic OSC2 renders the calibrated LFO 3 pitch excursion with an idle FM route");
    }
    {
        auto original=source();original.parameterCount=512;original.parameters[0]=12;
        original.parameters[40]=69;
        for(const unsigned raw:{0u,13u,64u,127u}) {
            original.parameters[41]=uint8_t(raw);
            original.parameters[160]=0;
            const auto unlinked=importVirusSingle(original);
            original.parameters[160]=1;
            const auto linked=importVirusSingle(original);
            const double absolute=20.*std::exp2(10.*(raw/127.));
            check(linked.patch.filterCutoffLink && linked.patch.cutoff2Hz==absolute &&
                  linked.patch.filter2OffsetSemitones==int(raw)-64,
                  "A41 absolute cutoff and signed offset are preserved with Link on");
            auto toggled=linked.patch;toggled.filterCutoffLink=false;
            check(toggled.ti2OriginalParameters.read(160)==1 && unlinked.patch.ti2OriginalParameters.read(160)==0,
                  "original Cutoff Link coordinates remain distinct in retained state");
            check(toggled.ti2OriginalParameters.write(160,0),"Cutoff Link comparison updates both original and projected coordinates");
            check(samePatch(unlinked.patch,toggled) && linked.source.parameters==original.parameters,
                  "toggling imported Cutoff Link off matches the same raw A41 imported as absolute cutoff");
        }
    }
    {
        auto original=source();
        original.parameterCount=512;
        original.parameters[0]=12;
        original.parameters[275]=2;
        const std::array<std::pair<unsigned,double>,5> carriers{{
            {0,-12000.}, {38,-85.969}, {64,0.}, {94,144.582}, {127,10626.632}
        }};
        for (const auto& [raw,hz] : carriers) {
            original.parameters[277]=static_cast<std::uint8_t>(raw);
            const auto imported=importVirusSingle(original);
            check(std::abs(imported.patch.effects.frequencyShiftHz-hz)<.01,
                  "imported TI Frequency Shifter follows the measured signed carrier scale");
            check(imported.source.parameters[277]==raw,"Frequency Shifter import preserves SysEx bytes");
        }
    }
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
    {
        auto original=source();
        original.parameterCount=512;
        original.parameters[148]=17;
        for (unsigned type=0;type<=3;++type)for (unsigned mode : {0u,1u,5u,6u}) {
            original.parameters[112]=std::uint8_t(mode);
            original.parameters[266]=std::uint8_t(type);
            const auto imported=importVirusSingle(original);
            const auto qualified=type==0 && mode>=1 && mode<=5;
            check(imported.patch.effects.delaySync==qualified,
                  "Clock 17 is consumed only by the measured Classic delay modes");
            if (qualified)check(imported.patch.effects.delayBeats==4.,"Clock 17 retains the four-beat carrier");
            check(imported.source.parameters==original.parameters,"Clock 17 import keeps original SysEx bytes");
        }
    }
    {
        auto original=source();original.parameterCount=512;original.parameters[0]=12;
        for(unsigned saturation=1;saturation<=14;++saturation) {
            original.parameters[49]=std::uint8_t(saturation);
            for(unsigned routing=0;routing<4;++routing)for(unsigned analog:{0u,4u}) {
                original.parameters[53]=std::uint8_t(routing);
                original.parameters[51]=std::uint8_t(analog);
                const auto imported=importVirusSingle(original);
                const auto& warnings=imported.warnings;
                const char* resource=analog?
                    "Analog filters bypass the separate voice-saturation selector and use Oscillator Volume for their ladder drive.":
                    "All voice saturation curves and routings require the private version 8 filter tables.";
                check(imported.patch.filterSaturation==saturation &&
                      std::find(warnings.begin(),warnings.end(),resource)!=warnings.end(),
                      "all original selectors survive import with the correct resource warning");
            }
        }
    }
    for (const auto version : {9u, 12u}) {
        auto original = source();
        original.parameterCount = 512;
        original.parameters[0] = std::uint8_t(version);
        for (unsigned routing = 0; routing <= 3; ++routing) {
            original.parameters[53] = std::uint8_t(routing);
            for (unsigned filter : {0u, 4u}) {
                original.parameters[51] = std::uint8_t(filter);
                original.parameters[49] = 0;
                const auto off = importVirusSingle(original);
                for (unsigned raw = 15; raw <= 127; ++raw) {
                    original.parameters[49] = std::uint8_t(raw);
                    const auto imported = importVirusSingle(original);
                    check(imported.patch.ti2OriginalParameters.read(49)==raw,
                          "reserved saturation retains its distinct original parameter");
                    auto projected=imported.patch;
                    check(projected.ti2OriginalParameters.write(49,0),"backend-only comparison normalizes the retained selector separately");
                    check(samePatch(projected, off.patch),
                          "reserved TI voice saturation shares the full Off filter backend");
                    check(imported.source.parameters == original.parameters,
                          "reserved saturation leaves the original TI SysEx bytes intact");
                }
            }
        }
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
        for (std::size_t slot = 0; slot < sources.size(); ++slot) {
            original.parameters[sources[slot]] = static_cast<std::uint8_t>(sourceCodes[slot]);
            const auto code = slot < 3 ? 24 : 4;
            for (const auto destination : destinations[slot]) {
                original.parameters[destination] = static_cast<std::uint8_t>(code);
                original.parameters[destination + 1] = 80;
            }
        }

        const auto imported = importVirusSingle(original);
        check(imported.performance.present && !imported.patch.tiModulation.portableFixedLfo,
              "TI presets retain their raw performance metadata and use the TI fixed LFO path");
        const auto& knobs = imported.performance.softKnobs;
        check(std::string_view(virusSoftKnobLabel(knobs[0])) == "Cutoff" && knobs[0].destination == 42,
              "first Soft Knob uses the stored name and target");
        check(std::string_view(virusSoftKnobLabel(knobs[1])) == "Osc 3 Volume"
              && std::string_view(virusSoftKnobLabel(knobs[2])) == "Control 03",
              "second and third Soft Knobs use their stored assignment labels");
        for (std::size_t slot = 0; slot < sources.size(); ++slot) {
            const auto& performanceSlot = imported.performance.matrix[slot];
            check(performanceSlot.source == sourceCodes[slot], "TI matrix keeps each stored source code");
            for (std::size_t leg=0;leg<performanceSlot.legs.size();++leg) {
                const auto& metadata = performanceSlot.legs[leg];
                check(metadata.amount == 80
                      && metadata.destination == (slot < 3 ? 24 : 4),
                      "TI matrix keeps all eighteen source-grouped destinations and original amounts");
                const auto& canonical = imported.patch.tiModulation.slots[slot];
                check(canonical.source == sourceCodes[slot] && canonical.amounts[leg] == 16
                      && canonical.destinations[leg] == (slot < 3 ? 24 : 4),
                      "TI matrix uses the canonical source and all signed destination depths");
            }
        }

        check(usesTIMatrix(imported.patch) &&
              std::none_of(imported.patch.modulationMatrix.begin(), imported.patch.modulationMatrix.end(),
                           [](const auto& slot){ return slot.source != ModSource::none; }),
              "full TI imports load only the canonical raw matrix");
        original.parameters[346] = 26;
        original.parameters[349] = 64;
        const auto partial = importVirusSingle(original).performance;
        check(partial.matrix[0].legs[1].destination==26 && partial.matrix[0].legs[1].amount==80 &&
              partial.matrix[0].legs[2].destination==24 && partial.matrix[0].legs[2].amount==64,
              "raw metadata retains resonance and neutral-depth targets");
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
        original.parameters[74]=original.parameters[75]=96;
        original.parameters[76]=80;original.parameters[88]=88;original.parameters[89]=52;original.parameters[90]=72;
        const auto classic=importVirusSingle(original);
        const auto& fixed=classic.patch.tiModulation;
        check(!classic.performance.present && !usesTIMatrix(classic.patch) && fixed.portableFixedLfo &&
              fixed.lfo1Depths==std::array<std::int8_t,5>{{32,32,16,0,0}} &&
              fixed.lfo2Depths==std::array<std::int8_t,5>{{0,0,24,-12,8}},
              "short Classic imports retain their dedicated LFO controls separately from matrix slots");
        for (std::size_t row=0;row<sourceCodes.size();++row) {
            const auto& slot=classic.patch.modulationMatrix[row];
            check(slot.source==virusMatrixSource(sourceCodes[row]) && slot.targets[0].amount==(row<3 ? 2. : 12.),
                  "short Classic imports preserve the original source in each of the six portable slots");
            const auto& tiSlot=fixed.slots[row];
            check(tiSlot.source==sourceCodes[row],"short imports also retain the original source for the TI editor");
            for(std::size_t leg=0;leg<slot.targets.size();++leg) {
                if(leg<tiMatrixOriginalTargetCounts[row]) {
                    const auto offset=destinations[row][leg];
                    check(tiSlot.destinations[leg]==original.parameters[offset] &&
                          tiSlot.amounts[leg]==int(original.parameters[offset+1])-64,
                          "short imports retain original destination and amount bytes");
                } else {
                    check(slot.targets[leg].destination==ModDestination::none && tiSlot.destinations[leg]==0,
                          "short imports leave TI-only extensions empty");
                }
            }
        }
    };
    checkPerformance();

    // Measure the audible control relationship while leaving the note held.
    const auto renderModulation = [](Patch patch, bool cc, unsigned block, bool settle = false) {
        Engine engine; engine.prepare(48000);
        check(engine.setPatch(patch), "modulation test patch loads");
        if (settle) engine.prepare(48000);
        else engine.panic();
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
    {
        Patch fixed;
        fixed.oscillator1=fixed.oscillator2=Waveform::pulse;
        fixed.amplitude={0.,0.,1.,.2};
        fixed.gain=.08;
        fixed.lfos[0].rateHz=4.;fixed.lfos[1].rateHz=7.;
        fixed.tiModulation.portableFixedLfo=true;
        fixed.tiModulation.lfo1Depths={{32,32,16,0,0}};
        fixed.tiModulation.lfo2Depths={{0,0,24,-12,8}};
        auto equivalent=fixed;
        equivalent.tiModulation.portableFixedLfo=false;
        equivalent.modulationMatrix[0]={ModSource::lfo1,{{{ModDestination::pulseWidth,.45*.25},{ModDestination::pitch,6.}}}};
        equivalent.modulationMatrix[1]={ModSource::lfo2,{{{ModDestination::cutoff1,3.},{ModDestination::cutoff2,-1.5},{ModDestination::pan,.125}}}};
        const auto audio=renderModulation(fixed,false,64,true);
        check(audio==renderModulation(equivalent,false,37,true),
              "dedicated portable LFOs retain the former routes' transfer and callback independence");
        fixed.matrixMode=MatrixMode::ti;
        check(audio==renderModulation(fixed,false,64,true),"matrix selection does not change dedicated Classic LFOs");
    }
    {
        Patch pitch;
        pitch.oscillator1 = pitch.oscillator2 = Waveform::sine;
        pitch.filter1Mode = pitch.filter2Mode = FilterMode::bypass;
        pitch.amplitude = {0., 0., 1., .2};
        pitch.filterEnvelope = {0., .06, 0., .1};
        pitch.gain = .25;
        pitch.tiModulation.enabled = true;
        pitch.oscillatorMix = 1.;
        const auto neutral = renderModulation(pitch, false, 64, true);
        pitch.tiModulation.filterOsc2PitchDepth = 48;
        const auto sweep = renderModulation(pitch, false, 64, true);
        check(sweep != neutral && sweep == renderModulation(pitch, false, 37, true),
              "dedicated filter-envelope pitch moves OSC2 independently of host block size");
        pitch.oscillatorMix = 0.;
        const auto first = renderModulation(pitch, false, 64, true);
        pitch.tiModulation.filterOsc2PitchDepth = 0;
        check(first == renderModulation(pitch, false, 64, true), "the fixed sweep leaves an isolated OSC1 unchanged");
    }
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

    // The fixed cutoff contribution has its own coordinate. Compare it to
    // the independent assignable destination under the measured trigger.
    for (unsigned filter : {0u, 1u}) {
        Patch fixed;
        fixed.oscillator1 = Waveform::sine;
        fixed.oscillatorMix = 0.;
        fixed.amplitude = {0., 0., 1., .2};
        fixed.gain = .25;
        fixed.filter1Mode = filter==0 ? FilterMode::lowpass24 : FilterMode::bypass;
        fixed.filter2Mode = filter==1 ? FilterMode::lowpass24 : FilterMode::bypass;
        fixed.filterBalance = double(filter);
        fixed.cutoffHz = fixed.cutoff2Hz = 800.;
        fixed.tiModulation.enabled = true;
        fixed.lfos[1].waveform = LfoWave::triangle;
        fixed.tiModulation.lfos[1].trigger = 2;
        auto neutral = fixed;
        auto assigned = fixed;
        assigned.tiModulation.lfos[1].destination = 24 + filter;
        assigned.tiModulation.lfos[1].amount = 16;
        fixed.tiModulation.lfo2Depths[2 + filter] = 32;
        const auto audible = renderModulation(assigned, false, 64);
        check(audible != renderModulation(neutral, false, 64), "cutoff probe moves a sounding filter");
        check(audible == renderModulation(fixed, false, 37), "measured fixed LFO2 cutoff depth matches its independent half-amount route");
        fixed.tiModulation.lfos[1].trigger = 64;
        assigned.tiModulation.lfos[1].trigger = 64;
        assigned.tiModulation.lfos[1].amount = 32;
        check(renderModulation(assigned, false, 64) == renderModulation(fixed, false, 37),
              "the independent trigger retains the existing fixed cutoff scale");
    }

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
    for (const auto anchor : {std::pair<unsigned, double>{0, 32}, {5, 35}, {64, 124},
                              {76, 160}, {77, 160}, {126, 458}, {127, 458}}) {
        auto eq = source();
        eq.parameters[173] = static_cast<std::uint8_t>(anchor.first);
        const auto converted = importVirusSingle(eq);
        check(converted.patch.effects.eqLowFrequencyHz == anchor.second,
              "TI2 import uses the nominal Low EQ frequency");
        check(converted.source.parameters == eq.parameters, "Low EQ conversion preserves SysEx");
    }
    {
        auto eq=source();eq.parameterCount=512;eq.parameters[0]=12;
        eq.parameters[220]=96;eq.parameters[222]=64;eq.parameters[221]=84;
        const auto boost=importVirusSingle(eq);
        eq.parameters[220]=32;
        const auto cut=importVirusSingle(eq);
        const auto converted=[](const EffectsSettings& fx) {
            return ti2::midEqualizerControls(fx.eqMidFrequencyHz,fx.eqMidQ,fx.eqMidGainDb,48000.);
        };
        check(std::abs(converted(boost.patch.effects).q-.4993)<.003 &&
              std::abs(converted(cut.patch.effects).q-1.2576)<.01,
              "TI Mid EQ gain and bandwidth match independent positive and negative response controls");
        check(cut.source.parameters==eq.parameters,"Mid EQ response mapping preserves original SysEx");
        check(std::abs(converted(boost.patch.effects).frequencyHz-2008.75)<1.5 &&
              converted(boost.patch.effects).frequencyHz==converted(cut.patch.effects).frequencyHz,
              "Mid EQ center matches the independent physical-frequency control at both gain polarities");
        check(boost.patch.effects.eqMidQ==cut.patch.effects.eqMidQ &&
              boost.patch.effects.eqMidFrequencyHz==cut.patch.effects.eqMidFrequencyHz,
              "Saved EQ carriers remain independent of the effective gain-dependent coefficient conversion");
        for(double gain:{-16.,0.,16.}) {
            double previous=0;
            for(unsigned raw=0;raw<128;++raw) {
                const double q=ti2::midEqualizerQ(raw,gain);
                check(std::isfinite(q) && q>previous && q>=.1 && q<=12,
                      "Mid EQ control remains monotonic and inside native physical Q bounds at every gain endpoint");
                previous=q;
            }
        }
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
    check(pwmImported.patch.oscillator3Routing==Oscillator3Routing::slave && !pwmImported.patch.ti2WavePWM[2],
          "Slave follows OSC2 PWM live without copying it into the independent OSC3");
    for(unsigned mode=4;mode<=7;++mode) {
        auto grain=source();grain.parameters[286]=grain.parameters[291]=uint8_t(mode);grain.parameters[293]=12;grain.parameters[313]=97;grain.parameters[298]=21;grain.parameters[318]=111;grain.parameters[299]=31;grain.parameters[319]=101;grain.parameters[169]=1;
        const auto native=importVirusSingle(grain);
        check(native.patch.oscillator1==Waveform::wavetable&&native.patch.oscillator2==Waveform::wavetable&&native.patch.ti2WavePhase&&native.patch.ti2GrainMode[0]==mode&&native.patch.ti2GrainMode[1]==mode,"all grain/formant modes retain their native mode instead of saw fallback");
        check(native.patch.ti2GrainSpread[0]==12&&native.patch.ti2GrainSpread[1]==97&&native.patch.ti2GrainShift[0]==21&&native.patch.ti2GrainShift[1]==111&&native.patch.ti2GrainDetune[0]==31&&native.patch.ti2GrainDetune[1]==101,"grain spread/shift/detune offsets map independently");
        check(native.patch.oscillator3Routing==Oscillator3Routing::slave && native.patch.ti2GrainMode[2]==0,
              "Slave follows OSC2 grain live without assigning it an OSC3 grain mode");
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
        // The original calibration's shape and panorama velocity controls are
        // also64. Raw0 is full inverse depth, not a disabled/neutral control.
        for(unsigned offset:{10u,46u,47u,48u,74u,75u,76u,88u,89u,90u,175u,176u,189u,220u,223u,224u})probe.parameters[offset]=64;
        probe.parameters[40]=probe.parameters[41]=127;probe.parameters[53]=2;probe.parameters[61]=127;
        probe.parameters[188]=64;probe.parameters[91]=static_cast<std::uint8_t>(anchor.first);
        const auto converted=importVirusSingle(probe);
        check(converted.patch.amplitudeVelocityAmount==0,"center amp-velocity depth disables velocity loudness response");
        // These measured volume anchors use the portable sine and envelope
        // carriers. Select that calibration domain explicitly.
        auto calibrationPatch=converted.patch;
        calibrationPatch.ti2Amplitude=calibrationPatch.ti2FilterEnvelope=false;
        calibrationPatch.ti2AmplitudeVelocity=false;
        calibrationPatch.ti2ClassicSourceGain=false;
        calibrationPatch.ti2OscillatorMix=calibrationPatch.ti2OutputHighpass=false;
        double first=0;
        for(int velocity:{64,100,127}) {
            Engine synth;check(synth.setPatch(calibrationPatch),"legacy volume calibration probe loads");synth.prepare(48000);synth.noteOn(69,velocity);
            std::vector<float> left(48000),right(48000);synth.render(left.data(),right.data(),left.size());
            double real=0,imaginary=0;
            for(unsigned i=24000;i<48000;++i) {
                real+=left[i]*std::cos(2*pi*440*i/48000);imaginary+=left[i]*std::sin(2*pi*440*i/48000);
            }
            const double peak=2*std::hypot(real,imaginary)/24000;
            check(std::abs(peak/anchor.second-1)<.005,"legacy calibrated neutral-sine carrier retains its measured volume anchors within 0.5 percent");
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
    raw.parameters[169]=0;
    check(importVirusSingle(raw).patch.oscillator3Routing==Oscillator3Routing::off,"original OSC3 Off survives import");
    for(unsigned mode=1;mode<=67;++mode) {
        raw.parameters[169]=static_cast<std::uint8_t>(mode);raw.parameters[170]=90;raw.parameters[171]=76;raw.parameters[172]=32;
        imported=importVirusSingle(raw);
        check(imported.patch.oscillator3Level==90.0/127 && imported.patch.oscillator3Semitones==12,"third oscillator level/tuning mapped");
        check(imported.patch.oscillator3Routing==(mode==1?Oscillator3Routing::slave:Oscillator3Routing::classic),
              "original OSC3 Slave and Classic modes survive import");
        if(mode>=6) check(imported.patch.oscillator3==Waveform::classic && imported.patch.classicWaveIds[2]==mode-4,"third spectral-wave identities mapped");
    }
    raw=source();raw.parameterCount=512;raw.parameters[0]=12;
    raw.parameters[169]=6;raw.parameters[171]=76;raw.parameters[172]=32;
    const auto unused=importVirusSingle(raw);
    check(unused.patch.oscillator3Routing==Oscillator3Routing::off &&
          unused.patch.oscillator3==Waveform::classic && unused.patch.classicWaveIds[2]==2 &&
          unused.patch.oscillator3Semitones==12 && unused.source.parameters==raw.parameters,
          "unused OSC3 imports as Off while retaining its waveform and tuning");
    raw.parameters[193]=97;raw.parameters[194]=64;
    check(importVirusSingle(raw).patch.oscillator3Routing==Oscillator3Routing::off,
          "a disconnected matrix leg does not keep unused OSC3 active");
    raw.parameters[192]=3;
    check(importVirusSingle(raw).patch.oscillator3Routing==Oscillator3Routing::classic,
          "a connected matrix route can raise OSC3 even when its depth starts at zero");
    raw.parameters[192]=0;raw.parameters[209]=97;raw.parameters[210]=64;
    check(importVirusSingle(raw).patch.oscillator3Routing==Oscillator3Routing::classic,
          "an assignable LFO can raise OSC3 even when its depth starts at zero");
    raw.parameters[209]=0;raw.parameters[190]=89;
    check(importVirusSingle(raw).patch.oscillator3Routing==Oscillator3Routing::classic,
          "an OSC3 Volume Soft Knob can raise OSC3 from zero");
    raw.parameters[169]=0;
    check(importVirusSingle(raw).patch.oscillator3Routing==Oscillator3Routing::off,
          "an explicit OSC3 Off stays Off even with a volume assignment");
    raw.parameters[169]=1;raw.parameters[190]=0;
    check(importVirusSingle(raw).patch.oscillator3Routing==Oscillator3Routing::slave,
          "OSC3 Slave stays active at zero independent level");
    // Mathematical placeholder resources exercise plumbing, not sound parity.
    WavetableLibrary waves;ClassicWaveLibrary classic;ArpPatternLibrary patterns;
    std::vector<float> sine(64);
    for(unsigned i=0;i<64;++i) sine[i]=static_cast<float>(std::sin(2*pi*i/64));
    for(auto& table:waves.tables) check(table.prepare({sine}),"synthetic wavetable prepares");
    for(auto& table:classic.tables) check(table.prepare({sine}),"synthetic classic wave prepares");
    for(unsigned i=1;i<64;++i) patterns.patterns[i].push_back({32768,65536,100});
    auto filterTables=distortion_native_fixture::waveEngineAtlas();filterTables.hasAnalog=true;filterTables.exponential.fill(0x7fffff);
    const auto phaser=virion::test::phaserFixture();check(bool(phaser),"synthetic Phaser resource validates for bank plumbing");
    Engine engine;check(engine.setTI2PhaserTables(&*phaser),"synthetic Phaser resource installs for bank plumbing");check(engine.setTI2FilterTables(filterTables),"synthetic analog resources install for bank integration");engine.setWavetables(&waves);engine.setClassicWaveforms(&classic);engine.setArpPatterns(&patterns);
    const auto common=distortion_native_fixture::commonTables();check(engine.setTI2CommonDistortionTables(&common),"synthetic native common distortion installs for bank plumbing");
    const auto reducers=distortion_native_fixture::modernTables();check(engine.setTI2ModernReducerTables(&reducers),"synthetic native reducers install for bank plumbing");
    const auto spices=distortion_native_fixture::spiceTables();check(engine.setTI2SpiceDistortionTables(&spices),"synthetic native spice installs for bank plumbing");
    const auto old=distortion_native_fixture::legacyRateTables();check(engine.setTI2LegacyReducerTables(&old),"synthetic legacy reducers install for bank plumbing");
    const auto legacyCommon=distortion_native_fixture::legacyCommonTables();check(engine.setTI2LegacyCommonDistortionTables(&legacyCommon),"synthetic Digital/Rectifier installs for bank plumbing");
    const auto primary=distortion_native_fixture::primaryTables();check(engine.setTI2PrimaryDistortionTables(&primary),"synthetic Soft/Medium installs for bank plumbing");
    const auto eq=virion::test::equalizerFixture();check(engine.setTI2EqualizerTables(&eq),"synthetic original-EQ resource installs for bank plumbing");
    ti2::analog_boost_word::Resources boost;boost.filter.curve.fill(0x100000);
    boost.filter.rateWords={1,2};boost.tuneLow=0x10000;boost.tuneHigh=0x20000;
    check(engine.setTI2AnalogBoostWordResource(&boost),"synthetic original Analog Boost resource installs for bank plumbing, without a fidelity claim");
    const auto character=virion::test::characterFixture();
    check(engine.setTI2CharacterTables(&character),"synthetic complete Character resource installs for bank plumbing, without a fidelity claim");
    ti2::EnvelopeTables envelopeTables;envelopeTables.hasSustainSlope=true;envelopeTables.hasVelocityGuard=true;
    envelopeTables.attack.fill(16384);envelopeTables.decay.fill(8192);
    for(unsigned i=0;i<33;++i)envelopeTables.sustain[i]=std::int32_t(i*200000);
    check(engine.setTI2EnvelopeTables(envelopeTables),"synthetic native envelope resources install for bank integration");

    auto nativeWave=source();nativeWave.parameterCount=512;nativeWave.parameters[0]=12;nativeWave.parameters[286]=2;
    const auto wavePatch=importVirusSingle(nativeWave).patch;
    check(engine.ti2WaveResourceStatus(wavePatch)==ti2::WaveResourceStatus::oscillatorTables && !engine.setPatch(wavePatch),
          "The sampled table library cannot satisfy the imported TI2 waveform");

    ti2::WaveLibrary decoded;
    decoded.indexSharpness.fill(32768);
    ti2::WaveTable cycle;cycle.frames=1;cycle.bands.push_back({0x7fffff,32,32,false});
    for(unsigned i=0;i<=sine.size();++i)cycle.samples.push_back(int32_t(std::lround(sine[i%sine.size()]*0x400000)));
    decoded.waves.fill(cycle);
    ti2::OscillatorTables oscillators;oscillators.rateOffset=0x18b4ec;
    oscillators.hasSubMix=oscillators.hasClassic=oscillators.hasPitchWarp=oscillators.hasGrain=oscillators.hasMix=true;
    oscillators.mixProfile={0x600000,0x600000,-0x200000,0x600000,-0x600000,0x200000};
    oscillators.hasOutputHighpass=true;
    oscillators.outputHighpassProfile={0x3ff000,0x1000};
    oscillators.grainProfile={-0x220000,-0x40000,0x80000,0x300000};
    for(unsigned i=0;i<129;++i)oscillators.grainWindow[i]=int32_t(std::min(8388607u,std::min(i,128-i)*131072u));
    for(unsigned i=0;i<65;++i)
        oscillators.exponential[i]=int32_t(std::min(8388607.0,std::round(std::exp2(double(i)/64-1)*8388608.0)));
    oscillators.distribution.fill(0x400000);
    for(unsigned i=19;i<28;++i)oscillators.distribution[i]=0x7fffff;
    for(unsigned i=0;i<13;++i)oscillators.pitchWarp[i]=int32_t(i*65536u);
    for(unsigned i=0;i<5;++i)oscillators.density[i]=int32_t(std::min(8388607u,i*2097152u));
    for(unsigned i=0;i<33;++i)
        oscillators.spread[i]=oscillators.subMix[i]=oscillators.pairedGain[i]=int32_t(std::min(8388607u,i*262144u));
    std::fill_n(oscillators.impulse.begin(),128,0x7fffff);
    oscillators.classicSamples={-4194304,0,4194304,0,-4194304,0};
    oscillators.classic.fill({32,32});
    check(engine.setTI2Waves(decoded)&&engine.setTI2OscillatorTables(oscillators),
          "Synthetic decoded waves and oscillator kernels install for bank integration");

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
            check(loaded.tiModulation.filterOsc2PitchDepth==int(patch.parameters[29])-64 &&
                  loaded.tiModulation.pulseWidthVelocity==int(patch.parameters[177])-64 &&
                  loaded.tiModulation.filterFmDepth==int(patch.parameters[30])-64 &&
                  loaded.tiModulation.velocityFmDepth==int(patch.parameters[178])-64,
                  "all factory OSC pitch, width and FM depths survive SysEx import and preset reload");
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
            engine.panic();const bool admitted=engine.setPatch(loaded);
            if(!admitted)std::cerr<<"Bank resource rejection index="<<count<<" selector="<<unsigned(loaded.effects.distortionType)
                                 <<" wave="<<engine.supportsTI2WaveShaperDistortion(loaded)<<" primary="<<engine.supportsTI2PrimaryDistortion(loaded)
                                 <<" rate="<<engine.sampleRate()<<'\n';
            check(admitted,"all 256 imported patches bind resources");
            engine.prepare(48000);engine.setTempo(converted.tempo);engine.noteOn(60,100);engine.render(left.data(),right.data(),left.size());
            for(unsigned i=0;i<left.size();++i) check(std::isfinite(left[i])&&std::isfinite(right[i]),"imported bank patch renders finite audio");
            ++count;
        }
    }
    check(count==256 && activeRoutes==1550,"all factory patches and their 1550 active matrix legs are covered");
    check(modernArps==45 && legacyArps==26,"all 71 factory presets with an active Arp mode are covered");
    std::cout << "PASS: TI wave/arp/unison/sync/ring/third/sub mappings and all 256 native imports; sound parity not established\n";
}
