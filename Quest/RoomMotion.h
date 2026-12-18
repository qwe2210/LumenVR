// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "Manipulation.h"

// Keep simulated travel separate from the OpenXR tracking space. Both eyes,
// hands and game input always retain the original local tracking coordinates.
struct RoomMotion {
    V offset{},speed{};
    XrTime last=0;
    bool armed=false;
    static float allowed(float here,float next,float extent){
        return std::clamp(next,std::min(-extent,here),std::max(extent,here));
    }
    static V limit(V here,V next){
        // Keep a margin from the rail, glass, shelves, sofa and side tables.
        // Never teleport the user back if real head movement crossed a limit.
        next.x=allowed(here.x,next.x,3.54f);
        next.z=allowed(here.z,next.z,3.87f);
        auto avoid=[&](float x,float z,float radius){
            float dx=next.x-x,dz=next.z-z;
            float d=hypotf(dx,dz),current=hypotf(here.x-x,here.z-z);
            float minD=std::min(radius,current);
            if(d<minD&&d>.0001f){next.x=x+dx*minD/d;next.z=z+dz*minD/d;}
            else if(d<minD){next.x=here.x;next.z=here.z;}
        };
        avoid(-2.51f,-.1f,.88f);avoid(2.81f,2.31f,.8f);
        avoid(-3.1f,-3.67f,.78f);avoid(3.1f,-3.67f,.78f);
        if(fabsf(next.z)<2.06f)next.x=std::max(next.x,std::min(here.x,-2.83f));
        next.x=allowed(here.x,next.x,3.54f);
        next.z=allowed(here.z,next.z,3.87f);
        return next;
    }
    V step(Pose head,float x,float y,XrTime time,bool visible,bool enabled){
        float dt=last&&time>last?std::min(.032f,float(time-last)*1.e-9f):0;
        last=time;
        if(!visible){V old=offset;offset=speed={};armed=false;return old*-1;}
        if(!enabled||!std::isfinite(x+y)){speed={};armed=false;return {};}
        float r=hypotf(x,y);
        if(r<.18f)armed=true;
        if(!armed||r<.18f){speed={};return {};}
        float amount=std::clamp((r-.18f)/.82f,0.f,1.f);
        V desired=rot(head.orientation,{x/r,0,-y/r})*(1.15f*amount);
        speed=speed+(desired-speed)*(1-expf(-dt*13));
        V current=head.position+offset;
        V delta=limit(current,current+speed*dt)-current;
        offset=offset+delta;
        return delta;
    }
};

inline Q correctedYaw(Q upright,int halfDegrees){
    float radians=std::clamp(halfDegrees,-12,12)*.00436332313f;
    return mul({upright,{}},{{0,0,sinf(radians),cosf(radians)}, {}}).orientation;
}

inline Q towardUser(V window,V head,Q fallback){
    V d=head-window;
    if(d.x*d.x+d.z*d.z<.04f)return fallback;
    float half=.5f*atan2f(d.x,d.z);
    return {0,sinf(half),0,cosf(half)};
}
