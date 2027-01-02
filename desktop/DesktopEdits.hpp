#pragma once
#include "DesktopContent.hpp"
#include "DesktopParameters.hpp"

namespace virion::desktop {
// Apply contextual MPC actions identically in the controller and processor.
// Host echoes remain inert; an explicit mode selection carries its per-source
// native routing mask through VST3 state, without changing another oscillator.
inline bool applyDesktopEdit(Patch& patch, unsigned& sourceMask, std::uint32_t id,
                             double value, const Content& content) {
    const auto* descriptor=findParameter(id);
    if (!descriptor || !std::isfinite(value)) return false;
    const auto next=descriptor->toNormalized(descriptor->toPlain(value));
    if (next==getParameter(patch,id)) return true;
    for (unsigned index=0; index<3; ++index) if (id==14351+index) {
        const auto type=unsigned(descriptor->toPlain(value));
        const auto previous=sound_actions::algorithm(patch,index);
        const auto bit=1u<<index;
        sourceMask=type>=2 ? sourceMask|bit : sourceMask&~bit;
        if (previous<2 && type>=2 && patch.wavetableIds[index]==0) {
            const auto* waves=content.nativeWaves();
            if (waves) for (unsigned table=0; table<WavetableLibrary::tableCount; ++table)
                if (waves->has(table) && waves->waves[table].frames>1) {patch.wavetableIds[index]=std::uint8_t(table);break;}
        }
    }
    for(unsigned index=0;index<3;++index)
        if (id==14332+index*3 || id==14333+index*3 || id==14341+index)
            sourceMask &= ~(1u<<index);
    return applyHostParameter(patch,id,value);
}
} // namespace virion::desktop
