#pragma once
#include "../Shared/Math.h"

// All physical tracking stays in Quest LOCAL through composition. Only the
// application world origins move for seated play, never the submitted eyes.
struct Located {
    Pose pose=zeroPose;
    Motion speed{{},{},3};
    bool valid=true;
};
static bool finite3(V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
static bool goodPose(Pose p){
    auto q=p.orientation;
    float n=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
    return finite3(p.position)&&n>.98f&&n<1.02f;
}
static void sanitize(Spatial& data){
    if(!(data.flags&HasStage)||!goodPose(data.stage))data.flags&=~(HasStage|HasBounds);
    if(!std::isfinite(data.floorY))data.flags&=~HasFloor;
    if(!(data.lift>=-.25f&&data.lift<=.9f))data.lift=0;
    if(!(data.bounds.width>0&&data.bounds.height>0&&std::isfinite(data.bounds.width)&&std::isfinite(data.bounds.height)))data.flags&=~HasBounds;
}
static Located locate(const Tracking& input,const Spatial& data,XrReferenceSpaceType type,
                      int hand,bool grip,Pose offset){
    Located out;
    if(hand>=0){
        auto& h=input.hand[hand];
        out.valid=(h.buttons&(grip?16:8))!=0;
        out.pose=grip?h.grip:h.aim;
        out.speed=grip?data.grip[hand]:data.aim[hand];
    }else if(type==XR_REFERENCE_SPACE_TYPE_VIEW){
        out.pose=input.eye[0].pose;
        out.pose.position=(out.pose.position+input.eye[1].pose.position)*.5f;
        // Center the view even for canted optics, including q and -q.
        // Leave each eye's actual orientation and FOV intact.
        const auto l=input.eye[0].pose.orientation,r=input.eye[1].pose.orientation;
        if(!goodPose(input.eye[0].pose)||!goodPose(input.eye[1].pose))return {zeroPose,{},false};
        float sign=l.x*r.x+l.y*r.y+l.z*r.z+l.w*r.w<0?-1.f:1.f;
        Q a{l.x+sign*r.x,l.y+sign*r.y,l.z+sign*r.z,l.w+sign*r.w};
        float n=sqrtf(a.x*a.x+a.y*a.y+a.z*a.z+a.w*a.w);
        out.pose.orientation={a.x/n,a.y/n,a.z/n,a.w/n};
        out.speed=data.head;
    }else{
        if(type==XR_REFERENCE_SPACE_TYPE_STAGE){
            out.valid=data.flags&HasStage;
            if(out.valid)out.pose=data.stage;
        }else if(type==XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT){
            out.valid=data.flags&HasFloor;
            if(out.valid)out.pose.position.y=data.floorY;
        }
        out.pose.position.y-=data.lift;
    }
    out.valid=out.valid&&goodPose(out.pose);
    if(!out.valid)return {zeroPose,{},false};
    auto& m=out.speed;
    if(!finite3(m.linear))m.valid&=~1u;
    if(!finite3(m.angular))m.valid&=~2u;
    V lever=rot(out.pose.orientation,offset.position);
    if(m.valid&2)m.linear=m.linear+cross(m.angular,lever);
    else if(dot(lever,lever)>1e-12f)m.valid&=~1u;
    out.pose=mul(out.pose,offset);
    return out;
}
static Motion relativeMotion(const Located& a,const Located& b){
    if(!a.valid||!b.valid)return {};
    Motion result{};
    Q q=inv(b.pose).orientation;
    if((a.speed.valid&b.speed.valid&2)!=0){
        result.angular=rot(q,a.speed.angular-b.speed.angular);
        result.valid|=2;
    }
    V delta=a.pose.position-b.pose.position;
    if((a.speed.valid&b.speed.valid&1)&&((b.speed.valid&2)||dot(delta,delta)<1e-12f)){
        V v=a.speed.linear-b.speed.linear;
        if(b.speed.valid&2)v=v-cross(b.speed.angular,delta);
        result.linear=rot(q,v);result.valid|=1;
    }
    return result;
}
