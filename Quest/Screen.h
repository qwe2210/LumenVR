#pragma once
#include "../Shared/Math.h"
#include <algorithm>

// Horizontal arc length, vertical height, and subtended half-angle. The same
// surface and inverse are used for both eyes and both tracked pointing rays.
struct Screen {
    float w,h,curve;
    // Reserve a strip outside the picture. Use width to size it so the
    // target stays equally reachable on wide and tall desktops. The toolbar
    // and keyboard start below the entire target, even when faded out.
    float barGap() const {return std::clamp(.022f*w,.024f,.062f)/h;}
    float barV() const {return 1+barGap();}
    float toolbarV() const {return 1+2*barGap();}
    float barHalfWidth() const {return std::clamp(.096f*w,.085f,.26f)/w;}
    // Catch imprecise rays beyond both rounded ends and below the bar.
    // Keep the bar itself fixed and never consume picture or toolbar input.
    float grabHalfWidth() const {return std::clamp(.165f*w,.152f,.48f)/w;}
    bool onMoveBar(float u,float v,bool desktop) const {
        float bottom=desktop?toolbarV():1+3.45f*barGap();
        return v>1&&v<bottom&&fabsf(u-.5f)<=grabHalfWidth();
    }
    V at(float u,float v) const {
        float s=u-.5f,y=(.5f-v)*h;
        if(curve<.001f)return {s*w,y,0};
        float r=.5f*w/curve,a=2*s*curve;
        return {r*sinf(a),y,r*(1-cosf(a))};
    }
    bool intersect(V o,V d,float& u,float& v,float& t,float margin=0) const {
        if(curve<.001f){
            if(d.z>=-.001f)return false;
            t=-o.z/d.z;
            u=.5f+(o.x+t*d.x)/w;
        }else{
            float r=.5f*w/curve;
            float a=d.x*d.x+d.z*d.z,b=o.x*d.x+(o.z-r)*d.z,c=o.x*o.x+(o.z-r)*(o.z-r)-r*r;
            float disc=b*b-a*c;
            if(disc<0||a<1e-6f)return false;
            t=(-b+sqrtf(disc))/a;
            u=.5f+atan2f(o.x+d.x*t,r-o.z-d.z*t)/(2*curve);
        }
        v=.5f-(o.y+t*d.y)/h;
        return t>.01f&&t<9.f&&u>=-margin&&u<=1+margin;
    }
};
