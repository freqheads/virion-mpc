#include "virion/effects.hpp"
#include "virion/preset_io.hpp"
#include "allocation_probe.hpp"
#include <cstdlib>
#include <iostream>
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
    Stereo observed{};
    auto bus = [&](Stereo frame) { observed = frame; return frame; };
    fx.process({.25,-.125},bus);
    check(observed.left==.125 && observed.right==-.0625,
          "Old Rate Reducer mixes half wet before the bus high pass");
    fx.process({-.125,.25},bus);
    check(observed.left==.0625 && observed.right==.0625,
          "Old Rate Reducer retains independent previous stereo samples");
    fx.reset();
    fx.process({0,0},bus);
    check(observed.left==0.0 && observed.right==0.0,
          "effect reset clears the reducer history");

    for (unsigned type : {1u,2u,3u,4u,5u,7u,8u,9u,10u,11u,12u}) {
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
        check(difference(wet,render(dryReference,1024))>.01,
              "the imported selector has a distinct response from native distortion");
    }
    // Unsupported selectors and native-authored/expanded settings retain
    // their existing transfer; selector admission must not broaden the chain.
    for(unsigned type : {0u,6u,13u,18u,25u}) {
        settings.distortionType=static_cast<std::uint8_t>(type);
        fx.setSettings(settings,120,true,true);fx.reset();
        dryReference.setSettings(settings,120,true,false);dryReference.reset();
        check(difference(render(fx),render(dryReference))==0,
              "unsupported imported selectors preserve the native fallback exactly");
    }
    settings.expanded=true;settings.distortionType=11;
    fx.setSettings(settings,120,true,true);fx.reset();
    dryReference.setSettings(settings,120,true,false);dryReference.reset();
    check(difference(render(fx),render(dryReference))==0,
          "expanded effects retain the same imported/native processing");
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
    Effects fx;fx.prepare(48000);fx.setSettings(dry());const auto baseline=render(fx);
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
    verifySelectiveTIModules();
    verifySelectiveTITailModules();
    std::cout<<"PASS: "<<variants<<" native effect variants/reset, shelf isolation, resource/selector validation, Atomizer controls, legacy persistence and realtime allocations\n";
}
