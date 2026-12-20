#pragma once
// Native fixed-point classic spectral source: phase crossings, interpolation,
// coupled residuals and history filtering. No firmware or opcode execution.
// Memory is a compact typed view supplied by the voice adapter. The optional
// research checker can instead bind captured state for independent validation.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
namespace virion::ti2::classic_detail {
using I = int64_t;
constexpr I Q = I(1) << 24, LO = -(I(1) << 23), HI = (I(1) << 23) - 1;
inline I s24(I v) {
    v &= 0xffffff;
    return v & 0x800000 ? v - Q : v;
}
inline I wrap(I v) {
    uint64_t u = uint64_t(v) & 0x00ffffffffffffffULL;
    return u & (uint64_t(1) << 55) ? I(u) - I(uint64_t(1) << 56) : I(u);
}
inline I clip(I v) { return std::clamp(v, LO, HI); }
inline I word(I v) { return clip(v >> 24); }
inline I rnd(I v) {
    I n = v >> 24, f = v & (Q - 1);
    return (n + (f > Q / 2 || (f == Q / 2 && (n & 1)))) * Q;
}
inline bool ext(I v) { return v < LO * Q || v > (HI * Q + Q - 1); }
inline I low(I v) { return s24(v); }
template <class Memory> struct ClassicSpectralLoop {
    Memory &memory;
    explicit ClassicSpectralLoop(Memory &view) : memory(view) {}
    std::array<int, 8> r{};
    I a = 0, b = 0, x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    bool e = true, init = true, pendingSecond = false, spectralSecond = false;
    unsigned crosses = 0, secondCrosses = 0, skips = 0;
    I X(int p) { return memory.readX(p); }
    I Y(int p) { return memory.readY(p); }
    void X(int p, I v) { memory.writeX(p, int32_t(s24(v))); }
    void Y(int p, I v) { memory.writeY(p, int32_t(s24(v))); }
    I mul(I u, I v) { return 2 * u * v; }
    I shiftl(I z, int n) { return wrap(I((uint64_t(z) << n) & 0x00ffffffffffffffULL)); }
    I logicalright(I z, int n) { return (z & ~(I(0xffffff) << 24)) | ((((z >> 24) & 0xffffff) >> n) << 24); }
    I logicalleft(I z, int n) {
        return (z & ~(I(0xffffff) << 24)) | (((((z >> 24) & 0xffffff) << n) & 0xffffff) << 24);
    }

    // Pitch table interpolation used only at the deferred first crossing.
    void pitchLookup() {
        x0 = word(a);
        y0 = Y(r[2]++);
        a = mul(y0, x0);
        b = Y(r[2]++) * Q;
        a = shiftl(a, 1);
        y0 = Y(r[2]++);
        I old = word(a);
        a = (s24((a >> 24) & y0) * Q) + (a & (Q - 1));
        x0 = old;
        b = wrap(b + x0 * (I(1) << 8)); // MAC #$10 => coefficient 2^-16, raw word scale 2^8
        x0 = word(a);
        y0 = Y(r[2]++);
        a = rnd(mul(y0, x0));
        x0 = Y(r[2]++);
        int n2 = Y(r[2]++);
        r[2] = word(b) & 0xffffff;
        a >>= 12;
        a = logicalleft(a, 2);
        a = wrap(a + x0 * Q);
        y1 = Y(r[2]);
        r[2] += n2;
        x1 = Y(r[2]);
        r[2] = word(a) & 0xffffff;
        a = low(a) * Q;
        x0 = Y(r[2]++);
        b = mul(x0, y1);
        x0 = word(b);
        y0 = Y(r[2]++);
        a = logicalright(a, 1);
        b = Y(r[2]++) * Q;
        b = wrap(b - y0 * Q);
        y1 = s24(a >> 24);
        I d = word(b);
        b = y0 * Q;
        y0 = d;
    }
    void interpolatePitchCoefficients() {
        Y(r[1], x0);
        a = I(r[6]) * Q;
        a -= 0xc00 * Q;
        x0 = Y(0x55fda);
        a >>= (x0 & 63);
        a = shiftl(a, 23);
        I alpha = word(a);
        a = y1 * Q;
        x0 = alpha;
        a -= y0 * Q;
        I diff = word(a);
        a = y0 * Q;
        y0 = diff;
        a = wrap(a + mul(y0, x0));
        x0 = Y(r[2]);
        I interp = word(a);
        a = mul(x1, x0);
        y1 = interp;
        x0 = word(a);
        Y(r[5]++, word(a));
        a = Y(0xe) * Q;
        a = wrap(a + mul(x0, y1));
        Y(r[5]--, word(a));
        x0 = low(a);
        a = LO * Q;
        a = wrap(a + x0 * Q);
        x1 = Y(r[1]);
        x0 = s24(a >> 24);
        a = mul(x1, x0);
        X(r[5]++, word(a));
        a = -mul(y1, x1);
        X(r[5]--, word(a));
        --r[5];
    }
    void deferredPitchUpdate() {
        I savedFraction = low(b);
        int savedR2 = r[2];
        r[2] = 0x469da;
        a = Y(0x46a5a) * Q;
        x0 = Y(0x46a5e);
        a -= x0 * Q;
        x0 = Y(0x46a45);
        a += x0 * Q;
        pitchLookup();
        b = wrap(b + mul(y1, y0));
        Y(r[5]++, x0);
        x0 = 0;
        Y(0xe, 0);
        y1 = Y(0x46a47);
        y0 = Y(0x46a49);
        x0 = Y(0x46a53);
        interpolatePitchCoefficients();
        x1 = word(b);
        b = 0x46a04 * Q;
        b = wrap(b + x1 * 128);
        r[0] += 6;
        r[2] = word(b) & 0xffffff;
        a = low(b) * Q;
        a = logicalright(a, 1);
        r[5] += 6;
        y0 = Y(r[2]++);
        b = Y(r[2]++) * Q;
        b -= y0 * Q;
        y1 = s24(a >> 24);
        I diff = word(b);
        b = y0 * Q;
        y0 = diff;
        b = wrap(b + mul(y1, y0));
        --r[5];
        x0 = X(r[5]++);
        y1 = word(b);
        b = mul(x0, y1);
        r[5] -= 6;
        Y(r[0], word(b));
        r[0] -= 6;
        Y(r[0], x1);
        r[2] = savedR2;
        b = (b & ~(Q - 1)) + (savedFraction & (Q - 1));
        x0 = 0;
        init = false;
    }
    // Conditional deferred refresh for the second oscillator, reached only by an extended residue.
    void deferredSecondPitchUpdate() {
        Y(0x46a59, s24(b >> 24));
        r[2] = 0x469da;
        a = 0x4fa0 * Q;
        --r[0];
        a += (Y(0x46a5a) - Y(0x46a5e) + Y(0x46a46)) * Q;
        pitchLookup();
        b = wrap(b + mul(y1, y0));
        X(r[5]++, x0);
        Y(0xe, 1);
        y1 = Y(0x46a48);
        y0 = Y(0x46a4a);
        x0 = Y(0x46a54);
        interpolatePitchCoefficients();
        r[0] -= 6;
        y0 = Y(r[0]);
        r[0] += 6;
        a = 0x46a04 * Q + y0 * 128;
        --r[5];
        r[2] = word(a) & 0xffffff;
        x1 = word(b);
        X(r[5]++, word(b));
        a = low(a) * Q;
        y0 = Y(r[2]++);
        a = logicalright(a, 1);
        b = Y(r[2]++) * Q;
        b -= y0 * Q;
        y1 = s24(a >> 24);
        I delta = word(b);
        b = y0 * Q;
        y0 = delta;
        b = wrap(b + mul(y1, y0));
        x0 = word(b);
        b = mul(x1, x0);
        Y(r[0]++, word(b));
        y0 = Y(0x46a4b);
        x0 = X(r[5]--);
        a = shiftl(mul(y0, x0), 6);
        b = Y(0x46a59) * Q;
        Y(r[5]++, word(a));
        X(0xb21, word(a));
        if (a == 0)
            b = s24(0x801000) * Q;
    }
    void refreshSecondAtCrossing() {
        ++r[1];
        --r[5];
        deferredSecondPitchUpdate();
        a = Y(0x46a60) * Q;
        x0 = 0;
        if (a <= 0x100000 * Q)
            pendingSecond = false;
        ++r[5];
        y0 = Y(r[5]++);
        a = Y(r[1]--) * Q;
        x0 = Y(r[5]);
        x1 = X(r[5]--);
    }
    // Table coordinate = descriptor center + phase * descriptor scale, with exact fractional interpolation.
    void spectralPhase() {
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
        r[4] += 2;
        bool crossing = ext(a);
        r[2] = word(b) & 0xffffff;
        if (crossing && init)
            deferredPitchUpdate();
        // Word-only logical shift preserves B0; following full ASR halves its fractional part.
        b = logicalleft(b, 1);
        b >>= 1;
        I sample0 = X(r[2]++), sample1 = X(r[2]);
        I phase = word(a), frac = low(b);
        I interpolated = sample0 * Q + mul(frac, sample1 - sample0);
        if (crossing) {
            ++crosses;
            I correction = X(r[4]), residue = Y(r[4]);
            a = interpolated;
            y0 = correction;
            x1 = X(r[0]);
            r[0] += 6;
            b = -residue * Q;
            y1 = Y(r[1]--);
            X(r[5], correction);
            r[5] += 6;
            x0 = X(r[1]);
            r[1] += 2;
            Y(r[4]--, word(b));
            b = wrap(b + mul(correction, x0));
            y0 = word(a);
            b = wrap(b + mul(y1, y0));
        } else {
            I originalX1 = x1;
            a = interpolated;
            b = mul(originalX1, phase);
            X(r[5], phase);
            r[5] += 6;
            x1 = X(r[0]);
            r[0] += 6;
            y1 = Y(r[4]--);
            b = wrap(b + y1 * Q);
            x1 = word(a);
            y0 = Y(r[1]++);
            b = wrap(b + mul(x1, y0));
        }
        x0 = Y(r[0]);
        x1 = X(r[0]);
    }
    void spectralSecondCrossing() {
        // Spectral OSC2 crossing: retain parallel-load order and deferred pitch refresh.
        X(r[0]++, word(a));
        Y(r[4], y1);
        b = std::abs(b);
        x0 = X(r[1]);
        r[1] += 2;
        y1 = Y(r[5]);
        I savedB = word(b);
        b = y1 * Q;
        a = X(r[1]--) * Q;
        y0 = savedB;
        b = wrap(b + mul(y0, x0));
        x1 = X(r[1]);
        x0 = Y(r[1]);
        ++r[1];
        // The MAC consumes the old y1 before the parallel X-space load.
        a = wrap(a + mul(x0, y1));
        y1 = X(r[5]);
        a >>= 4;
        b = wrap(b + y1 * Q);
        y0 = Y(r[1]);
        r[1] -= 2;
        b = wrap(b + y1 * Q);
        r[2] = word(a) & 0xffffff;
        if (pendingSecond && ext(b)) {
            r[1] += 2;
            deferredSecondPitchUpdate();
            x0 = 0;
            pendingSecond = false;
            a = X(r[1]--) * Q;
            y1 = Y(r[5]);
            x1 = X(r[1]);
            x0 = Y(r[1]);
            ++r[1];
            a = wrap(a + mul(x0, y1));
            a >>= 4;
            y0 = Y(r[1]);
            r[1] -= 2;
            r[2] = word(a) & 0xffffff;
        }
        a = logicalleft(a, 1);
        Y(r[5], s24(b >> 24));
        a >>= 1;
        x0 = X(r[2]++);
        y1 = low(a);
        a = x0 * Q;
        a = wrap(a - mul(x0, y1));
        x0 = X(r[2]);
        a = wrap(a + mul(x0, y1));
        --r[1];
        x0 = Y(r[5]);
        r[5] -= 6;
        I sampled = word(a);
        a = mul(x1, x0);
        x0 = sampled;
        a = wrap(a + mul(y0, x0));
        b = Y(r[0]) * Q;
    }
    void secondPhase() {
        a = x1 * Q;
        x1 = X(r[4]--);
        I oldb = word(b);
        a = wrap(a + x0 * Q);
        b = X(r[4]++) * Q;
        y1 = oldb;
        bool crossing = ext(a);
        if (crossing)
            a = wrap(a + x1 * Q);
        if (!crossing) {
            X(r[0]++, word(a));
            Y(r[4], y1);
            a = Y(r[0]) * Q;
            b = X(r[0]) * Q;
            --r[1];
            r[5] -= 6;
        } else if (spectralSecond) {
            ++secondCrosses;
            spectralSecondCrossing();
        } else {
            ++secondCrosses;
            // Active helper6EB: triangular transform and original parallel state writes.
            X(r[0]++, word(a));
            Y(r[4], y1);
            b = wrap(2 * (std::abs(b) - (Q / 4) * Q));
            x0 = X(r[1]);
            r[1] += 2;
            y0 = Y(r[5]);
            I old = word(b);
            b = y0 * Q;
            x1 = X(r[5]++);
            y0 = old;
            b = wrap(b + mul(y0, x0));
            y0 = Y(r[5]++);
            b = wrap(b + x1 * Q);
            a = Y(r[1]--) * Q;
            b = wrap(b + x1 * Q);
            x0 = Y(r[5]);
            x1 = X(r[5]--);
            if (pendingSecond && ext(b))
                refreshSecondAtCrossing();
            y1 = s24(b >> 24);
            b = x0 * Q;
            b = rnd(wrap(b + mul(y1, y0)));
            y0 = X(r[5]--);
            if (b == 0)
                a = y0 * Q;
            else if (b < 0)
                a = -a;
            a = wrap(a + x1 * Q);
            x0 = X(r[1]);
            r[1] -= 2;
            a = wrap(a + mul(x0, y1));
            b = Y(r[0]) * Q;
            Y(r[5], y1);
            r[5] -= 6;
        }
        // Coupled difference/sum, preserving old B and old A memory writes.
        I oldA = word(a), oldB = word(b);
        a = wrap(a - b);
        X(r[0], oldB);
        Y(r[0]--, oldA);
        x0 = X(r[0]++);
        y0 = Y(r[4]--);
        b = wrap(b + y0 * Q);
        x1 = word(a);
        y0 = Y(r[0]);
        r[0] -= 6;
    }
    void historyFilter() {
        b = wrap(b + mul(x1, x0));
        --r[0];
        --r[0];
        I saved = word(b);
        b >>= 1;
        x1 = X(r[0]);
        x0 = Y(r[0]);
        b >>= 1;
        Y(r[0]--, saved);
        b >>= 1;
        y1 = X(r[0]);
        y0 = Y(r[0]);
        b >>= 1;
        Y(r[0], x1);
        X(r[0]++, y0);
        X(r[0]++, x0);
        b = wrap(b + y1 * (Q >> 4) + y0 * (Q >> 2) + x1 * (Q >> 4) + x1 * (Q >> 2) + x0 * (Q >> 2));
        ++r[0];
        x1 = Y(r[0]--);
    }
    void residualTail() {
        a = x1 * Q;
        y0 = Y(r[0]);
        y1 = X(r[0]++);
        I bword = word(b);
        a = wrap(a - mul(y1, x1));
        x0 = bword;
        Y(r[0]--, bword);
        a = wrap(a + mul(x0, y1));
        b = X(r[0]++) * Q;
        y1 = Y(r[4]--);
        b = wrap(b + mul(y1, y0));
        X(r[0]--, x1);
        y0 = Y(r[4]++);
        e = ext(b);
        if (e)
            b = wrap(b + y0 * Q);
    }
    void sawPitchRefresh() {
        ++r[1];
        --r[5];
        r[2] = 0x469da;
        a = (Y(0x46a5a) - Y(0x46a5e) + Y(0x46a45)) * Q;
        pitchLookup();
        b = wrap(b + mul(y1, y0));
        Y(r[5]++, x0);
        x0 = 0;
        Y(0xe, 0);
        y1 = Y(0x46a47);
        y0 = Y(0x46a49);
        x0 = Y(0x46a53);
        interpolatePitchCoefficients();
        x1 = word(b);
        b = wrap(0x46a04 * Q + x1 * 128);
        r[0] += 6;
        r[2] = word(b) & 0xffffff;
        a = logicalright(low(b) * Q, 1);
        r[5] += 6;
        y0 = Y(r[2]++);
        b = Y(r[2]++) * Q - y0 * Q;
        y1 = s24(a >> 24);
        I delta = word(b);
        b = y0 * Q;
        y0 = delta;
        b = wrap(b + mul(y1, y0));
        --r[5];
        x0 = X(r[5]++);
        y1 = word(b);
        b = mul(x0, y1);
        r[5] -= 6;
        Y(r[0], word(b));
        r[0] -= 6;
        Y(r[0], x1);
        b = Y(r[1]--) * Q;
        ++r[5];
        a = Y(0x46a5f) * Q;
        x0 = 0;
        if (a <= 0x100000 * Q)
            init = false;
    }
    void sawFirstPhase() {
        a = wrap(a + y1 * Q);
        b = X(r[1]--) * Q;
        y0 = Y(r[5]++);
        a = wrap(a + y1 * Q);
        bool crossing = ext(a);
        x0 = X(r[0]);
        r[0] += 6;
        y0 = Y(r[5]++);
        x0 = Y(r[5]);
        x1 = X(r[5]--);
        I phase = word(a);
        a = x0 * Q;
        X(r[4], phase);
        r[4] += 2;
        y1 = phase;
        if (crossing) {
            ++crosses;
            r[0] -= 6;
            if (init)
                sawPitchRefresh();
            x1 = X(r[4]);
            y1 = word(b);
            x0 = X(r[0]);
            r[0] += 6;
            b = Y(r[4]) * Q;
            b = -b;
            x0 = X(r[1]);
            r[1] += 2;
            y0 = Y(r[5]++);
            y0 = X(r[5]--);
            --r[5];
            I old = word(b);
            b = wrap(b + y0 * Q);
            Y(r[4]--, old);
            b = wrap(b - mul(y1, x1));
            X(r[5], x1);
            r[5] += 6;
            b = wrap(b + mul(x1, x0));
        } else {
            a = rnd(wrap(a + mul(y1, y0)));
            y0 = X(r[5]--);
            if (a == 0)
                b = y0 * Q;
            else if (a < 0)
                b = -b;
            b = wrap(b + x1 * Q);
            x0 = X(r[1]);
            r[1] += 2;
            y0 = Y(r[4]--);
            b = wrap(b + mul(x0, y1));
            X(r[5], y1);
            r[5] += 6;
            b = wrap(b + y0 * Q);
        }
        x0 = Y(r[0]);
        x1 = X(r[0]);
    }

    void render(bool saw = false) {
        for (int outer = 0; outer < 64; ++outer) {
            y0 = Y(0x46a5c);
            for (int inner = 0; inner < 2; ++inner) {
                I old = word(b);
                b = x0 * Q;
                X(r[0], old);
                y1 = Y(r[5]);
                if (e) {
                    if (saw)
                        sawFirstPhase();
                    else
                        spectralPhase();
                    secondPhase();
                    historyFilter();
                } else
                    ++skips;
                residualTail();
                I output = word(a);
                a = X(r[3]) * Q;
                y0 = output;
            }
            Y(r[6], y0);
            r[6] = 0xc00 + ((r[6] + 1) & 63);
        }
        r[4] += 2;
    }
};

} // namespace virion::ti2::classic_detail
