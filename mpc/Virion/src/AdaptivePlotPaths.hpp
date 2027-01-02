#pragma once
#include "AllPlotPaths.hpp"

namespace virion_adaptive_plot {

using virion_editor_plot::Point;
constexpr int mainFilterChunks=8,detailFilterChunks=16;
constexpr int filterStride=mainFilterChunks+detailFilterChunks;
constexpr int filterCarriers=2*filterStride;
constexpr int lfoChoices=68;
constexpr size_t carrierCount=2*filterCarriers;

inline constexpr auto addresses=[] {
    std::array<int16_t,kParamCount> result{};
    for(auto& entry:result)entry=-1;
    for(int channel=0;channel<2;++channel) {
        for(int i=0;i<filterCarriers;++i)
            result[size_t(virion_native_graph::parameter(3+channel,
                virion_native_graph::nativeFilterPoints[size_t(i)]))]=int16_t(channel*filterCarriers+i);
    }
    return result;
}();

inline bool format(uint64_t token,std::string& out) {
    return virion_plot_paths::format(token,out);
}

// Reuse the bounded polyline simplifier and split its pairs into the
// individual closed triangles supported by the MPC XL Path display.
template<size_t Size>
inline size_t build(const Point* points,int count,double pixels,std::array<uint64_t,Size>& output) {
    static_assert(Size>0);
    output.fill(0);
    if(count<2)return 0;
    std::array<uint64_t,(Size+1)/2> pairs{};
    if(!virion_editor_plot::build(points,size_t(count),pixels,pairs.data(),pairs.size()))return 0;
    size_t used=0;
    for(const auto pair:pairs) {
        if(!pair)break;
        used+=pair&virion_editor_plot::thirdPoint?2:1;
    }
    if(used>Size)return 0;
    size_t index=0;
    for(const auto pair:pairs) {
        if(!pair)break;
        using virion_editor_plot::readPoint;
        output[index++]=virion_plot_paths::segment(readPoint(pair,0),readPoint(pair,1));
        if(pair&virion_editor_plot::thirdPoint)
            output[index++]=virion_plot_paths::segment(readPoint(pair,1),readPoint(pair,2));
    }
    return used;
}

template<size_t Size>
inline void filter(const float* detail,const float* preview,bool main,std::array<uint64_t,Size>& output) {
    std::array<Point,virion_native_graph::nativeFilterPoints.size()> points{};
    int count=0;
    const auto append=[&](int bin,float sample) {
        if(!main || bin%12==0)
            points[size_t(count++)]={2*(main?bin*5/6:virion_editor_plot::filterX(bin)),
                                     virion_editor_plot::editorY(sample,main?58:112)};
    };
    if(preview) {
        const auto& bins=virion_native_graph::nativeFilterPreviewPoints;
        for(size_t i=0;i<bins.size();++i)append(bins[i],preview[i]);
    } else for(const auto bin:virion_native_graph::nativeFilterPoints)append(bin,detail[bin]);
    // Complex traces can consume more segments than the active viewport has.
    // Increase only the display tolerance and keep both frequency endpoints.
    for(double pixels=1.5;pixels<=192;pixels*=2)
        if(build(points.data(),count,pixels,output))return;
}

} // namespace virion_adaptive_plot
