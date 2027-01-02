#define VIRION_EFFECTS_TEST_COUNTERS
#define VIRION_PRESET_FEATURE_AUDIT
#include "virion/engine.hpp"
#include "virion/virus_performance.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
namespace {
void check(bool ok,const char* why){if(!ok){std::cerr<<"FAIL: "<<why<<'\n';std::exit(1);}}
std::vector<float> render(virion::Patch patch,bool edit=false,unsigned block=32) {
    auto engine=std::make_unique<virion::Engine>();engine->prepare(48000);
    check(engine->setPatch(patch),"phase fixture accepted");engine->prepare(48000);
    engine->noteOn(65,64);std::vector<float> out(4096),right(4096);
    for(unsigned i=0;i<out.size();) {
        if(i==2048 && edit){patch.tiModulation.slots[0].amounts[0]=63;check(engine->setPatch(patch),"held phase route edit accepted");}
        const auto count=std::min({block,unsigned(out.size())-i,2048u-(i%2048)});
        engine->render(out.data()+i,right.data()+i,count);i+=count;
    }
    return out;
}

void importedDataEntryCases(const char* wavesPath,const char* oscillatorsPath) {
    using namespace virion;
    ti2::WaveLibrary waves;
    ti2::OscillatorTables oscillators;
    std::ifstream waveFile(wavesPath),oscillatorFile(oscillatorsPath);
    check(ti2::loadWaveLibrary(waveFile,waves) && ti2::loadOscillatorTables(oscillatorFile,oscillators),
          "Data Entry fixture loads the original oscillator resources");
    Patch fixture;
    fixture.oscillator1=Waveform::sine;
    fixture.oscillator2=Waveform::wavetable;
    fixture.oscillatorMix=1.;
    fixture.wavetableIds[1]=0;
    fixture.ti2WavePhase=true;
    fixture.ti2PitchControls=true;
    fixture.tiModulation.enabled=true;
    fixture.ti2OriginalParameters.present=true;
    fixture.ti2OriginalParameters.values[0]=12;

    for(bool bank:{false,true}) {
        auto primary=std::make_unique<Engine>();
        check(primary->setTI2Waves(waves) && primary->setTI2OscillatorTables(oscillators),
              "install tested wave resources");
        auto worker=bank ? primary->prepareVoiceBank(48000,false,false,false) : nullptr;
        check(!bank || bool(worker),"prepare Data Entry worker");
        auto& engine=bank ? *worker : *primary;
        const auto renderPhase=[&] {
            if(bank) {
                std::array<Stereo,32> out{};
                engine.renderVoiceBank(out.data(),out.size());
            } else {
                float left[32]{},right[32]{};
                engine.render(left,right,32);
            }
            return engine.presetInitialPhaseWordForAudit();
        };
        const auto tryNote=[&](const Patch& patch,unsigned value) {
            engine.panic();
            check(engine.loadSingleProgram(patch),"recall exact phase fixture");
            engine.prepare(48000);
            engine.midiControllerByte(6,value);
            engine.noteOn(69,100);
            return renderPhase();
        };
        for(const auto& condition:std::array<std::array<int,4>,8>{{
            {{127,-49,127,1900544}},{{64,19,64,5439488}},{{64,19,127,6684671}},
            {{64,-19,127,1703936}},{{1,63,64,4259839}},{{1,63,126,8323071}},
            {{64,49,127,8388607}},{{64,-32,127,0}},
        }}) {
            fixture.ti2OscInitPhase=uint8_t(condition[0]);
            fixture.tiModulation.slots[2]={7,{{88,0,0}},{{int8_t(condition[1]),0,0}}};
            check(tryNote(fixture,unsigned(condition[2]))==condition[3],
                  "saturating TI Data Entry phase matches the original first-vector coordinate");
        }

        fixture.ti2OscInitPhase=64;
        fixture.tiModulation.slots[2].amounts[0]=19;
        const auto exact=tryNote(fixture,127);
        check(exact==6684671,"positive high endpoint truncates its fractional word");
        engine.midiControllerByte(6,0);
        check(renderPhase()==exact,"held phase survives a Data Entry change");

        auto control=fixture;
        control.ti2OriginalParameters.present=false;
        check(tryNote(control,127)==6684672,"native-authored matrix keeps its previous rounding");
        control.tiModulation.slots[2].amounts[0]=-32;
        check(tryNote(control,127)==1,"native-authored matrix keeps the half-word rounded phase");
        control=fixture;
        control.matrixMode=MatrixMode::native;
        check(tryNote(control,127)==64*65536,"native matrix mode does not admit the TI slot");
        control=fixture;
        control.tiModulation.slots[3]={7,{{88,0,0}},{{0,0,0}}};
        check(tryNote(control,127)==6684672,"multiple phase writers keep the previous path");
        control=fixture;
        control.tiModulation.slots[3]={7,{{85,0,0}},{{0,0,0}}};
        check(tryNote(control,127)==6684672,"depth-writer graphs keep their previous path");
        control=fixture;
        control.tiModulation.lfos[0].destination=88;
        check(tryNote(control,127)==6684672,"assigned phase LFO keeps the previous path");
        control=fixture;
        control.tiModulation.slots[2].amounts[0]=-49;
        check(tryNote(control,127)==0,"zero-coordinate free-phase admission remains unchanged");
    }
}
}
int main(int argc,char** argv) {
    using namespace virion;
    check(hasTIMatrixDestination(88)&&std::string(virus_performance_detail::matrixDestinations[88])=="Osc Initial Phase","phase receiver has a named destination");
    for(unsigned raw=0;raw<128;++raw)for(unsigned source=0;source<3;++source)
        check(ti2::wavetableInitialPhaseWord(int32_t(raw)*65536,source)==ti2::wavetableInitialPhase(raw,source),
              "fractional carrier entry preserves every static initial-phase endpoint");
    Patch patch;patch.oscillator1=patch.oscillator2=Waveform::saw;
    patch.oscillatorMix=.5;patch.detuneCents=0;patch.gain=.01;patch.amplitude={0,0,1,0};
    patch.tiModulation.enabled=true;patch.ti2PitchControls=true;patch.ti2OscInitPhase=64;
    const auto baseline=render(patch);
    patch.tiModulation.slots[0]={33,{{88,0,0}},{{0,0,0}}};
    check(render(patch)==baseline,"neutral phase route is byte-identical to no assignment");
    check(render(patch,true)==baseline,"editing the phase assignment leaves a held note unchanged");
    patch.tiModulation.slots[0].amounts[0]=63;
    check(render(patch)!=baseline,"phase assignment affects a new note");
    check(render(patch)==render(patch,false,37),"phase assignment is callback independent");
    auto engine=std::make_unique<Engine>();engine->prepare(48000);check(engine->setPatch(patch),"latch fixture loads");engine->prepare(48000);
    engine->noteOn(65,64);float left[32]{},right[32]{};engine->render(left,right,32);
    const auto latched=engine->presetInitialPhaseWordForAudit();
    check(latched>64*65536,"positive route reaches note-on phase carrier");
    patch.tiModulation.slots[0].amounts[0]=-64;check(engine->setPatch(patch),"opposite amount loads");engine->render(left,right,32);
    check(engine->presetInitialPhaseWordForAudit()==latched,"per-note carrier persists through held route edits");
    engine->panic();patch.tiModulation.slots[0]={24,{{88,0,0}},{{31,0,0}}};
    check(engine->setPatch(patch),"polyphonic velocity-to-phase route accepted");
    engine->noteOn(60,32);engine->render(left,right,32);
    const auto first=engine->presetInitialPhaseWordForAudit(0);
    engine->noteOn(67,100);engine->render(left,right,32);
    check(engine->presetInitialPhaseWordForAudit(0)==first,"second note does not replace first note's phase latch");
    check(engine->presetInitialPhaseWordForAudit(1)>first,"simultaneous notes retain independent velocity-driven phase latches");
    if(argc==3)importedDataEntryCases(argv[1],argv[2]);
    std::cout<<"PASS: initial phase receiver, static compatibility, note-on latch and callback partition\n";
}
