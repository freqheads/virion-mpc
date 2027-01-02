#include "virion/ti2_room_reverb.hpp"
#include "virion/ti2_classic_reverb.hpp"
#include "virion/effects.hpp"
#include "allocation_probe.hpp"
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <vector>
namespace {
void check(bool value,const char* message){if(!value){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}

void feedbackPredelayContracts() {
    namespace room = virion::ti2::room;
    namespace original = virion::ti2::classic_reverb;
    std::mt19937 words(398352477u);
    const auto nextWord = [&] { return static_cast<int32_t>(words() & 0xffffffu) - 0x800000; };
    for (const bool inside : {false, true}) for (const unsigned raw : {0u, 55u, 96u, 127u}) {
        auto stream = std::make_unique<room::RoomStream>();
        auto ring = std::make_unique<original::Ring>();
        for (auto& word : ring->words) word = nextWord();
        stream->core.words = ring->words;
        stream->cursor = 12000;
        stream->inputHead = 13500;
        stream->time = stream->targetTime = 0x400000;
        stream->color = {0x300000, -0x100000, 0x500000};
        stream->feedbackWord = static_cast<int32_t>(raw << 16);
        stream->feedbackInside = inside;
        stream->lastInput = nextWord();
        stream->lastOutput = nextWord();

        original::State expected;
        expected.cursorY64 = stream->cursor;
        expected.tapY75 = stream->inputHead;
        expected.common.currentY66 = stream->time;
        expected.common.stampY6F = 1;
        expected.common.modeX64 = inside ? -3 : -2;
        expected.common.feedbackY6A = stream->feedbackWord;
        expected.common.filter = {stream->color[0], stream->color[1], stream->color[2]};
        expected.common.history[0].input = stream->lastInput;
        expected.common.history[0].output = stream->lastOutput;

        std::array<int32_t, 32> input{};
        for (auto& word : input) word = nextWord();
        check(original::predelay(*ring, expected, 1024, input, 0x80000, nullptr),
              "original Feedback 1 predelay accepts the bounded fixture");
        for (const auto word : input) stream->ingress(word);
        check(stream->core.words == ring->words, "streaming Feedback predelay publishes the original ring words");
        check(stream->cursor == static_cast<int>(expected.cursorY64)
                  && stream->inputHead == static_cast<int>(expected.tapY75)
                  && stream->lastInput == expected.common.history[0].input
                  && stream->lastOutput == expected.common.history[0].output,
              "streaming Feedback predelay preserves original predelay cursor and filter history");
    }
}

void feedbackInsideLifecycle(const virion::ti2::EffectPresets& resources,
                             const virion::ti2::FilterTables& filter) {
    using virion::ti2::room::Runtime;
    auto runtime = std::make_unique<Runtime>();
    runtime->setPresets(resources);
    runtime->setFilterTables(filter);
    unsigned selected = 4;
    for (unsigned i = 0; i < 4; ++i)
        if (runtime->supportsFeedbackInside(i)) { selected = i; break; }
    check(selected < 4, "actual resources provide a deferred Feedback 2 geometry");
    const auto time = runtime->target(selected, 5, false, 1., 120.);
    const auto edit = runtime->target(selected, 31, false, 1., 120.);
    check(time && edit && *time != *edit, "Feedback 2 lifecycle uses distinct valid times");
    check(runtime->configure(selected, 96, 32, 64, *time, 48, true), "static Feedback 2 configures");
    const std::array<double,2> weights{{.4,.6}};
    (void)runtime->process({{.17,-.13}}, weights); // retain an unfinished stereo pair
    auto copied = std::make_unique<Runtime>(*runtime);
    bool heard = false;
    {
        allocation_probe::allocations = 0;
        allocation_probe::trackAllocations = true;
        for (unsigned frame = 0; frame < 24000; ++frame) {
            if (frame == 1 || frame == 1000) {
                check(runtime->configure(selected, 96, 32, frame == 1 ? 0 : 127,
                                         *time, frame == 1 ? 127 : 0, true),
                      "Feedback 2 color and feedback edits keep the native owner");
                check(copied->configure(selected, 96, 32, frame == 1 ? 0 : 127,
                                        *time, frame == 1 ? 127 : 0, true),
                      "copied Feedback 2 accepts matching edits");
            }
            const double sample = frame < 12000 ? .14 * std::sin(.043 * frame) : 0.;
            const auto a = runtime->process({{sample,-.7 * sample}}, weights);
            const auto b = copied->process({{sample,-.7 * sample}}, weights);
            check(a == b, "Feedback 2 odd-frame copy preserves pending controls and tail");
            heard |= a[0] != .4 * sample;
        }
        allocation_probe::trackAllocations = false;
        check(allocation_probe::allocations == 0, "Feedback 2 processing and color edits allocate nothing");
    }
    check(heard, "Feedback 2 lifecycle is nonvacuous");
    check(!runtime->configure(selected, 96, 32, 64, *edit, 48, true),
          "live Feedback 2 time edits decline the fixed-delay contract");
    runtime->deactivate();
    for (unsigned attempt = 0; attempt < 3; ++attempt)
        check(!runtime->configure(selected, 96, 32, 64, *edit, 48, true),
              "fallback does not reenter native Feedback 2 on the next sample");
    runtime->reset();
    check(runtime->configure(selected, 96, 32, 64, *edit, 48, true),
          "explicit reset permits a fresh static Feedback 2 delay");
    (void)runtime->process({{.1,.2}}, weights);
    check(!runtime->configure(selected, 96, 32, 64, *time, 48, true), "second live edit is guarded");
    runtime->setFilterTables(filter);
    check(!runtime->running() && runtime->configure(selected, 96, 32, 64, *time, 48, true),
          "resource replacement clears running and rejected-edit history");
    runtime->reset();
    auto fresh = std::make_unique<Runtime>();fresh->setPresets(resources);fresh->setFilterTables(filter);
    check(fresh->configure(selected, 96, 32, 64, *time, 48, true), "fresh Feedback 2 control");
    for (unsigned frame = 0; frame < 1000; ++frame) {
        const std::array<double,2> input{{.11 * std::sin(.07 * frame),.03}};
        check(runtime->process(input, weights) == fresh->process(input, weights),
              "reset matches a fresh Feedback 2 runtime");
    }
}

void feedbackInsideAdmission(const virion::ti2::EffectPresets& resources,
                             const virion::ti2::FilterTables& filter,
                             const virion::ti2::EnvelopeTables& envelopes) {
    for (const bool expanded : {false,true}) for (unsigned profile = 0; profile < 4; ++profile)
    for (const bool routed : {false,true}) {
        auto actual = std::make_unique<virion::Effects>();
        auto portable = std::make_unique<virion::Effects>();
        auto missing = resources; missing.hasRoomRuntime = false;
        auto reference = std::make_unique<virion::ti2::room::Runtime>();
        reference->setPresets(resources);reference->setFilterTables(filter);
        virion::EffectsSettings settings;
        settings.expanded = expanded;
        settings.eqEnabled = settings.distortionEnabled = settings.chorusEnabled = false;
        settings.characterEnabled = settings.filterBankEnabled = settings.phaserEnabled = settings.delayEnabled = false;
        settings.reverbEnabled = true;settings.reverbMode = 3;settings.reverbType = profile;
        settings.reverbMix = 63. / 127.;settings.reverbSize = 96. / 127.;
        settings.reverbDamping = .95 * 32. / 127.;settings.reverbColor = 0.;
        settings.reverbFeedback = .95 * (48. - 64.) / 64.;
        settings.reverbPredelayMs = 500. * 5. / 127.;settings.reverbSync = false;
        for (auto* effect : {actual.get(),portable.get()}) {
            effect->prepare(48000.);effect->setPresets(effect == actual.get() ? resources : missing);
            effect->setTI2WaveShaperTables(filter);effect->setTI2SendCurve(&envelopes.sustain);
            if (routed) effect->setTILegacyModules(virion::Effects::tiLegacyModuleForMatrixDestination(111));
            effect->setSettings(settings,120.,true,true);effect->reset();
        }
        const auto target = reference->target(profile,5,false,1.,120.);
        const bool admitted = !routed && reference->supportsFeedbackInside(profile) && target &&
            reference->configure(profile,96,32,64,*target,48,true);
        const auto weights = virion::ti2::effectSendWeights(envelopes.sustain, settings.reverbMix, true);
        bool differs = false;
        for (unsigned frame = 0; frame < 8192; ++frame) {
            const double sample = frame < 4096 ? .13 * std::sin(.037 * frame) : 0.;
            const virion::Stereo input{sample,.7 * sample};
            const auto a = actual->process(input), b = portable->process(input);
            if (admitted) {
                const auto expected = reference->process({{input.left,input.right}},weights);
                check(a.left == expected[0] && a.right == expected[1],
                      "ordinary/Expanded static Feedback 2 uses recovered runtime and authored Feedback");
                differs |= a.left != b.left || a.right != b.right;
            } else check(a.left == b.left && a.right == b.right,
                         "unsafe geometry and routed Feedback 2 keep the existing portable owner");
        }
        check(!admitted || differs, "Feedback 2 admission witness differs from portable fallback");
    }
}

void routedFeedbackRetainsHistory(const virion::ti2::EffectPresets& resources,
                                  const virion::ti2::FilterTables& filter,
                                  const virion::ti2::EnvelopeTables& envelopes) {
    auto routed = std::make_unique<virion::Effects>();
    auto fallback = std::make_unique<virion::Effects>();
    auto staticRoom = std::make_unique<virion::Effects>();
    virion::EffectsSettings settings;
    settings.eqEnabled = settings.distortionEnabled = settings.chorusEnabled = false;
    settings.characterEnabled = settings.filterBankEnabled = settings.phaserEnabled = settings.delayEnabled = false;
    settings.reverbEnabled = true;
    settings.reverbMode = 2;
    settings.reverbMix = 0.75;
    settings.reverbSize = 0.5;
    settings.reverbFeedback = 0.3;
    for (auto* effect : {routed.get(), fallback.get(), staticRoom.get()}) {
        effect->prepare(48000);
        effect->setTI2WaveShaperTables(filter);
        effect->setTI2SendCurve(&envelopes.sustain);
        effect->setSettings(settings, 120, true, true);
    }
    routed->setPresets(resources);
    staticRoom->setPresets(resources);
    staticRoom->setTILegacyModules(virion::Effects::tiLegacyModuleForMatrixDestination(111));
    const auto mask = virion::Effects::tiLegacyModuleForMatrixDestination(108);
    routed->setTILegacyModules(mask);
    fallback->setTILegacyModules(mask);

    std::array<double, 128> offsets{};
    bool heardStaticRoom = false;
    for (unsigned frame = 0; frame < 24000; ++frame) {
        if (frame == 8000 || frame == 16000) {
            offsets[108] = frame == 8000 ? 0.5 : 0.0;
            routed->setTIMatrixModulation(offsets);
            fallback->setTIMatrixModulation(offsets);
        }
        const double sample = frame < 12000 ? 0.12 * std::sin(0.037 * frame) : 0.0;
        const virion::Stereo input{sample, 0.7 * sample};
        const auto a = routed->process(input);
        const auto b = fallback->process(input);
        const auto room = staticRoom->process(input);
        check(a.left == b.left && a.right == b.right,
              "declared reverb modulation retains fallback history across zero crossings");
        if (frame < 8000) heardStaticRoom |= room.left != a.left || room.right != a.right;
    }
    check(heardStaticRoom, "Feedback 1 with only its free predelay route admits Room");
}

void verifyRoutedFreePredelay(const virion::ti2::EffectPresets& resources,
                              const virion::ti2::FilterTables& filter,
                              const virion::ti2::EnvelopeTables& envelopes,
                              bool expanded = false, unsigned selected = 0, unsigned mode = 2) {
    auto routed = std::make_unique<virion::Effects>();
    auto explicitTime = std::make_unique<virion::Effects>();
    auto fixed = std::make_unique<virion::Effects>();
    virion::EffectsSettings settings;
    settings.expanded = expanded;
    settings.eqEnabled = settings.distortionEnabled = settings.chorusEnabled = false;
    settings.characterEnabled = settings.filterBankEnabled = settings.phaserEnabled = settings.delayEnabled = false;
    settings.reverbEnabled = true;
    settings.reverbMode = mode;
    settings.reverbType = selected;
    settings.reverbMix = 63. / 127.;
    settings.reverbSize = 16. / 127.;
    settings.reverbDamping = .95 / 127.;
    settings.reverbColor = (47. - 64.) / 64.;
    settings.reverbPredelayMs = 500. * 72. / 127.;
    settings.reverbSync = false;
    settings.reverbFeedback = .95 * (65. - 64.) / 64.;
    for (auto* effect : {routed.get(), explicitTime.get(), fixed.get()}) {
        effect->prepare(48000.);
        effect->setPresets(resources);
        effect->setTI2WaveShaperTables(filter);
        effect->setTI2SendCurve(&envelopes.sustain);
        effect->setSettings(settings, 120., true, true);
    }
    virion::ti2::room::Runtime targets;
    targets.setPresets(resources);
    targets.setFilterTables(filter);
    const auto lower = targets.target(selected, 28, false, 1., 120.);
    const auto base = targets.target(selected, 72, false, 1., 120.);
    const auto higher = targets.target(selected, 90, false, 1., 120.);
    check(lower && base && higher && *lower < *base && *base < *higher,
          "Room 0 provides three distinct predelay coordinates");
    const auto predelayRoute = virion::Effects::tiLegacyModuleForMatrixDestination(111);
    routed->setTILegacyModules(predelayRoute);
    explicitTime->setTILegacyModules(predelayRoute);
    fixed->setTILegacyModules(predelayRoute);

    std::array<double, 128> offsets{};
    auto effective = settings;
    bool heardMove = false;
    allocation_probe::allocations = 0;
    allocation_probe::trackAllocations = true;
    for (unsigned frame = 0; frame < 64000; ++frame) {
        if (frame == 6000 || frame == 12000 || frame == 18000 || frame == 24000 ||
            frame == 30000 || frame == 36000) {
            offsets[111] = frame == 6000 ? -44. / 127. : frame == 12000 ? 18. / 127. :
                frame == 18000 ? -1. : frame == 24000 ? 1. : frame == 30000 ? 0. : -.25;
            routed->setTIMatrixModulation(offsets);
            effective.reverbPredelayMs = std::clamp(settings.reverbPredelayMs + 500. * offsets[111],0.,500.);
            explicitTime->setSettings(effective, 120., true, true);
        }
        if (frame == 42000) {
            // reset() clears matrix offsets; the explicit control must return
            // to the same saved base rather than retain its last intervention.
            offsets.fill(0.);
            effective = settings;
            explicitTime->setSettings(settings,120.,true,true);
            routed->reset(); explicitTime->reset(); fixed->reset();
        }
        const auto sample = frame < 30000 || frame >= 42000 ? .12 * std::sin(.037 * frame) : 0.;
        const virion::Stereo input{sample, sample * .7};
        const auto output = routed->process(input);
        const auto expected = explicitTime->process(input);
        const auto fixedOutput = fixed->process(input);
        if (output.left != expected.left || output.right != expected.right) {
            std::cerr << "predelay mismatch expanded=" << expanded << " mode=" << mode
                      << " type=" << selected << " frame=" << frame
                      << " offset=" << offsets[111] << " explicitMs=" << effective.reverbPredelayMs << '\n';
            check(false,"routed predelay matches explicit time changes, clamps, tails and reset on the same Room history");
        }
        if (frame >= 12000) heardMove |= output.left != fixedOutput.left || output.right != fixedOutput.right;
    }
    allocation_probe::trackAllocations = false;
    check(heardMove, "the free predelay route changes the feedback return");
    check(allocation_probe::allocations == 0, "predelay modulation allocates nothing in the audio path");
}

// Predelay-only admission must not admit a different, unqualified receiver.
// Compare against the same portable graph with only its Room resource absent.
void verifyPredelayGuards(const virion::ti2::EffectPresets& resources,
                         const virion::ti2::FilterTables& filter,
                         const virion::ti2::EnvelopeTables& envelopes) {
    for (const bool expanded : {false,true}) {
        for (const unsigned receiver : {72u,108u,109u,110u,112u,111u}) {
            auto guarded = std::make_unique<virion::Effects>();
            auto portable = std::make_unique<virion::Effects>();
            auto missing = resources;
            missing.hasRoomRuntime = false;
            virion::EffectsSettings settings;
            settings.expanded = expanded;
            settings.eqEnabled = settings.distortionEnabled = settings.chorusEnabled = false;
            settings.characterEnabled = settings.filterBankEnabled = settings.phaserEnabled = settings.delayEnabled = false;
            settings.reverbEnabled = true;
            settings.reverbMode = 1;
            settings.reverbMix = .8;
            settings.reverbSize = .4;
            settings.reverbSync = receiver == 111;
            for (auto* effect : {guarded.get(),portable.get()}) {
                effect->prepare(48000.);
                effect->setPresets(effect == guarded.get() ? resources : missing);
                effect->setTI2WaveShaperTables(filter);
                effect->setTI2SendCurve(&envelopes.sustain);
                effect->setTILegacyModules(virion::Effects::tiLegacyModuleForMatrixDestination(111) |
                    virion::Effects::tiLegacyModuleForMatrixDestination(receiver));
                effect->setSettings(settings,120.,true,true);
                std::array<double,128> offsets{};
                offsets[111] = .125;
                offsets[receiver] = .25;
                effect->setTIMatrixModulation(offsets);
            }
            for (unsigned frame = 0; frame < 8192; ++frame) {
                const auto sample = frame < 4096 ? .12 * std::sin(.037 * frame) : 0.;
                const virion::Stereo input{sample,.7 * sample};
                const auto output = guarded->process(input);
                const auto expected = portable->process(input);
                check(output.left == expected.left && output.right == expected.right,
                      "other Room receivers and synced predelay retain the portable guard");
            }
        }
    }
}
}
int main(int argc,char**argv){
 using namespace virion::ti2;
 feedbackPredelayContracts();
 room::Runtime missing;
 check(!missing.available(),"missing resources remain unavailable");
 if(argc==1){std::cout<<"PASS missing room resource contract; actual-resource lifecycle requires effects/filter/envelope arguments\n";return 0;}
 check(argc==4,"supply private effects/filter/envelope resources");
 EffectPresets resources;FilterTables filter;EnvelopeTables envelopes;
 std::ifstream effectFile(argv[1]),filterFile(argv[2]),envelopeFile(argv[3]);
 check(loadEffectPresets(effectFile,resources)&&resources.hasRoomRuntime&&resources.hasRoomClock,"actual room runtime and clock resource");
 check(loadFilterTables(filterFile,filter)&&filter.hasFullVoiceSaturation,"actual V8 filter resource");
 check(loadEnvelopeTables(envelopeFile,envelopes),"actual envelope resource");
 feedbackInsideLifecycle(resources,filter);
 feedbackInsideAdmission(resources,filter,envelopes);
 routedFeedbackRetainsHistory(resources,filter,envelopes);
 verifyPredelayGuards(resources,filter,envelopes);
 verifyRoutedFreePredelay(resources,filter,envelopes);
 {
  std::ifstream file(argv[1]);std::string text((std::istreambuf_iterator<char>(file)),{});
  const auto start=text.find("geometry0");const auto line=text.find('\n',start)+1;const auto end=text.find('\n',line);
  std::istringstream words(text.substr(line,end-line));std::array<int32_t,43> geometry{};for(auto& w:geometry)words>>w;geometry[42]=-1;
  std::ostringstream invalid;for(const auto w:geometry)invalid<<w<<' ';
  text.replace(line,end-line,invalid.str());EffectPresets unchanged=resources;std::istringstream bad(text);std::string error;
  check(!loadEffectPresets(bad,unchanged,&error)&&!error.empty()&&unchanged.reverb[0].geometry==resources.reverb[0].geometry,"invalid room span rejected atomically");
 }
 auto runtime=std::make_unique<room::Runtime>();runtime->setPresets(resources);runtime->setFilterTables(filter);
 check(runtime->available(),"complete original resource admission");
 check(runtime->target(0,0,false,1,120)==0,"original Room 0 free-time word at raw 0");
 check(runtime->target(0,16,false,1,120)==1073742,"original Room 0 free-time word at raw 16");
 check(runtime->target(0,32,false,1,120)==2147484,"original Room 0 free-time word at raw 32");
 check(runtime->target(0,64,false,1,120)==4294968,"original Room 0 free-time word at raw 64");
 check(runtime->target(0,127,false,1,120)==6039552,"original Room 0 free-time word at raw 127");
 check(runtime->target(2,2,true,.125,120)==768000,"clock target matches original VerbPad part readback");
 check(runtime->target(2,68,false,1,80)==resources.reverb[2].geometry[42]*512,"free target matches original SkyObserve part readback");
 check(runtime->target(2,2,true,.125,120.5)==764814,"fractional clock target uses the original Q16 tempo receiver");
 constexpr unsigned frames=65537;
 std::vector<std::array<double,2>> baseline(frames);
 const auto weights=effectSendWeights(envelopes.sustain,1.,false);
 for(unsigned selected=0;selected<4;++selected){
  const auto time=runtime->target(selected,1,false,1,120);check(bool(time),"free original time available");
  runtime->configure(selected,119,23,45,*time);runtime->reset();
  for(unsigned i=0;i<frames;++i){const double signal=i<frames/2?.12*std::sin(.037*i):0.;baseline[i]=runtime->process({signal,.7*signal},weights);}
  runtime->reset();
  // Copy at an odd full-rate frame, including pending downsample input.
  const auto first=runtime->process({0.,0.},weights);check(first==baseline[0],"reset reproduces cold start");
  auto copied=std::make_unique<room::Runtime>(*runtime);
  auto independentlyEdited=std::make_unique<room::Runtime>(*runtime);
  independentlyEdited->configure((selected+1)%4,0,127,104,0);
  allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  for(unsigned i=1;i<frames;++i){const double signal=i<frames/2?.12*std::sin(.037*i):0.;const std::array<double,2> input{signal,.7*signal};const auto a=runtime->process(input,weights),b=copied->process(input,weights);(void)independentlyEdited->process(input,weights);
   check(a==baseline[i]&&b==baseline[i],"independent copy and reset retain exact pending input/ring histories");
   for(const auto v:a)check(std::isfinite(v)&&v>=-1.&&v<1.,"finite signed24 output through release tail");
  }
  allocation_probe::trackAllocations=false;check(allocation_probe::allocations==0,"no room audio-processing allocations");
 }
 for(const bool expanded:{false,true})for(unsigned selected=0;selected<4;++selected){
  virion::Effects effects;effects.prepare(48000);effects.setPresets(resources);effects.setTI2WaveShaperTables(filter);effects.setTI2SendCurve(&envelopes.sustain);
  virion::EffectsSettings settings;settings.expanded=expanded;settings.characterEnabled=settings.eqEnabled=settings.distortionEnabled=settings.filterBankEnabled=settings.chorusEnabled=settings.phaserEnabled=settings.delayEnabled=false;
  settings.reverbEnabled=true;settings.reverbMode=1;settings.reverbType=selected;settings.reverbMix=1.;settings.reverbSize=119./127.;settings.reverbDamping=.95*23./127.;settings.reverbColor=(45.-64.)/64.;settings.reverbPredelayMs=0;settings.reverbSync=false;
  effects.setSettings(settings,120,true,true);runtime->configure(selected,119,23,45,0);runtime->reset();
  double tail=0;
  for(unsigned i=0;i<48000;++i){
   if(i==8000){settings.reverbMix=0;effects.setSettings(settings,120,true,true);}
   const double signal=i<8000?.12*std::sin(.037*i):0.;const auto output=effects.process({signal,signal*.7});
   const auto expected=runtime->process({signal,signal*.7},effectSendWeights(envelopes.sustain,i<8000?1.:0.,false));
   check(output.left==expected[0]&&output.right==expected[1],"ordinary and expanded Room match the runtime; Mix zero retains the existing tail");
   if(i>8000)tail+=std::abs(output.left)+std::abs(output.right);
  }
  check(tail>0,"zero-Mix tail control is audible");
  settings.reverbEnabled=false;effects.setSettings(settings,120,true,true);
  check(effects.process({0.,0.}).left==0.,"explicit module bypass stops the room");
  settings.reverbEnabled=true;settings.reverbMix=1.;effects.setSettings(settings,120,true,true);
  check(effects.process({0.,0.}).left==0.,"explicit bypass does not resurrect a stale room tail");
 }
 // Actual-resource Effects dispatch with independently executed original tempo
 // words and the maintained original time producer. Preserve the cohorts above.
 for(const bool expanded:{false,true})for(unsigned selected=0;selected<4;++selected){
  auto effects=std::make_unique<virion::Effects>();effects->prepare(48000.);
  effects->setPresets(resources);check(effects->setTI2WaveShaperTables(filter),"fractional Room filter resources");effects->setTI2SendCurve(&envelopes.sustain);
  auto expected=std::make_unique<room::Runtime>();expected->setPresets(resources);expected->setFilterTables(filter);
  virion::EffectsSettings settings;settings.expanded=expanded;
  settings.characterEnabled=settings.eqEnabled=settings.distortionEnabled=settings.filterBankEnabled=settings.chorusEnabled=settings.phaserEnabled=settings.delayEnabled=false;
  settings.reverbEnabled=true;settings.reverbMode=1;settings.reverbType=selected;settings.reverbMix=1.;
  settings.reverbSize=119./127.;settings.reverbDamping=.95*23./127.;settings.reverbColor=(45.-64.)/64.;
  settings.reverbSync=true;settings.reverbBeats=.5;
  double bpm=63.5;int clock=483783;
  const auto target=[&](){
   classic_delay::State state;state.maximumY65=resources.reverb[selected].geometry[42]*512;
   state.syncX6A=24;state.stampY6F=1;classic_delay::Context context;context.tempo1F75=clock;
   check(classic_delay::updateTime(state,context),"original fractional Room time producer");return state.targetX66;
  };
  effects->setSettings(settings,bpm,true,true);check(expected->configure(selected,119,23,45,target()),"fractional Room cold configuration");
  double tail=0.;allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
  for(unsigned i=0;i<48000;++i){
   if(i==5001||i==17003){bpm=i==5001?120.5:190.-1./65536.;clock=i==5001?254938:161684;effects->setSettings(settings,bpm,true,true);check(expected->configure(selected,119,23,45,target()),"fractional Room retained retune");}
   if(i==7000)effects->setSettings(settings,bpm+.25/65536.,true,true); // same Q16 receiver word
   if(i==32000){settings.reverbMix=0.;effects->setSettings(settings,bpm,true,true);}
   const double signal=i<3000?.06*std::sin(.037*i):0.;
   const auto actual=effects->process({signal,.7*signal});
   const auto wanted=expected->process({signal,.7*signal},effectSendWeights(envelopes.sustain,i<32000?1.:0.,false));
   check(actual.left==wanted[0]&&actual.right==wanted[1],"ordinary/Expanded fractional Room stays on the native history through tempo edits and Send zero");
   if(i>32000)tail+=std::abs(actual.left)+std::abs(actual.right);
  }
  allocation_probe::trackAllocations=false;
  check(!allocation_probe::allocations&&tail>0.,"fractional Room retains its audible tail without allocations");
 }
 std::cout<<"PASS actual-resource room clocks, reset, odd-frame deep copies, independent edits, fractional ordinary/Expanded tempo targets/retunes, tails and zero process allocations\n";
}
