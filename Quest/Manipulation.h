// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "../Shared/Math.h"
#include <algorithm>
#include <cmath>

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
            if(hands==3)w=std::clamp(width*sep/span,lower,upper);
        }
        return true;
    }
};
