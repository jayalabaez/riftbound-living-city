#pragma once
#include <cmath>
namespace VoyagerTransit {
struct TransitPoint {double x=0,y=0,dx=1,dy=0;};
inline TransitPoint RoundedTransit(double distance,double halfWidth,double corner)
{
    constexpr double pi=3.14159265358979323846;
    if(halfWidth<=0||corner<=0||corner>halfWidth)return {};
    const double straight=2*(halfWidth-corner),quarter=straight+corner*pi*.5;
    double d=std::fmod(distance,quarter*4);if(d<0)d+=quarter*4;
    const int side=int(d/quarter);d-=side*quarter;
    TransitPoint p;
    if(d<straight)p={-halfWidth+corner+d,-halfWidth,1,0};
    else {const double a=-pi*.5+(d-straight)/corner;p={halfWidth-corner+corner*std::cos(a),-halfWidth+corner+corner*std::sin(a),-std::sin(a),std::cos(a)};}
    for(int i=0;i<side;++i)p={-p.y,p.x,-p.dy,p.dx};
    return p;
}
}
