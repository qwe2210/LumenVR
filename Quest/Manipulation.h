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

struct GrabRay {
    float depth=0;
    void start(V direction,float distance){depth=-direction.z*distance;}
    V point(V origin,V direction) const {
        // Preserve the grab depth as the wrist rotates. Translating the
        // controller forward or back then moves the surface one-to-one.
        return origin+direction*(depth/std::max(.23f,-direction.z));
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
