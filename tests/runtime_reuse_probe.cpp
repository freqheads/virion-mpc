// Real synthesis/effects regression using original procedural resources only.
// Covers fractional delays, both effects paths, smoothing, filters and reset.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <virion/engine.hpp>
template <class T> void emit(T value) {
    if (!std::isfinite(double(value)))
        std::abort();
    std::fwrite(&value, sizeof(value), 1, stdout);
}

int main() {
    for (double rate : {8000., 44100., 48000., 96000., 192000.})
        for (int block : {1, 37, 128, 511})
            for (bool expanded : {false, true}) {
                virion::Engine dsp(rate);
                virion::Patch p;
                p.effects.expanded = expanded;
                p.effects.chorusMix = .3;
                p.effects.delayMix = .3;
                p.effects.delaySeconds = .007;
                p.effects.reverbMix = .2;
                p.effects.distortionMix = .2;
                p.effects.drive = 3;
                p.effects.eqMidGainDb = 6;
                p.effects.eqLowGainDb = -4;
                p.effects.eqHighGainDb = 3;
                dsp.setPatch(p);
                dsp.noteOn(48, 110);
                emit(rate);
                emit(block);
                std::array<float, 512> l{}, r{};
                for (int epoch = 0; epoch < 4; ++epoch) {
                    if (epoch == 1) {
                        p.effects.delaySeconds = .009;
                        p.effects.eqMidGainDb = -7;
                        dsp.setPatch(p);
                        dsp.noteOn(67, 93);
                    }
                    if (epoch == 2) {
                        dsp.noteOff(48);
                        dsp.noteOff(67);
                    }
                    if (epoch == 3) {
                        dsp.panic();
                        dsp.noteOn(60, 100);
                    }
                    for (int at = 0; at < 12000; at += block) {
                        int n = std::min(block, 12000 - at);
                        dsp.render(l.data(), r.data(), std::size_t(n));
                        for (int j = 0; j < n; ++j) {
                            emit(l[j]);
                            emit(r[j]);
                        }
                    }
                }
            }
}
