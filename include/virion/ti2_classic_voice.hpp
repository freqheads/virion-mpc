#pragma once
#include "virion/ti2_classic.hpp"
#include "virion/ti2_wavetable_phase.hpp"
#include <algorithm>
#include <cstddef>
#include <limits>
namespace virion::ti2 {
// Bounded, stable pitch 48k profile. Renderer flags are semantic inputs until
// their upstream selector producer has independent validation.
struct ClassicRawControls {
    unsigned shape = 0, midiNote = 69, wave = 0, width1 = 32, width2 = 32, fmAmount = 32, phase = 1;
    // A supplied allocation word can override the nonzero phase-control law.
    int32_t driftAmount = std::numeric_limits<int32_t>::min(), transpose = 0, resetFlag = 1;
    int32_t priorWorkY = -0x800000, refreshThreshold = 0x8100;
    bool known48kProfile = false, coupledSpectral = false;
    bool initialize = false, pendingSecond = false;
};
struct ClassicSpectralVoice {
    ClassicSpectralBlock block{};
    unsigned cursor = 64;
    int32_t lastOutput = 0;
    bool active = false, initialized = false;
    static int32_t word(int64_t x) { return classic_setup::signedWord(x); }
    static int32_t fmAmount(unsigned raw, const OscillatorTables &t) {
        if (raw > 127)
            throw std::out_of_range("classic FM amount");
        const auto u = std::min(0x7fffffu, (raw < 126 ? raw : 2 * raw - 126) << 16);
        const unsigned j = u >> 21, f = u & 0x1fffff;
        return t.classicFMcurve[j] +
               int32_t((int64_t(t.classicFMcurve[j + 1] - t.classicFMcurve[j]) * f) >> 21);
    }
    static int32_t effectiveDrift(const ClassicRawControls &c) {
        return c.driftAmount == std::numeric_limits<int32_t>::min() ? int32_t(c.phase * 16384u)
                                                                    : c.driftAmount;
    }
    struct Pitch {
        int32_t first, second, attenuation1, attenuation2;
    };
    static int32_t noteScale(const ClassicRawControls &c, const OscillatorTables &t) {
        constexpr int64_t Q = int64_t{1} << 24;
        const int64_t note = int64_t(c.midiNote) * 65536, scale = word(t.classicProfile[1]);
        const auto a = int64_t(c.transpose) * scale + 2 * scale * (note - 0x3c0000);
        const auto coordinate = (int64_t{0x46aaa} << 24) + (a >> 19);
        const auto first = t.hasRawPitch ? 0x46aa5 : 0x46aa7;
        const auto index = (coordinate >> 24) - first;
        const auto count = t.hasRawPitch ? t.noteScaleExtended.size() : t.classicNoteScale.size();
        if (index < 0 || index + 1 >= int64_t(count))
            throw std::out_of_range("classic note scale profile");
        const auto sample = [&](unsigned i) {
            return t.hasRawPitch ? t.noteScaleExtended[i] : t.classicNoteScale[i];
        };
        const auto fraction = (coordinate & 0xffffff) >> 1;
        return int32_t((int64_t(sample(unsigned(index))) * Q +
                        2 * fraction * (int64_t(sample(unsigned(index + 1))) - sample(unsigned(index)))) >>
                       24);
    }
    static int64_t commonPitch(const ClassicRawControls &c, const OscillatorTables &t) {
        constexpr int64_t Q = int64_t{1} << 24;
        const int64_t note = int64_t(c.midiNote) * 65536, fine = word(t.classicProfile[0]);
        const auto target = (0x362d0 * Q + (note + fine) * (int64_t{1} << 20)) >> 24;
        const auto increment = (2 * int64_t(effectiveDrift(c)) * noteScale(c, t)) >> 24;
        return target * Q + 2 * increment * word(t.classicProfile[2]);
    }
    static Pitch pitch(const ClassicRawControls &c, const OscillatorTables &t) {
        constexpr int64_t Q = int64_t{1} << 24;
        const auto full = commonPitch(c, t);
        const auto clipped = std::max(full, int64_t{0xc000} * Q);
        const auto second = (clipped >> 24) * Q;
        auto attenuation = [](int64_t p) {
            return int32_t(std::min(int64_t{0x7fffff},
                                    std::max(int64_t{0}, (int64_t{0xb8000} * (int64_t{1} << 24) - p) * 64) /
                                        (int64_t{1} << 24)));
        };
        return {int32_t(clipped >> 24), int32_t(second >> 24), attenuation(clipped), attenuation(second)};
    }
    bool eligible(const ClassicRawControls &c, const OscillatorTables &t) const {
        // Saw/Pulse are bounded to the raw-control profiles independently
        // validated against consecutive original blocks, not arbitrary shapes.
        if (c.shape != 0 &&
            !(((c.shape == 64 && c.width1 == 32) || (c.shape == 127 && c.width1 == 64)) && c.wave == 0 &&
              c.midiNote == 69 && c.width2 == 32 && c.fmAmount == 32 && c.phase == 1 && c.resetFlag == 1 &&
              c.refreshThreshold == 0x8100 && c.priorWorkY == -0x800000 && effectiveDrift(c) == 16384))
            return false;
        if (!c.known48kProfile || !c.coupledSpectral || c.wave >= 64 || c.width1 >= 128 || c.width2 >= 128 ||
            c.fmAmount >= 128 || c.midiNote >= 128 || c.phase == 0 || c.phase >= 128 || c.transpose != 0 ||
            effectiveDrift(c) < -0x800000 || effectiveDrift(c) > 0x7fffff || !t.hasClassic ||
            !t.hasClassicPitch)
            return false;
        // Validate table coordinates before entering the real-time arithmetic.
        // A syntactically valid alternate profile need not support every note.
        const int64_t note = int64_t(c.midiNote) * 65536;
        const int64_t scale = t.classicProfile[1];
        const auto coordinate =
            (int64_t(t.hasRawPitch ? 5 : 3) << 24) + ((2 * scale * (note - 0x3c0000)) >> 19);
        const auto index = coordinate >> 24;
        if (index < 0 ||
            index + 1 >= int64_t(t.hasRawPitch ? t.noteScaleExtended.size() : t.classicNoteScale.size()))
            return false;
        const auto candidate = pitch(c, t);
        for (const int64_t input :
             {int64_t(candidate.first) - 0xc000, int64_t(candidate.second) - 0xc000 + 0x4fa0}) {
            const auto exponent = ((4 * input * 0x555555) >> 24) >> 16;
            if (exponent < 0 || exponent >= 18)
                return false;
        }
        return true;
    }
    bool reset(const ClassicRawControls &c, const OscillatorTables &t) {
        active = false;
        initialized = false;
        cursor = 64;
        lastOutput = 0;
        block = {};
        if (!eligible(c, t) || !c.initialize)
            return false;
        // Ordinary spectral descriptor and reset-free scratch constants, not snapshots.
        block.state.workX[1] = -0x800000;
        block.state.workX[2] = -0x7ff000;
        block.state.workY[0] = 0x7fffff;
        block.state.workX[4] = word(int64_t(t.classic[c.wave].center) + int64_t(0x40082) * 16);
        block.state.workY[3] = t.classic[c.wave].scale;
        block.state.workX[7] = word(int64_t(t.classic[c.shape ? 13 : 1].center) + int64_t(0x40082) * 16);
        block.state.workY[6] = t.classic[c.shape ? 13 : 1].scale;
        classic_setup::resetNote(block.state, int32_t(c.phase << 16), c.resetFlag);
        active = true;
        return true;
    }
    bool begin(const ClassicRawControls &c, const OscillatorTables &t) {
        if (!eligible(c, t))
            return false;
        block.state.workX[4] = word(int64_t(t.classic[c.wave].center) + int64_t(0x40082) * 16);
        block.state.workY[3] = t.classic[c.wave].scale;
        const auto p = pitch(c, t);
        auto &v = block.controls;
        v.fill(0);
        auto set = [&](unsigned a, int32_t x) { v[a - 0x46a45] = x; };
        const auto target1 = int32_t(c.width1 * 66052u), target2 = int32_t(c.width2 * 66052u);
        const auto gains = classicSourceGains(int32_t(c.shape * 66052u), 0, p.attenuation1, true);
        const auto gain = gains[0];
        if (c.shape) {
            block.state.workX[3] = gains[1];
            block.state.workX[4] = block.state.workY[4] = gain;
        }
        set(0x46a45, p.first);
        set(0x46a46, p.second);
        set(0x46a47, target1);
        set(0x46a48, target2);
        set(0x46a49, block.state.voiceX[15]);
        set(0x46a4a, block.state.voiceY[15]);
        set(0x46a4b, fmAmount(c.fmAmount, t));
        set(0x46a53, gain);
        set(0x46a54, 0);
        set(0x46a55, p.attenuation1);
        set(0x46a56, p.attenuation2);
        set(0x46a5c, 2);
        set(0x46a5d, 64);
        set(0x46a5e, 0xc000);
        set(0x46a60, c.refreshThreshold);
        if (c.shape)
            set(0x46a5f, int32_t(c.shape * 66052u) - 0x400000);
        classic_setup::BlockControls b;
        b.pitch1 = p.first;
        b.pitch2 = p.second;
        b.target1 = target1;
        b.target2 = target2;
        b.previous1 = block.state.voiceX[15];
        b.previous2 = block.state.voiceY[15];
        b.fm = fmAmount(c.fmAmount, t);
        b.gain1 = gain;
        b.gain2 = 0;
        b.rateCorrection = 0xc000;
        b.initialize = c.initialize && !initialized;
        const bool cold = b.initialize;
        classic_setup::beginBlock(block.state, b, classic_setup::pitchTableView(t));
        if (cold) {
            if (c.shape)
                classic_setup::storeModulationTargets(block.state, target1, target2);
            set(0x46a49, target1);
            set(0x46a4a, target2);
        }
        if (!block.render(t, c.priorWorkY, c.pendingSecond, c.shape != 0))
            return false;
        initialized = true;
        block.finish();
        classic_setup::storeModulationTargets(block.state, target1, target2);
        block.postProcess(t.classicProfile[3], p.attenuation1, p.attenuation2);
        cursor = 0;
        return true;
    }
    // Controls latch only when the previous 64 sample vector is consumed. A caller
    // can split callbacks anywhere; lastOutput always means the last returned word.
    bool process(int32_t *output, std::size_t count, const ClassicRawControls &c, const OscillatorTables &t) {
        if (!active)
            return false;
        for (std::size_t i = 0; i < count; ++i) {
            if (cursor == 64 && !begin(c, t)) {
                active = false;
                return false;
            }
            output[i] = lastOutput = block.output[cursor++];
        }
        return true;
    }
};
} // namespace virion::ti2
