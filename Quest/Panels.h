// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "Screen.h"
#include "Manipulation.h"

// The resize target sits outside the image so it never consumes a Mac
// scrollbar, a title-bar button, or an app's upper-right controls.
inline bool topRight(Screen s,float u,float v){
    float size=std::clamp(s.w*.054f,.065f,.145f);
    float x=(u-1)*s.w,y=-v*s.h;
    return (x>0||y>0)&&x>-.52f*size&&y>-.52f*size&&x<size&&y<size;
}
struct CornerResize {
    int hand=-1;
    Pose initial=zeroPose;
    Screen base{};
    V grab{};
    bool hit(Pose ray,V& point) const{
        Pose r=mul(inv(initial),ray);
        V d=rot(r.orientation,{0,0,-1});
        if(d.z>=-.015f)return false;
        float t=(base.at(1,0).z-r.position.z)/d.z;
        if(t<=0||t>12)return false;
        point=r.position+d*t;
        return true;
    }
    void begin(int side,Pose ray,Pose plane,Screen s){
        base=s;initial=plane;
        hand=hit(ray,grab)?side:-1;
    }
    // Resize about the panel center. The caller retains its pose and
    // distance, even at the width limits. On a curve the corner moves
    // in Z too, so project the scaled grab onto the initial corner plane.
    void update(Pose ray,float& width,float lower,float upper) const{
        V p;if(!hit(ray,p))return;
        V d=rot(mul(inv(initial),ray).orientation,{0,0,-1});
        V axis=grab-d*(grab.z/d.z);
        float denom=dot(axis,axis);
        if(denom<.0001f)return;
        float k=1+dot(p-grab,axis)/denom;
        width=std::clamp(k*base.w,lower,upper);
    }
};
struct PanelGrip {
    Manipulation drag;
    Orbit orbit;
    CornerResize corner;
    Q axes{};
    bool pinch[2]{};
    int mask() const{return corner.hand>=0?1<<corner.hand:drag.mask;}
    void reset(){drag.reset();corner.hand=-1;}
};

struct PanelHit {
    int slot=-1;
    float u=0,v=0,t=100;
    bool near=false;
    float depth=0;
};
struct PanelGeometry {
    Pose pose=zeroPose;
    Screen surface{};
    float tools=0;
    const float* info=nullptr;
    float start() const{return surface.toolbarV();}
    float end() const{return start()+tools*surface.w/(1440*surface.h);}
    bool inside(float u,float v) const{
        if(u<0||u>1||v<0||v>1)return false;
        if(!info||!info[29])return true;
        float radius=info[25+(u>.5f?1:0)+(v>.5f?2:0)];
        float x=std::max(0.f,radius-std::min(u,1-u));
        float y=std::max(0.f,radius-std::min(v,1-v)*info[29]);
        return x*x+y*y<=radius*radius;
    }
    bool target(float u,float v) const{
        return inside(u,v)||topRight(surface,u,v)||surface.onMoveBar(u,v,true)||
            (u>=0&&u<=1&&v>=start()&&v<=end());
    }
    // A fingertip touching a panel wins over distant rays. Otherwise
    // order surfaces by intersection distance, never by stream number.
    void consider(int slot,Pose ray,const V* tip,PanelHit& best) const {
        if(surface.w<=0||surface.h<=0)return;
        if(tip){
            V p=mul(inv(pose),Pose{zeroPose.orientation,*tip}).position;
            float u=.5f+p.x/surface.w,v=.5f-p.y/surface.h,z=p.z;
            if(surface.curve>.001f){
                float r=.5f*surface.w/surface.curve;
                u=.5f+atan2f(p.x,r-p.z)/(2*surface.curve);
                z=r-hypotf(p.x,r-p.z);
            }
            if(z>=-.065f&&z<=.11f&&target(u,v)&&(!best.near||fabsf(z)<fabsf(best.depth))){
                best={slot,u,v,0,true,z};return;
            }
        }
        if(best.near)return;
        auto r=mul(inv(pose),ray);
        float u,v,t;
        if(surface.intersect(r.position,rot(r.orientation,{0,0,-1}),u,v,t,.12f)&&
           t<best.t&&target(u,v))best={slot,u,v,t,false,0};
    }
};
