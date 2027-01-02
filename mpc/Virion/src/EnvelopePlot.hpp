#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace virion_envelope_plot {

struct Point { int x, y; };

struct Line { Point start, peak; };

inline int stageOffset(int width, int handleSize, float time) {
    return int(std::ceil(float(width/4-(handleSize+1)/2)*std::clamp(time,0.f,1.f)));
}

inline Line nativeAttack(int width, int height, int handleSize, float attack) {
    // Headerless ADSFR places Attack in the first quarter of the view.
    // Paths use doubled pixel coordinates, including half-pixel handle centers.
    const int offset=stageOffset(width,handleSize,attack);
    return {{2*(handleSize/2),2*(height-handleSize/2)}, {2*offset+handleSize,handleSize}};
}

inline bool writePath(const char* buffer, int length, std::string& text) {
    if(length<=0 || length>=32)return false;
    text.assign(buffer,std::size_t(length));
    return true;
}

inline bool ribbon(Point a, Point b, Point c, Point d, int triangle, std::string& text) {
    const Point second=triangle==0?b:c, third=triangle==0?c:d;
    char buffer[32];
    const int length=std::snprintf(buffer,sizeof(buffer),"m %d %d l %d %d %d %d z",
                                   a.x,a.y,second.x,second.y,third.x,third.y);
    return writePath(buffer,length,text);
}

inline bool stroke(Line line, int height, int lineWidth, int triangle, std::string& text) {
    const auto start=line.start, end=line.peak;
    const int dx=end.x-start.x, dy=end.y-start.y;
    if(dx<=0)return true;
    const double scale=double(lineWidth)/std::hypot(dx,dy);
    const int nx=int(std::lround(-dy*scale)), ny=int(std::lround(dx*scale));
    const auto corner=[&](Point point,int sign) {
        return Point{std::clamp(point.x+sign*nx,start.x,end.x),
                     std::clamp(point.y+sign*ny,0,2*height)};
    };
    return ribbon(corner(start,-1),corner(start,1),corner(end,1),corner(end,-1),triangle,text);
}

inline bool formatAttack(int width, int height, int handleSize, int lineWidth,
                         float attack, int component, std::string& text) {
    text.clear();
    if(!std::isfinite(attack))return true;
    const auto line=nativeAttack(width,height,handleSize,attack);
    const auto [start,peak]=line;
    if(peak.x<=start.x)return true;
    if(component)return stroke(line,height,lineWidth,component-1,text);

    char buffer[32];
    // Zero-shape Quadratic Attack lies above this line. Cover that region
    // and leave the existing fill below it, stopping at the start of Decay.
    const int length=std::snprintf(buffer,sizeof(buffer),"m 0 0 l %d 0 %d %d %d %d z",
                                   peak.x,peak.x,peak.y,start.x,start.y);
    return writePath(buffer,length,text);
}

struct Fade { Line line; int correction; };

inline Fade correctedFade(int width, int height, int handleSize, float attack, float decay,
                          float sustain, float slope) {
    const int decayPosition=stageOffset(width,handleSize,attack)+stageOffset(width,handleSize,decay);
    const int left=2*decayPosition+handleSize;
    const int sustainSpan=2*((width/4+handleSize/2)/2);
    const int right=left+2*sustainSpan-2*(handleSize%2);
    const float sustainTravel=float(height-handleSize);
    const float inset=sustain*float(handleSize);
    const float sustainY=float(int(sustainTravel-std::ceil(sustainTravel*sustain)+inset)+handleSize/2)-inset;
    const auto fadeY=[&](float level) {
        return float(height)-.5f*float(handleSize)-std::ceil(float(height-2*handleSize)*level)-float(handleSize)*level;
    };
    const float level=sustain+(2.f*slope-1.f)*(slope<.5f?sustain:1.f-sustain);
    const int nativeEnd=int(std::lround(2.f*fadeY(level)));
    const int start=std::clamp(int(std::lround(2.f*sustainY)),int(sustain<1.f),2*height-int(sustain>0.f));
    int end=start;
    // Anchor the native fade displacement at the drawn Sustain level.
    // Use one half-pixel for the weakest visible slopes, with plateaus at the rails.
    if(slope<.5f && sustain>0.f)
        end=std::min(2*height,start+std::max(1,int(std::lround(2.f*(fadeY(level)-fadeY(sustain))))));
    if(slope>.5f && sustain<1.f)
        end=std::max(0,start+std::min(-1,int(std::lround(2.f*(fadeY(level)-fadeY(sustain))))));
    return {{{left,start},{right,end}},std::abs(end-nativeEnd)};
}

constexpr int fadeTileWidth(int width) { return width<=480?width/2:480; }

inline bool formatFade(int width, int height, int handleSize, int lineWidth, float attack, float decay,
                       float sustain, float slope, int component, std::string& text) {
    text.clear();
    if(!std::isfinite(attack) || !std::isfinite(decay) || !std::isfinite(sustain) || !std::isfinite(slope))return true;
    const auto fade=correctedFade(width,height,handleSize,attack,decay,sustain,slope);
    const auto line=fade.line;
    const int tile=2*fadeTileWidth(width);
    const int origin=(component/2)*tile;
    const int left=std::max(line.start.x,origin), right=std::min(line.peak.x,origin+tile);
    if(left>=right)return true;
    const auto point=[&](int x) {
        const double fraction=double(x-line.start.x)/double(line.peak.x-line.start.x);
        return Point{x-origin,line.start.y+int(std::lround(fraction*(line.peak.y-line.start.y)))};
    };
    // Use vertical edges so adjacent tiles share both boundary vertices.
    // The replacement stays within the Fade span and meets native Release.
    const int dx=line.peak.x-line.start.x,dy=line.peak.y-line.start.y;
    const int halfWidth=int(std::lround((lineWidth+fade.correction)*std::hypot(dx,dy)/dx));
    const auto corner=[&](Point p,int sign) {return Point{p.x,std::clamp(p.y+sign*halfWidth,0,2*height)};};
    const auto start=point(left),end=point(right);
    return ribbon(corner(start,-1),corner(start,1),corner(end,1),corner(end,-1),component%2,text);
}

} // namespace virion_envelope_plot
