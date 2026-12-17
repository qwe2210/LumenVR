#pragma once
#include "Gestures.h"
#include <array>
struct Hands {
    using Joints=std::array<XrHandJointLocationEXT,XR_HAND_JOINT_COUNT_EXT>;
    bool available=false,hasAim=false,hasSource=false;
    XrHandTrackerEXT trackers[2]{};
    PFN_xrCreateHandTrackerEXT create=nullptr;
    PFN_xrLocateHandJointsEXT locate=nullptr;
    PFN_xrDestroyHandTrackerEXT destroy=nullptr;
    Joints joints[2]{};
    gestures::Gesture gesture[2];
    bool shown[2]{},back=false,center=false;
    float progress[2]{};
    void extensions(std::vector<const char*>& enabled){
        uint32_t n=0;
        if(XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr,0,&n,nullptr)))return;
        std::vector<XrExtensionProperties> list(n,{XR_TYPE_EXTENSION_PROPERTIES});
        if(XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr,n,&n,list.data())))return;
        auto add=[&](const char* name){
            for(auto& it:list)if(!strcmp(name,it.extensionName)){enabled.push_back(name);return true;}
            return false;
        };
        available=add(XR_EXT_HAND_TRACKING_EXTENSION_NAME);
        if(available){
            hasAim=add(XR_FB_HAND_TRACKING_AIM_EXTENSION_NAME);
            hasSource=add(XR_EXT_HAND_TRACKING_DATA_SOURCE_EXTENSION_NAME);
        }
        LOG("Hand extensions joints=%d aim=%d source=%d",available,hasAim,hasSource);
    }
    void init(XrInstance instance,XrSystemId system,XrSession session){
        if(!available)return;
        XrSystemHandTrackingPropertiesEXT support{XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT};
        XrSystemProperties props{XR_TYPE_SYSTEM_PROPERTIES,&support};
        if(XR_FAILED(xrGetSystemProperties(instance,system,&props))||!support.supportsHandTracking){
            LOG("Hand tracking unavailable; Touch input active");return;
        }
        xrGetInstanceProcAddr(instance,"xrCreateHandTrackerEXT",(PFN_xrVoidFunction*)&create);
        xrGetInstanceProcAddr(instance,"xrLocateHandJointsEXT",(PFN_xrVoidFunction*)&locate);
        xrGetInstanceProcAddr(instance,"xrDestroyHandTrackerEXT",(PFN_xrVoidFunction*)&destroy);
        if(!create||!locate||!destroy)return;
        XrHandTrackingDataSourceEXT optical=XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT;
        XrHandTrackingDataSourceInfoEXT src{XR_TYPE_HAND_TRACKING_DATA_SOURCE_INFO_EXT,nullptr,1,&optical};
        for(int i=0;i<2;++i){
            XrHandTrackerCreateInfoEXT request{XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT};
            request.hand=i?XR_HAND_RIGHT_EXT:XR_HAND_LEFT_EXT;
            request.handJointSet=XR_HAND_JOINT_SET_DEFAULT_EXT;
            if(hasSource)request.next=&src;
            auto result=create(session,&request,trackers+i);
            if(XR_FAILED(result)&&hasSource){
                request.next=nullptr;result=create(session,&request,trackers+i);
            }
            if(XR_FAILED(result))trackers[i]=XR_NULL_HANDLE;
            LOG("Hand tracker %d result=%d",i,result);
        }
    }
    void close(){
        for(auto& t:trackers)if(t&&destroy){destroy(t);t=XR_NULL_HANDLE;}
    }
    // Only the derived pointer, grip and selection value enter the existing
    // OpenXR action packet. Joint positions stay local to the headset.
    bool poll(int i,Tracking& frame,XrSpace space,XrTime time,bool streaming){
        if(!trackers[i])return false;
        XrHandJointsLocateInfoEXT info{XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT,nullptr,space,time};
        XrHandTrackingAimStateFB aim{XR_TYPE_HAND_TRACKING_AIM_STATE_FB};
        XrHandTrackingDataSourceStateEXT source{XR_TYPE_HAND_TRACKING_DATA_SOURCE_STATE_EXT};
        XrHandJointLocationsEXT positions{XR_TYPE_HAND_JOINT_LOCATIONS_EXT};
        if(hasAim)positions.next=&aim;
        if(hasSource){source.next=positions.next;positions.next=&source;}
        auto& j=joints[i];positions.jointCount=j.size();positions.jointLocations=j.data();
        if(XR_FAILED(locate(trackers[i],&info,&positions))||!positions.isActive)return false;
        if(hasSource&&source.isActive&&source.dataSource==XR_HAND_TRACKING_DATA_SOURCE_CONTROLLER_EXT)return false;
        Hand& hand=frame.hand[i];
        if(!(source.isActive&&source.dataSource==XR_HAND_TRACKING_DATA_SOURCE_UNOBSTRUCTED_EXT)
            &&(hand.buttons&8)&&(hand.trigger>.05f||hand.squeeze>.1f||(hand.buttons&7)||fabsf(hand.x)+fabsf(hand.y)>.15f))return false;
        hand={};
        auto& state=gesture[i];
        auto& palm=j[XR_HAND_JOINT_PALM_EXT];
        if((aim.status&XR_HAND_TRACKING_AIM_SYSTEM_GESTURE_BIT_FB)||!gestures::valid(palm)){
            state.reset();return true;
        }
        const auto& thumb=j[XR_HAND_JOINT_THUMB_TIP_EXT];
        const auto& index=j[XR_HAND_JOINT_INDEX_TIP_EXT];
        const auto& middle=j[XR_HAND_JOINT_MIDDLE_TIP_EXT];
        Pose target=zeroPose;
        float indexPinch=0,middlePinch=0;
        if(aim.status&XR_HAND_TRACKING_AIM_VALID_BIT_FB){
            target=aim.aimPose;
            indexPinch=(aim.status&XR_HAND_TRACKING_AIM_INDEX_PINCHING_BIT_FB)?1.f:aim.pinchStrengthIndex;
            middlePinch=(aim.status&XR_HAND_TRACKING_AIM_MIDDLE_PINCHING_BIT_FB)?1.f:aim.pinchStrengthMiddle;
        }else{
            // Runtimes without FB aim can still provide optical hand joints.
            auto& base=j[XR_HAND_JOINT_INDEX_PROXIMAL_EXT];
            if(!gestures::valid(base)||!gestures::valid(index)||!gestures::valid(thumb)||!gestures::valid(middle)){
                state.reset();return true;
            }
            auto pinch=[&](V tip){return std::clamp((.048f-gestures::norm(tip-thumb.pose.position))/.034f,0.f,1.f);};
            indexPinch=pinch(index.pose.position);middlePinch=pinch(middle.pose.position);
            V head=(frame.eye[0].pose.position+frame.eye[1].pose.position)*.5f;
            V shoulder=head+rot(frame.eye[0].pose.orientation,{i?.15f:-.15f,-.21f,.04f});
            target.position=base.pose.position;
            target.orientation=gestures::forward(target.position-shoulder);
        }
        auto event=state.advance(target,indexPinch,middlePinch,time,streaming);
        back|=event.back;center|=event.center;progress[i]=event.progress;
        hand.aim=state.aim;hand.grip=palm.pose;
        hand.buttons=8;
        if(palm.locationFlags&XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)hand.buttons|=16;
        hand.trigger=state.select?1.f:0.f;
        if(event.select)LOG("Pinch select hand=%d",i);
        if(event.back||event.center)LOG("Hand navigation %s",event.back?"back":"recenter");
        return true;
    }
    void update(Tracking& frame,XrSpace space,XrTime time,bool focused,bool streaming){
        back=center=false;
        for(int i=0;i<2;i++){
            progress[i]=0;
            bool seen=focused&&poll(i,frame,space,time,streaming);
            if(!seen)gesture[i].reset();
            if(shown[i]!=seen)LOG("Optical hand %d active=%d",i,seen);
            shown[i]=seen;
        }
    }
    void draw(Mesh& m,int side,V eye){
        if(!shown[side])return;
        const auto& j=joints[side];
        V tint=gesture[side].select?V{1,.72f,.32f}:V{.44f,.98f,.85f};
        for(int k=2;k<XR_HAND_JOINT_COUNT_EXT;k++){
            bool root=k==2||k==6||k==11||k==16||k==21;
            int a=root?1:k-1;
            if(!gestures::valid(j[a])||!gestures::valid(j[k]))continue;
            V p=j[a].pose.position,q=j[k].pose.position;
            if(gestures::norm(p-q)>.17f)continue;
            V dir=gestures::normalized(q-p);
            float r=root?.0048f:.004f;
            V x=gestures::normalized(cross(dir,eye-p))*r;
            V y=cross(dir,x);
            p=p-dir*r;q=q+dir*r;
            V c=(k==5||k==10)?tint:k==15&&gesture[side].middle?V{1,.72f,.32f}:V{.51f,.79f,.89f};
            m.quad(p-x,p+x,q+x,q-x,c*(root?.54f:.81f));
            m.quad(p-y-x*.5f,p-y+x*.5f,q-y+x*.5f,q-y-x*.5f,c);
            if(k==5||k==10||k==15)m.box(q,{.011f,.011f,.011f},c);
        }
    }
};
