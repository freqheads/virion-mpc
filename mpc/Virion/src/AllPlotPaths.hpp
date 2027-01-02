#pragma once

#include "EditorPlotProjection.hpp"

namespace virion_plot_paths {
using namespace virion_editor_plot;

constexpr size_t scopeChunks=96;
constexpr size_t tableChunks=25;
constexpr size_t mainFilterChunks=24,detailFilterChunks=2*filterChunks,filterLayers=3;
constexpr size_t mainFilterOffset=filterLayers*detailFilterChunks;
constexpr size_t filterCarrierCount=mainFilterOffset+filterLayers*mainFilterChunks;
constexpr size_t pointCount=virion_native_graph::pointCount;
constexpr size_t storageCount=pointCount+3*scopeChunks;
constexpr int detailTableSecondOrigin=288;
constexpr int maxDisplayCoordinate=999;
constexpr int strokeEdgeWidth=3*coordinateScale;
static_assert(scopeChunks<=virion_native_graph::tableReferenceSize);

constexpr bool oscillatorSlot(size_t slot) {
    return slot>=pointCount || slot<size_t(virion_native_graph::offset(3));
}

constexpr size_t scopeSlot(int graph,bool main,size_t chunk) {
    return main?pointCount+size_t(graph)*scopeChunks+chunk:
        size_t(virion_native_graph::offset(graph))+chunk;
}

constexpr int filterCarrierPoint(size_t ordinal) {
    const auto& points=virion_native_graph::nativeFilterPoints;
    // Any extra carriers use odd bins previously unused by the native curves.
    return ordinal<points.size()?points[ordinal]:int(2*(ordinal-points.size())+1);
}

constexpr size_t filterSlot(int graph,bool main,size_t layer,size_t chunk) {
    const size_t ordinal=(main?mainFilterOffset:0)+layer*(main?mainFilterChunks:detailFilterChunks)+chunk;
    return size_t(virion_native_graph::offset(graph)+filterCarrierPoint(ordinal));
}

constexpr int parameterAt(size_t position) {
    if(position<pointCount)return virion_native_graph::parameters()[position];
    const size_t slot=position-pointCount;
    return kNativeTableParameters[slot/scopeChunks][slot%scopeChunks];
}

inline constexpr auto positions=[] {
    std::array<int16_t,kParamCount> result{};
    for(auto& position:result)position=-1;
    for(int graph=0;graph<virion_native_graph::graphCount;++graph) {
        if(graph==3 || graph==4) {
            for(size_t i=0;i<filterCarrierCount;++i) {
                const auto slot=size_t(virion_native_graph::offset(graph)+filterCarrierPoint(i));
                result[size_t(parameterAt(slot))]=int16_t(slot);
            }
        } else {
            for(size_t chunk=0;chunk<scopeChunks;++chunk) {
                const auto detail=scopeSlot(graph,false,chunk);
                result[size_t(parameterAt(detail))]=int16_t(detail);
                if(graph<3) {
                    const auto main=scopeSlot(graph,true,chunk);
                    result[size_t(parameterAt(main))]=int16_t(main);
                }
            }
        }
    }
    return result;
}();

inline uint64_t segment(Point start,Point finish) {
    if(start==finish)return 0;
    return packPoint(start)|(packPoint(finish)<<pointBits);
}

inline bool format(uint64_t token,std::string& out) {
    out.clear();
    if(!token)return true;
    const Point start=readPoint(token,0),finish=readPoint(token,1);
    if(start==finish || start.x>finish.x || finish.x>maxDisplayCoordinate ||
       start.y>maxDisplayCoordinate || finish.y>maxDisplayCoordinate)return false;
    // The MPC XL probe draws VST display text as a closed Path with drawPath off.
    // Keep the first edge on the original curve. Widen only the filled edge,
    // retaining the triangle syntax and the three-digit display coordinates.
    Point edge=finish;
    if(finish.x-start.x>=std::abs(finish.y-start.y))
        edge.y+=finish.y<=maxDisplayCoordinate-strokeEdgeWidth?strokeEdgeWidth:-strokeEdgeWidth;
    else
        edge.x+=finish.x>=strokeEdgeWidth?-strokeEdgeWidth:strokeEdgeWidth;
    char text[32];
    const int length=std::snprintf(text,sizeof(text),"m %d %d l %d %d %d %d z",
                                   start.x,start.y,finish.x,finish.y,edge.x,edge.y);
    if(length<=0 || std::size_t(length)>=sizeof(text))return false;
    out.assign(text,std::size_t(length));
    return true;
}

inline void scope(const float* levels,int graph,bool main,std::array<uint64_t,scopeChunks>& chunks) {
    const int step=main?4:graph==2?8:6;
    const int height=main?152:graph==2?212:graph>=5?192:204;
    for(size_t tile=0;tile<chunks.size();++tile) {
        chunks[tile]=segment({0,editorY(levels[tile],height)},
                             {coordinateScale*step,editorY(levels[tile+1],height)});
    }
}

inline void table(const float* levels,float focus,bool main,std::array<uint64_t,scopeChunks>& chunks) {
    constexpr int intervals=(kNativeTablePoints-1)/2;
    constexpr int depths=kNativeTableFocusLayouts-1;
    static_assert(intervals==12 && depths==8 && tableChunks==2*intervals+1);
    const int depth=std::clamp(int(std::lround(focus*depths)),0,depths);
    const int average=main?48+2*depth:72+3*depth;
    const int first=roundQuarter(average);
    const int second=roundQuarter(2*average)-first;
    const int periodWidth=6*(first+second);
    const int left=(main?9:14)*(depths-depth);
    const auto point=[&](int period,int i) {
        const int origin=period && !main?detailTableSecondOrigin:0;
        const int x=left+period*periodWidth+std::min(i,6)*first+std::max(0,i-6)*second-origin;
        return Point{coordinateScale*x,editorY(levels[2*i],main?152:204)};
    };
    for(int period=0;period<2;++period)
        for(int i=0;i<intervals;++i)
            chunks[size_t(period*(intervals+1)+i)]=segment(point(period,i),point(period,i+1));
    const Point end=point(0,intervals);
    chunks[intervals]=segment(end,{end.x,point(1,0).y});
}

inline void filter(const float* detail,const float* preview,bool main,uint64_t* chunks,size_t count) {
    using namespace virion_native_graph;
    std::array<virion_editor_plot::Point,nativeFilterPoints.size()> points{};
    size_t length=0;
    const auto append=[&](int point,float level) {
        if(!main || point%12==0)
            points[length++]={coordinateScale*(main?point*5/6:filterX(point)),
                              editorY(level,main?58:filterHeight)};
    };
    if(preview) {
        for(size_t i=0;i<nativeFilterPreviewPoints.size();++i)
            append(nativeFilterPreviewPoints[i],preview[i]);
    } else {
        for(const int point:nativeFilterPoints)append(point,detail[point]);
    }
    std::array<uint64_t,filterChunks> pairs{};
    if(!build(points.data(),length,main?0.:1.,pairs.data(),count/2))return;
    size_t slot=0;
    for(const auto pair:pairs) {
        if(!pair)break;
        chunks[slot++]=segment(readPoint(pair,0),readPoint(pair,1));
        if(pair&thirdPoint)chunks[slot++]=segment(readPoint(pair,1),readPoint(pair,2));
    }
}
}
