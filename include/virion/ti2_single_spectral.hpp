#pragma once
#include "virion/ti2_classic.hpp"
// Semantic single-source spectral kernel (P4F84D..4F889). Caller owns
// source selection, gate, pulse-width/phase controls, pitch setup and table selection.
// Input state is after pitch/source coefficient setup and before work priming.
// Coupled beginBlock workX[5]/workY[2] primes must not be applied here.
// Supported contract: shape0 spectral source, exactly 64 output words.
namespace virion::ti2::classic_detail {
template <class Memory> struct SingleSpectralLoop : ClassicSpectralLoop<Memory> {
    using Base = ClassicSpectralLoop<Memory>;
    using Base::a;
    using Base::b;
    using Base::Base;
    using Base::crosses;
    using Base::deferredPitchUpdate;
    using Base::e;
    using Base::init;
    using Base::logicalleft;
    using Base::mul;
    using Base::r;
    using Base::residualTail;
    using Base::skips;
    using Base::X;
    using Base::x0;
    using Base::x1;
    using Base::Y;
    using Base::y0;
    using Base::y1;
    void spectralPhaseSingle() {
        b = X(r[1]--) * Q;
        y0 = word(a);
        a = wrap(a + y1 * Q);
        x0 = Y(r[1]);
        x1 = X(r[1]++);
        b = wrap(b + mul(y0, x0));
        x0 = Y(r[1]);
        b >>= 4;
        I phaseStore = word(a);
        a = wrap(a + y1 * Q);
        X(r[4], phaseStore);
        ++r[4];
        bool crossing = ext(a);
        r[2] = word(b) & 0xffffff;
        if (crossing && init) {
            Y(0x46a58, r[2]);
            Y(0x46a59, low(b));
            deferredPitchUpdate();
        }
        // Word-only logical shift preserves B0; following full ASR halves its fractional part.
        b = logicalleft(b, 1);
        b >>= 1;
        I sample0 = X(r[2]++), sample1 = X(r[2]);
        I phase = word(a), frac = low(b);
        I interpolated = sample0 * Q + mul(frac, sample1 - sample0);
        if (crossing) {
            ++r[4];
            ++crosses;
            I correction = X(r[4]--), residue = Y(r[4]);
            a = interpolated;
            y0 = correction;
            x1 = X(r[0]);
            ++r[0];
            b = -residue * Q;
            y1 = Y(r[1]--);
            X(r[5], correction);

            x0 = X(r[1]);
            ++r[1];
            Y(r[4]--, word(b));
            b = wrap(b + mul(correction, x0));
            y0 = word(a);
            b = wrap(b + mul(y1, y0));
        } else {
            I originalX1 = x1;
            a = interpolated;
            b = mul(originalX1, phase);
            X(r[5], phase);

            x1 = X(r[0]);
            ++r[0];
            y1 = Y(r[4]--);
            b = wrap(b + y1 * Q);
            x1 = word(a);
            y0 = Y(r[1]);
            b = wrap(b + mul(x1, y0));
        }
        x1 = Y(r[0]--);
    }
    void renderSingle() {
        for (unsigned sample = 0; sample < 64; ++sample) {
            I old = word(b);
            b = x0 * Q;
            X(r[0], old);
            y1 = Y(r[5]);
            if (e)
                spectralPhaseSingle();
            else
                ++skips;
            residualTail();
            I output = word(a);
            a = X(r[3]) * Q;
            Y(r[6]++, output);
        }
        ++r[4];
        Y(r[0] + 12, Y(r[4]));
        X(r[0] + 14, Y(0xb20));
        Y(r[0] + 14, Y(0xb23));
    }
};
} // namespace virion::ti2::classic_detail
namespace virion::ti2 {
struct SingleSpectralBlock : ClassicSpectralBlock {
    unsigned crosses = 0, skips = 0;
    bool renderSingle(const OscillatorTables &tables, int32_t prior, bool refreshFirst) {
        if (!tables.hasClassic || !tables.hasClassicPitch || controls[0x46a50 - 0x46a45] != 0x559 ||
            controls[0x46a5c - 0x46a45] != 64)
            return false;
        valid = true;
        priorWorkY = prior;
        auto seed = classic_setup::primeBlock(state, prior);
        state.workY[1] = state.voiceY[14];
        MemoryView memory{*this, tables};
        classic_detail::SingleSpectralLoop<MemoryView> loop(memory);
        loop.r = {0x67, 0xb20, 0, 0x6a, 0xb1c, 0x6a, 0xc00, 0};
        loop.a = seed.accumulatorA;
        loop.b = seed.accumulatorB;
        loop.x0 = seed.x0;
        loop.x1 = seed.x1;
        loop.y0 = 64;
        loop.y1 = seed.y1;
        loop.e = seed.extension;
        loop.init = refreshFirst;
        loop.renderSingle();
        crosses = loop.crosses;
        skips = loop.skips;
        return valid;
    }
};
} // namespace virion::ti2
