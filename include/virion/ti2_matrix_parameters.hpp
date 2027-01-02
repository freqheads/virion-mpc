#pragma once
#include "patch.hpp"

namespace virion::ti2::matrix_parameters {
struct SlotOrdinals { unsigned source; std::array<unsigned,3> destinations; };
inline constexpr std::array<SlotOrdinals,6> slots{{
    {192,{{193,346,348}}},{195,{{196,198,350}}},{200,{{201,203,205}}},
    {231,{{232,352,354}}},{234,{{235,356,358}}},{237,{{238,360,362}}}
}};
enum class Field : unsigned { source,destination,amount };

inline constexpr std::optional<unsigned> ordinal(unsigned slot,Field field,unsigned leg=0) noexcept {
    if(slot>=slots.size() || leg>=3)return {};
    switch(field) {
    case Field::source:return leg==0 ? std::optional<unsigned>(slots[slot].source) : std::nullopt;
    case Field::destination:return slots[slot].destinations[leg];
    case Field::amount:return slots[slot].destinations[leg]+1;
    }
    return {};
}
// The editor's amount is byte-64. No percent conversion, receiver invocation,
// source reassignment event or original provenance is invented by this setter.
// Only the 40 documented sources are selectable; unsupported retained original
// source bytes survive a bulk synchronization until an explicit source edit.
inline bool setParameter(Patch& patch,unsigned slot,Field field,int plain,unsigned leg=0) noexcept {
    const auto original=ordinal(slot,field,leg);
    if(!original || plain<(field==Field::amount ? -64 : 0) ||
       plain>(field==Field::amount ? 63 : field==Field::source ? 39 : 127))return false;
    auto& route=patch.tiModulation.slots[slot];
    switch(field) {
    case Field::source:route.source=std::uint8_t(plain);break;
    case Field::destination:route.destinations[leg]=std::uint8_t(plain);break;
    case Field::amount:route.amounts[leg]=std::int8_t(plain);break;
    }
    patch.ti2OriginalParameters.write(*original,unsigned(plain+(field==Field::amount ? 64 : 0)));
    return true;
}
// Reconcile existing editor state, including older saves with stale original
// matrix bytes. A sanitized unsupported source is Off in the playback view;
// reading/saving it must not silently replace the retained unsupported byte.
inline void synchronizeOriginal(Patch& patch) noexcept {
    if(!patch.ti2OriginalParameters.present)return;
    for(unsigned row=0;row<slots.size();++row) {
        const auto& route=patch.tiModulation.slots[row];
        const auto retained=patch.ti2OriginalParameters.read(slots[row].source);
        if(retained && *retained<40 && route.source<40)
            patch.ti2OriginalParameters.write(slots[row].source,route.source);
        for(unsigned leg=0;leg<3;++leg) {
            patch.ti2OriginalParameters.write(slots[row].destinations[leg],route.destinations[leg]);
            if(route.amounts[leg]>=-64 && route.amounts[leg]<=63)
                patch.ti2OriginalParameters.write(slots[row].destinations[leg]+1,unsigned(int(route.amounts[leg])+64));
        }
    }
}
} // namespace virion::ti2::matrix_parameters
