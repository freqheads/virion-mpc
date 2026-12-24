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
