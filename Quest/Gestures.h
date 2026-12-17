#pragma once
#include "../Shared/Math.h"
#include <algorithm>
#include <cmath>

namespace gestures {
inline float norm(V v){return sqrtf(dot(v,v));}
inline V normalized(V v){return v*(1.f/std::max(.00001f,norm(v)));}
inline bool valid(const XrHandJointLocationEXT& j){
    return (j.locationFlags&XR_SPACE_LOCATION_POSITION_VALID_BIT)!=0;
}
inline Q forward(V d){
    V f={0,0,-1};d=normalized(d);
    float w=1+dot(f,d);
    if(w<.00001f)return {0,1,0,0};
    V a=cross(f,d);
    float k=1.f/sqrtf(w*w+dot(a,a));
    return {a.x*k,a.y*k,a.z*k,w*k};
}
inline Q smooth(Q from,Q to,float t){
    float flip=from.x*to.x+from.y*to.y+from.z*to.z+from.w*to.w<0?-1:1;
    Q v{from.x*(1-t)+to.x*t*flip,from.y*(1-t)+to.y*t*flip,
        from.z*(1-t)+to.z*t*flip,from.w*(1-t)+to.w*t*flip};
    float k=1.f/sqrtf(std::max(.000001f,v.x*v.x+v.y*v.y+v.z*v.z+v.w*v.w));
    return {v.x*k,v.y*k,v.z*k,v.w*k};
}
struct Result {bool select=false,back=false,center=false;float progress=0;};
struct Gesture {
    bool armed=false,select=false,middle=false,consumed=false,stream=false;
    XrTime start=0,last=0;
    Pose aim=zeroPose;
    void reset(){*this=Gesture{};}
    Result advance(Pose target,float index,float other,XrTime time,bool playing){
        Result event;
        bool reacquired=!last||time<=last||time-last>150000000||stream!=playing;
        if(reacquired){reset();aim=target;stream=playing;}
        float dt=std::max(0.f,float(time-last)*1.e-9f);last=time;
        // A more stable pointer during pinch onset keeps small keypad targets selectable.
        float alpha=1-expf(-dt*(index>.45f?19.f:40.f));
        aim.position=aim.position+(target.position-aim.position)*alpha;
        aim.orientation=smooth(aim.orientation,target.orientation,alpha);
        if(!armed){
            armed=index<.42f&&other<.42f;
            return event;
        }
        if(!middle&&select&&index<.46f){select=false;armed=other<.42f;return event;}
        if(!middle&&!select){
            if(index>=.79f&&other<.68f){select=true;event.select=true;}
            else if(other>=.81f&&index<.55f){middle=true;start=time;consumed=false;}
            else if(index>=.79f&&other>=.68f)armed=false;
        }
        if(middle){
            auto elapsed=time-start;
            const XrDuration hold=900000000;
            event.progress=std::min(1.f,float(elapsed)/hold);
            if(index>.7f){middle=false;armed=false;return {};}
            if(other<.45f){
                event.back=!consumed&&!playing&&elapsed>=85000000;
                middle=false;armed=false;
            }else if(!consumed&&elapsed>=hold){
                consumed=true;event.back=playing;event.center=!playing;
            }
        }
        return event;
    }
};
}
