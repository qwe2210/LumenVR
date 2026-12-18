// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "../Shared/Math.h"
#include <algorithm>
#include <cmath>

// Average both optical axes. Canted eye poses are symmetric about the
// viewer's heading. Keep panels upright relative to the tracking floor.
inline Pose roomAnchor(const Eye* eyes){
    Pose a=eyes[0].pose,b=eyes[1].pose;
    V front=rot(a.orientation,{0,0,-1})+rot(b.orientation,{0,0,-1});
    if(front.x*front.x+front.z*front.z<.01f){
        V right=rot(a.orientation,{1,0,0})+rot(b.orientation,{1,0,0});
        front={right.z,0,-right.x};
    }
    float yaw=atan2f(-front.x,-front.z)*.5f;
    return {{0,sinf(yaw),0,cosf(yaw)},(a.position+b.position)*.5f};
}

// The drawer lives under its own upright space for the entire edit. Its
// physical dimensions and pose never depend on width, lift, distance or arc.
inline Pose settingsAnchor(Pose origin){
    constexpr float pitch=-.186f;
    Pose offset={{sinf(pitch),0,0,cosf(pitch)},{0,-.52f,-1.23f}};
    return mul(origin,offset);
}

// An orbit is defined about the user's eyes, never the original panel
// plane. A 90 degree turn therefore has exactly the same reach as 0 degrees.
struct Orbit {
    float distance=0,arm=0,radii[2]{};
    static V hit(V o,V d,float r){
        float b=dot(o,d),disc=b*b+r*r-dot(o,o);
        float t=-b+sqrtf(std::max(0.f,disc));
        // When holding the controller beyond a very close window, continue
        // following its direction instead of flipping behind the controller.
        if(t<=0||disc<0)return d*r;
        return o+d*t;
    }
    static float scroll(float axis){
        if(!std::isfinite(axis)||fabsf(axis)<.20f)return 0;
        float value=std::min(1.f,(fabsf(axis)-.20f)/.8f);
        return copysignf(1.75f*value*(.55f+.45f*value),axis);
    }
    float update(float reach,float axis,float dt,float minimum,float maximum){
        float increment=std::clamp(reach-arm,-.06f,.06f);
        arm=reach;
        distance=std::clamp(distance+increment+scroll(axis)*std::clamp(dt,0.f,.034f),minimum,maximum);
        return distance;
    }
    // Return the center relative to the viewer. Keep the contact point
    // under the ray even for a grab far from the center of the window.
    static V center(V origin,V dir,V local,float radius,float minRange){
        V shifted=origin-V{0,local.y,0};
        float depth=radius,y=0;
        V p{};
        for(int i=0;i<4;i++){
            float r=sqrtf(std::max(.001f,radius*radius+local.x*local.x+
                                         local.z*(local.z-2*depth)));
            p=hit(shifted,dir,r);
            float maxY=sqrtf(std::max(0.f,radius*radius-minRange*minRange));
            y=std::clamp(p.y,-maxY,maxY);
            depth=sqrtf(std::max(0.f,radius*radius-y*y));
        }
        float yaw=atan2f(-p.x,-p.z)-atan2f(-local.x,depth-local.z);
        return {-depth*sinf(yaw),y,-depth*cosf(yaw)};
    }
};

struct Contact {
    bool armed=false,pressed=false;
    void clear(){armed=pressed=false;}
    bool step(float z){
        if(z>.11f||z<-.065f){clear();return false;}
        if(z>.034f){armed=true;pressed=false;}
        if(armed&&!pressed&&z<=.009f){
            pressed=true;armed=false;return true;
        }
        return false;
    }
};

// A controller side grip, or a pinch at the rim, moves the surface. Capture
// the baseline again on every change in hand count to avoid a position jump.
struct Manipulation {
    int mask=0;
    V reference{},pivot{};
    float span=0,width=0;
    bool edge=false;
    float direction=1;
    void reset(){mask=0;edge=false;}
    static float length(V v){return sqrtf(dot(v,v));}
    bool move(int hands,const V* points,int rim,V& pos,float& w,float lower,float upper){
        if(!hands){reset();return false;}
        V mid=hands==3?(points[0]+points[1])*.5f:points[hands==1?0:1];
        float sep=length(points[0]-points[1]);
        if(mask!=hands){
            mask=hands;reference=mid;pivot=pos;width=w;span=std::max(.09f,sep);
            edge=rim!=0&&mask!=3;direction=rim<0?-1:1;return true;
        }
        V delta=mid-reference;
        if(edge){
            w=std::clamp(width+2*delta.x*direction,lower,upper);
        }else{
            pos=pivot+delta;
            if(hands==3){
                w=std::clamp(width*sep/span,lower,upper);
                pos=mid+(pivot-reference)*(w/width);
            }
        }
        return true;
    }
};
