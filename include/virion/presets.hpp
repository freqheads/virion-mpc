#pragma once
#include "patch.hpp"
#include <string_view>

namespace virion::presets {
inline constexpr std::array<std::string_view, 6> names{{"init", "pluck", "pad", "bass", "brass", "motion"}};
inline Patch make(std::string_view name) {
    Patch patch;
    if (name == "pluck") {
        patch.cutoffHz = 260; patch.filter1Mode = FilterMode::lowpass24;
        patch.filterEnvelopeOctaves = 5.0; patch.keyTracking = 0.5;
        patch.amplitude = {0.002, 0.45, 0.12, 0.25}; patch.filterEnvelope = {0.001, 0.3, 0.0, 0.15};
        patch.effects.delayMix = 0.2; patch.effects.delaySync = true; patch.effects.delayBeats = 0.75;
        patch.effects.reverbMix = 0.15;
    } else if (name == "pad") {
        patch.detuneCents = 12; patch.cutoffHz = 1600; patch.cutoff2Hz = 90;
        patch.filter1Mode = FilterMode::lowpass24; patch.filter2Mode = FilterMode::highpass12;
        patch.amplitude = {0.35, 0.6, 0.8, 1.5}; patch.filterEnvelope = {1.2, 1.0, 0.3, 1.5};
        patch.filterEnvelopeOctaves = 1.5; patch.subLevel = 0.12;
        patch.lfos[0].rateHz = 0.16; patch.lfos[1].rateHz = 0.11;
        patch.modulationMatrix[0] = {ModSource::lfo1, {{{ModDestination::cutoff1,0.6}}}};
        patch.modulationMatrix[1] = {ModSource::lfo2, {{{ModDestination::pan,0.45}}}};
        patch.effects.chorusMix = 0.35; patch.effects.reverbMix = 0.3; patch.effects.reverbSize = 0.85;
    } else if (name == "bass") {
        patch.oscillator2 = Waveform::pulse; patch.pulseWidth = patch.pulseWidth2 = 0.35;
        patch.subLevel = 0.4; patch.detuneCents = 0; patch.cutoffHz = 180;
        patch.filter1Mode = FilterMode::lowpass24; patch.resonanceQ = 1.3;
        patch.filterEnvelopeOctaves = 4; patch.keyTracking = 0.5;
        patch.amplitude = {0.003, 0.25, 0.4, 0.1}; patch.filterEnvelope = {0.001, 0.2, 0.0, 0.08};
        patch.effects.drive = 4; patch.effects.distortionMix = 0.25;
    } else if (name == "brass") {
        patch.detuneCents = 5; patch.cutoffHz = 500; patch.filterEnvelopeOctaves = 3;
        patch.resonanceQ = 0.9; patch.velocityToCutoff = 1;
        patch.amplitude = {0.04, 0.18, 0.7, 0.22}; patch.filterEnvelope = {0.06, 0.25, 0.5, 0.2};
        patch.lfos[0].rateHz = 5.0;
        patch.modulationMatrix[0] = {ModSource::lfo1, {{{ModDestination::pitch,0.05}}}};
        patch.modulationMatrix[1] = {ModSource::aftertouch, {{{ModDestination::cutoff1,2.0}}}};
        patch.effects.reverbMix = 0.12;
    } else if (name == "motion") {
        patch.oscillator1 = Waveform::pulse; patch.oscillator2 = Waveform::saw;
        patch.filter1Mode = FilterMode::bandpass; patch.filter2Mode = FilterMode::lowpass24;
        patch.filterRouting = FilterRouting::parallel; patch.filterBalance = 0.6;
        patch.cutoffHz = 900; patch.cutoff2Hz = 1800; patch.resonanceQ = 2;
        patch.amplitude = {0.03, 0.25, 0.6, 0.7}; patch.noiseLevel = 0.03;
        patch.lfos[0] = {LfoWave::triangle, 1.0, true, 2.0};
        patch.lfos[1] = {LfoWave::sine, 0.3, false, 1.0};
        patch.modulationMatrix[0] = {ModSource::lfo1, {{{ModDestination::cutoff1,1.5}}}};
        patch.modulationMatrix[1] = {ModSource::lfo2, {{{ModDestination::pulseWidth,0.25}}}};
        patch.modulationMatrix[2] = {ModSource::envelope1, {{{ModDestination::cutoff2,1.0}}}};
        patch.modulationMatrix[3] = {ModSource::modWheel, {{{ModDestination::pan,0.5}}}};
        patch.effects.drive = 2; patch.effects.distortionMix = 0.1;
        patch.effects.chorusMix = 0.25; patch.effects.delayMix = 0.25;
        patch.effects.delaySync = true; patch.effects.reverbMix = 0.15;
    }
    return patch;
}
} // namespace virion::presets
