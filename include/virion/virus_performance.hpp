#pragma once
#include "patch.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace virion {
struct VirusSoftKnob {
    std::uint8_t name = 0;
    std::uint8_t destination = 0;
};

struct VirusMatrixLeg {
    std::uint8_t destination = 0;
    std::uint8_t amount = 64;
    std::int8_t nativeRoute = -1;
};

struct VirusMatrixSlot {
    std::uint8_t source = 0;
    std::array<VirusMatrixLeg, 3> legs{};
};

// Original UI metadata describes the source preset. The playback Patch
// keeps its usual routed slot order, independent of the original grouping.
struct VirusPerformance {
    bool present = false;
    std::array<VirusSoftKnob, 3> softKnobs{};
    std::array<VirusMatrixSlot, 6> matrix{};
    std::uint8_t nativeRouteCount = 0;

    bool routesFullyMapped(unsigned source) const {
        if (!present || source == 0) return false;
        bool found = false;
        for (const auto& slot : matrix) {
            if (slot.source != source) continue;
            for (const auto& leg : slot.legs) {
                if (leg.destination == 0 || leg.amount == 64) continue;
                if (leg.nativeRoute < 0) return false;
                found = true;
            }
        }
        return found;
    }
};

namespace virus_performance_detail {
// TI ordinal/display-label data checked against OsTIrus's public
// parameterDescriptions_TI.json at gearmulator 451e71abb1bd4c7edb35d7fc7d514456270c7218.
inline constexpr std::array<const char*, 88> softKnobNames{{
    "~Para", "+3rds", "+4ths", "+5ths", "+7ths", "+Octave",
    "Access", "ArpMode", "ArpOct", "Attack", "Balance", "Chorus",
    "Cutoff", "Decay", "Delay", "Depth", "Destroy", "Detune",
    "Disolve", "Distort", "Dive", "Effects", "Elevate", "Energy",
    "EqHigh", "EqLow", "EqMid", "Fast", "Fear", "Filter",
    "FM", "Glide", "Hold", "Hype", "Infect", "Length",
    "Mix", "Morph", "Mutate", "Noise", "Open", "Orbit",
    "Pan", "Phaser", "Phatter", "Pitch", "Pulsate", "Push",
    "PWM", "Rate", "Release", "Reso", "Reverb", "Scream",
    "Shape", "Sharpen", "Slow", "Soften", "Speed", "SubOsc",
    "Sustain", "Sweep", "Swing", "Tempo", "Thinner", "Tone",
    "Tremolo", "Vibrato", "WahWah", "Warmth", "Warp", "vf",
    "Bite", "Flanger", "RingMod", "Punch", "Fuzz", "Modulate",
    "Party!", "Interpolation", "F-Shift", "F-Spread", "Bush", "Muscle",
    "Sack", "Vowel", "Comb", "Speaker",
}};

inline constexpr std::array<const char*, 128> softKnobDestinations{{
    "Off", "Modulation Wheel", "Breath", "Control 03", "Foot Pedal", "Data Entry",
    "Balance", "Control 09", "Expression", "Control 12", "Control 13", "Control 14",
    "Control 15", "Control 16", "Patch Volume", "Channel Volume", "Panorama", "Transpose",
    "Portamento", "Unison Detune", "Unison Spread", "Unison LFO Phase", "Chorus Mix", "Chorus Rate",
    "Chorus Depth", "Chorus Delay", "Chorus Feedback", "Effect Send (Delay)", "DelayTime", "Delay Feedback",
    "Delay Rate", "Delay Depth", "Osc 1 Wave Select", "Osc 1 Pulse Width", "Osc 1 Pitch", "Osc 1 Key Follow",
    "Osc 2 Wave Select", "Osc 2 Pulse Width", "FiltEnv > Osc 2 Pitch", "FiltEnv > FM Amount", "Osc 2 Key Follow", "Noise Volume",
    "Filter 1 Resonance", "Filter 2 Resonance", "Filter 1 Env Amount", "Filter 2 Env Amount", "Filter 1 Key Follow", "Filter 2 Key Follow",
    "LFO 1 Contour", "LFO 1 > Osc 1", "LFO 1 > Osc 2", "LFO 1 > Pulse Width", "LFO 1 > Resonance", "LFO 1 > Filter Gain",
    "LFO 2 Contour", "LFO 2 > Shape", "LFO 2 > Fm Amount", "LFO 2 > Cutoff 1", "LFO 2 > Cutoff 2", "LFO 2 > Panorama",
    "LFO 3 Rate", "LFO 3 > Assign Amt", "Bend Up", "Bend Down", "Aftertouch", "Velo > FM Amount",
    "Velo > Filt 1 Env Amt", "Velo > Filt 2 Env Amt", "Velo > Resonance 1", "Velo > Resonance 2", "Velo > Volume", "Velo > Panorama",
    "Assign 1 Amount 1", "Assign 2 Amount 1", "Assign 2 Amount 2", "Assign 3 Amount 1", "Assign 3 Amount 2", "Assign 3 Amount 3",
    "ClockTempo", "InputThru", "Osc Initial Phase", "Punch Intensity", "Ring Modulator", "Noise Color",
    "Delay Coloration", "Analog Boost Int", "Analog Boost Tune", "Distortion Intensity", "Filterbank Frequency", "Osc 3 Volume",
    "Osc 3 Pitch", "Osc 3 Detune", "LFO 1 > Assign Amt", "LFO 2 > Assign Amt", "Phaser Mix", "Phaser Rate",
    "Phaser Depth", "Phaser Frequency", "Phaser Feedback", "Phaser Spread", "Reverb Decay", "Reverb Damping",
    "Reverb Coloration", "Reverb Feedback", "Surround Balance", "Arp Mode", "Arp Pattern", "Arp Resolution",
    "Arp Note Length", "Arp Swing", "Arp Octaves", "Arp Hold", "EQ Mid Gain", "EQ Mid Frequency",
    "EQ Mid Q-Factor", "Assign 4 Amount 1", "Assign 5 Amount 1", "Assign 6 Amount 1", "Effect Send (Revb)", "Osc 1 Local Detune",
    "Osc 2 Local Detune", "Osc 1 F-Shift", "Osc 2 F-Shift", "Osc 1 F-Spread", "Osc 2 F-Spread", "Osc 1 Interpolation",
    "Osc 2 Interpolation", "Filter Bank Mix",
}};

inline constexpr std::array<const char*, 40> matrixSources{{
    "Off", "Pitch Bend", "Chan Pressure", "Mod Wheel", "Breath", "Controller 3",
    "Foot Pedal", "Data Entry", "Balance", "Controller 9", "Expression", "Controller 12",
    "Controller 13", "Controller 14", "Controller 15", "Controller 16", "Hold Pedal", "Portamento Sw",
    "Sost Pedal", "Amp Envelope", "Filter Envelope", "LFO 1 bipolar", "LFO 2 bipolar", "LFO 3 bipolar",
    "Velocity On", "Velocity Off", "Key Follow", "Random", "Arp Input", "LFO 1 unipolar",
    "LFO 2 unipolar", "LFO 3 unipolar", "1% constant", "10% constant", "AnaKey1 Fine", "AnaKey2 Fine",
    "AnaKey1Coarse", "AnaKey2Coarse", "Envelope 3", "Envelope 4",
}};

inline constexpr std::array<const char*, 128> matrixDestinations{{
    "Off", "Patch Volume", "Osc 1 Interpolation", "Panorama", "Transpose", "Portamento",
    "Osc 1 Shape/Index", "Osc 1 Pulse Width", "Osc 1 Wave Select", "Osc 1 Pitch", "Slot 6 Amount 3", "Osc 2 Shape/Index",
    "Osc 2 Pulse Width", "Osc 2 Wave Select", "Osc 2 Pitch", "Osc 2 Detune", "Osc 2 FM Amount", "FiltEnv > Osc 2 Pitch",
    "FiltEnv>FM/Sync", "Osc 2 Interpolation", "Osc Balance", "Sub Osc Volume", "Osc Volume", "Noise Volume",
    "Filter 1 Cutoff", "Filter 2 Cutoff", "Filter 1 Resonance", "Filter 2 Resonance", "Filter 1 Env Amount", "Filter 2 Env Amount",
    "Slot 5 Amount 2", "Slot 5 Amount 3", "Filter Balance", "Filter Env Attack", "Filter Env Decay", "Filter Env Sustain",
    "Filter Env Slope", "Filter Env Release", "Amp Env Attack", "Amp Env Decay", "Amp Env Sustain", "Amp Env Slope",
    "Amp Env Release", "LFO 1 Rate", "LFO 1 Contour", "LFO 1>Osc 1 Pitch", "LFO 1>Osc 2 Pitch", "LFO 1>Pulse Width",
    "LFO 1>Resonance", "LFO 1>Filter Gain", "LFO 2 Rate", "LFO 2 Contour", "LFO 2>Shape", "LFO 2>FM Amount",
    "LFO 2>Cutoff 1", "LFO 2>Cutoff 2", "LFO 2>Panorama", "LFO 3 Rate", "LFO 3 Assign Amt", "Unison Detune",
    "Pan Spread", "Unison LFO Phase", "Chorus Mix", "Chorus Mod Rate", "Chorus Mod Depth", "Chorus Delay",
    "Chorus Feedback", "Delay Send", "Delay Time", "Delay Feedback", "Delay Mod Rate", "Delay Mod Depth",
    "Reverb Send", "Osc 1 Wavetable Index", "Osc 2 Wavetable Index", "Slot 6 Amount 2", "Slot 4 Amount 2", "Slot 4 Amount 3",
    "Filterbank Reso", "Filterbank Poles", "Slot 2 Amount 3", "Filterbank Slope", "Slot 1 Amount 1", "Slot 2 Amount 1",
    "Slot 2 Amount 2", "Slot 3 Amount 1", "Slot 3 Amount 2", "Slot 3 Amount 3", nullptr, "Punch Intensity",
    "Ring Modulator", "Noise Color", "Delay Coloration", "Slot 1 Amount 2", "Slot 1 Amount 3", "Distortion Intensity",
    "Filterbank Freq", "Osc 3 Volume", "Osc 3 Pitch", "Osc 3 Detune", "LFO 1 Assign Amt", "LFO 2 Assign Amt",
    "Phaser Mix", "Phaser Mod Rate", "Phaser Mod Depth", "Phaser Frequency", "Phaser Feedback", "Phaser Spread",
    "Reverb Time", "Reverb Damping", "Reverb Color", "Reverb PreDelay", "Reverb Feedback", "Surround Balance",
    "Arp Note Length", "Arp Swing Factor", "Arp Pattern", "EQ Mid Gain", "EQ Mid Frequency", "EQ Mid Q-Factor",
    "Slot 4 Amount 1", "Slot 5 Amount 1", "Slot 6 Amount 1", "Osc 1 F-Shift", "Osc 2 F-Shift", "Osc 1 F-Spread",
    "Osc 2 F-Spread", "Distortion Mix",
}};

template<std::size_t Count>
constexpr const char* label(const std::array<const char*, Count>& names, unsigned code,
                            const char* unknown) {
    return code < names.size() && names[code] ? names[code] : unknown;
}
} // namespace virus_performance_detail

inline constexpr const char* virusSoftKnobDestinationLabel(unsigned destination) {
    using namespace virus_performance_detail;
    return label(softKnobDestinations, destination, "Unknown destination");
}

inline constexpr const char* virusSoftKnobLabel(const VirusSoftKnob& knob) {
    using namespace virus_performance_detail;
    if (knob.destination == 0) return "Off";
    // The name table uses ~Para (ordinal 0) to show the destination name.
    if (knob.name != 0 && knob.name < softKnobNames.size()) return softKnobNames[knob.name];
    return virusSoftKnobDestinationLabel(knob.destination);
}

inline constexpr const char* virusMatrixSourceLabel(unsigned source) {
    using namespace virus_performance_detail;
    return label(matrixSources, source, "Unknown source");
}

inline constexpr const char* virusMatrixDestinationLabel(unsigned destination) {
    using namespace virus_performance_detail;
    return label(matrixDestinations, destination, "Unknown destination");
}

struct VirusMatrixDestination {
    ModDestination destination;
    double scale;
};

// The codes describe the original assignment. Only these routes have a
// playback mapping in the native TI preset importer.
inline constexpr ModSource virusMatrixSource(unsigned source) {
    switch (source) {
    case 2: return ModSource::aftertouch;
    case 3: return ModSource::modWheel;
    case 19: return ModSource::amplitudeEnvelope;
    case 20: return ModSource::filterEnvelope;
    case 21: return ModSource::lfo1;
    case 22: return ModSource::lfo2;
    case 24: return ModSource::velocity;
    case 26: return ModSource::key;
    case 38: return ModSource::envelope1;
    case 39: return ModSource::envelope2;
    default: return ModSource::none;
    }
}

inline constexpr std::optional<VirusMatrixDestination> virusMatrixDestination(unsigned destination) {
    switch (destination) {
    case 1: return VirusMatrixDestination{ModDestination::amplitude, 1};
    case 3: return VirusMatrixDestination{ModDestination::pan, 1};
    case 4: return VirusMatrixDestination{ModDestination::pitch, 48};
    case 20: return VirusMatrixDestination{ModDestination::oscillatorMix, 1};
    case 24: return VirusMatrixDestination{ModDestination::cutoff1, 8};
    case 25: return VirusMatrixDestination{ModDestination::cutoff2, 8};
    default: return std::nullopt;
    }
}
} // namespace virion
