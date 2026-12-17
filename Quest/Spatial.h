#pragma once
#include "../Shared/Math.h"
#include <algorithm>
#include <cmath>

// Only the XR render thread writes/consumes these, via Lumen.tick().
static Rumble requested[2]{};
extern "C" JNIEXPORT void JNICALL Java_studio_lumen_bridge_Lumen_pulse(JNIEnv*,jobject,jint side,jfloat amplitude,jfloat frequency,jint micros){
    if(side>=0&&side<2)requested[side]={1u<<side,amplitude,frequency,(uint32_t)micros};
}
struct History {
    Pose previous=zeroPose;
    XrTime last=0;
    bool wasOptical=false;
    void sample(Motion& value,Pose pose,XrTime time,bool valid,bool optical=false){
        if(!valid){value={};last=0;return;}
        const float dt=(time-last)*1e-9f;
        if(last&&dt>.001f&&dt<.055f&&wasOptical==optical){
            // Used only if the device did not provide the requested component.
            if(!(value.valid&1)){
                V v=(pose.position-previous.position)*(1.f/dt);
                if(dot(v,v)<900){value.linear=v;value.valid|=1;}
            }
            if(!(value.valid&2)){
                Q q=mul(pose,inv(previous)).orientation;
                V axis={q.x,q.y,q.z};
                if(q.w<0)axis=axis*-1;
                float s=sqrtf(dot(axis,axis));
                V w=axis*(s>1e-6f?2*atan2f(s,fabsf(q.w))/(s*dt):2/dt);
                if(dot(w,w)<6400){value.angular=w;value.valid|=2;}
            }
        }
        last=time;previous=pose;wasOptical=optical;
    }
};
struct SpatialTracking {
    XrSpace headSpace{},floor{},stage{};
    bool extFloor=false,buzzing[2]{},initialized=false;
    XrTime nextBounds=0,changedAt=0,lastTime=0;
    XrExtent2Df rect{};
    uint32_t revision=0,lastFlags=~0u;
    int mode=-1;
    float lift=0,target=0;
    bool haveSeat=false,calibrated=false;
    History head,aim[2],grip[2];
    void extensions(std::vector<const char*>& names){
        uint32_t n=0;
        if(XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr,0,&n,nullptr)))return;
        std::vector<XrExtensionProperties> list(n,{XR_TYPE_EXTENSION_PROPERTIES});
        if(XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr,n,&n,list.data())))return;
        for(auto& e:list)if(!strcmp(e.extensionName,XR_EXT_LOCAL_FLOOR_EXTENSION_NAME)){
            names.push_back(XR_EXT_LOCAL_FLOOR_EXTENSION_NAME);extFloor=true;break;
        }
    }
    void init(XrSession session){
        XrReferenceSpaceCreateInfo info{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        info.poseInReferenceSpace=zeroPose;
        auto create=[&](XrReferenceSpaceType type,XrSpace* space){
            info.referenceSpaceType=type;
            if(XR_FAILED(xrCreateReferenceSpace(session,&info,space)))*space=XR_NULL_HANDLE;
        };
        create(XR_REFERENCE_SPACE_TYPE_VIEW,&headSpace);
        create(XR_REFERENCE_SPACE_TYPE_STAGE,&stage);
        if(extFloor)create(XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT,&floor);
        LOG("Spatial spaces view=%d floor=%d stage=%d",!!headSpace,!!floor,!!stage);
    }
    static bool locate(XrSpace space,XrSpace local,XrTime time,Pose& pose,Motion& motion){
        XrSpaceVelocity v{XR_TYPE_SPACE_VELOCITY};
        XrSpaceLocation loc{XR_TYPE_SPACE_LOCATION,&v};
        if(!space||XR_FAILED(xrLocateSpace(space,local,time,&loc))||(loc.locationFlags&3)!=3)return false;
        pose=loc.pose;
        motion={v.linearVelocity,v.angularVelocity,(uint32_t)(v.velocityFlags&3)};
        return true;
    }
    void before(XrTime time){
        if(changedAt&&time>=changedAt){
            ++revision;changedAt=nextBounds=0;haveSeat=false;
            head={};for(int i=0;i<2;++i)aim[i]=grip[i]={};
        }
    }
    void gather(XrSession session,XrSpace local,XrTime time,Tracking14& packet,
                const bool* optical,int selection){
        auto& t=packet.input;auto& m=packet.space;
        Pose eye=t.eye[0].pose;
        eye.position=(eye.position+t.eye[1].pose.position)*.5f;
        locate(headSpace,local,time,eye,m.head);
        head.sample(m.head,eye,time,true);
        for(int i=0;i<2;++i){
            if(optical[i])m.aim[i]=m.grip[i]={};
            aim[i].sample(m.aim[i],t.hand[i].aim,time,t.hand[i].buttons&8,optical[i]);
            grip[i].sample(m.grip[i],t.hand[i].grip,time,t.hand[i].buttons&16,optical[i]);
        }
        Motion unused{};Pose plane=zeroPose;
        m.flags=HasHaptics;m.revision=revision;
        if(locate(stage,local,time,m.stage,unused)){
            m.flags|=HasStage;
            if(time>=nextBounds){
                XrExtent2Df b{};
                if(xrGetReferenceSpaceBoundsRect(session,XR_REFERENCE_SPACE_TYPE_STAGE,&b)==XR_SUCCESS&&
                   b.width>0&&b.height>0&&std::isfinite(b.width)&&std::isfinite(b.height))rect=b;
                else rect={};
                nextBounds=time+1000000000;
            }
            if(rect.width>0){m.bounds=rect;m.flags|=HasBounds;}
        }else {rect={};nextBounds=0;}
        if(locate(floor,local,time,plane,unused)){
            m.floorY=plane.position.y;m.flags|=HasFloor;
        }else if(m.flags&HasStage){
            m.floorY=m.stage.position.y;m.flags|=HasFloor;
        }
        bool seated=selection&1,real=m.flags&HasFloor;
        if(seated)m.flags|=Seated;
        if(mode!=selection||!haveSeat||(!calibrated&&real)){
            // Latch the seat once. Never cancel subsequent leaning or crouching.
            mode=selection;haveSeat=true;calibrated=real;
            target=!seated?0.f:real?std::clamp(1.62f-(eye.position.y-m.floorY),-.25f,.9f):.40f;
        }
        float step=std::clamp(float(time-lastTime)*1e-9f,0.f,.04f)*1.5f;
        if(!initialized){lift=target;initialized=true;}
        else lift+=std::clamp(target-lift,-step,step);
        lastTime=time;m.lift=lift;
        if(lastFlags!=m.flags){
            LOG("Spatial flags=%u room=%.2fx%.2f posture=%s",m.flags,m.bounds.width,m.bounds.height,seated?"seated":"standing");
            lastFlags=m.flags;
        }
    }
    void rumble(XrSession session,XrAction action,const XrPath* hands,bool allow,const bool* optical){
        for(int i=0;i<2;++i){
            Rumble r=requested[i];requested[i]={};
            bool permitted=allow&&!optical[i];
            XrHapticActionInfo info{XR_TYPE_HAPTIC_ACTION_INFO,nullptr,action,hands[i]};
            if(permitted&&r.mask&&r.micros&&r.amplitude>0){
                XrHapticVibration pulse{XR_TYPE_HAPTIC_VIBRATION,nullptr,r.micros==1?XR_MIN_HAPTIC_DURATION:
                    (XrDuration)std::min(r.micros,2000000u)*1000,r.frequency,r.amplitude};
                XrResult result=xrApplyHapticFeedback(session,&info,(XrHapticBaseHeader*)&pulse);
                if(!buzzing[i])LOG("Touch haptic side=%d result=%d",i,result);
                buzzing[i]=result==XR_SUCCESS;
            }else if((!permitted&&buzzing[i])||r.mask){
                xrStopHapticFeedback(session,&info);buzzing[i]=false;
            }
        }
    }
};
