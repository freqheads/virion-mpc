#pragma once
#include "Parameters.hpp"
#include "../../../include/virion/virus_performance.hpp"
#include <algorithm>

namespace virion_ti_matrix {

enum class Field : std::uint8_t { none, source, destination, amount, available, sourceLabel, destinationLabel };

struct Address {
    std::uint8_t slot = 0;
    std::uint8_t leg = 0;
    Field field = Field::none;
};

inline constexpr auto addresses = [] {
    std::array<Address,kParamCount> result{};
    for(std::uint8_t slot=0;slot<kTIMatrixSlots.size();++slot) {
        const auto& controls=kTIMatrixSlots[slot];
        result[controls.source.input]={slot,0,Field::source};
        result[controls.source.available]={slot,0,Field::available};
        result[controls.source.label]={slot,0,Field::sourceLabel};
        for(std::uint8_t leg=0;leg<controls.destinations.size();++leg) {
            const auto& destination=controls.destinations[leg];
            result[destination.input]={slot,leg,Field::destination};
            result[destination.available]={slot,leg,Field::available};
            result[destination.label]={slot,leg,Field::destinationLabel};
            result[controls.amounts[leg]]={slot,leg,Field::amount};
        }
    }
    return result;
}();

inline constexpr auto nativeInputs = [] {
    std::array<bool,kParamCount> result{};
    for(const auto& route:kTIMatrixNativeRoutes) {
        result[route.source]=true;
        result[route.destination]=true;
        result[route.amount]=true;
    }
    for (const auto& slot : kTIRawMatrixSlots) {
        result[slot.source] = true;
        for (const auto destination : slot.destinations) result[destination] = true;
        for (const auto amount : slot.amounts) result[amount] = true;
    }
    return result;
}();

using RouteAssignments=std::array<std::array<int,3>,6>;

inline RouteAssignments routeAssignments(const virion::VirusPerformance& performance) {
    RouteAssignments assignments{};
    int unused=performance.nativeRouteCount;
    for(std::size_t slot=0;slot<assignments.size();++slot) {
        const auto& original=performance.matrix[slot];
        for(std::size_t leg=0;leg<assignments[slot].size();++leg) {
            const auto& route=original.legs[leg];
            if(!performance.present) {
                assignments[slot][leg]=int(3*slot+leg);
            } else if(route.nativeRoute>=0) {
                assignments[slot][leg]=route.nativeRoute;
            } else if((original.source && virion::virusMatrixSource(original.source)==virion::ModSource::none)
                      || (route.destination && !virion::virusMatrixDestination(route.destination))
                      || unused>=int(kTIMatrixNativeRoutes.size())) {
                assignments[slot][leg]=-1;
            } else {
                // Existing imported routes retain their flatter audio order.
                // Only editable empty legs reserve canonical tail slots.
                assignments[slot][leg]=unused++;
            }
        }
    }
    return assignments;
}

inline int sourceOption(virion::ModSource source) {
    const auto it=std::find_if(kTIMatrixSourceCodes.begin(),kTIMatrixSourceCodes.end(),
                              [source](unsigned code){return virion::virusMatrixSource(code)==source;});
    return it==kTIMatrixSourceCodes.end()?-1:int(it-kTIMatrixSourceCodes.begin());
}

inline int destinationOption(virion::ModDestination destination) {
    const auto it=std::find_if(kTIMatrixDestinationCodes.begin()+1,kTIMatrixDestinationCodes.end(),
                              [destination](unsigned code){
                                  const auto mapped=virion::virusMatrixDestination(code);
                                  return mapped && mapped->destination==destination;
                              });
    return it==kTIMatrixDestinationCodes.end()?-1:int(it-kTIMatrixDestinationCodes.begin());
}

template<std::size_t Size>
inline int originalOption(const std::array<unsigned,Size>& choices,unsigned code) {
    const auto it=std::find(choices.begin(),choices.end(),code);
    return it==choices.end()?-1:int(it-choices.begin());
}

inline constexpr int nativeLabelBase=128;

} // namespace virion_ti_matrix
