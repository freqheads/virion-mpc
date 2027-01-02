#include "virion/engine.hpp"
#include "virion/effects.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include "ti2_character_effect_fixture.hpp"
#include "ti2_distortion_common_fixture.hpp"
#include "ti2_distortion_rate_fixture.hpp"
#include "ti2_distortion_legacy_rate_fixture.hpp"
#include "ti2_distortion_legacy_common_fixture.hpp"
#include "ti2_distortion_primary_fixture.hpp"
#include "ti2_distortion_wave_fixture.hpp"
#include "ti2_distortion_spice_fixture.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>

namespace {
using namespace virion;
void check(bool ok,const char* message){if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
std::string resource(){
    std::ostringstream out;out<<"VirionEffectPresets 1\n";
    for(unsigned i=0;i<4;++i){out<<"geometry"<<i<<'\n';for(unsigned j=0;j<43;++j)out<<100+i*100+j<<' ';out<<"\ncurve"<<i<<'\n';for(unsigned j=0;j<9;++j)out<<(j==8?8388607:j*1000000)<<' ';out<<'\n';}
    out<<"sharedDelayRecords\n0 0 0 8388607 -1 0 -2 0 -3 0 ";
    for(unsigned i=5;i<26;++i)out<<12<<' '<<8388607<<' ';
    return out.str();
}
EffectsSettings dry(){EffectsSettings s;s.expanded=true;s.chorusMix=s.delayMix=s.reverbMix=s.distortionMix=0;return s;}
std::vector<Stereo> render(Effects& fx,unsigned length=12000){
    std::vector<Stereo> out(length);
    for(unsigned i=0;i<length;++i){double v=i<length/2?.13*std::sin(2*pi*347*i/48000)+.07*std::sin(2*pi*1879*i/48000):0;out[i]=fx.process({v,.7*v});check(std::isfinite(out[i].left)&&std::isfinite(out[i].right),"finite effect output");}
    return out;
}
double difference(const std::vector<Stereo>& a,const std::vector<Stereo>& b){double sum=0;for(unsigned i=0;i<a.size();++i)sum+=std::abs(a[i].left-b[i].left)+std::abs(a[i].right-b[i].right);return sum;}
void verifyTICabinetOrder() {
    for (unsigned distortionType=0;distortionType<26;++distortionType) {
    for (const double rate : {44100., 48000.}) {
        auto settings=dry();
        settings.expanded=false;
        settings.characterType=8;
        settings.characterAmount=.4;
        settings.characterTuneHz=56.;
        settings.distortionType=distortionType;
        settings.distortionMix=1.;
        settings.drive=15.;
        Effects combined, mint;
        ti2::character::Effect cabinet;
        const auto resource=characterEffectFixture();
        check(combined.setTI2CharacterResource(resource),"Character resource binds");
        check(mint.setTI2CharacterResource(resource),"Character comparison resource binds");
        check(cabinet.setResource(resource),"Cabinet reference resource binds");
        combined.prepare(rate);
        mint.prepare(rate);
        const bool nativeCommon=ti2::distortion_classic_word::CommonStream::supports(distortionType);
        const bool nativeReducer=ti2::distortion_rate_word::ModernStream::supports(distortionType);
        const bool nativeSpice=ti2::distortion_spice_word::selector(distortionType);
        const bool nativeLegacy=ti2::distortion_rate_word::LegacyStream::supports(distortionType);
        const bool nativeLegacyCommon=ti2::distortion_classic_word::LegacyCommonStream::supports(distortionType);
        const bool nativePrimary=ti2::distortion_classic_word::PrimaryStream::supports(distortionType);
        const bool nativeWave=ti2::distortion_classic_word::WaveShaperStream::supports(distortionType);
        const bool nativeWord=nativeWave||nativeCommon||nativeReducer||nativeSpice||nativeLegacy||nativeLegacyCommon||nativePrimary;
        const auto nativeTables=distortion_native_fixture::commonTables();
        const auto reducerTables=distortion_native_fixture::modernTables();
        const auto spiceTables=distortion_native_fixture::spiceTables();
        const auto legacyTables=distortion_native_fixture::legacyRateTables();
        const auto legacyCommonTables=distortion_native_fixture::legacyCommonTables();
        const auto primaryTables=distortion_native_fixture::primaryTables();
        if(nativeCommon) {
            check(combined.setTI2CommonDistortionTables(&nativeTables)&&mint.setTI2CommonDistortionTables(&nativeTables),"native distortion tables bind");
            if(rate!=48000.) {check(!combined.supportsTI2CommonDistortion(settings),"native common distortion rejects unsupported rate");continue;}
        }
        if(nativeReducer) {
            check(combined.setTI2ModernReducerTables(&reducerTables)&&mint.setTI2ModernReducerTables(&reducerTables),"native reducer tables bind");
            if(rate!=48000.) {check(!combined.supportsTI2ModernReducers(settings),"native reducer rejects unsupported rate");continue;}
        }
        if(nativeSpice) {
            check(combined.setTI2SpiceDistortionTables(&spiceTables)&&mint.setTI2SpiceDistortionTables(&spiceTables),"native spice tables bind");
            if(rate!=48000.) {check(!combined.supportsTI2SpiceDistortion(settings),"native spice rejects unsupported rate");continue;}
        }
        if(nativeLegacy) {
            check(combined.setTI2LegacyReducerTables(&legacyTables)&&mint.setTI2LegacyReducerTables(&legacyTables),"native legacy reducer tables bind");
            if(rate!=48000.) {check(!combined.supportsTI2LegacyReducers(settings),"native legacy reducer rejects unsupported rate");continue;}
        }
        if(nativeLegacyCommon) {
            check(combined.setTI2LegacyCommonDistortionTables(&legacyCommonTables)&&mint.setTI2LegacyCommonDistortionTables(&legacyCommonTables),"native Digital/Rectifier resources bind");
            if(rate!=48000.) {check(!combined.supportsTI2LegacyCommonDistortion(settings),"Digital/Rectifier unsupported rate rejects");continue;}
        }
        if(nativePrimary) {
            check(combined.setTI2PrimaryDistortionTables(&primaryTables)&&mint.setTI2PrimaryDistortionTables(&primaryTables),"native Soft/Medium resources bind");
            if(rate!=48000.) {check(!combined.supportsTI2PrimaryDistortion(settings),"Soft/Medium unsupported rate rejects");continue;}
        }
        if(nativeWave) {
            const auto atlas=distortion_native_fixture::waveAtlas();
            check(combined.setTI2PrimaryDistortionTables(&primaryTables)&&mint.setTI2PrimaryDistortionTables(&primaryTables)&&combined.setTI2WaveShaperTables(atlas)&&mint.setTI2WaveShaperTables(atlas),"native Wave Shaper resource owners bind");
            if(rate!=48000.) {check(!combined.supportsTI2WaveShaperDistortion(settings),"Wave Shaper unsupported rate rejects");continue;}
        }
        cabinet.prepare(rate);
        combined.setSettings(settings,120.,true,true);
        auto mintOnly=settings;
        mintOnly.characterEnabled=false;
        mint.setSettings(mintOnly,120.,true,true);
        cabinet.configure(true,8,settings.characterAmount,settings.characterTuneHz);

        bool differs=false;
        for (unsigned frame=0; frame<4096; ++frame) {
            const Stereo input{.12*std::sin(2*pi*130.8*frame/rate),0.};
            const auto distorted=mint.process(input);
            const auto expected=cabinet.process(distorted);
            const auto actual=combined.process(input);
            if(actual.left!=expected.left||actual.right!=0.)
                std::cerr<<"Cabinet composition selector="<<distortionType<<" rate="<<rate<<" frame="<<frame
                         <<" actual="<<actual.left<<','<<actual.right<<" expected="<<expected.left<<','<<expected.right<<'\n';
            check(actual.left==expected.left && actual.right==0.,
                  "TI Cabinet filters the selected distortion output with independent channels");
            differs|=actual.left!=distorted.left;
        }
        if(!differs)std::cerr<<"Cabinet null selector="<<distortionType<<" rate="<<rate<<'\n';
        check(differs,"Cabinet is audible with each qualified distortion selector");

        auto cabinetOnly=settings;
        cabinetOnly.distortionType=0;
        auto dryMint=settings;
        dryMint.distortionMix=0.;
        combined.setSettings(cabinetOnly,120.,true,true);
        combined.reset();
        mint.setSettings(dryMint,120.,true,true);
        mint.reset();
        differs=false;
        ti2::distortion_classic_word::CommonRuntime nativeDry;
        ti2::distortion_rate_word::ModernRuntime reducerDry;
        ti2::distortion_spice_word::Runtime spiceDry;
        ti2::distortion_rate_word::LegacyRuntime legacyDry;
        ti2::distortion_classic_word::LegacyCommonRuntime legacyCommonDry;
        ti2::distortion_classic_word::PrimaryRuntime primaryDry;
        ti2::distortion_classic_word::WaveShaperRuntime waveDry;
        if(nativeWord) {
            nativeDry.prepare(rate);check(nativeDry.setTables(&nativeTables),"native dry reference binds");nativeDry.setBase(dryMint,false);cabinet.reset();
            reducerDry.prepare(rate);check(reducerDry.setTables(&reducerTables),"native reducer dry reference binds");reducerDry.setBase(dryMint,false);
            spiceDry.prepare(rate);check(spiceDry.setTables(&spiceTables),"native spice dry reference binds");spiceDry.setBase(dryMint,false);
            legacyDry.prepare(rate);check(legacyDry.setTables(&legacyTables),"native legacy dry reference binds");legacyDry.setBase(dryMint,false);
            legacyCommonDry.prepare(rate);check(legacyCommonDry.setTables(&legacyCommonTables),"native Digital/Rectifier dry reference binds");legacyCommonDry.setBase(dryMint,false);
            primaryDry.prepare(rate);check(primaryDry.setTables(&primaryTables),"native Soft/Medium dry reference binds");primaryDry.setBase(dryMint,false);
            const auto wave=distortion_native_fixture::waveTables();waveDry.prepare(rate);check(waveDry.setTables(&wave),"native Wave Shaper dry reference binds");waveDry.setBase(dryMint,false);
        }
        for (unsigned frame=0; frame<1024; ++frame) {
            const Stereo input{frame==0?.1:0.,frame==40?-.07:0.};
            const auto off=combined.process(input);
            const auto zeroMix=mint.process(input);
            if(nativeWord) {
                const auto wordDry=nativeWave?waveDry.process(input):nativePrimary?primaryDry.process(input):nativeLegacyCommon?legacyCommonDry.process(input):nativeLegacy?legacyDry.process(input):nativeCommon?nativeDry.process(input):nativeReducer?reducerDry.process(input):spiceDry.process(input);check(bool(wordDry),"native Mix0 reference runs");
                const auto expected=cabinet.process(*wordDry);
                check(expected.left==zeroMix.left&&expected.right==zeroMix.right,"Cabinet consumes native Mix0 word output");
            } else check(off.left==zeroMix.left && off.right==zeroMix.right,
                  "Cabinet sounds the same with Distortion Off or selected Mix zero");
            differs|=off.left!=input.left || off.right!=input.right;
        }
        check(differs,"Cabinet stays active when Distortion is Off");

        combined.setSettings(mintOnly,120.,true,true);
        combined.reset();
        mint.setSettings(mintOnly,120.,true,true);
        mint.reset();
        for (unsigned frame=0; frame<512; ++frame) {
            const Stereo input{frame==0 ? .1 : 0.,0.};
            const auto bypassed=combined.process(input);
            const auto expected=mint.process(input);
            check(bypassed.left==expected.left && bypassed.right==expected.right,
                  "disabling Cabinet leaves only the selected distortion response");
        }
    }
    }
}

void verifyTIShifterBeforeOldRateReducer() {
    for (double rate : {44100.,48000.}) {
        for (bool useShifter : {false,true}) {
            for (bool useReducer : {false,true}) {
                auto settings=dry();
                settings.expanded=false;
                settings.filterBankType=2;
                settings.filterBankMix=useShifter ? 1. : 0.;
                settings.frequencyShiftHz=10626.63;
                settings.distortionType=9;
                settings.distortionMix=useReducer ? 1. : 0.;
                settings.drive=20.;

                Effects effects;
                effects.prepare(rate);
                const auto tables=distortion_native_fixture::legacyRateTables();check(effects.setTI2LegacyReducerTables(&tables),"old reducer resources bind");
                if(rate!=48000.) {check(!effects.supportsTI2LegacyReducers(settings),"old reducer rate rejection is explicit");continue;}
                effects.setSettings(settings,120.,true,true);
                ExtendedEffects shifter;
                shifter.prepare(rate);
                shifter.setTICarrierFilterBankProfile(true);
                shifter.setSettings(settings,120.);
                ti2::distortion_rate_word::LegacyRuntime reducer;
                reducer.prepare(rate);check(reducer.setTables(&tables),"native old reducer reference binds");reducer.setBase(settings,false);

                for (unsigned i=0; i<4096; ++i) {
                    const Stereo input{.1*std::sin(2*pi*347*i/rate),.07*std::sin(2*pi*587*i/rate)};
                    const auto shifted=useShifter ? shifter.processTIFilterBank(input) : input;
                    const auto expected=reducer.process(shifted);check(bool(expected),"native old reducer Mix graph runs");
                    const auto actual=effects.process(input);
                    check(actual.left==expected->left && actual.right==expected->right,
                          "TI Old Rate Reducer takes the Frequency Shifter output and preserves bypasses");
                }
            }
        }
    }
}
void verifyTICarrierControls() {
    auto settings=dry();
    settings.expanded=false;
    settings.filterBankType=2;
    settings.filterBankMix=1.;
    settings.frequencyShiftHz=144.;
    const auto capture=[](EffectsSettings settings,unsigned legacyMask=0) {
        Effects effects;
        effects.prepare(48000.);
        effects.setTILegacyModules(legacyMask);
        effects.setSettings(settings,120.,true,true);
        std::vector<Stereo> result(16800);
        for(unsigned i=0;i<result.size();++i) {
            const double input=.1*std::cos(2*pi*440*i/48000.);
            result[i]=effects.process({input,input});
        }
        return result;
    };
    const auto component=[](const std::vector<Stereo>& pcm,double hz) {
        double real=0.,imaginary=0.;
        for(unsigned i=4800;i<pcm.size();++i) {
            const double phase=2*pi*hz*i/48000.;
            real+=pcm[i].left*std::cos(phase);
            imaginary+=pcm[i].left*std::sin(phase);
        }
        return std::hypot(real,imaginary);
    };
    settings.filterBankShapeL=-1.;
    const auto down=capture(settings);
    const auto withRoute=capture(settings,Effects::tiLegacyModuleForMatrixDestination(96));
    check(difference(down,withRoute)==0.,"static TI Frequency Shifter works without a target assignment");
    settings.filterBankShapeL=1.;
    const auto up=capture(settings);
    check(component(down,296.)>3.*component(down,584.) && component(up,584.)>3.*component(up,296.),
          "left Shape selects the lower or upper sideband in the recovered carrier profile");
    for(unsigned i=0;i<up.size();++i)
        check(up[i].right==down[i].right,"shifter left Shape leaves the right channel unchanged");

    settings.filterBankType=1;
    settings.filterBankFrequencyHz=20.*std::exp2(10.*94./127.);
    const auto ring=capture(settings);
    check(component(ring,295.43)>100.*component(ring,440.),"static TI Ring uses the A277 carrier");
    settings.filterBankMix=0.;
    const auto mixZero=capture(settings);
    settings.filterBankType=0;
    check(difference(mixZero,capture(settings))==0.,"Ring Mix zero preserves the bypass PCM");
    settings.filterBankType=1;
    settings.filterBankMix=1.;
    settings.filterBankFrequencyHz=20.*std::exp2(10.*64./127.);
    check(difference(mixZero,capture(settings))==0.,"center Ring carrier keeps the native dry level");

    Effects switched;
    switched.prepare(48000.);
    settings.filterBankType=2;
    switched.setSettings(settings,120.,true,true);
    switched.process({.2,-.1});
    settings.filterBankType=1;
    switched.setSettings(settings,120.,true,true);
    switched.process({});
    settings.filterBankType=2;
    switched.setSettings(settings,120.,true,true);
    for(unsigned frame=0;frame<128;++frame) {
        const auto sample=switched.process({});
        check(sample.left==0. && sample.right==0.,"wet Ring and Shifter transitions discard old quadrature history");
    }
}

void verifyTIEqualizerAfterCarrier() {
    for(unsigned type:{1u,2u}) {
        auto settings=dry();
        settings.expanded=false;
        settings.filterBankType=static_cast<uint8_t>(type);
        settings.filterBankMix=1.;
        settings.filterBankFrequencyHz=20.*std::exp2(10.*127./127.);
        settings.frequencyShiftHz=10626.63;
        settings.filterBankShapeL=settings.filterBankShapeR=1.;
        settings.eqHighFrequencyHz=3000.;
        settings.eqHighGainDb=6.;
        Effects full;
        full.prepare(48000.);
        full.setSettings(settings,120.,true,true);
        ExtendedEffects stages;
        stages.prepare(48000.);
        stages.setTICarrierFilterBankProfile(true);
        stages.setTIEqualizerProfile(true);
        stages.setSettings(settings,120.);
        ti2::distortion_classic_word::PrimaryRuntime nativeDry;
        nativeDry.prepare(48000.);nativeDry.setBase(settings,false);
        for(unsigned i=0;i<2048;++i) {
            const Stereo input{.1*std::sin(2*pi*440*i/48000.),.05*std::cos(2*pi*550*i/48000.)};
            const auto distorted=nativeDry.process(stages.processTIFilterBank(input));
            check(bool(distorted),"native dry distortion endpoint after carrier is available");
            const auto expected=stages.processTIEqualizer(*distorted);
            const auto actual=full.process(input);
            check(actual.left==expected.left && actual.right==expected.right,
                  "original EQ receives the output of the Ring and Frequency Shifter inserts");
        }
    }
}

void verifyTIRotaryMix() {
    auto settings=dry();
    settings.expanded=false;
    settings.chorusType=6;
    settings.chorusDepthMs=3.;
    settings.chorusDelayMs=.05+39.95*64./127.;
    const auto capture=[](const EffectsSettings& value) {
        Effects effects;
        effects.prepare(48000.);
        effects.setSettings(value,120.,true,true);
        return render(effects);
    };
    const auto dryBatch=capture(settings);
    settings.chorusMix=1.;
    check(difference(dryBatch,capture(settings))==0.,"Rotary ignores the ordinary Chorus Mix A105");
    settings.chorusSecondaryMix=1.;
    const auto wetBatch=capture(settings);
    check(difference(dryBatch,wetBatch)>1.,"Rotary plays with A104 wet and no modulation assignment");
    settings.chorusMix=0.;
    check(difference(wetBatch,capture(settings))==0.,"wet Rotary still ignores A105");
    const auto micAngle=[](EffectsSettings values) {
        Effects fx;
        fx.prepare(48000.);
        fx.setSettings(values,120.,true,true);
        double side=0.;
        for(unsigned i=0;i<2048;++i) {
            const double signal=.1*std::sin(2*pi*440*i/48000.);
            const auto output=fx.process({signal,signal});
            side+=std::abs(output.left-output.right);
        }
        return side;
    };
    check(micAngle(settings)<1.e-10,"central TI mic angle keeps mono input centered");
    settings.chorusDelayMs=40.;
    check(micAngle(settings)>1.e-3,"moving TI mic angle changes the channel relationship");
}

void verifyTIAnalogBoostResource() {
    std::string data="VIRABQ22";
    const auto append=[&](std::uint32_t word) {
        for(unsigned shift=0;shift<32;shift+=8)data.push_back(char((word>>shift)&255));
    };
    for(std::uint32_t word:{1u,64u,48000u,0u,128u,128u,3u,22u,49152u,196608u,0u,0u,1u,0u})append(word);
    for(unsigned i=0;i<virion::ti2::AnalogBoostTables::count;++i) {
        append(1u<<21);append(0);append(1u<<20);
    }
    auto resource=std::make_shared<ti2::AnalogBoostTables>();
    std::istringstream input(data);
    check(resource->load(input),"valid synthetic Analog Boost resource loads");
    std::istringstream trailing(data+"x");
    check(!resource->load(trailing) && resource->ready(),"invalid resource cannot replace a valid table");
    Effects fx;
    fx.prepare(48000.);
    check(fx.setTI2AnalogBoostResource(resource),"Analog Boost accepts an immutable resource");
    auto settings=dry();
    settings.expanded=false;
    settings.characterType=0;
    settings.characterAmount=1.;
    fx.setSettings(settings,120.,true,true);
    auto sample=fx.process({.5,-.25});
    check(sample.left==.25 && sample.right==-.125,"Analog Boost scales both original input words independently");
    sample=fx.process({0.,0.});
    check(sample.left==.0625 && sample.right==-.03125,"Analog Boost carries the signed output feedback");
    settings.characterAmount=0.;
    fx.setSettings(settings,120.,true,true);
    sample=fx.process({.5,-.25});
    check(sample.left==.5 && sample.right==-.25,"Analog Boost Amount zero bypasses the insert");
    settings.characterAmount=1.;
    fx.setSettings(settings,120.,true,true);
    sample=fx.process({0.,0.});
    check(sample.left==0. && sample.right==0.,"Analog Boost bypass clears history before re-enable");
    fx.prepare(44100.);
    fx.setSettings(settings,120.,true,true);
    sample=fx.process({.5,-.25});
    check(sample.left==.5 && sample.right==-.25,"Analog Boost bypasses a nonqualified DSP rate");
    fx.prepare(48000.);
    fx.setSettings(settings,120.,true,true);
    sample=fx.process({0.,0.});
    check(sample.left==0. && sample.right==0.,"returning to the qualified DSP rate starts with empty history");
}

void verifyTITapeClocks() {
    for (const double rate : {44100.,48000.}) {
        Effects effects;
        effects.prepare(rate);
        auto settings = dry();
        settings.expanded = false;
        settings.delayType = 1;
        settings.delayMode = 1;
        settings.delayFeedback = 0.;
        settings.tapeLeftClock = 4;
        settings.tapeRightClock = 2;
        const auto measure = [&](const EffectsSettings& state, double tempo) {
            effects.reset();
            effects.setSettings(state,tempo,true,true);
            const auto end = static_cast<unsigned>(rate);
            std::array<unsigned,2> first{end,end};
            for (unsigned frame = 0; frame < end; ++frame) {
                const double impulse = frame == 0 ? .1 : 0.;
                const auto output = effects.process({impulse,impulse});
                if (first[0] == end && std::abs(output.left) > .001) first[0] = frame;
                if (first[1] == end && std::abs(output.right) > .001) first[1] = frame;
            }
            return first;
        };
        check(measure(settings,120.) == std::array<unsigned,2>{0,0},
              "Tape Clocked Send Off passes the dry sample immediately");
        settings.delayMix = 1.;
        for (const double tempo : {90.,120.}) {
            const auto beat = static_cast<unsigned>(std::llround(60.*rate/tempo));
            // At 48 kHz and 90 BPM the original Q7 targets are just below
            // 32,000 and 16,000; the interpolator reaches those preceding frames.
            const unsigned early=rate==48000.&&tempo==90.?1u:0u;
            const std::array<unsigned,2> expected{beat-early,beat/2-early};
            check(measure(settings,tempo) == expected,
                  "TI Tape Clocked reads its independently stored stereo times");
            auto shared = settings;
            shared.delaySync = true;
            shared.delayBeats = 2.;
            check(measure(shared,tempo) == expected,
                  "a saved common clock does not override the two Tape clocks");
            std::swap(shared.tapeLeftClock,shared.tapeRightClock);
            check(measure(shared,tempo) == std::array<unsigned,2>{expected[1],expected[0]},
                  "swapping the Tape clocks swaps the first stereo echoes");
        }
    }
}
void verifyRecoveredTapeClockTargets() {
    constexpr double rate=48000.;
    constexpr double capped=8388607./(128.*rate);
    auto settings=dry();
    settings.expanded=false;
    settings.delayType=1;
    settings.delayMode=1;
    settings.delayMix=1.;
    settings.delayFeedback=0.;
    settings.delayModDepthMs=0.;
    settings.tapeLeftClock=4;
    settings.tapeRightClock=8;
    auto extended=std::make_unique<ExtendedEffects>();
    extended->prepare(rate);
    extended->setSettings(settings,63.);
    const auto portable=extended->preparedDelayTimes();
    check(portable==std::array<double,2>{60./63.,120./63.},"native-authored Clocked targets retain existing timing");
    extended->setTITapeClockProfile(true);
    extended->setSettings(settings,63.);
    check(extended->preparedDelayTimes()==std::array<double,2>{45714.375/rate,capped},"original clock profile refreshes both targets");
    extended->setSettings(settings,120.);
    check(extended->preparedDelayTimes()==std::array<double,2>{.5,1.},"tempo change reads the new clock word");
    extended->setSettings(settings,63.5);
    check(extended->preparedDelayTimes()==std::array<double,2>{5805396./(128.*rate),capped},
          "fractional tempo uses the original Q16 receiver and stereo Q7 targets");
    extended->setSettings(settings,63.);
    extended->setTITapeClockProfile(false);
    extended->setSettings(settings,63.);
    check(extended->preparedDelayTimes()==portable,"profile transition refreshes cached targets");
    extended->setTITapeClockProfile(true);
    extended->setSettings(settings,63.);
    extended->prepare(44100.);
    extended->setSettings(settings,63.);
    check(extended->preparedDelayTimes()==std::array<double,2>{42000.1875/44100.,8388607./(128.*44100.)},
          "44.1 kHz uses the original tempo word for that rate");
    extended->prepare(96000.);
    extended->setSettings(settings,63.);
    check(extended->preparedDelayTimes()==portable,"unsupported rate retains portable targets");

    struct ClockCase { double sampleRate,tempo;unsigned firstLeft; };
    constexpr ClockCase cases[]{{44100.,63.,42000},{48000.,63.,45714},
                                {44100.,63.5,41669},{48000.,63.5,45354}};
    for(bool routed:{false,true}) for(const auto& clock:cases) {
        auto effects=std::make_unique<Effects>();
        effects->prepare(clock.sampleRate);
        if(routed)effects->setTILegacyModules(Effects::tiLegacyModuleForMatrixDestination(70));
        effects->setSettings(settings,clock.tempo,true,true);
        std::array<unsigned,2> first{0,0};
        for(unsigned frame=0;frame<70000;++frame) {
            const double impulse=frame==0?.2:0.;
            const auto output=effects->process({impulse,impulse});
            if(!frame)check(std::abs(output.left)<1e-6 && std::abs(output.right)<1e-6,
                            "fully wet Clocked path limits initial dry return to the fixed-point floor");
            if(!first[0]&&std::abs(output.left)>1e-6)first[0]=frame;
            if(!first[1]&&std::abs(output.right)>1e-6)first[1]=frame;
        }
        check(first==std::array<unsigned,2>{clock.firstLeft,65535},
              "ordinary and routed Clocked playback consume recovered integer and fractional stereo targets");
    }
}
void verifyRecoveredFreeTapeTargets() {
    const double authored=.6936*(64./127.);
    for(double rate:{44100.,48000.}) for(unsigned type:{2u,3u}) for(bool routed:{false,true}) {
        auto settings=dry();
        settings.expanded=false;
        settings.delayType=type;
        settings.delayMix=1.;
        settings.delayFeedback=0.;
        settings.delaySeconds=authored;
        settings.delayModDepthMs=0.;
        settings.tapeRatio=0;
        const auto measure=[&](const EffectsSettings& source,double timeModulation) {
            auto effect=std::make_unique<Effects>();
            effect->prepare(rate);
            if(routed)effect->setTILegacyModules(Effects::tiLegacyModuleForMatrixDestination(70));
            std::array<double,128> offsets{};offsets[68]=timeModulation;
            effect->setTIMatrixModulation(offsets);
            effect->setSettings(source,120.,true,true);
            std::array<unsigned,2> first{};
            for(unsigned frame=0;frame<24000;++frame) {
                const double impulse=frame==0?.2:0.;
                const auto output=effect->process({impulse,impulse});
                if(!first[0]&&std::abs(output.left)>1e-6)first[0]=frame;
                if(!first[1]&&std::abs(output.right)>1e-6)first[1]=frame;
            }
            return first;
        };
        const std::array<unsigned,2> expected=rate==48000.
            ? std::array<unsigned,2>{4194,16776} : std::array<unsigned,2>{3853,15413};
        check(measure(settings,0.)==expected,"static Tape Free and Doppler read both original targets on first activation");
        auto synced=settings;
        synced.delaySync=true;synced.delayBeats=2.;
        check(measure(synced,0.)==expected,"stored Classic clock leaves Tape Free/Doppler timing unchanged");
        const auto tiny=measure(settings,.00001);
        for(unsigned channel=0;channel<2;++channel)
            check(tiny[channel]&&std::abs(int(tiny[channel])-int(expected[channel]))<=1,
                  "a tiny live Time offset moves neither Tape tap by more than one sample");
        const auto modulated=measure(settings,.125);
        check(modulated[0]>expected[0]&&modulated[1]>expected[1]&&
              std::abs(4*int(modulated[0])-int(modulated[1]))<=4,
              "Time modulation moves both Tape taps without losing the authored 1:4 ratio");
        check(measure(synced,.125)==modulated,"the Classic clock does not disable Tape Time modulation");
    }
    namespace tape=ti2::tape_delay;
    auto time=tape::FreeTimeControl::prepare(.001,0,48000.);
    check(time.has_value(),"Tape Time admits the raw-zero host carrier");
    const auto minimum=time->targets(.001);
    check(minimum==std::array<double,2>{196./48000.,196./48000.},"Tape enforces its minimum after scaling both taps");
    const auto capped=time->targets(1.);
    check(capped==std::array<double,2>{8176./48000.,32704./48000.},"Tape caps long Time before applying the stereo ratio");
    check(!tape::FreeTimeControl::prepare(authored,0,96000.),"unverified rates retain their existing timing");
}
void verifyTIClassicClock17() {
    for (const double rate : {44100.,48000.}) {
        Effects effects;
        effects.prepare(rate);
        auto settings=dry();
        settings.expanded=false;
        settings.delayType=0;
        settings.delayMode=2;
        settings.delaySync=true;
        settings.delayBeats=4.;
        settings.delayFeedback=0.;
        settings.delayMix=1.;
        const auto firstReturn=[&](double tempo) {
            effects.reset();
            effects.setSettings(settings,tempo,true,true);
            const auto end=static_cast<unsigned>(rate);
            std::array<unsigned,2> first{end,end};
            for (unsigned frame=0;frame<end;++frame) {
                const auto input=frame==0?.125:0.;
                const auto wet=effects.process({input,input});
                if (first[0]==end && std::abs(wet.left)>.0005)first[0]=frame;
                if (first[1]==end && std::abs(wet.right)>.0005)first[1]=frame;
                if (first[0]!=end && first[1]!=end)break;
            }
            return first;
        };
        const auto expected=std::array<unsigned,2>{static_cast<unsigned>(rate/2),static_cast<unsigned>(rate/4)};
        check(firstReturn(120.)==expected,"TI Classic Clock 17 folds before applying stereo ratios");
        settings.delaySeconds=.2;
        check(firstReturn(120.)==expected,"TI Classic Clock 17 ignores the free Time control");
        const auto late=firstReturn(177.);
        if (rate==44100.) {
            check(late[0]>29896 && late[0]<29901 && late[1]>14946 && late[1]<14953,
                  "44.1 kHz Clock 17 retains the longer period at the boundary");
        } else {
            check(late[0]>16268 && late[0]<16274 && late[1]>8133 && late[1]<8139,
                  "48 kHz Clock 17 reaches the next fold at the same tempo");
        }
        settings.delayMix=0.;
        check(firstReturn(120.)==std::array<unsigned,2>{0,0},"Clock 17 keeps exact dry bypass");
    }
}
void verifyTIVariSlope() {
    Effects fx, reference;
    fx.prepare(48000);
    reference.prepare(48000);
    auto settings=dry();
    settings.expanded=false;
    settings.filterBankType=ti2::bpVariSlopeType;
    settings.filterBankFrequencyHz=20.*std::exp2(10.*44./127.);
    settings.filterBankMix=0;
    auto off=settings;
    off.filterBankEnabled=false;
    const auto capture=[&](const EffectsSettings& state) {
        fx.reset();
        fx.setSettings(state,120,true,true);
        return render(fx,4096);
    };
    const auto wet=capture(settings);
    const auto bypassed=capture(off);
    check(difference(wet,bypassed)>.1,"TI BP VariSlope applies without a modulation assignment at stored Mix zero");
    settings.filterBankMix=1;
    check(difference(wet,capture(settings))==0,"the stored TI BP VariSlope Mix byte is inactive");
    for(const auto control:{&EffectsSettings::filterBankShapeL,&EffectsSettings::filterBankSlope}) {
        auto edited=settings;
        edited.*control=0;
        auto other=edited;
        other.*control=1;
        const auto lower=capture(edited);
        check(difference(lower,capture(other))>.1,"both Poles and Slope change BP VariSlope");
    }
    fx.reset();
    fx.setSettings(settings,120,true,true);
    for(unsigned i=0;i<1024;++i) {
        const auto output=fx.process({.15,0});
        check(output.right==0,"BP VariSlope keeps separate stereo history");
    }
    // An off/on sequence can occur between two audio renders.
    fx.setSettings(off,120,true,true);
    fx.setSettings(settings,120,true,true);
    for(unsigned i=0;i<256;++i) {
        const auto output=fx.process({0,0});
        check(output.left==0 && output.right==0,"BP VariSlope bypass clears each integrator");
    }
    fx.reset();
    reference.setSettings(settings,120,true,true);
    fx.setTILegacyModules(Effects::tiLegacyModuleForMatrixDestination(96));
    const auto normal=render(reference,4096);
    check(difference(normal,render(fx,4096))==0,"neutral route admission leaves TI BP VariSlope unchanged");
    std::array<double,128> slopeOffset{};
    slopeOffset[81]=-.5;
    fx.setTIMatrixModulation(slopeOffset);
    check(difference(render(reference,4096),render(fx,4096))>.1,
          "Slope-only modulation updates the BP VariSlope coefficients");

    auto comb=settings;
    comb.filterBankType=4;
    fx.reset();
    fx.setSettings(comb,120,true,true);
    fx.process({.25,-.125});
    fx.setSettings(settings,120,true,true);
    fx.setSettings(comb,120,true,true);
    for(unsigned i=0;i<4800;++i) {
        const auto output=fx.process({0,0});
        check(output.left==0 && output.right==0,"switching through BP VariSlope discards the old comb tail");
    }

    for(double rate:{8000.,44100.,48000.,192000.}) {
        fx.prepare(rate);
        fx.setTILegacyModules(Effects::tiLegacyModuleForMatrixDestination(96));
        settings.filterBankResonanceQ=20;
        fx.setSettings(settings,120,true,true);
        std::array<double,128> offsets{};
        allocation_probe::allocations=0;
        allocation_probe::trackAllocations=true;
        for(unsigned i=0;i<8192;++i) {
            if(i%16==0) {
                offsets[96]=(i/16)%2==0?.45:-.45;
                offsets[81]=(i/16)%2==0?.5:-.5;
                fx.setTIMatrixModulation(offsets);
            }
            const auto output=fx.process({.05*std::sin(2*pi*347*i/rate),0});
            check(std::isfinite(output.left)&&std::abs(output.left)<2.&&output.right==0,
                  "rapid resonant BP VariSlope modulation remains bounded and channel-local");
        }
        allocation_probe::trackAllocations=false;
        check(allocation_probe::allocations==0,"BP VariSlope and coefficient updates allocate nothing");
        fx.setTIMatrixModulation({});
        double peak=0;
        for(unsigned i=0;i<8192;++i) {
            const auto output=fx.process({.01*std::sin(2*pi*347*i/rate),0});
            if(i>=4096)peak=std::max(peak,std::abs(output.left));
        }
        check(peak>1e-4&&peak<.5,"BP VariSlope continues responding after fast coefficient changes");
    }
}
double response(double hz,double low,double high){
    Effects fx;fx.prepare(48000);auto s=dry();s.eqLowGainDb=low;s.eqHighGainDb=high;fx.setSettings(s);
    double power=0;for(unsigned i=0;i<24000;++i){auto v=fx.process({.1*std::sin(2*pi*hz*i/48000),0});if(i>=12000)power+=v.left*v.left;}
    return std::sqrt(power/12000/.005);
}
void verifyLegacyTIDistortion() {
    Effects fx, dryReference;
    fx.prepare(48000);
    check(!fx.ti2ResearchModels(),"imported distortion is tested with the broad research profile off");
    dryReference.prepare(48000);
    const auto nativeTables=distortion_native_fixture::commonTables();
    check(fx.setTI2CommonDistortionTables(&nativeTables)&&dryReference.setTI2CommonDistortionTables(&nativeTables),"modern distortion resource binds");
    const auto reducerTables=distortion_native_fixture::modernTables();
    check(fx.setTI2ModernReducerTables(&reducerTables)&&dryReference.setTI2ModernReducerTables(&reducerTables),"modern reducer resources bind");
    const auto spiceTables=distortion_native_fixture::spiceTables();check(fx.setTI2SpiceDistortionTables(&spiceTables)&&dryReference.setTI2SpiceDistortionTables(&spiceTables),"native spice resources bind");
    const auto legacyTables=distortion_native_fixture::legacyRateTables();check(fx.setTI2LegacyReducerTables(&legacyTables)&&dryReference.setTI2LegacyReducerTables(&legacyTables),"legacy reducer resources bind");
    const auto legacyCommonTables=distortion_native_fixture::legacyCommonTables();check(fx.setTI2LegacyCommonDistortionTables(&legacyCommonTables)&&dryReference.setTI2LegacyCommonDistortionTables(&legacyCommonTables),"Digital/Rectifier resources bind");
    const auto primaryTables=distortion_native_fixture::primaryTables();check(fx.setTI2PrimaryDistortionTables(&primaryTables)&&dryReference.setTI2PrimaryDistortionTables(&primaryTables),"Soft/Medium resources bind");
    const auto atlas=distortion_native_fixture::waveAtlas();check(fx.setTI2WaveShaperTables(atlas)&&dryReference.setTI2WaveShaperTables(atlas),"Wave Shaper decoded atlas binds");
    auto settings = dry();
    settings.expanded = false;
    settings.distortionType = 11;
    settings.distortionHighCutHz = 20.0;
    settings.drive = 1.0 + 19.0 * (64.0 / 127.0);
    fx.setSettings(settings,120,true,true);
    dryReference.setSettings(settings,120,true);
    check(difference(render(fx),render(dryReference))==0,
          "imported distortion maintains exact dry audio at zero Mix");

    settings.distortionMix = 1.0;
    fx.reset();
    settings.distortionType = 11;
    fx.setSettings(settings,120,true,true);
    for (unsigned i = 0; i < 3000; ++i) fx.process({.125,0.0});
    const auto high = fx.process({.125,0.0});
    check(std::abs(high.left)<1e-12 && high.right==0.0,
          "imported High Pass rejects DC without coupling stereo channels");
    settings.distortionType = 10;
    fx.setSettings(settings,120,true,true);
    for (unsigned i = 0; i < 3000; ++i) fx.process({.125,0.0});
    const auto low = fx.process({.125,0.0});
    check(std::abs(low.left-.125)<1e-12 && low.right==0.0,
          "imported Low Pass retains DC without coupling stereo channels");

    settings.distortionType = 9;
    settings.drive = 1.0;
    settings.distortionMix = 64.0 / 127.0;
    fx.setSettings(settings,120,true,true);
    fx.reset();
    ti2::distortion_rate_word::LegacyRuntime reference;reference.prepare(48000);
    check(reference.setTables(&legacyTables),"old reducer half-Mix reference binds");reference.setBase(settings,false);
    Stereo observed{};auto bus=[&](Stereo frame){observed=frame;return frame;};
    for(const Stereo input:{Stereo{.25,-.125},Stereo{-.125,.25}}) {
        const auto expected=reference.process(input);check(bool(expected),"old reducer reference runs");fx.process(input,bus);
        check(observed.left==expected->left&&observed.right==expected->right,
              "Old Rate Reducer consumes original ramps and independent previous stereo samples before high pass");
    }
    fx.reset();reference.reset();const auto resetExpected=reference.process({0,0});fx.process({0,0},bus);
    check(resetExpected&&observed.left==resetExpected->left&&observed.right==resetExpected->right,
          "effect reset clears the native reducer history");

    constexpr std::array selectors{1u,2u,3u,4u,5u,7u,8u,9u,10u,11u,12u,13u,14u,15u,16u,17u,18u,19u,20u,21u,22u,23u,24u,25u};
    for (const auto type : selectors) {
        settings.distortionType = static_cast<std::uint8_t>(type);
        settings.distortionMix = 1.0;
        settings.drive = 20.0;
        fx.reset();
        fx.setSettings(settings,120,true,true);
        const auto wet = render(fx,1024);
        fx.reset();
        check(difference(wet,render(fx,1024))==0,
              "TI distortion selector reset reproduces its response exactly");
        dryReference.setSettings(settings,120,true);
        dryReference.reset();
        const auto portableDifference=difference(wet,render(dryReference,1024));
        check(portableDifference==0.,"authored and imported selectors use the same processor");
    }
    // Isolate the distortion stage. Other effects may still give the two
    // topologies different inputs or consume the result at different points.
    for (const auto type : selectors) {
        settings.distortionType=static_cast<std::uint8_t>(type);
        settings.distortionMix=.72;
        settings.drive=7.;
        for(bool imported:{false,true}) {
            settings.expanded=false;
            fx.setSettings(settings,120,true,imported);fx.reset();
            settings.expanded=true;
            dryReference.setSettings(settings,120,true,imported);dryReference.reset();
            auto expected=render(fx);
            // Expanded retains its separate final output floor and bounds.
            const auto expandedOutput=[](double x){return std::abs(x)>=1e-20?std::clamp(x,-32.,32.):0.;};
            for(auto& frame:expected)frame={expandedOutput(frame.left),expandedOutput(frame.right)};
            const auto differenceInOutput=difference(expected,render(dryReference));
            if(differenceInOutput!=0.)std::cerr<<"Selector "<<type<<", imported="<<imported
                <<", absolute difference="<<differenceInOutput<<'\n';
            check(differenceInOutput==0,
                  "Expanded Effects uses the same TI distortion transfer and wet/dry blend");
        }
    }
    settings.distortionType=15;
    settings.expanded=false;
    fx.setSettings(settings,120,true,true);fx.reset();
    const auto existingFold=render(fx);
    settings.expanded=true;
    fx.setSettings(settings,120,true,true);fx.reset();
    check(difference(existingFold,render(fx))<1e-12,
          "native imported Sine Fold agrees in both profiles");
    settings.expanded=true;settings.distortionType=9;settings.distortionMix=1.;settings.drive=1.;
    fx.setSettings(settings,120,true,false);fx.reset();
    (void)fx.process({.25,-.125});
    settings.distortionEnabled=false;
    fx.setSettings(settings,120,true,false);
    const auto bypassed=fx.process({-.125,.25});
    check(bypassed.left==-.125 && bypassed.right==.25,"Expanded bypass passes the dry sample");
    settings.distortionEnabled=true;
    fx.setSettings(settings,120,true,false);
    const auto resumed=fx.process({.125,.25});
    check(resumed.left==0. && resumed.right==0.,"Expanded bypass clears the shared reducer history");
}
void verifyNoLegacyCommonDistortion() {
    ti2::LegacyDistortion legacy;legacy.prepare(48000);
    for(unsigned selector=12;selector<=17;++selector) {
        legacy.configure(selector,20.);
        check(!legacy.enabled(),"legacy processor has no Wide/Bounce/Fold substitute");
    }
}

void verifySpiceNativeGraphs() {
    namespace spice=ti2::distortion_spice_word;
    const auto tables=distortion_native_fixture::spiceTables();
    for(unsigned selector=20;selector<=25;++selector) {
        Effects actual;actual.prepare(48000);check(actual.setTI2SpiceDistortionTables(&tables),"native spice graph resource binds");
        auto settings=dry();settings.expanded=false;settings.characterEnabled=false;
        settings.distortionType=std::uint8_t(selector);settings.distortionMix=1.;settings.drive=1.;
        settings.distortionTone=0.;settings.distortionHighCutHz=20.;actual.setSettings(settings,120,true,true);
        spice::Runtime controls;controls.prepare(48000);check(controls.setTables(&tables),"native spice controls bind");controls.setBase(settings,false);
        spice::Graph reference;check(reference.construct(selector),"spice graph constructs");
        for(unsigned vector=0;vector<64;++vector) {
            spice::Audio input{};std::array<Stereo,64> samples{};
            for(unsigned i=0;i<64;++i) {
                samples[i]={.1*std::sin(2*pi*130.8*(vector*64+i)/48000.),0};
                input[0][i]=ti2::analog_boost_word::Runtime::busWord(samples[i].left);
            }
            check(reference.processOriginal(tables.transfer,tables.controls,controls.visit(),input),"original spice graph runs at zero Drive");
            for(unsigned i=0;i<64;++i) {
                const auto output=actual.process(samples[i]);
                check(output.left==input[0][i]/8388608.&&output.right==input[1][i]/8388608.,
                      "zero Drive spice uses its original filters and transfer rather than a dry shortcut");
            }
        }
        actual.reset();const auto silent=actual.process({0,0});
        check(silent.left==0&&silent.right==0,"native spice reset clears all histories");
    }
}

void verifyZeroDriveReducers() {
    const auto tables=distortion_native_fixture::modernTables();
    for(double rate:{44100.,48000.,96000.})for(unsigned type:{18u,19u})for(double mix:{.2,1.}) {
        auto settings=dry();settings.expanded=false;settings.distortionType=type;
        settings.distortionMix=mix;settings.drive=1.;settings.distortionHighCutHz=300.;
        Effects imported,authored;imported.prepare(rate);authored.prepare(rate);
        check(imported.setTI2ModernReducerTables(&tables)&&authored.setTI2ModernReducerTables(&tables),"reducer resources bind");
        if(rate!=48000.) {check(!imported.supportsTI2ModernReducers(settings),"reducer rejects unsupported Engine rate");continue;}
        imported.setSettings(settings,120.,true,true);authored.setSettings(settings,120.,true,false);
        ti2::distortion_rate_word::ModernRuntime reference;reference.prepare(rate);
        check(reference.setTables(&tables),"reducer word reference binds");reference.setBase(settings,false);
        for(unsigned i=0;i<4096;++i) {
            const Stereo input{1.2*std::sin(2*pi*117*i/rate),-.6*std::sin(2*pi*499*i/rate)};
            const auto actual=imported.process(input),native=authored.process(input);const auto expected=reference.process(input);
            check(expected&&actual.left==expected->left&&actual.right==expected->right&&actual.left==native.left&&actual.right==native.right,
                  "zero Drive reducers visit the original signed-word Mix graph");
        }
    }
}

void verifyOriginalBitReducer() {
    const auto tables=distortion_native_fixture::modernTables();
    for(double rate:{44100.,48000.,96000.}) {
        ti2::LegacyDistortion removed;removed.prepare(rate);removed.configure(19,20.,true,0.,0.,127.);
        check(!removed.enabled(),"no legacy Bit Reducer substitute remains");
        std::array<ti2::distortion_rate_word::ModernRuntime,3> effects;
        for(unsigned i=0;i<effects.size();++i) {
            effects[i].prepare(rate);check(effects[i].setTables(&tables),"Bit Reducer tables bind");
            auto settings=dry();settings.distortionType=19;settings.distortionMix=1.;settings.drive=20.;
            settings.distortionHighCutHz=i==0?20.:i==1?500.:20000.;effects[i].setBase(settings,false);
            check(effects[i].supports(settings,false)==(rate==48000.),"Bit Reducer rate admission");
        }
        if(rate!=48000.)continue;
        for(unsigned i=0;i<4096;++i) {
            const Stereo input{.12*std::sin(2*pi*173*i/rate),-.07*std::cos(2*pi*349*i/rate)};
            const auto a=effects[0].process(input),b=effects[1].process(input),c=effects[2].process(input);
            check(a&&b&&c&&a->left==b->left&&a->right==b->right&&a->left==c->left&&a->right==c->right,
                  "native Bit Reducer ignores High Cut");
        }
    }
}

void verifyNeutralZeroDriveFolds() {
    const auto tables=distortion_native_fixture::commonTables();
    for(const double rate:{44100.,48000.,96000.})for(const auto type:{14u,15u,17u})
    for(const double mix:{.2,.76,1.}) {
        auto settings=dry();settings.expanded=false;settings.distortionType=type;
        settings.distortionMix=mix;settings.drive=1.;settings.distortionHighCutHz=20.;
        settings.distortionTreble=settings.distortionTone=0.;
        Effects imported,authored;imported.prepare(rate);authored.prepare(rate);
        check(imported.setTI2CommonDistortionTables(&tables)&&authored.setTI2CommonDistortionTables(&tables),"fold resources bind");
        if(rate!=48000.) {check(!imported.supportsTI2CommonDistortion(settings),"fold rejects unqualified rate");continue;}
        imported.setSettings(settings,120.,true,true);authored.setSettings(settings,120.,true,false);
        ti2::distortion_classic_word::CommonRuntime reference;reference.prepare(rate);
        check(reference.setTables(&tables),"fold word reference binds");reference.setBase(settings,false);
        for(unsigned i=0;i<4096;++i) {
            const Stereo input{1.2*std::sin(2*pi*117*i/rate),-.6*std::sin(2*pi*499*i/rate)};
            const auto actual=imported.process(input),native=authored.process(input);const auto expected=reference.process(input);
            check(expected&&actual.left==expected->left&&actual.right==expected->right,"zero Drive Fold follows the original Mix graph at the signed-word boundary");
            check(actual.left==native.left&&actual.right==native.right,"authored and imported Fold share native word processing");
        }
        for(const bool colored:{false,true}) {
            auto outside=settings;outside.drive=colored?1.:5.;outside.distortionHighCutHz=colored?500.:20.;
            imported.setSettings(outside,120.,true,true);imported.reset();
            authored.setSettings(outside,120.,true,false);authored.reset();
            reference.setBase(outside,false);reference.reset();
            for(unsigned i=0;i<512;++i) {
                const Stereo input{.2*std::sin(2*pi*173*i/rate),0.};
                const auto a=imported.process(input),b=authored.process(input);const auto expected=reference.process(input);
                check(expected&&a.left==expected->left&&a.right==expected->right&&a.left==b.left&&a.right==b.right,"driven and colored Fold never reach a generic fallback");
            }
        }
    }
}

void verifyOriginalRateReducerClock() {
    const auto tables=distortion_native_fixture::modernTables();
    for(unsigned quality:{0u,64u,127u})for(unsigned rawDrive:{64u,127u}) {
        std::array<ti2::distortion_rate_word::ModernRuntime,3> effects;
        for(unsigned i=0;i<effects.size();++i) {
            effects[i].prepare(48000);check(effects[i].setTables(&tables),"Rate Reducer tables bind");
            auto settings=dry();settings.distortionType=18;settings.drive=1.+19.*rawDrive/127.;settings.distortionMix=1.;
            settings.ti2DistortionQualityValid=true;settings.ti2DistortionQualityRaw=std::uint8_t(quality);
            settings.distortionHighCutHz=i==0?20.:i==1?500.:20000.;effects[i].setBase(settings,false);
        }
        auto prerollReference=effects[1];
        for(unsigned i=0;i<65536;++i) {
            const auto a=effects[1].process({0,0}),b=prerollReference.process({0,0});
            check(a&&b&&a->left==0&&a->right==0&&a->left==b->left&&a->right==b->right,"silent vectors visit the original reducer state");
        }
        bool audible=false;
        for(unsigned i=0;i<8192;++i) {
            const Stereo input{.07+.04*std::sin(2*pi*173*i/48000.),0};
            const auto a=effects[0].process(input),b=effects[1].process(input),c=effects[2].process(input),d=prerollReference.process(input);
            check(a&&b&&c&&d&&a->left==c->left&&a->right==c->right&&b->left==d->left&&b->right==d->right,
                  "Rate Reducer ignores High Cut and preserves its actual preroll history");
            check(a->right==0&&std::abs(a->left)<=.111,"Rate Reducer preserves a silent channel and bounded held samples");audible|=a->left!=0;
        }
        check(audible,"Rate Reducer captures input");
        effects[0].reset();
        for(unsigned i=0;i<4096;++i) {
            const auto output=effects[0].process({std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()});
            check(output&&output->left==0&&output->right==0,"reset clears reducer history; bus conversion contains nonfinite inputs");
        }
    }
}

void verifyOverdriveOutputHighpassOrder() {
    for(unsigned type:{13u,18u,19u,20u,21u,22u,23u,24u,25u}) {
        auto settings=dry();settings.expanded=false;settings.distortionType=type;
        settings.distortionMix=1.;settings.distortionHighCutHz=20.;settings.drive=12.;
        settings.ti2DistortionQualityValid=true;settings.ti2DistortionQualityRaw=127;
        Effects chain;chain.prepare(48000);
        const auto commonTables=distortion_native_fixture::commonTables();const auto reducerTables=distortion_native_fixture::modernTables();const auto spiceTables=distortion_native_fixture::spiceTables();
        check(chain.setTI2CommonDistortionTables(&commonTables)&&chain.setTI2ModernReducerTables(&reducerTables)&&chain.setTI2SpiceDistortionTables(&spiceTables),"native distortion order resources bind");chain.setSettings(settings,120.,true,true);
        ti2::distortion_classic_word::CommonRuntime common;common.prepare(48000);check(common.setTables(&commonTables),"common order reference binds");common.setBase(settings,false);
        ti2::distortion_rate_word::ModernRuntime reducer;reducer.prepare(48000);check(reducer.setTables(&reducerTables),"reducer order reference binds");reducer.setBase(settings,false);
        ti2::distortion_spice_word::Runtime spice;spice.prepare(48000);check(spice.setTables(&spiceTables),"spice order reference binds");spice.setBase(settings,false);
        const auto bus=[](Stereo v){return Stereo{.5*v.left,.75*v.right};};
        for(unsigned i=0;i<4096;++i) {
            const Stereo input{.3*std::sin(2*pi*173*i/48000.),0.};
            const auto shaped=type==13?common.process(input):(type==18||type==19)?reducer.process(input):spice.process(input);
            check(bool(shaped),"native order reference runs");const auto expected=bus(*shaped);const auto actual=chain.process(input,bus);
            check(actual.left==expected.left&&actual.right==expected.right,"native distortion and Mix precede the part output-highpass callback");
        }
        common.reset();reducer.reset();spice.reset();
        const auto silent=type==13?common.process({0,0}):(type==18||type==19)?reducer.process({0,0}):spice.process({0,0});
        check(silent&&silent->left==0&&silent->right==0,"native distortion reset clears all histories");
    }
}

void verifyDeferredDistortionPatchVolume() {
    constexpr std::size_t frames=256;
    auto direct=std::make_unique<Engine>();
    auto bank=std::make_unique<Engine>();
    auto quiet=std::make_unique<Engine>();
    const auto commonTables=distortion_native_fixture::commonTables();
    const auto reducerTables=distortion_native_fixture::modernTables();
    for(auto* engine:{direct.get(),bank.get(),quiet.get()}) {
        check(engine->setTI2CommonDistortionTables(&commonTables),"deferred native distortion resources bind");
        const auto primaryTables=distortion_native_fixture::primaryTables();check(engine->setTI2PrimaryDistortionTables(&primaryTables),"deferred native Soft/Medium resources bind");
        check(engine->setTI2FilterTables(distortion_native_fixture::waveEngineAtlas()),"deferred native Wave Shaper atlas binds");
        check(engine->setTI2ModernReducerTables(&reducerTables),"deferred native reducer resources bind");
        const auto spiceTables=distortion_native_fixture::spiceTables();check(engine->setTI2SpiceDistortionTables(&spiceTables),"deferred native spice resources bind");
    }
    std::array<float,frames> left{},right{},bankLeft{},bankRight{},quietLeft{},quietRight{};
    std::array<Stereo,frames> signal{};
    std::array<double,frames> patchVolumes{};
    for (const auto type : {1u,2u,3u,4u,6u,13u,16u,18u,19u,20u,21u,22u,23u,24u,25u}) {
        for (auto* engine : {direct.get(),bank.get(),quiet.get()}) {
            engine->panic();
            Patch patch;
            patch.effects=dry();
            patch.effects.expanded=false;
            patch.effects.distortionType=static_cast<std::uint8_t>(type);
            patch.effects.ti2DistortionQualityValid=true;patch.effects.ti2DistortionQualityRaw=127;
            patch.effects.distortionMix=.8;
            patch.effects.distortionHighCutHz=5500;
            patch.effects.drive=12;
            patch.tiModulation.enabled=true;
            patch.gain=engine==quiet.get() ? 0.0 : virusPatchVolume(123);
            check(engine->setPatch(patch),"prepare the imported insert test patch");
            engine->prepare(48000);
            engine->noteOn(60,127);
            check(engine->effectsUseDeferredPatchVolume(),"supported insert defers Patch Volume");
        }
        for (unsigned span=0;span<16;++span) {
            direct->render(left.data(),right.data(),frames);
            bank->renderVoiceBank(signal.data(),frames,nullptr,false,false,bank->effectsUseDeferredPatchVolume(),patchVolumes.data());
            bank->renderEffectsBus(signal.data(),bankLeft.data(),bankRight.data(),frames,nullptr,0,patchVolumes.data());
            quiet->render(quietLeft.data(),quietRight.data(),frames);
            check(left==bankLeft && right==bankRight,
                  "serial and banked rendering apply the same Patch Volume after distortion");
            for (std::size_t i=0;i<frames;++i)
                check(quietLeft[i]==0.0f && quietRight[i]==0.0f,"Patch Volume zero mutes both channels");

            if (span==3 || span==7) {
                auto patch=direct->patch();
                patch.gain=span==3 ? .12 : 0.0;
                direct->setPatch(patch);
                bank->setPatch(patch);
            }
        }
    }
}

void verifyBitReducerMixRouting() {
    auto engine=std::make_unique<Engine>();
    const auto reducerTables=distortion_native_fixture::modernTables();check(engine->setTI2ModernReducerTables(&reducerTables),"routing reducer resources bind");
    Patch patch;
    patch.effects=dry();
    patch.effects.expanded=false;
    patch.effects.distortionType=19;
    patch.effects.distortionMix=0.;
    patch.tiModulation.enabled=true;
    auto& slot=patch.tiModulation.slots[0];
    slot.source=13;
    slot.destinations[0]=102;
    slot.amounts[0]=8;
    const auto checkRouting=[&](bool deferred) {
        check(engine->setPatch(patch),"prepare Bit Reducer Mix routing");
        engine->prepare(48000);
        check(engine->hasSharedEffectModulation(),"keep imported FX route active");
        check(engine->effectsUseDeferredPatchVolume()==deferred,"native reducer Mix0 still precedes Patch Volume; software bypass does not");
    };
    checkRouting(true);
    slot.destinations[0]=127;
    checkRouting(true);
    patch.effects.distortionEnabled=false;
    checkRouting(false);
    patch.effects.distortionEnabled=true;
    slot.destinations[0]=102;
    patch.effects.distortionMix=.5;
    checkRouting(true);
}

void verifyTIMatrixEffects() {
    for (const bool expanded : {false, true}) {
        Effects base, modulated;
        base.prepare(48000);
        modulated.prepare(48000);
        auto settings = dry();
        settings.expanded = expanded;
        settings.delaySeconds = .03;
        settings.delayFeedback = 0;
        base.setSettings(settings,120,true);
        modulated.setSettings(settings,120,true);
        std::array<double,128> offsets{};
        // Zero send sleeps the effect: its earlier dry input is not captured.
        for (unsigned i=0; i<1440; ++i) {
            const Stereo input{i==0 ? .75 : 0.,0.};
            const auto dryFrame=base.process(input);
            modulated.setTIMatrixModulation(offsets);
            const auto wetFrame=modulated.process(input);
            check(dryFrame.left==wetFrame.left && dryFrame.right==wetFrame.right,
                  "neutral effect modulation preserves audio exactly");
            if (i==99) offsets[67]=1;
        }
        check(modulated.process({0,0}).left==0,
              "live delay send does not reveal input from a sleeping delay");
        modulated.process({.75,0});
        for(unsigned i=1;i<1440;++i)modulated.process({0,0});
        check(std::abs(modulated.process({0,0}).left)>.25,
              "live delay send captures new audio after waking");
        modulated.reset();
        base.reset();
        check(difference(render(base),render(modulated))==0,
              "effect reset restores the unmodulated settings");

        settings.delayMode=0;
        settings.chorusType=0;
        settings.reverbMode=0;
        settings.distortionType=0;
        base.setSettings(settings,120,true);
        modulated.setSettings(settings,120,true);
        offsets[62]=offsets[72]=offsets[127]=1;
        modulated.setTIMatrixModulation(offsets);
        check(difference(render(base),render(modulated))==0,
              "effect matrix modulation respects disabled effect modes");
    }
    Effects base, modulated;
    base.prepare(48000);
    modulated.prepare(48000);
    auto settings=dry();
    settings.eqMidGainDb=12;
    settings.eqMidQ=std::pow(120.,.25);
    base.setSettings(settings,120,true);
    modulated.setSettings(dry(),120,true);
    std::array<double,128> offsets{};
    offsets[117]=.25;
    offsets[119]=.25;
    modulated.setTIMatrixModulation(offsets);
    check(difference(render(modulated),render(base))==0,
          "expanded matrix EQ matches the native settings path");
    allocation_probe::allocations=0;
    allocation_probe::trackAllocations=true;
    for (unsigned i=0; i<128; ++i) {
        offsets[117]=double(i)/128;
        offsets[72]=double(i)/128;
        modulated.setTIMatrixModulation(offsets);
        modulated.process({.25,-.125});
    }
    allocation_probe::trackAllocations=false;
    check(allocation_probe::allocations==0,"effect modulation updates without allocating");
}

void verifySelectiveTIModules() {
    Effects legacy, expanded;
    legacy.prepare(48000);
    expanded.prepare(48000);
    auto s=dry();
    s.expanded=false;
    const auto mixedProgram=[&](unsigned matrixId, unsigned softId, const EffectsSettings& targeted,
                                const std::array<double,128>& offsets) {
        const unsigned mask=Effects::tiLegacyModuleForMatrixDestination(matrixId);
        check(mask && Effects::tiLegacyModuleForSoftDestination(softId)==mask,
              "matrix and Soft Knob destinations select the same legacy module");
        check(Effects::supportsTIMatrixDestination(matrixId,false,mask) &&
              !Effects::supportsTIMatrixDestination(matrixId,false),
              "legacy matrix admission is selective");
        legacy.reset();
        legacy.setTILegacyModules(mask);
        legacy.setSettings(targeted,120,true);
        legacy.setTIMatrixModulation(offsets);
        auto reference=targeted;
        reference.expanded=true;
        expanded.reset();
        expanded.setSettings(reference,120,true);
        expanded.setTIMatrixModulation(offsets);
        check(difference(render(legacy),render(expanded))<1e-10,
              "selective legacy module reuses Expanded processing and reacts to the same modulation");
    };
    std::array<double,128> offsets{};
    auto targeted=s;
    offsets[102]=.5;
    mixedProgram(102,94,targeted,offsets);
    offsets={};
    offsets[117]=.25;
    mixedProgram(117,112,targeted,offsets);
    offsets={};
    offsets[96]=.1;
    targeted.filterBankType=1;
    targeted.filterBankFrequencyHz=220;
    mixedProgram(96,88,targeted,offsets);

    legacy.reset();
    legacy.setTILegacyModules(0);
    s.delaySeconds=.03;
    s.delayMix=1;
    legacy.setSettings(s,120,true);
    Effects uninterrupted;uninterrupted.prepare(48000);uninterrupted.setSettings(s,120,true);
    legacy.process({.75,0});
    uninterrupted.process({.75,0});
    for (unsigned frame=1; frame<1440; ++frame) {
        if (frame==1000) {
            legacy.setTILegacyModules(Effects::tiLegacyModuleForSoftDestination(94));
            legacy.setSettings(s,120);
        }
        legacy.process({0,0});
        uninterrupted.process({0,0});
    }
    const auto retained=legacy.process({0,0}),expected=uninterrupted.process({0,0});
    check(retained.left==expected.left && retained.right==expected.right && retained.left>0,
          "changing a selective legacy module preserves the separate effect's delay history");
}

void verifySelectiveTITailModules() {
    Effects fx, reference;
    fx.prepare(48000);
    reference.prepare(48000);
    auto s=dry();
    s.expanded=false;
    s.chorusDepthMs=0;
    s.chorusDelayMs=12;
    s.delaySeconds=.03;
    s.delayFeedback=0;
    const auto setModule=[&](unsigned matrixId,unsigned softId) {
        const auto mask=Effects::tiLegacyModuleForMatrixDestination(matrixId);
        check(mask && Effects::tiLegacyModuleForSoftDestination(softId)==mask,
              "matrix and Soft Knob select the same TI tail module");
        fx.setTILegacyModules(mask);
    };
    fx.setSettings(s,120,true);
    fx.process({.75,0});
    for (unsigned frame=1; frame<576; ++frame) {
        if (frame==500) {
            setModule(65,25);
            s.chorusMix=1;
            fx.setSettings(s,120,true);
        }
        fx.process({0,0});
    }
    check(fx.process({0,0}).left==0,
          "live TI chorus activation starts with empty history after zero mix");

    fx.reset();
    fx.setTILegacyModules(0);
    s.chorusMix=0;
    s.delayMix=1;
    fx.setSettings(s,120,true);
    reference.reset();reference.setSettings(s,120,true);
    fx.process({.75,0});
    reference.process({.75,0});
    for (unsigned frame=1; frame<1440; ++frame) {
        if (frame==1000) {
            setModule(70,30);
            fx.setSettings(s,120,true);
        }
        fx.process({0,0});
        reference.process({0,0});
    }
    const auto retained=fx.process({0,0}),expected=reference.process({0,0});
    check(retained.left==expected.left && retained.right==expected.right && retained.left>0,
          "live TI delay activation reads the impulse from the original delay ring");

    fx.reset();
    fx.setTILegacyModules(0);
    s.delayMix=0;
    s.reverbMix=1;
    s.reverbColor=0;
    s.reverbPredelayMs=0;
    fx.setSettings(s,120,true);
    reference.setSettings(s,120,true);
    fx.process({.75,0});
    reference.process({.75,0});
    double wetPeak=0;
    for (unsigned frame=1; frame<6000; ++frame) {
        if (frame==1000) {
            setModule(110,102);
            fx.setSettings(s,120,true);
            std::array<double,128> offsets{};
            offsets[110]=.25;
            fx.setTIMatrixModulation(offsets);
        }
        const auto colored=fx.process({0,0});
        const auto wet=reference.process({0,0});
        if(frame>=1000){
            wetPeak=std::max(wetPeak,std::abs(wet.left));
            check(std::abs(wet.left*1.2-colored.left)<1e-12,
                  "live reverb color preserves the active room tail");
        }
    }
    check(wetPeak>.001,"live reverb color check observes a nonzero room tail");

    fx.reset();
    reference.reset();
    s.chorusType=0;s.delayType=0;s.delayMode=0;s.reverbMode=0;s.reverbMix=0;
    fx.setTILegacyModules(Effects::tiLegacyModuleForMatrixDestination(65) |
                         Effects::tiLegacyModuleForMatrixDestination(70) |
                         Effects::tiLegacyModuleForMatrixDestination(110));
    fx.setSettings(s,120,true);
    reference.setSettings(s,120,true);
    std::array<double,128> offsets{};
    offsets[65]=offsets[66]=offsets[70]=offsets[71]=offsets[92]=offsets[110]=offsets[111]=offsets[112]=1;
    fx.setTIMatrixModulation(offsets);
    check(difference(render(fx),render(reference))==0,
          "the selected TI tail processors remain gated when the preset effect is off");

    for (const unsigned id : {65u,66u,70u,71u,92u,110u,111u,112u}) {
        fx.reset();
        reference.reset();
        auto enabled=dry();
        enabled.expanded=false;
        enabled.chorusMix=.65;
        enabled.chorusFeedback=.4;
        enabled.delayMix=.7;
        enabled.delaySeconds=.035;
        enabled.delayModDepthMs=4;
        enabled.reverbMix=.65;
        enabled.reverbMode=2;
        const auto mask=Effects::tiLegacyModuleForMatrixDestination(id);
        fx.setTILegacyModules(mask);
        reference.setTILegacyModules(mask);
        fx.setSettings(enabled,120,true);
        reference.setSettings(enabled,120,true);
        offsets={};
        offsets[id]=.25;
        fx.setTIMatrixModulation(offsets);
        check(difference(render(fx),render(reference))>.05,
              "each selected TI chorus, delay and reverb matrix destination changes output");
    }
}
}
int main(){
    verifyTITapeClocks();
    verifyRecoveredTapeClockTargets();
    verifyRecoveredFreeTapeTargets();
    verifyTIClassicClock17();
    verifyTIShifterBeforeOldRateReducer();
    using namespace virion;
    DelayLine boundary;boundary.prepare(4);boundary.write(.25);
    check(boundary.read(std::nextafter(1.,2.))==.25,"fractional delay wrapping never indexes capacity");
    ti2::EffectPresets data;std::string error;std::istringstream input(resource());check(ti2::loadEffectPresets(input,data,&error),"synthetic resource loads");
    for(const auto& text:{resource()+"extra",resource().substr(0,120),std::string("VirionEffectPresets 2")}){std::istringstream bad(text);check(!ti2::loadEffectPresets(bad,data,&error)&&!error.empty(),"malformed resource rejected");check(data.reverb[3].geometry[0]==400,"resource load failure atomic");}
    for(unsigned raw=0;raw<128;++raw){check(ti2::classicDelayIndex(raw)<26,"all raw delay selectors bounded");check(ti2::reverbProfileIndex(raw)<4,"all raw room selectors bounded");check(ti2::sharedReverbModeIndex(raw)<5,"all raw reverb modes bounded");}
    check(std::abs(response(10000,-12,0)-1)<.01,"low shelf leaves distant highs at unity");
    check(response(30,-12,0)<.3,"low shelf attenuates lows");
    check(std::abs(response(40,0,-12)-1)<.01,"high shelf leaves distant lows at unity");
    check(response(18000,0,-12)<.32,"high shelf attenuates highs");
    Effects fx;fx.prepare(48000);const auto primaryTables=distortion_native_fixture::primaryTables();check(fx.setTI2PrimaryDistortionTables(&primaryTables),"ordinary Soft/Medium resources bind");check(fx.setTI2WaveShaperTables(distortion_native_fixture::waveAtlas()),"ordinary Wave Shaper atlas binds");const auto legacyCommonTables=distortion_native_fixture::legacyCommonTables();check(fx.setTI2LegacyCommonDistortionTables(&legacyCommonTables),"ordinary Digital/Rectifier resources bind");const auto legacyTables=distortion_native_fixture::legacyRateTables();check(fx.setTI2LegacyReducerTables(&legacyTables),"ordinary legacy reducer resources bind");const auto spiceTables=distortion_native_fixture::spiceTables();check(fx.setTI2SpiceDistortionTables(&spiceTables),"ordinary spice resource binds");const auto reducerTables=distortion_native_fixture::modernTables();check(fx.setTI2ModernReducerTables(&reducerTables),"ordinary reducer resource binds");const auto commonTables=distortion_native_fixture::commonTables();check(fx.setTI2CommonDistortionTables(&commonTables),"ordinary native common resource binds");fx.setSettings(dry());const auto baseline=render(fx);
    // Each implemented family has an audible, deterministic path and full reset.
    unsigned variants=0;
    const auto verify=[&](EffectsSettings s){fx.reset();fx.setSettings(s);const auto a=render(fx);check(difference(a,baseline)>.1,"effect variant changes audio");fx.reset();fx.setSettings(s);check(difference(a,render(fx))==0,"effect reset repeats exactly");++variants;};
    for(unsigned n=1;n<7;++n){auto s=dry();s.chorusType=n;s.chorusMix=.7;s.chorusFeedback=.35;verify(s);}
    for(unsigned n=1;n<=6;++n){auto s=dry();s.phaserStages=n;s.phaserMix=.6;s.phaserFeedback=.2;verify(s);}
    for(unsigned n=0;n<9;++n){auto s=dry();s.characterType=n;s.characterAmount=.8;verify(s);}
    for(unsigned n=1;n<26;++n){auto s=dry();s.distortionType=n;s.distortionMix=.7;s.drive=7;verify(s);}
    for(unsigned n=1;n<12;++n){auto s=dry();s.filterBankType=n;s.frequencyShiftHz=123;s.filterBankFrequencyHz=900;verify(s);}
    for(unsigned n=0;n<4;++n)for(unsigned mode=1;mode<=22;++mode){auto s=dry();s.delayType=n;s.delayMode=mode;s.delayMix=.5;s.delaySeconds=.04;s.delayFeedback=.5;verify(s);}
    for(unsigned mode=1;mode<4;++mode)for(unsigned type=0;type<4;++type){auto s=dry();s.reverbMode=mode;s.reverbType=type;s.reverbMix=.7;s.reverbFeedback=.6;verify(s);}
    for(unsigned n=1;n<=16;++n){auto s=dry();s.atomizerMode=n;s.atomizerBeats=.0625;verify(s);}
    // Check independent Atomizer performance edits after a real capture interval.
    auto atom=dry();atom.atomizerMode=1;atom.atomizerBeats=.0625;
    const auto capture=[&]{for(unsigned i=0;i<6000;++i){const double v=.1*std::sin(2*pi*(100+i*.03)*i/48000);fx.process({v,.7*v});}};
    fx.reset();fx.setSettings(atom);capture();atom.atomizerFreeze=true;fx.setSettings(atom);const auto frozen=render(fx,4000);
    for(unsigned mode=0;mode<3;++mode){fx.reset();auto s=atom;s.atomizerFreeze=false;fx.setSettings(s);capture();s.atomizerFreeze=true;s.atomizerReverse=mode==0;s.atomizerTranspose=mode==1?12:0;s.atomizerGate=mode==2?.2:1;fx.setSettings(s);check(difference(frozen,render(fx,4000))>1,"atomizer reverse transpose gate affect captured audio");}
    // New settings survive native save/load; older documents retain legacy path.
    Patch patch;patch.effects=atom;std::ostringstream saved;check(savePreset(saved,patch),"extended effects save");Patch loaded;std::istringstream text(saved.str());check(loadPreset(text,loaded),"extended effects load");check(loaded.effects.atomizerFreeze&&loaded.effects.expanded,"effect mode persisted");
    std::istringstream rows(saved.str());std::ostringstream old;std::string line;
    std::set<std::string> extended;
#define FX_KEY(type,name,value,lo,hi) extended.insert("effects." #name);
    VIRION_EXTENDED_EFFECT_FIELDS(FX_KEY)
#undef FX_KEY
    while(std::getline(rows,line)){if(!extended.count(line.substr(0,line.find(' '))))old<<line<<'\n';}
    std::istringstream previous(old.str());check(loadPreset(previous,loaded)&&!loaded.effects.expanded,"old effects load in legacy mode");
    auto partial=old.str()+"effects.expanded 1\n";std::istringstream invalid(partial);check(!loadPreset(invalid,loaded),"partial extended group rejected");
    // Sustained processing, settings updates and reset perform no allocations.
    auto all=dry();all.chorusMix=.3;all.phaserMix=.4;all.delayMix=.4;all.reverbMix=.4;all.distortionMix=.4;all.filterBankType=2;all.atomizerMode=1;all.atomizerBeats=.0625;fx.setSettings(all);fx.reset();
    allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
    for(unsigned i=0;i<30000;++i){fx.process({.1,.2});if(i%256==0)fx.setSettings(all,123);}
    fx.reset();allocation_probe::trackAllocations=false;check(allocation_probe::allocations==0,"expanded effects realtime path allocation-free");
    // Rate extremes and maximum settings must not produce nonfinite output.
    for(double rate:{8000.,44100.,48000.,96000.,192000.}){fx.prepare(rate);all.filterBankType=3;all.filterBankResonanceQ=20;all.phaserFeedback=.95;all.chorusFeedback=.95;all.delayFeedback=.95;all.reverbFeedback=.95;all.reverbSize=1;fx.setSettings(all);for(unsigned i=0;i<12000;++i){auto v=fx.process({i==0?1.:0,0});check(std::isfinite(v.left)&&std::isfinite(v.right),"extreme rate and feedback finite");}}
    verifyTIMatrixEffects();
    verifyLegacyTIDistortion();
    verifyTIVariSlope();
    verifyNoLegacyCommonDistortion();
    verifySpiceNativeGraphs();
    verifyTICabinetOrder();
    verifyTICarrierControls();
    verifyTIEqualizerAfterCarrier();
    verifyTIRotaryMix();
    verifyTIAnalogBoostResource();
    verifyZeroDriveReducers();
    verifyOriginalBitReducer();
    verifyNeutralZeroDriveFolds();
    verifyOriginalRateReducerClock();
    verifyOverdriveOutputHighpassOrder();
    verifyDeferredDistortionPatchVolume();
    verifyBitReducerMixRouting();
    verifySelectiveTIModules();
    verifySelectiveTITailModules();
    std::cout<<"PASS: "<<variants<<" native effect variants/reset, shelf isolation, resource/selector validation, Atomizer controls, legacy persistence and realtime allocations\n";
}
