#pragma once

#include "virion/patch.hpp"
#include "DesktopSoundActions.hpp"
#include "virion/ti2_envelope_parameters.hpp"
#include "virion/ti2_phaser_parameters.hpp"
#include "virion/ti2_equalizer_parameters.hpp"
#include "virion/ti2_pitch_parameters.hpp"
#include "virion/ti2_distortion_parameters.hpp"
#include "virion/ti2_character_parameters.hpp"
#include "virion/ti2_live_parameter_bindings.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace virion::desktop {

// Desktop IDs are persistent DAW automation identities. Keep them independent
// of the MPC's generated parameter order and append new IDs instead of reusing.
enum class Mapping { linear, logarithmic };

struct Parameter {
    std::uint32_t id;
    const char* title;
    const char* units;
    std::int32_t steps;
    double minimum;
    double maximum;
    Mapping mapping;
    const char* const* choices;
    double (*read)(const Patch&) noexcept;
    void (*write)(Patch&, double) noexcept;
    // Set only for original-coordinate editors backed by native DSP admission.
    // A retained original byte or an approximate Hz carrier is insufficient.
    std::int16_t ti2OriginalOrdinal = -1;
    // A reviewed byte identity can exist before the complete processor path
    // has an admission guard. Keep that weaker claim distinct in the audit.
    std::int16_t ti2CoordinateOrdinal = -1;
    // Preserve the published ID for old state while removing Virion-only
    // controls from the host's visible, automatable parameter surface.
    bool legacyStorageOnly = false;

    double toPlain(double normalized) const noexcept {
        if (!std::isfinite(normalized) || normalized <= 0.) return minimum;
        if (normalized >= 1.) return maximum;
        if (steps != 0)
            return minimum + (maximum - minimum) * std::round(normalized * steps) / steps;
        if (mapping == Mapping::logarithmic)
            return minimum * std::pow(maximum / minimum, normalized);
        return minimum + (maximum - minimum) * normalized;
    }

    double toNormalized(double plain) const noexcept {
        if (!std::isfinite(plain) || plain <= minimum) return 0.;
        if (plain >= maximum) return 1.;
        if (mapping == Mapping::logarithmic)
            return std::log(plain / minimum) / std::log(maximum / minimum);
        const double normalized = (plain - minimum) / (maximum - minimum);
        return steps ? std::round(normalized * steps) / steps : normalized;
    }

    const char* choiceLabel(double normalized) const noexcept {
        if (!choices) return nullptr;
        const double safeValue = std::isfinite(normalized) ? std::clamp(normalized, 0., 1.) : 0.;
        return choices[static_cast<std::size_t>(std::round(safeValue * steps))];
    }
};

namespace detail {
constexpr Parameter legacyStorage(Parameter parameter) {
    parameter.legacyStorageOnly=true;
    return parameter;
}
template<auto Member, int Scale = 1>
constexpr Parameter field(std::uint32_t id, const char* title, const char* units, double minimum, double maximum,
                          Mapping mapping = Mapping::linear, int steps = 0, const char* const* choices = nullptr) {
    return {id, title, units, steps, minimum, maximum, mapping, choices,
            [](const Patch& patch) noexcept { return double(patch.*Member) * Scale; },
            [](Patch& patch, double plain) noexcept {
                using Field = std::decay_t<decltype(patch.*Member)>;
                patch.*Member = static_cast<Field>(plain / Scale);
            }};
}

template<auto Group, auto Member, int Scale = 1>
constexpr Parameter grouped(std::uint32_t id, const char* title, const char* units, double minimum, double maximum,
                            Mapping mapping = Mapping::linear, int steps = 0, const char* const* choices = nullptr) {
    return {id, title, units, steps, minimum, maximum, mapping, choices,
            [](const Patch& patch) noexcept { return double((patch.*Group).*Member) * Scale; },
            [](Patch& patch, double plain) noexcept {
                using Field = std::decay_t<decltype((patch.*Group).*Member)>;
                (patch.*Group).*Member = static_cast<Field>(plain / Scale);
            }};
}

template<auto Member, std::size_t Index, int Scale = 1>
constexpr Parameter indexed(std::uint32_t id, const char* title, const char* units, double minimum, double maximum,
                            int steps = 0) {
    return {id, title, units, steps, minimum, maximum, Mapping::linear, nullptr,
            [](const Patch& patch) noexcept { return double((patch.*Member)[Index]) * Scale; },
            [](Patch& patch, double plain) noexcept {
                using Field = std::decay_t<decltype((patch.*Member)[Index])>;
                (patch.*Member)[Index] = static_cast<Field>(plain / Scale);
            }};
}

template<unsigned Axis> constexpr Parameter equalizer(std::uint32_t id,const char* title) {
    return {id,title,"",127,0.,127.,Mapping::linear,nullptr,
        [](const Patch& patch)noexcept{return double(ti2::equalizer::parameter(patch,Axis));},
        [](Patch& patch,double plain)noexcept{ti2::equalizer::setParameter(patch,Axis,unsigned(std::clamp(std::round(plain),0.,127.)));},
        std::int16_t(ti2::equalizer::parameterOrdinals[Axis])};
}
inline constexpr const char* switches[]{"Off", "On"};
inline constexpr const char* waveforms[]{"Sine", "Saw", "Pulse", "Triangle", "Wavetable", "Classic", "HyperSaw"};
inline constexpr const char* subWaveforms[]{"Sine", "Square", "Triangle"};
inline constexpr const char* filterModes[]{
    "Low Pass 12", "Low Pass 24", "High Pass 12", "High Pass 24", "Band Pass", "Band Stop", "Bypass",
    "Analog 1 Pole", "Analog 2 Pole", "Analog 3 Pole", "Analog 4 Pole"};
inline constexpr const char* filterRoutings[]{"Serial 4", "Parallel", "Serial 6", "Split"};
inline constexpr const char* lfoWaves[]{"Sine", "Triangle", "Saw", "Square", "Sample & Hold", "Sample & Glide"};
inline constexpr const char* keyModes[]{"Poly", "Mono 1", "Mono 2", "Mono 3", "Mono 4", "Hold"};
inline constexpr const char* arpModes[]{"Off", "Up", "Down", "Up & Down", "As Played", "Random", "Chord", "Matrix"};
inline constexpr const char* arpClocks[]{
    "Default", "1/128", "1/64", "1/32", "1/16", "1/8", "1/4", "3/128", "3/64", "3/32", "3/16",
    "1/48", "1/24", "1/12", "1/6", "1/3", "3/8", "1/2"};

inline std::uint8_t raw7(double normalized) noexcept {
    return static_cast<std::uint8_t>(std::lround(127. * std::clamp(normalized, 0., 1.)));
}

template<std::size_t Oscillator>
constexpr Parameter oscillatorWave(std::uint32_t id, const char* title) {
    return {id, title, "", 6, 0., 6., Mapping::linear, waveforms,
            [](const Patch& patch) noexcept {
                const auto wave = Oscillator == 0 ? patch.oscillator1 : patch.oscillator2;
                return wave == Waveform::saw && patch.ti2HyperSaw[Oscillator] ? 6. : double(wave);
            },
            [](Patch& patch, double plain) noexcept {
                auto& wave = Oscillator == 0 ? patch.oscillator1 : patch.oscillator2;
                const bool hyperSaw = plain == 6.;
                const auto next = hyperSaw ? Waveform::saw : static_cast<Waveform>(plain);
                if (wave == next && patch.ti2HyperSaw[Oscillator] == hyperSaw) return;
                wave = next;
                patch.ti2HyperSaw[Oscillator] = hyperSaw;
                if (next != Waveform::wavetable) {
                    patch.ti2WavePWM[Oscillator] = false;
                    patch.ti2GrainMode[Oscillator] = 0;
                }
                patch.ti2ClassicCoupled = false;
            }};
}

template<auto Group, auto Member, std::size_t Stage>
constexpr Parameter envelope(std::uint32_t id, const char* title) {
    constexpr bool amplitude = Group == &Patch::amplitude;
    return {id, title, "", 127, 0., 127., Mapping::linear, nullptr,
            [](const Patch& patch) noexcept { return double(ti2::envelopeParameter(patch, Group == &Patch::amplitude, Stage)); },
            [](Patch& patch, double plain) noexcept {
                ti2::setEnvelopeParameter(patch, Group == &Patch::amplitude, Stage, unsigned(plain));
            }, std::int16_t((amplitude ? 59 : 54) + Stage)};
}

template<std::size_t Index, auto Member>
constexpr Parameter lfo(std::uint32_t id, const char* title, const char* units, double minimum, double maximum,
                        Mapping mapping = Mapping::linear, int steps = 0, const char* const* choices = nullptr) {
    return {id, title, units, steps, minimum, maximum, mapping, choices,
            [](const Patch& patch) noexcept { return double(patch.lfos[Index].*Member); },
            [](Patch& patch, double plain) noexcept {
                using Field = std::decay_t<decltype(patch.lfos[Index].*Member)>;
                if constexpr (std::is_same_v<Field, LfoWave>) {
                    auto& waveform = patch.lfos[Index].*Member;
                    if (waveform != static_cast<LfoWave>(plain)) {
                        waveform = static_cast<LfoWave>(plain);
                        patch.tiModulation.lfos[Index].extraWave = 0;
                    }
                } else {
                    patch.lfos[Index].*Member = static_cast<Field>(plain);
                }
            }};
}

constexpr Parameter filterCutoff1() {
    return {30, "Filter 1 Cutoff", "Hz", 0, 20., 20480., Mapping::logarithmic, nullptr,
            [](const Patch& patch) noexcept {
                return patch.ti2Filter1CarrierHz > 0. ? patch.ti2Filter1CarrierHz : patch.cutoffHz;
            },
            [](Patch& patch, double plain) noexcept {
                patch.cutoffHz = plain;
                if (patch.ti2Filter1CarrierHz > 0.) patch.ti2Filter1CarrierHz = plain;
            }};
}

constexpr Parameter filterRouting() {
    return {36, "Filter Routing", "", 3, 0., 3., Mapping::linear, filterRoutings,
            [](const Patch& patch) noexcept { return double(patch.filterRouting); },
            [](Patch& patch, double plain) noexcept {
                const auto route = static_cast<FilterRouting>(plain);
                if (route == patch.filterRouting) return;
                patch.filterRouting = route;
                patch.ti2Serial6 = route == FilterRouting::serial6;
                if (!hasTI2VoiceFilterProvenance(patch)) return;
                patch.ti2ParallelMix = route == FilterRouting::parallel &&
                    patch.filter1Mode <= FilterMode::notch && patch.filter2Mode <= FilterMode::notch;
            }};
}

template<ti2::pitch_parameters::Axis Axis>
constexpr Parameter pitch(std::uint32_t id,const char* title) {
    return {id,title,"",127,0.,127.,Mapping::linear,nullptr,
            [](const Patch& patch) noexcept {return double(ti2::pitch_parameters::parameter(patch,Axis));},
            [](Patch& patch,double plain) noexcept {ti2::pitch_parameters::setParameter(patch,Axis,unsigned(plain));},
            -1,std::int16_t(ti2::pitch_parameters::ordinals[unsigned(Axis)])};
}

template<ti2::distortion_parameters::Axis Axis>
constexpr Parameter distortion(std::uint32_t id,const char* title) {
    return {id,title,"",127,0.,127.,Mapping::linear,nullptr,
            [](const Patch& patch) noexcept {return double(ti2::distortion_parameters::parameter(patch,Axis));},
            [](Patch& patch,double plain) noexcept {ti2::distortion_parameters::setParameter(patch,Axis,unsigned(plain));},
            -1,std::int16_t(ti2::distortion_parameters::ordinals[unsigned(Axis)])};
}

constexpr Parameter chorusMix() {
    return {72, "FX Chorus or Rotary Mix", "%", 0, 0., 100., Mapping::linear, nullptr,
            [](const Patch& patch) noexcept {
                const auto& effect = patch.effects;
                const bool rotary = patch.tiModulation.enabled && !effect.expanded && effect.chorusType == 6;
                return 100. * (rotary ? effect.chorusSecondaryMix : effect.chorusMix);
            },
            [](Patch& patch, double plain) noexcept {
                auto& effect = patch.effects;
                const bool rotary = patch.tiModulation.enabled && !effect.expanded && effect.chorusType == 6;
                (rotary ? effect.chorusSecondaryMix : effect.chorusMix) = plain * .01;
            }};
}

constexpr Parameter phaserMix() {
    return {75, "FX Phaser Mix", "", 127, 0., 127., Mapping::linear, nullptr,
            [](const Patch& patch) noexcept { return double(ti2_phaser::parameter(patch.effects,4)); },
            [](Patch& patch, double plain) noexcept {
                ti2_phaser::setParameter(patch,4,unsigned(plain));
            }, 213};
}
} // namespace detail

inline constexpr auto legacyParameters = [] {
    using namespace detail;
    return std::array{
        field<&Patch::gain, 100>(1, "Patch Volume", "%", 0., 100.),
        pitch<ti2::pitch_parameters::Axis::panorama>(2,"Panorama"),
        oscillatorWave<0>(10, "Osc 1 Waveform"),
        oscillatorWave<1>(11, "Osc 2 Waveform"),
        field<&Patch::oscillatorMix, 100>(12, "Osc 1/2 Balance", "%", 0., 100.),
        indexed<&Patch::classicShapes, 0, 100>(13, "Osc 1 Classic Shape", "%", 0., 100.),
        indexed<&Patch::classicShapes, 1, 100>(14, "Osc 2 Classic Shape", "%", 0., 100.),
        pitch<ti2::pitch_parameters::Axis::coarse1>(15,"Osc 1 Tuning"),
        pitch<ti2::pitch_parameters::Axis::coarse2>(16,"Osc 2 Tuning"),
        pitch<ti2::pitch_parameters::Axis::fine>(17,"Osc 2 Fine"),
        field<&Patch::subLevel, 100>(18, "Osc Sub Level", "%", 0., 100.),
        field<&Patch::noiseLevel, 100>(19, "Osc Noise Level", "%", 0., 100.),
        field<&Patch::pulseWidth, 100>(20, "Osc 1 Pulse Width", "%", 0., 100.),
        field<&Patch::pulseWidth2, 100>(21, "Osc 2 Pulse Width", "%", 0., 100.),
        indexed<&Patch::wavetablePositions, 0, 100>(22, "Osc 1 Wavetable Position", "%", 0., 100.),
        indexed<&Patch::wavetablePositions, 1, 100>(23, "Osc 2 Wavetable Position", "%", 0., 100.),
        indexed<&Patch::wavetableIds, 0>(24, "Osc 1 Wavetable", "", 0., 99., 99),
        indexed<&Patch::wavetableIds, 1>(25, "Osc 2 Wavetable", "", 0., 99., 99),
        field<&Patch::subWaveform>(26, "Osc Sub Waveform", "", 0., 2., Mapping::linear, 2, subWaveforms),
        field<&Patch::oscillatorSync>(27, "Osc Sync", "", 0., 1., Mapping::linear, 1, switches),
        indexed<&Patch::classicWaveIds, 0>(28, "Osc 1 Spectral Wave", "", 0., 63., 63),
        indexed<&Patch::classicWaveIds, 1>(29, "Osc 2 Spectral Wave", "", 0., 63., 63),
        filterCutoff1(),
        field<&Patch::cutoff2Hz>(31, "Filter 2 Cutoff", "Hz", 20., 20480., Mapping::logarithmic),
        field<&Patch::resonanceQ>(32, "Filter 1 Res", "Q", .5, 10., Mapping::logarithmic),
        field<&Patch::resonance2Q>(33, "Filter 2 Res", "Q", .5, 10., Mapping::logarithmic),
        field<&Patch::filter1Mode>(34, "Filter 1 Mode", "", 0., 10., Mapping::linear, 10, filterModes),
        field<&Patch::filter2Mode>(35, "Filter 2 Mode", "", 0., 6., Mapping::linear, 6, filterModes),
        filterRouting(),
        field<&Patch::filterBalance, 100>(37, "Filter Balance", "%", 0., 100.),
        field<&Patch::filterCutoffLink>(38, "Filter Cutoff Link", "", 0., 1., Mapping::linear, 1, switches),
        field<&Patch::filter2OffsetSemitones>(39, "Filter 2 Linked Offset", "st", -64., 63., Mapping::linear, 127),
        envelope<&Patch::amplitude, &EnvelopeSettings::attack, 0>(40, "Env Amp Attack"),
        envelope<&Patch::amplitude, &EnvelopeSettings::decay, 1>(41, "Env Amp Decay"),
        envelope<&Patch::amplitude, &EnvelopeSettings::sustain, 2>(42, "Env Amp Sustain"),
        envelope<&Patch::amplitude, &EnvelopeSettings::release, 4>(43, "Env Amp Release"),
        envelope<&Patch::filterEnvelope, &EnvelopeSettings::attack, 0>(44, "Env Filter Attack"),
        envelope<&Patch::filterEnvelope, &EnvelopeSettings::decay, 1>(45, "Env Filter Decay"),
        envelope<&Patch::filterEnvelope, &EnvelopeSettings::sustain, 2>(46, "Env Filter Sustain"),
        envelope<&Patch::filterEnvelope, &EnvelopeSettings::release, 4>(47, "Env Filter Release"),
        field<&Patch::filterEnvelopeOctaves>(48, "Filter Shared Envelope Amount", "oct", -8., 8.),
        field<&Patch::filter1EnvelopeOctaves>(49, "Filter 1 Envelope Amount", "oct", 0., 8.),
        field<&Patch::filter2EnvelopeOctaves>(50, "Filter 2 Envelope Amount", "oct", 0., 8.),
        lfo<0, &LfoSettings::rateHz>(51, "LFO 1 Rate", "Hz", .01, 40., Mapping::logarithmic),
        lfo<1, &LfoSettings::rateHz>(52, "LFO 2 Rate", "Hz", .01, 40., Mapping::logarithmic),
        lfo<0, &LfoSettings::waveform>(53, "LFO 1 Waveform", "", 0., 5., Mapping::linear, 5, lfoWaves),
        lfo<1, &LfoSettings::waveform>(54, "LFO 2 Waveform", "", 0., 5., Mapping::linear, 5, lfoWaves),
        lfo<0, &LfoSettings::tempoSync>(55, "LFO 1 Sync", "", 0., 1., Mapping::linear, 1, switches),
        lfo<1, &LfoSettings::tempoSync>(56, "LFO 2 Sync", "", 0., 1., Mapping::linear, 1, switches),
        lfo<0, &LfoSettings::beatsPerCycle>(57, "LFO 1 Clock Period", "beats", .0625, 64., Mapping::logarithmic),
        lfo<1, &LfoSettings::beatsPerCycle>(58, "LFO 2 Clock Period", "beats", .0625, 64., Mapping::logarithmic),
        field<&Patch::keyMode>(59, "Key Mode", "", 0., 5., Mapping::linear, 5, keyModes),
        field<&Patch::unison>(60, "Unison Voices", "", 1., 8., Mapping::linear, 7),
        pitch<ti2::pitch_parameters::Axis::unisonDetune>(61,"Unison Detune"),
        pitch<ti2::pitch_parameters::Axis::unisonSpread>(62,"Unison Stereo Spread"),
        grouped<&Patch::tiModulation, &TIModulationSettings::portamento>(63, "Portamento", "", 0., 127.,
                                                                      Mapping::linear, 127),
        grouped<&Patch::arpeggiator, &ArpSettings::mode>(64, "Arp Mode", "", 0., 7., Mapping::linear, 7, arpModes),
        grouped<&Patch::arpeggiator, &ArpSettings::clock>(65, "Arp Clock", "", 0., 17., Mapping::linear, 17, arpClocks),
        grouped<&Patch::arpeggiator, &ArpSettings::octaves>(66, "Arp Octaves", "", 1., 4., Mapping::linear, 3),
        grouped<&Patch::arpeggiator, &ArpSettings::hold>(67, "Arp Hold", "", 0., 1., Mapping::linear, 1, switches),
        grouped<&Patch::arpeggiator, &ArpSettings::pattern>(68, "Arp Pattern", "", 0., 63., Mapping::linear, 63),
        distortion<ti2::distortion_parameters::Axis::mix>(70,"FX Distortion Mix"),
        distortion<ti2::distortion_parameters::Axis::drive>(71,"FX Distortion Drive"),
        chorusMix(),
        grouped<&Patch::effects, &EffectsSettings::chorusRateHz>(73, "FX Chorus Rate", "Hz", .01, 10., Mapping::logarithmic),
        grouped<&Patch::effects, &EffectsSettings::chorusDepthMs>(74, "FX Chorus Depth", "ms", 0., 8.),
        phaserMix(),
        grouped<&Patch::effects, &EffectsSettings::delayMix, 100>(76, "FX Delay Send", "%", 0., 100.),
        grouped<&Patch::effects, &EffectsSettings::delaySeconds>(77, "FX Delay Time", "s", .001, 2., Mapping::logarithmic),
        grouped<&Patch::effects, &EffectsSettings::delayFeedback, 100>(78, "FX Delay Feedback", "%", 0., 95.),
        grouped<&Patch::effects, &EffectsSettings::delaySync>(79, "FX Delay Sync", "", 0., 1., Mapping::linear, 1, switches),
        grouped<&Patch::effects, &EffectsSettings::delayBeats>(80, "FX Delay Clock Period", "beats", .03125, 16.,
                                                             Mapping::logarithmic),
        grouped<&Patch::effects, &EffectsSettings::reverbMix, 100>(81, "FX Reverb Send", "%", 0., 100.),
        grouped<&Patch::effects, &EffectsSettings::reverbSize, 100>(82, "FX Reverb Size", "%", 0., 100.),
        grouped<&Patch::effects, &EffectsSettings::reverbDamping, 100>(83, "FX Reverb Damping", "%", 0., 95.),
        equalizer<0>(84,"FX EQ Low Gain"),
        equalizer<2>(85,"FX EQ Mid Gain"),
        equalizer<5>(86,"FX EQ High Gain"),
        legacyStorage(grouped<&Patch::effects, &EffectsSettings::distortionEnabled>(90, "FX Distortion Enabled", "", 0., 1.,
                                                                     Mapping::linear, 1, switches)),
        grouped<&Patch::effects, &EffectsSettings::chorusEnabled>(91, "FX Chorus Enabled", "", 0., 1.,
                                                                 Mapping::linear, 1, switches),
        legacyStorage(grouped<&Patch::effects, &EffectsSettings::phaserEnabled>(92, "FX Phaser Enabled", "", 0., 1.,
                                                                 Mapping::linear, 1, switches)),
        grouped<&Patch::effects, &EffectsSettings::delayEnabled>(93, "FX Delay Enabled", "", 0., 1.,
                                                                Mapping::linear, 1, switches),
        grouped<&Patch::effects, &EffectsSettings::reverbEnabled>(94, "FX Reverb Enabled", "", 0., 1.,
                                                                 Mapping::linear, 1, switches),
        legacyStorage(grouped<&Patch::effects, &EffectsSettings::eqEnabled>(95, "FX EQ Enabled", "", 0., 1.,
                                                             Mapping::linear, 1, switches)),
    };
}();

#include "MpcSoundParameters.inc"

inline constexpr auto parameters = [] {
    std::array<Parameter, legacyParameters.size() + mpcParameters.size()> result{};
    std::size_t index = 0;
    for (const auto& parameter : legacyParameters) result[index++] = parameter;
    for (const auto& parameter : mpcParameters) result[index++] = parameter;
    return result;
}();

static_assert([] {
    for (std::size_t i = 1; i < parameters.size(); ++i)
        if (parameters[i - 1].id >= parameters[i].id) return false;
    return legacyParameters.back().id < 1000 && mpcParameters.front().id >= 10000;
}(), "Desktop sound IDs must be ordered and avoid the program and MIDI namespaces");

inline const Parameter* findParameter(std::uint32_t id) noexcept {
    const auto it = std::lower_bound(parameters.begin(), parameters.end(), id,
        [](const Parameter& parameter, std::uint32_t wanted) { return parameter.id < wanted; });
    return it != parameters.end() && it->id == id ? &*it : nullptr;
}

inline double getParameter(const Patch& patch, std::uint32_t id) noexcept {
    const auto* parameter = findParameter(id);
    return parameter ? parameter->toNormalized(parameter->read(patch)) : 0.;
}

inline bool setParameter(Patch& patch, std::uint32_t id, double normalized) noexcept {
    const auto* parameter = findParameter(id);
    if (!parameter || !std::isfinite(normalized)) return false;
    parameter->write(patch, parameter->toPlain(normalized));
    return true;
}

inline bool applyHostParameter(Patch& patch, std::uint32_t id, double normalized) noexcept {
    const auto* parameter = findParameter(id);
    if (!parameter || !std::isfinite(normalized)) return false;
    // Hosts replay unchanged values during activation and state restore. A
    // replay must not opt a portable control into a native resource owner or
    // rewrite the retained state behind one of its editor aliases.
    const auto plain = parameter->read(patch);
    const auto current = parameter->toNormalized(plain);
    if (std::isfinite(plain) && current == parameter->toNormalized(parameter->toPlain(normalized))) return true;
    return setParameter(patch, id, normalized);
}

} // namespace virion::desktop
