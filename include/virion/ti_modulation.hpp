#pragma once
#include <array>
#include <cstdint>

namespace virion {

// The source and destination fields use the original TI ordinal tables.
struct TIMatrixSlot {
    std::uint8_t source = 0;
    std::array<std::uint8_t, 3> destinations{};
    std::array<std::int8_t, 3> amounts{};
};

struct TILfoControls {
    bool envelope = false, mono = false;
    std::int8_t contour = 0;
    std::uint8_t keyFollow = 0, trigger = 0, fade = 0, destination = 0, extraWave = 0;
    std::int8_t amount = 0;
};

// LFO 1 and 2 use signed amounts, while the fixed-target LFO 3 is unipolar.
struct TIModulationSettings {
    bool enabled = false;
    std::array<TIMatrixSlot, 6> slots{};
    std::array<TILfoControls, 3> lfos{};
    std::array<std::uint8_t, 3> softDestinations{}, softNames{};
    std::array<std::int8_t, 5> lfo1Depths{};
    std::array<std::int8_t, 5> lfo2Depths{};
    std::uint8_t portamento = 0, noiseColor = 64, bendUp = 66, bendDown = 62;
    std::uint8_t classicFmSource = 0, classicFmAmount = 0, punch = 0;
    std::int8_t filterFmDepth = 0, velocityFmDepth = 0;
    double lfo3Rate = .01;
    unsigned lfo3Wave = 0;
    bool lfo3Sync = false;
    double lfo3Beats = 1.0;
};

inline constexpr std::array<unsigned, 16> tiMatrixControllers{{1,2,3,4,6,8,9,11,12,13,14,15,16,64,65,66}};

inline constexpr bool tiMatrixCoreDestination(unsigned id) {
    if (id <= 60) return id > 0;
    switch (id) {
    case 73: case 74: case 89: case 90: case 91: case 97: case 98: case 99: case 100: case 101:
    case 114: case 115: case 116: case 123: case 124: case 125: case 126:
        return true;
    default:
        return false;
    }
}

inline constexpr int tiMatrixDepthLeg(unsigned destination) {
    switch (destination) {
    case 82: return 0; case 93: return 1; case 94: return 2;
    case 83: return 3; case 84: return 4; case 80: return 5;
    case 85: return 6; case 86: return 7; case 87: return 8;
    case 120: return 9; case 76: return 10; case 77: return 11;
    case 121: return 12; case 30: return 13; case 31: return 14;
    case 122: return 15; case 75: return 16; case 10: return 17;
    default: return -1;
    }
}
} // namespace virion
