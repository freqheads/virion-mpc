#pragma once
#include "virion/patch.hpp"

namespace virion::desktop::sound_actions {
inline Waveform& wave(Patch& patch, unsigned index) noexcept {
    return index == 0 ? patch.oscillator1 : index == 1 ? patch.oscillator2 : patch.oscillator3;
}
inline Waveform wave(const Patch& patch, unsigned index) noexcept {
    return index == 0 ? patch.oscillator1 : index == 1 ? patch.oscillator2 : patch.oscillator3;
}
inline unsigned algorithm(const Patch& patch, unsigned index) noexcept {
    if (wave(patch, index) == Waveform::wavetable) {
        const auto grain = patch.ti2GrainMode[index];
        return grain >= 4 && grain <= 7 ? grain : patch.ti2WavePWM[index] ? 3 : 2;
    }
    return wave(patch, index) == Waveform::saw && patch.ti2HyperSaw[index] ? 1 : 0;
}
// Same mode transitions as the MPC's activateClassic/activateOscillatorType.
// Per-source native admission is kept by the VST3 wrapper, as on MPC.
inline void selectAlgorithm(Patch& patch, unsigned index, unsigned type) noexcept {
    if (index >= 3 || type > 7) return;
    const auto previous = wave(patch, index);
    if (type == 0 && previous <= Waveform::triangle) {
        patch.classicShapes[index] = previous == Waveform::saw ? 64. / 127. : previous == Waveform::pulse ? 1. : 0.;
        if (previous == Waveform::sine || previous == Waveform::triangle) {
            patch.classicWaveIds[index] = previous == Waveform::triangle ? 1 : 0;
            patch.classicWaveBlends[index] = 0.;
        }
    }
    patch.ti2HyperSaw[index] = type == 1;
    patch.ti2WavePWM[index] = type == 3;
    patch.ti2GrainMode[index] = type >= 4 ? std::uint8_t(type) : 0;
    wave(patch, index) = type == 0 ? Waveform::classic : type == 1 ? Waveform::saw : Waveform::wavetable;
}
inline double classicRaw(const Patch& patch, unsigned index) noexcept {
    const auto current = wave(patch, index);
    return current == Waveform::saw ? 64. : current == Waveform::pulse ? 127. :
           current == Waveform::classic ? patch.classicShapes[index] * 127. : 0.;
}
inline double classicShape(const Patch& patch, unsigned index) noexcept {
    const auto raw = classicRaw(patch, index);
    return raw <= 64. ? raw * 50. / 64. : 50. + (raw - 64.) * 50. / 63.;
}
inline double& width(Patch& patch, unsigned index) noexcept {
    return classicWidthSource(true, patch.ti2OscillatorMix, patch.oscillator3, index) == 1 ? patch.pulseWidth2 : patch.pulseWidth;
}
inline double width(const Patch& patch, unsigned index) noexcept {
    return classicWidthSource(patch, index) == 1 ? patch.pulseWidth2 : patch.pulseWidth;
}
inline void setClassicShape(Patch& patch, unsigned index, double shape) noexcept {
    selectAlgorithm(patch, index, 0);
    patch.classicShapes[index] = (shape <= 50. ? shape * 64. / 50. : 64. + (shape - 50.) * 63. / 50.) / 127.;
}
inline double classicDual(const Patch& patch, unsigned index) noexcept {
    if (classicRaw(patch,index)>=64.-1e-5) return 1.-2.*width(patch,index);
    const auto current=wave(patch,index);
    if (current==Waveform::sine) return 0.;
    if (current==Waveform::triangle) return 1./63.;
    return (patch.classicWaveIds[index]+patch.classicWaveBlends[index])/63.;
}
inline void setClassicDual(Patch& patch, unsigned index, double value) noexcept {
    const bool spectral = classicRaw(patch, index) < 64. - 1e-5;
    selectAlgorithm(patch, index, 0);
    if (spectral) {
        auto position = std::clamp(value * 63., 0., 63.);
        if (std::abs(position - std::round(position)) < 1e-6) position = std::round(position);
        patch.classicWaveIds[index] = std::uint8_t(position);
        patch.classicWaveBlends[index] = position - patch.classicWaveIds[index];
    } else {
        width(patch, index) = .5 * (1. - value);
        patch.ti2ClassicPulseWidth = true;
    }
}
} // namespace virion::desktop::sound_actions
