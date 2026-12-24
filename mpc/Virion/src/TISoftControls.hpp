#pragma once
#include "Parameters.hpp"

// MPC editor handles. Native tabs reuse the former one-root page proxies;
// the underlying preset values and automation are still canonical.
namespace virion_ti_soft {
constexpr int count=3;
constexpr int modWheel=-2;
constexpr int unavailable=-1;
constexpr int caption(int slot){return kUIQLinkParameters[slot];}
constexpr int readout(int slot){return kUIQLinkParameters[4+slot];}
constexpr int knob(int slot){return kUIQLinkParameters[8+slot];}
constexpr int enabled(int slot){return kUIQLinkParameters[12+slot];}
constexpr int forHandle(int index) {
    for(int slot=0;slot<count;++slot)
        if(index==caption(slot) || index==readout(slot) || index==knob(slot) || index==enabled(slot))return slot;
    return -1;
}

// Soft Knob ordinals and matrix destination ordinals are different tables.
enum class MixEffect { none, chorus, delay, reverb, phaser, filterBank, distortion };

constexpr MixEffect directMixEffect(unsigned destination) {
    switch(destination) {
    case 22: return MixEffect::chorus;
    case 27: return MixEffect::delay;
    case 94: return MixEffect::phaser;
    case 118: return MixEffect::reverb;
    case 127: return MixEffect::filterBank;
    default: return MixEffect::none;
    }
}

constexpr MixEffect matrixMixEffect(unsigned destination) {
    switch(destination) {
    case 62: return MixEffect::chorus;
    case 67: return MixEffect::delay;
    case 72: return MixEffect::reverb;
    case 102: return MixEffect::phaser;
    case 127: return MixEffect::distortion;
    default: return MixEffect::none;
    }
}

constexpr unsigned matrixControllerSource(unsigned destination) {
    if(destination>=1 && destination<=13)return destination+2;
    return destination==64?2:0;
}

constexpr int matrixAmountLeg(unsigned destination) {
    constexpr std::array<int,6> firstSix{{0,3,4,6,7,8}};
    if(destination>=72 && destination<=77)return firstSix[destination-72];
    if(destination>=115 && destination<=117)return 3*int(destination-112);
    return -1;
}

struct EffectCaption {
    const char* name=nullptr;
    const char* suffix="";
    unsigned variant=0;
};

constexpr bool expandedOnly(unsigned code) {
    switch(code) {
    case 25: case 26: case 30: case 31: case 84:
    case 94: case 95: case 96: case 97: case 98: case 99:
    case 102: case 103: case 112: case 113: case 114: case 127:
        return true;
    default:
        return false;
    }
}
} // namespace virion_ti_soft
