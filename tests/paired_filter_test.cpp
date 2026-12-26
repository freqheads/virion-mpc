#include "virion/engine.hpp"
#include "allocation_probe.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>

namespace {
using namespace virion;
void check(bool okay,const char* message) {
    if(!okay){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
void sameHistory(const ti2::Cascade& a,const ti2::Cascade& b) {
    check(a.c==b.c && a.hx==b.hx && a.hz==b.hz && a.hy==b.hy,
          "paired output preserves every independent scalar history");
}
void cascadePairs() {
    // Literal signed ties and endpoints guard the transfer independently of
    // either implementation. Do not reproduce the shared dot-product math.
    constexpr int64_t unit=4194304,half=2097152;
    check(ti2::quantize(half)==0 && ti2::quantize(unit+half)==2 &&
          ti2::quantize(-half)==0 && ti2::quantize(-unit-half)==-2,
          "signed halfway transfers round to even");
    check(ti2::quantize(half-1)==0 && ti2::quantize(half+1)==1 &&
          ti2::quantize(-half-1)==-1 && ti2::quantize(-half+1)==0,
          "one accumulator bit on either side of a signed tie");
    check(ti2::quantize(8388608LL*unit)==8388607 &&
          ti2::quantize(-8388609LL*unit)==-8388608,
          "signed24 saturation endpoints");
    constexpr std::array<std::array<int32_t,10>,3> designs{{
        {{1048576,2097152,1048576,0,0,4194304,0,0,0,0}},
        {{2097152,-1048576,524288,1048576,-262144,3145728,524288,-262144,524288,-131072}},
        {{8388607,8388607,-8388608,8388607,-8388608,8388607,-8388608,8388607,-8388608,8388607}}
    }};
    constexpr std::array<int32_t,12> input{{0,1,-1,8388607,-8388608,2,-3,2097152,-2097152,0,7,0}};
    for(const auto& c:designs)for(bool cascade:{false,true}) {
        ti2::Cascade a,b;a.c=b.c=c;
        a.hx={{-7,11}};a.hz={{13,-17}};a.hy={{19,-23}};
        b.hx={{29,-31}};b.hz={{-37,41}};b.hy={{43,47}};
        auto scalarA=a,scalarB=b;
        for(unsigned i=0;i<96;++i) {
            // Disable/re-enable the second stage without dropping its history.
            const bool second=cascade && (i<24 || i>=48);
            const auto x=input[i%input.size()],y=input[(i*5+3)%input.size()];
            const std::array<int32_t,2> expected{{scalarA.step(x,second),scalarB.step(y,second)}};
            check(ti2::Cascade::stepPair(a,b,x,y,second)==expected,"paired stages equal unchanged scalar oracle");
            sameHistory(a,scalarA);sameHistory(b,scalarB);
        }
    }
    ti2::Cascade a,b;a.c=b.c=designs[1];
    for(unsigned i=0;i<64;++i) {
        const auto output=ti2::Cascade::stepPair(a,b,i==0?4194304:0,0,true);
        check(output[1]==0 && b.hx==std::array<int32_t,2>{} &&
              b.hz==std::array<int32_t,2>{} && b.hy==std::array<int32_t,2>{},
              "impulse in one lane cannot excite its silent partner");
    }
    // Exercise the Filter adapter's inferred identity-stage and cascade modes.
    for(const auto& c:designs) {
        Filter a0,b0,sa,sb;a0.configureTI2(c);b0.configureTI2(c);sa.configureTI2(c);sb.configureTI2(c);
        for(unsigned i=0;i<48;++i) {
            const auto x=input[i%input.size()],y=input[(i+4)%input.size()];
            check(Filter::processRecoveredPair(a0,b0,x,y)==std::array<int32_t,2>{
                  sa.processWord(x,FilterMode::lowpass12),sb.processWord(y,FilterMode::lowpass12)},
                  "Filter pair agrees with ordinary per-filter word dispatch");
        }
    }
}
ti2::FilterTables filterFixture(bool parallel=false) {
    // Authored moving-average/analog fixture, as in ti2_filter_test. No
    // firmware, proprietary table or recovered-resource installation needed.
    ti2::FilterTables t;for(auto& gain:t.gain)gain.fill(0x7fffff);
    t.hasAnalog=true;
    for(unsigned i=0;i<t.exponential.size();++i)
        t.exponential[i]=int32_t(std::min(8388607.0,std::round(std::exp2(double(i)/64-1)*8388608.0)));
    if(parallel) {
        t.hasParallelMix=true;
        for(unsigned i=0;i<t.balanceCurve.size();++i)
            t.balanceCurve[i]=int32_t(std::min(8388607u,i*1048576u));
        t.parallelProfile={{2097152,4194304,-1048576,1048576,1048576,-1048576}};
    }
    return t;
}
struct EngineCase {
    // Scalar oracle, platform default, Unison-lane policy, voice batching.
    std::array<std::unique_ptr<Engine>,4> engines;
    double energy=0,spread=0;
    EngineCase(const Patch& p,double rate,bool resource,bool shared=false,bool parallel=false) {
        const auto tables=filterFixture(parallel);
        for(auto& engine:engines) {
            engine=std::make_unique<Engine>(rate);
            if(resource)check(engine->setTI2FilterTables(tables),"authored filter fixture accepted");
            check(engine->setPatch(p),"authored patch accepted");engine->prepare(rate);
            check(engine->setSharedUnisonFilter(shared),"shared topology policy set while idle");
        }
        check(engines[0]->setPairedFilterProcessing(false),"scalar opt-out accepted while idle");
        check(engines[2]->setPairedFilterProcessing(true),"explicit admission accepted while idle");
        check(engines[3]->setNeonVoiceBatching(true)==Engine::supportsNeonVoiceBatching(),
              "NEON policy enabled only where supported");
        engines[3]->prepare(rate);
    }
    void render(std::size_t frames) {
        std::array<std::array<std::array<float,257>,2>,4> audio{};
        // Different host segmentation also catches state lost at render entry.
        for(std::size_t at=0;at<frames;) {
            const auto n=std::min<std::size_t>(37,frames-at);
            engines[0]->render(audio[0][0].data()+at,audio[0][1].data()+at,n);at+=n;
        }
        for(std::size_t e=1;e<engines.size();++e) {
            engines[e]->render(audio[e][0].data(),audio[e][1].data(),frames);
            check(engines[e]->activeVoices()==engines[0]->activeVoices(),"voice admission and retirement match");
            for(unsigned channel=0;channel<2;++channel)
                check(std::memcmp(audio[0][channel].data(),audio[e][channel].data(),frames*sizeof(float))==0,
                      "default/explicit dispatch is bit-exact to scalar, including signed zero");
        }
        for(unsigned channel=0;channel<2;++channel)for(std::size_t i=0;i<frames;++i) {
            check(std::isfinite(audio[0][channel][i]),"finite authored audio");
            energy+=double(audio[0][channel][i])*audio[0][channel][i];
        }
        for(std::size_t i=0;i<frames;++i)spread+=std::abs(double(audio[0][0][i])-audio[0][1][i]);
    }
};
void engineParity() {
    constexpr std::array<FilterRouting,4> routes{{FilterRouting::serial,FilterRouting::serial6,
                                               FilterRouting::parallel,FilterRouting::split}};
    for(unsigned profile=0;profile<4;++profile)for(unsigned u=1;u<=8;++u)for(auto route:routes) {
        Patch p;p.oscillator1=Waveform::saw;p.oscillator2=Waveform::triangle;
        p.unison=UnisonCount(u);p.filterRouting=route;p.filterBalance=.37;
        p.cutoffHz=1700;p.cutoff2Hz=3100;p.gain=.05;p.amplitude={0,.003,.7,.003};
        // The shared design admits pairs when keytracking is off. When
        // enabled, different pitches can leave incompatible filter designs.
        p.keyTracking=u%2 ? 0. : .75;
        p.filter1Mode=u%2?FilterMode::lowpass12:FilterMode::lowpass24;
        p.filter2Mode=u%3?FilterMode::highpass12:FilterMode::lowpass24;
        if(profile==1){p.filter1Mode=FilterMode::analog1;p.filter2Mode=FilterMode::analog4;}
        if(profile==2)p.ti2ClassicFilters=false;
        if(profile==3)p.filter1Mode=p.filter2Mode=FilterMode::bypass;
        EngineCase test(p,u%2?44100:48000,profile!=2);
        allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
        test.render(0);test.render(37);
        for(auto& e:test.engines){e->noteOn(60,100);e->noteOn(67,93);e->noteOn(72,111);}
        test.render(257);
        check(!test.engines[3]->setNeonVoiceBatching(!Engine::supportsNeonVoiceBatching()),
              "voice batching changes rejected during notes or on unsupported platforms");
        for(auto& e:test.engines) {
            check(e->activeVoices()==3,"three held voices admitted");
            check(!e->setPairedFilterProcessing(false),"dispatch policy change rejected during notes");
            e->sustain(true);e->noteOff(67);
        }
        test.render(129);
        for(auto& e:test.engines){e->sustain(false);e->noteOff(60);}
        test.render(257);
        for(auto& e:test.engines)for(int note=36;note<55;++note)e->noteOn(note,101);
        test.render(65);
        for(auto& e:test.engines)check(e->activeVoices()==Engine::voiceCount,"voice-steal admission bounded");
        // Changing unison across the dispatch boundary preserves lane history
        // and initializes newly admitted lanes identically to the scalar path.
        for(unsigned next:{1u,8u,u}) {
            p.unison=UnisonCount(next);p.cutoffHz+=17;
            for(auto& e:test.engines)check(e->setPatch(p),"held unison/coefficient update accepted");
            test.render(129);
        }
        for(auto& e:test.engines)e->allNotesOff();
        test.render(257);test.render(257);
        for(auto& e:test.engines){e->panic();check(e->activeVoices()==0,"panic retires all admitted voices");e->noteOn(57,104);}
        test.render(129);
        allocation_probe::trackAllocations=false;
        check(allocation_probe::allocations==0,"events, paired/scalar render and held updates allocate nothing");
        check(test.energy>0,"authored Engine parity includes audible output");
    }
}
void sharedUnisonFilter() {
    const auto tables = filterFixture();
    for (const auto routing : {FilterRouting::serial, FilterRouting::parallel}) {
        for (const auto mode : {FilterMode::lowpass24, FilterMode::analog4}) {
            auto perLane = std::make_unique<Engine>();
            auto shared = std::make_unique<Engine>();
            auto splitBlocks = std::make_unique<Engine>();
            const Patch initial = [] {
                Patch patch;
                patch.oscillator1 = Waveform::saw;
                patch.oscillator2 = Waveform::triangle;
                patch.unison = UnisonCount::eight;
                patch.unisonDetuneCents = 20;
                patch.unisonStereoSpread = .8;
                patch.gain = .04;
                patch.amplitude = {0, .003, .7, .003};
                patch.ti2ClassicFilters = false;
                return patch;
            }();
            auto patch = initial;
            patch.filter1Mode = mode;
            patch.filter2Mode = FilterMode::lowpass12;
            patch.filterRouting = routing;
            patch.filterBalance = .37;
            for (auto* engine : {perLane.get(), shared.get(), splitBlocks.get()}) {
                check(engine->setTI2FilterTables(tables) && engine->setPatch(patch),
                      "shared filter fixture configures");
                check(engine->setSharedUnisonFilter(engine != perLane.get()), "policy sets while idle");
                engine->prepare(48000);
                engine->noteOn(60, 100);
            }
            check(!shared->setSharedUnisonFilter(false), "shared filter policy rejects held-note changes");
            std::array<float, 1000> left{}, right{}, refLeft{}, refRight{}, splitLeft{}, splitRight{};
            allocation_probe::allocations=0;
            allocation_probe::trackAllocations=true;
            const auto render = [&] {
                perLane->render(refLeft.data(), refRight.data(), refLeft.size());
                shared->render(left.data(), right.data(), left.size());
                for (std::size_t at=0; at<left.size(); at+=37) {
                    const auto frames=std::min<std::size_t>(37,left.size()-at);
                    splitBlocks->render(splitLeft.data()+at,splitRight.data()+at,frames);
                }
                check(left==splitLeft && right==splitRight,"shared stereo is independent of block segmentation");
            };
            render();
            double error=0, spread=0, energy=0;
            for (std::size_t i=0; i<left.size(); ++i) {
                check(std::isfinite(left[i]) && std::isfinite(right[i]),"shared output stays finite");
                error=std::max({error,std::abs(double(left[i])-refLeft[i]),std::abs(double(right[i])-refRight[i])});
                spread+=std::abs(left[i]-right[i]);
                energy+=std::abs(left[i])+std::abs(right[i]);
            }
            check(energy>.001 && spread>.001,"shared filtering keeps audible stereo spread");
            if(mode==FilterMode::analog4)check(error>1e-6,"shared Analog has a distinct nonlinear response");
            else check(error<1e-7,"linear filters commute with the fixed stereo mix");
            for (auto lanes : {UnisonCount::one, UnisonCount::two, UnisonCount::eight}) {
                patch.unison=lanes;
                for(auto* engine : {perLane.get(), shared.get(), splitBlocks.get()})
                    check(engine->setPatch(patch),"held unison transitions configure");
                render();
            }
            for(auto* engine : {perLane.get(), shared.get(), splitBlocks.get()}) {
                engine->panic();
                patch.unison=UnisonCount::one;
                check(engine->setPatch(patch),"one-lane null fixture configures");
                engine->noteOn(60,100);
            }
            render();
            check(left==refLeft && right==refRight,"Unison 1 is unchanged by shared filtering");
            allocation_probe::trackAllocations=false;
            check(allocation_probe::allocations==0,"shared filter events and rendering allocate nothing");
        }
    }
}

void sharedRecoveredParity() {
    constexpr std::array<FilterRouting,4> routes{{FilterRouting::serial,FilterRouting::serial6,
                                               FilterRouting::parallel,FilterRouting::split}};
    constexpr std::array<FilterMode,11> modes{{FilterMode::lowpass12,FilterMode::lowpass24,
        FilterMode::highpass12,FilterMode::highpass24,FilterMode::bandpass,FilterMode::notch,
        FilterMode::bypass,FilterMode::analog1,FilterMode::analog2,FilterMode::analog3,FilterMode::analog4}};
    // Identical topology in every Engine: scalar opt-out is the exact oracle.
    // The other policies may pair the two independent stereo histories, never
    // Unison inputs before their established sum/pan/normalization boundary.
    for(bool recovered:{false,true})for(auto route:routes)for(unsigned mode=0;mode<modes.size();++mode)
        for(unsigned count:{2u,3u,8u}) {
            Patch p;p.oscillator1=Waveform::saw;p.oscillator2=Waveform::triangle;
            p.unison=UnisonCount(count);p.unisonDetuneCents=27;p.unisonStereoSpread=.83;
            p.filterRouting=route;p.filter1Mode=modes[mode];p.filter2Mode=modes[(mode*3+2)%modes.size()];
            p.ti2ClassicFilters=recovered;p.ti2ParallelMix=true;p.ti2Serial6=mode%2;
            p.cutoffHz=1700;p.cutoff2Hz=3100;p.resonanceQ=6.7;p.resonance2Q=4.1;
            p.filterBalance=.37;p.keyTracking=.43;p.filterEnvelopeOctaves=.31;
            p.gain=.025;p.amplitude={0,.003,.7,.003};
            EngineCase test(p,count%2?44100:48000,true,true,true);
            allocation_probe::allocations=0;allocation_probe::trackAllocations=true;
            test.render(0);test.render(1);
            for(auto& e:test.engines){e->noteOn(48,81);e->noteOn(67,117);}
            test.render(257);
            for(double balance:{0.,1.,.37}) {
                p.filterBalance=balance;p.cutoffHz+=31;p.cutoff2Hz+=17;
                p.resonanceQ=.5+std::fmod(p.resonanceQ+.13,9.5);
                for(auto& e:test.engines)check(e->setPatch(p),"shared held coefficient/balance edit accepted");
                test.render(129);
            }
            // Bypass/recovered/Analog/generic paths retain their own history
            // during live Unison boundary changes and subsequent reentry.
            for(unsigned next:{1u,8u,count}) {
                p.unison=UnisonCount(next);
                for(auto& e:test.engines)check(e->setPatch(p),"shared live lane-boundary edit accepted");
                test.render(65);
            }
            const auto initialMode=p.filter1Mode;
            for(auto next:{FilterMode::bypass,FilterMode::analog4,initialMode}) {
                p.filter1Mode=next;
                for(auto& e:test.engines)check(e->setPatch(p),"shared live filter-mode fallback/reentry accepted");
                test.render(65);
            }
            for(bool next:{!recovered,recovered}) {
                p.ti2ClassicFilters=next;
                for(auto& e:test.engines)check(e->setPatch(p),"shared live generic/recovered fallback/reentry accepted");
                test.render(65);
            }
            for(auto& e:test.engines){e->sustain(true);e->noteOff(48);}
            test.render(129);
            for(auto& e:test.engines){e->sustain(false);e->noteOff(67);}
            test.render(257);test.render(257);
            for(auto& e:test.engines){e->panic();e->noteOn(57,104);}
            test.render(129);
            allocation_probe::trackAllocations=false;
            check(allocation_probe::allocations==0,"shared stereo paired/scalar events and render allocate nothing");
            if(recovered && mode==0)
                check(test.energy>0 && test.spread>0,"eligible shared recovered fixture has independent audible stereo");
            // Some authored Analog/mode combinations intentionally emit zero;
            // the dedicated shared and recovered fixtures establish audibility.
        }
}

void adaptivePolyphony() {
    auto engine=std::make_unique<Engine>();
    check(engine->setAdaptivePolyphony(true),"adaptive policy sets while idle");
    Patch light;
    check(engine->setPatch(light),"light preset configures");
    const auto lightCost=engine->patchComplexity();
    check(engine->adaptiveVoiceLimit()==Engine::voiceCount,"light preset keeps full polyphony");
    auto heavy=light;
    heavy.unison=UnisonCount::eight;
    heavy.filter1Mode=FilterMode::analog4;
    heavy.filter2Mode=FilterMode::lowpass24;
    const auto tables=filterFixture();
    check(engine->setTI2FilterTables(tables) && engine->setPatch(heavy),"heavy preset configures");
    const auto heavyCost=engine->patchComplexity();
    const auto heavyLimit=engine->adaptiveVoiceLimit();
    check(heavyCost>lightCost && heavyLimit<Engine::voiceCount,"heavy preset gets a lower limit");
    for(int note=40;note<65;++note)engine->noteOn(note,100);
    check(engine->activeVoices()==heavyLimit && engine->consumeVoiceSteal(),
          "adaptive note-on steals instead of exceeding its cap");
    check(!engine->setAdaptivePolyphony(false),"voice budget policy rejects held-note changes");
    engine->panic();
    check(engine->setSharedUnisonFilter(true),"adaptive policy can use shared filtering");
    check(engine->patchComplexity()<heavyCost && engine->adaptiveVoiceLimit()==heavyLimit,
          "shared chains reduce Virion work without changing the Access-factor note budget");
    check(engine->setPatch(light),"light preset restores full cap");
    for(int note=40;note<56;++note)engine->noteOn(note,100);
    auto analog=heavy;
    analog.unison=UnisonCount::one;
    check(engine->setPatch(analog) && engine->activeVoices()==16 && !engine->consumeVoiceSteal(),
          "a lower patch estimate lets held notes finish inside the hard lane cap");
    check(engine->setPatch(heavy) && engine->activeVoices()==2 && engine->activeSynthesisVoices()==16 &&
          engine->consumeVoiceSteal(),"a held Unison increase immediately trims to the hard lane cap");
    engine->noteOn(56,100);
    check(engine->activeVoices()==2 && engine->consumeVoiceSteal(),
          "new notes replace existing notes while above the lower patch estimate");
}

}
int main() {
    cascadePairs();engineParity();sharedUnisonFilter();sharedRecoveredParity();adaptivePolyphony();
    std::cout<<"PASS: paired/scalar Cascade histories, literal rounding/saturation, 128 ordinary + 264 shared Engine cases and noalloc";
#if defined(__aarch64__) && defined(__ARM_NEON)
    std::cout<<" (AArch64 NEON Unison-lane, shared-stereo and independent-note admission exercised)\n";
#else
    std::cout<<" (Engine dispatch scalar on this platform; direct Cascade pair fallback exercised)\n";
#endif
}
