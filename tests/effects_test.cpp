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
    std::cout<<"PASS: "<<variants<<" native effect variants/reset, shelf isolation, resource/selector validation, Atomizer controls, legacy persistence and realtime allocations\n";
}
