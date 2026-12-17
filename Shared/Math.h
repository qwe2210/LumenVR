#pragma once
#include "Wire.h"
#include <cmath>
using V=XrVector3f;
using Q=XrQuaternionf;
using Pose=XrPosef;
constexpr Pose zeroPose={{0,0,0,1},{0,0,0}};
inline V operator+(V a,V b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline V operator-(V a,V b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline V operator*(V a,float t){return {a.x*t,a.y*t,a.z*t};}
inline float dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline V rot(Q q,V a){V v={q.x,q.y,q.z}; return a+cross(v,cross(v,a)+a*q.w)*2;}
inline Pose inv(Pose a){Q q={-a.orientation.x,-a.orientation.y,-a.orientation.z,a.orientation.w};return {q,rot(q,a.position*-1)};}
inline Pose mul(Pose p,Pose r){
    Q a=p.orientation,b=r.orientation;
    V x={a.x,a.y,a.z},y={b.x,b.y,b.z},v=x*b.w+y*a.w+cross(x,y);
    return {{v.x,v.y,v.z,a.w*b.w-dot(x,y)},p.position+rot(a,r.position)};
}
