#pragma once
#include "Visuals.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

// Virion's existing packed graph parameters, adapted to MPC's native Path
// display strings. No host extension or array-valued VST parameter is needed.
namespace virion_runtime_graph {
enum class Kind { source, overview, filter, lfo, tableFront, unused };
struct Point { Kind kind=Kind::unused;int channel=0,point=0; };
struct Geometry { int step=0,height=0,levels=64; };
constexpr int cacheScale=2; // MPC XL 3.11 caches native Path widgets at 2x.
constexpr int tableStride=virion_visual::tableLayers*virion_visual::tableRearSegments+virion_visual::tableFrontSegments;
constexpr int overviewPoints=96;
constexpr Point pointAt(size_t point) {
    if(point<288)return {Kind::source,int(point/96),int(point%96)};
    if(point<480)return {Kind::filter,int((point-288)/96),int((point-288)%96)};
    if(point<virion_visual::primaryCount)return {Kind::lfo,int((point-480)/96),int((point-480)%96)};
    if(point<virion_visual::legacyCount) {
        const int local=int(point-virion_visual::primaryCount),within=local%tableStride;
        if(within<overviewPoints)return {Kind::overview,local/tableStride,within};
        if(within>=virion_visual::tableLayers*virion_visual::tableRearSegments)
            return {Kind::tableFront,local/tableStride,within-virion_visual::tableLayers*virion_visual::tableRearSegments};
        return {};
    }
    if(point<virion_visual::visualCount)return {Kind::filter,int((point-virion_visual::legacyCount)/192),96+int((point-virion_visual::legacyCount)%192)};
    return {};
}
// Keep this control count aligned with mpc_source_grid.controls().
constexpr int sourceControlCount(int oscillator,int algorithm) {
    int count=algorithm==0?2+(oscillator<2):algorithm==1?3:
        2+(algorithm==3?2:0)+(algorithm>=4?1:0)+(algorithm==5 || algorithm==7?2:0)+(oscillator==1?2:0);
    return count+1+(oscillator>0);
}
constexpr int sourceLayout(int oscillator,int algorithm) {return (sourceControlCount(oscillator,algorithm)+3)/4-1;}
constexpr Geometry geometry(Point point,int algorithm) {
    const int columns=sourceLayout(point.channel,algorithm)+1;
    switch(point.kind) {
        case Kind::source:return {columns==1?11:columns==2?9:8,416,64};
        case Kind::overview:return {4,316,64};
        case Kind::filter:return {2,192,128};
        case Kind::lfo:return {6,192,64};
        case Kind::tableFront:return {columns==1?15:columns==2?12:11,48,64};
        default:return {};
    }
}
constexpr unsigned geometryKey(Geometry value) {return unsigned(value.height*32+value.step);}
constexpr unsigned contextKey(Point point,int algorithm) {
    const unsigned layout=geometryKey(geometry(point,algorithm))*8;
    return layout+unsigned(point.kind==Kind::source || point.kind==Kind::tableFront?algorithm:0);
}
inline int packedCode(float packed,int levels) {
    const double normalized=std::isfinite(packed)?std::clamp(double(packed),0.0,1.0):0.0;
    return int(std::lround(normalized*(levels*levels-1)));
}
inline float contextRefreshValue(Point point,float proposed,int algorithm,float stored,float delivered) {
    if(point.kind==Kind::unused)return proposed;
    const float base=std::isfinite(proposed)?std::clamp(proposed,0.f,1.f):0.f;
    if(base!=stored && base!=delivered)return base;
    const auto g=geometry(point,algorithm);const int last=g.levels*g.levels-1,code=packedCode(base,g.levels);
    const double direction=code<=last/2?1.0:-1.0;
    // MPC's native cache ignores equal normalized values, even when the Path
    // display context changed. These inward offsets remain inside the same
    // packed-code bin, including 0 and 1, without subnormal endpoint values.
    // For both supported level counts the three floats are distinct, so at
    // least one differs from both the SDK input and last delivered host value.
    for(const double offset:{.125,.0625,.03125}) {
        const float candidate=float((code+direction*offset)/last);
        if(candidate!=stored && candidate!=delivered)return candidate;
    }
    return base;
}
inline bool format(Point point,float packed,int algorithm,std::string& result) {
    if(point.kind==Kind::unused)return false;
    const auto g=geometry(point,algorithm);
    const int code=packedCode(packed,g.levels);
    const auto y=[&](int endpoint) {
        return int(std::lround(cacheScale*(2+(1-double(endpoint)/(g.levels-1))*(g.height-5))))-3;
    };
    const int first=y(code/g.levels),last=y(code%g.levels),right=cacheScale*(g.step+1);
    // JUCE permits repeated numeric pairs after 'l'. A closed narrow outline
    // fits the SDK's 31-character display payload and spans four native pixels.
    char text[32];
    const int length=std::snprintf(text,sizeof(text),"m 2 %d l %d %d %d %d 2 %d z",first,right,last,right,last+7,first+7);
    if(length<=0 || size_t(length)>=sizeof(text))return false;
    result.assign(text,size_t(length));return true;
}
}
