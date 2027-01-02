#include "virion/effects.hpp"
#include "allocation_probe.hpp"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
using namespace virion;
using Audio = std::array<Stereo, 3001>;
void check(bool value, const char* message) {
    if (!value) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
bool near(double a, double b) { return std::abs(a-b) < 1e-13; }
struct Case {
    unsigned mode = 2;
    bool imported = true, curve = false;
    double mix = 1, feedback = 0, bandwidth = 20;
    Stereo input{.25, .125};
};
EffectsSettings settings(const Case& c) {
    EffectsSettings s;
    s.expanded = false;
    s.chorusMix = s.reverbMix = s.distortionMix = s.phaserMix = 0;
    s.delayMode = static_cast<std::uint8_t>(c.mode);
    s.delayType = 0; s.delaySeconds = .02; s.delaySync = false;
    s.delayMix = c.mix; s.delayFeedback = c.feedback;
    s.delayModDepthMs = s.delayColor = 0;
    s.delayBandwidthHz = c.bandwidth;
    return s;
}
Audio pulse(const Case& c) {
    Effects fx;
    fx.prepare(48000);
    std::array<std::int32_t,33> curve{};
    for (unsigned i=0; i<curve.size(); ++i) curve[i]=std::int32_t(i*i*8191);
    fx.setTI2SendCurve(c.curve ? &curve : nullptr, true, false);
    fx.setSettings(settings(c), 120, true, c.imported);
    Audio result{};
    allocation_probe::allocations=0; allocation_probe::trackAllocations=true;
    for (std::size_t i=0; i<result.size(); ++i)
        result[i]=fx.process(i==0 ? c.input : Stereo{});
    allocation_probe::trackAllocations=false;
    check(!allocation_probe::allocations, "Classic pulse processing allocates nothing");
    for (const auto frame : result)
        check(std::isfinite(frame.left) && std::isfinite(frame.right), "finite Classic pulse");
    return result;
}
void same(const Audio& a, const Audio& b, const char* message) {
    for (std::size_t i=0; i<a.size(); ++i)
        check(a[i].left==b[i].left && a[i].right==b[i].right, message);
}
void verifyClockedSimpleDelay() {
    for (const double rate : {44100., 48000.}) {
        Effects fx;
        fx.prepare(rate);
        Case c;
        c.mode=1;
        auto s=settings(c);
        s.delaySync=true;
        s.delayBeats=3.;
        fx.setSettings(s,90.,true,true);
        const auto expected=unsigned(rate*.5);
        for (unsigned frame=0;frame<=expected+1;++frame) {
            const auto result=fx.process(frame==0 ? c.input : Stereo{});
            const double sample=frame==expected ? .1875 : 0.;
            check(near(result.left,sample) && near(result.right,sample),
                  "three-beat imported Classic Simple folds twice into the delay buffer");
        }
        fx.reset();
        fx.setSettings(s,90.,true,false);
        for (unsigned frame=0;frame<=expected+1;++frame) {
            const auto result=fx.process(frame==0 ? c.input : Stereo{});
            check(result.left==0. && result.right==0.,
                  "native-authored Classic keeps its complete clock period");
        }
    }
}

double earlyDryGain(double rate, Case c, unsigned type, bool routed,
                    bool expanded=false, bool research=false) {
    Effects fx;
    fx.prepare(rate);
    std::array<std::int32_t,33> curve{};
    fx.setTI2SendCurve(c.curve ? &curve : nullptr);
    fx.setTI2ResearchModels(research);
    fx.setTILegacyModules(routed ? Effects::tiLegacyModuleForMatrixDestination(70) : 0);
    auto s=settings(c);
    s.delayType=static_cast<std::uint8_t>(type);
    s.expanded=expanded;
    fx.setSettings(s,120.,true,c.imported);
    return fx.process(c.input).left/c.input.left;
}
void verifySelectiveClassicSend() {
    for (const double rate : {44100., 48000., 96000.}) {
        Case c;
        c.curve=true;
        for (unsigned mode : {1u, 2u, 3u, 4u, 5u}) {
            c.mode=mode;
            for (unsigned raw : {0u, 32u, 90u, 96u, 126u, 127u}) {
                c.mix=raw/127.;
                check(near(earlyDryGain(rate,c,0,true),earlyDryGain(rate,c,0,false)),
                      "selective Simple and Ping Pong keep the Classic dry Send gain");
            }
        }
        c.mix=90./127.;
        const double linearDry=1.-c.mix;
        c.mode=6;
        check(near(earlyDryGain(rate,c,0,true),linearDry),"selective pattern keeps its dry gain");
        c.mode=1;
        c.imported=false;
        check(near(earlyDryGain(rate,c,0,true),linearDry),"native-authored delay keeps its dry gain");
        c.imported=true;
        c.curve=false;
        check(near(earlyDryGain(rate,c,0,true),linearDry),"missing Send table keeps the fallback");
    }
}
void verifyTapeDrySend() {
    for (const double rate : {44100.,48000.}) {
        for (unsigned type : {1u,2u,3u}) {
            Case c;
            c.mode=0; // Tape selectors are independent of the Classic Delay Mode.
            for (unsigned raw : {0u,32u,90u,96u,112u,126u,127u}) {
                c.mix=raw/127.;
                const double expected=raw==0 ? 1. : ti2::tapeDelayDryWeight(c.mix);
                check(near(earlyDryGain(rate,c,type,false),expected),
                      "ordinary imported Tape uses the shared dry send");
                check(near(earlyDryGain(rate,c,type,true),expected),
                      "selectively routed imported Tape uses the shared dry send");
            }
            c.mix=90./127.;
            const double linear=1.-c.mix;
            check(near(earlyDryGain(rate,c,type,false,true),
                       type==1 ? ti2::tapeDelayDryWeight(c.mix) : linear),
                  "Expanded Tape retains its existing dry gain");
            check(near(earlyDryGain(rate,c,type,false,false,true),linear),
                  "research Tape retains its linear dry gain");
            c.imported=false;
            check(near(earlyDryGain(rate,c,type,false),linear),
                  "native-authored Tape retains its linear dry gain");
        }
    }
}
}

int main() {
    Case c;
    const auto ratio=pulse(c);
    for (unsigned i=0; i<ratio.size(); ++i) {
        check(near(ratio[i].left, i==960 ? .1875 : 0), "2:1 left tap reads the mono input at full delay");
        check(near(ratio[i].right, i==480 ? .1875 : 0), "2:1 right tap reads the same mono input at half delay");
    }
    c.mode=1;
    const auto simple=pulse(c);
    for (unsigned i=0; i<simple.size(); ++i)
        check(near(simple[i].left, i==960 ? .1875 : 0) &&
              near(simple[i].right, i==960 ? .1875 : 0), "Simple delay returns dual mono");

    c.mode=2; c.input={.25,-.25};
    const auto cancelled=pulse(c);
    for (auto frame : cancelled)
        check(frame.left==0 && frame.right==0, "opposite-polarity input cancels in the mono send");
    c=Case{}; c.imported=false;
    const auto native=pulse(c);
    check(native[480].left==0 && native[480].right==0 &&
          near(native[960].left,.25) && near(native[960].right,.125),
          "native-authored fallback keeps its existing stereo timing");

    c=Case{}; c.input={.25,0}; c.feedback=.95*(64./127.);
    for (unsigned mode : {1u,2u}) {
        c.mode=mode;
        const auto feedback=pulse(c);
        check(near(feedback[960].left,.125) && near(feedback[1920].left,.0625) &&
              near(feedback[2880].left,.03125), "raw64 feedback halves each full-delay cycle");
        if (mode==1)
            check(near(feedback[960].right,.125) && near(feedback[1920].right,.0625),
                  "Simple delay shares the mono feedback history");
        else
            check(near(feedback[480].right,.125) && near(feedback[1440].right,.0625) &&
                  near(feedback[2400].right,.03125), "2:1 reads offset taps from the long feedback cycle");
    }
    for (unsigned raw : {19u,55u,95u,123u}) {
        c=Case{}; c.curve=true; c.mix=raw/127.; c.mode=1;
        const auto first=pulse(c);
        c.mode=2;
        const auto second=pulse(c);
        check(first[960].right==second[480].right,
              "Simple and 2:1 use the same nonlinear TI send response");
        check(first[0].left==second[0].left && first[0].right==second[0].right,
              "Simple and 2:1 use the same dry send weight");
    }
    const std::array<unsigned, 3> rightTapFrames{720, 240, 840};
    for (unsigned mode : {3u, 4u, 5u}) {
        c=Case{};
        c.mode=mode;
        c.feedback=.95*(64./127.);
        const auto right=rightTapFrames[mode-3];
        const auto pingPong=pulse(c);
        constexpr std::array<double, 3> echoes{.1875, .09375, .046875};
        Audio expected{};
        for (unsigned echo=0; echo<echoes.size(); ++echo) {
            expected[(echo+1)*960].left=echoes[echo];
            expected[right+echo*960].right=echoes[echo];
        }
        for (unsigned frame=0; frame<pingPong.size(); ++frame) {
            check(near(pingPong[frame].left,expected[frame].left) &&
                  near(pingPong[frame].right,expected[frame].right),
                  "imported Ping Pong ratios read separate taps from one full-delay feedback cycle");
        }
        c.curve=true;
        c.mix=53./127.;
        const auto weighted=pulse(c);
        c.mode=1;
        const auto weightedSimple=pulse(c);
        check(weighted[0].left==weightedSimple[0].left && weighted[0].right==weightedSimple[0].right &&
            weighted[right].right==weightedSimple[960].right,
            "imported Ping Pong and Simple use the same recovered send weights");
        c.mode=mode;
        c.mix=0.;
        const auto bypassed=pulse(c);
        check(bypassed[0].left==c.input.left && bypassed[0].right==c.input.right &&
            bypassed[right].right==0. && bypassed[960].left==0.,
            "Ping Pong Send zero keeps dry stereo and skips feedback");
    }
    c=Case{}; c.curve=true;
    const auto narrow=pulse(c);
    c.bandwidth=18000;
    same(narrow,pulse(c),"inactive tape bandwidth cannot change ordinary Classic 2:1");
    c.mix=0;
    const auto off=pulse(c);
    check(off[0].left==c.input.left && off[0].right==c.input.right,
          "zero send retains exact dry stereo");
    for (unsigned i=1; i<off.size(); ++i)
        check(off[i].left==0 && off[i].right==0, "zero send has no new tail");

    Effects a,b;
    a.prepare(48000); b.prepare(48000);
    c=Case{}; c.feedback=.95*(64./127.);
    auto active=settings(c), previous=active; previous.delayMode=1;
    a.setSettings(active,120,true,true); b.setSettings(previous,120,true,true);
    allocation_probe::allocations=0; allocation_probe::trackAllocations=true;
    for (unsigned i=0; i<3001; ++i) {
        if (i==600) b.setSettings(active,120,true,true);
        const auto input=i==0 ? c.input : Stereo{};
        const auto x=a.process(input), y=b.process(input);
        if (i>=600) check(x.left==y.left && x.right==y.right,
                          "changing Simple to 2:1 retains the common mono feedback history");
    }
    allocation_probe::trackAllocations=false;
    check(!allocation_probe::allocations,"held Classic mode edit allocates nothing");
    verifyClockedSimpleDelay();
    verifySelectiveClassicSend();
    verifyTapeDrySend();
    std::cout << "PASS: imported Classic timing and feedback, shared Classic and Tape dry sends, profile nulls and allocation-free held edits\n";
}
