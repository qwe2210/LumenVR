#pragma once
// These helpers use the same physical sample and velocity transforms as OpenXR.
static recursive_mutex state;
static ETrackingUniverseOrigin origin=TrackingUniverseStanding;
static Pose seat=zeroPose;
static uint64_t frame=0;
static XrTime deadline=0;
static bool focusChanged=false;
static bool ShouldApplicationPause(){return spatial.flags&MenuFocus;}
static uint32_t GetCurrentSceneFocusProcess(){return ShouldApplicationPause()?0:getpid();}
static uint32_t GetCurrentSceneProcessId(){return getpid();}
static bool disconnected=false,quitSent=false,submitted[2]{};
static std::unique_ptr<Encoder> encoder;
static id<MTLDevice> gpu;
static uint32_t copyText(const char *v,char *dst,uint32_t n){
    uint32_t size=uint32_t(strlen(v)+1);
    if(dst&&n)strlcpy(dst,v,n);
    return size;
}
static HmdMatrix34_t matrix(Pose p){
    V x=rot(p.orientation,{1,0,0}),y=rot(p.orientation,{0,1,0}),z=rot(p.orientation,{0,0,1}),t=p.position;
    return {{{x.x,y.x,z.x,t.x},{x.y,y.y,z.y,t.y},{x.z,y.z,z.z,t.z}}};
}
static Located reference(ETrackingUniverseOrigin space){
    XrReferenceSpaceType kind=XR_REFERENCE_SPACE_TYPE_LOCAL;
    if(space==TrackingUniverseStanding){
        if(spatial.flags&HasStage)kind=XR_REFERENCE_SPACE_TYPE_STAGE;
        else if(spatial.flags&HasFloor)kind=XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT;
    }
    auto ref=locate(current,spatial,kind,-1,false,zeroPose);
    if(space==TrackingUniverseSeated)ref.pose=mul(ref.pose,seat);
    if(space==TrackingUniverseStanding&&kind==XR_REFERENCE_SPACE_TYPE_LOCAL)ref.pose.position.y-=1.62f;
    return ref;
}
static Located head(){
    return locate(current,spatial,XR_REFERENCE_SPACE_TYPE_VIEW,-1,false,zeroPose);
}
static void ResetSeatedZeroPose(){
    auto h=head().pose;
    auto front=rot(h.orientation,{0,0,-1});
    float angle=atan2f(-front.x,-front.z)*.5f;
    seat={{0,sinf(angle),0,cosf(angle)},h.position};
    seat.position.y+=spatial.lift;
}
static TrackedDevicePose_t pose(uint32_t index,ETrackingUniverseOrigin space,bool grip=true){
    TrackedDevicePose_t out{};
    if(index>=3||disconnected)return out;
    auto b=reference(space);
    auto a=index?locate(current,spatial,XR_REFERENCE_SPACE_TYPE_LOCAL,index-1,grip,zeroPose):head();
    if(index&&grip&&!a.valid)a=locate(current,spatial,XR_REFERENCE_SPACE_TYPE_LOCAL,index-1,false,zeroPose);
    out.bPoseIsValid=out.bDeviceIsConnected=a.valid;
    out.eTrackingResult=a.valid?TrackingResult_Running_OK:TrackingResult_Uninitialized;
    if(a.valid){
        out.mDeviceToAbsoluteTracking=matrix(mul(inv(b.pose),a.pose));
        auto m=relativeMotion(a,b);
        out.vVelocity={{m.linear.x,m.linear.y,m.linear.z}};
        out.vAngularVelocity={{m.angular.x,m.angular.y,m.angular.z}};
    }
    return out;
}
static void GetRecommendedRenderTargetSize(uint32_t *w,uint32_t *h){if(w)*w=W;if(h)*h=H;}
static void GetProjectionRaw(EVREye eye,float*l,float*r,float*t,float*b){
    auto f=current.eye[eye==Eye_Right].fov;
    if(l)*l=tanf(f.angleLeft);if(r)*r=tanf(f.angleRight);
    // OpenVR calls the negative tangent "top".
    if(t)*t=tanf(f.angleDown);if(b)*b=tanf(f.angleUp);
}
static HmdMatrix44_t GetProjectionMatrix(EVREye eye,float nearZ,float farZ){
    float l,r,d,u;GetProjectionRaw(eye,&l,&r,&d,&u);
    HmdMatrix44_t p{};
    p.m[0][0]=2/(r-l);p.m[1][1]=2/(u-d);
    p.m[0][2]=(r+l)/(r-l);p.m[1][2]=(u+d)/(u-d);
    p.m[2][2]=-farZ/(farZ-nearZ);p.m[2][3]=-nearZ*farZ/(farZ-nearZ);p.m[3][2]=-1;
    return p;
}
static HmdMatrix34_t GetEyeToHeadTransform(EVREye e){
    return matrix(mul(inv(head().pose),current.eye[e==Eye_Right].pose));
}
static HmdMatrix34_t GetSeatedZeroPoseToStandingAbsoluteTrackingPose(){
    return matrix(mul(inv(reference(TrackingUniverseStanding).pose),reference(TrackingUniverseSeated).pose));
}
static HmdMatrix34_t GetRawZeroPoseToStandingAbsoluteTrackingPose(){
    return matrix(mul(inv(reference(TrackingUniverseStanding).pose),reference(TrackingUniverseRawAndUncalibrated).pose));
}
static void GetDeviceToAbsoluteTrackingPose(ETrackingUniverseOrigin where,float,TrackedDevicePose_t* p,uint32_t count){
    if(p)for(uint32_t i=0;i<count;i++)p[i]=pose(i,where);
}
static void SetTrackingSpace(ETrackingUniverseOrigin where){origin=where;}
static ETrackingUniverseOrigin GetTrackingSpace(){return origin;}
static EVRCompositorError GetLastPoses(TrackedDevicePose_t* render,uint32_t nr,TrackedDevicePose_t* game,uint32_t ng){
    GetDeviceToAbsoluteTrackingPose(origin,0,render,nr);
    GetDeviceToAbsoluteTrackingPose(origin,0,game,ng);
    return disconnected?VRCompositorError_DoNotHaveFocus:VRCompositorError_None;
}
static EVRCompositorError GetLastPoseForTrackedDeviceIndex(uint32_t i,TrackedDevicePose_t* r,TrackedDevicePose_t* g){
    if(i>2)return VRCompositorError_IndexOutOfRange;
    if(r)*r=pose(i,origin);if(g)*g=pose(i,origin);return VRCompositorError_None;
}
static void ClearLastSubmittedFrame(){submitted[0]=submitted[1]=false;}
static EVRCompositorError WaitGetPoses(TrackedDevicePose_t*r,uint32_t nr,TrackedDevicePose_t*g,uint32_t ng){
    deadline=std::max(deadline+XrTime(1000000000/liveHz.load()),now());
    std::this_thread::sleep_until(Clock::time_point(std::chrono::nanoseconds(deadline)));
    previous=current;bool paused=ShouldApplicationPause();
    if(!drainTracking()||(encoder&&encoder->failed))disconnected=true;
    if(paused!=ShouldApplicationPause())focusChanged=true;
    ClearLastSubmittedFrame();++frame;
    return GetLastPoses(r,nr,g,ng);
}
static bool GetTimeSinceLastVsync(float*seconds,uint64_t*counter){
    if(seconds)*seconds=deadline?std::max(0.f,float(now()-deadline)*1e-9f):0;if(counter)*counter=frame;return true;
}
static bool CanRenderScene(){return !disconnected;}
static bool IsInputAvailable(){return !disconnected&&!ShouldApplicationPause();}
static bool IsTrackedDeviceConnected(uint32_t i){return i<3&&pose(i,origin).bDeviceIsConnected;}
static ETrackedDeviceClass GetTrackedDeviceClass(uint32_t i){
    return i==0?TrackedDeviceClass_HMD:i<3?TrackedDeviceClass_Controller:TrackedDeviceClass_Invalid;
}
static uint32_t GetSortedTrackedDeviceIndicesOfClass(ETrackedDeviceClass kind,uint32_t *dst,uint32_t n,uint32_t){
    uint32_t count=0;
    for(uint32_t i=0;i<3;i++)if(GetTrackedDeviceClass(i)==kind&&IsTrackedDeviceConnected(i)){
        if(dst&&count<n)dst[count]=i;count++;
    }
    return count;
}
static EDeviceActivityLevel GetTrackedDeviceActivityLevel(uint32_t i){
    return IsTrackedDeviceConnected(i)?k_EDeviceActivityLevel_UserInteraction:k_EDeviceActivityLevel_Standby;
}
static uint32_t GetTrackedDeviceIndexForControllerRole(ETrackedControllerRole role){
    return role==TrackedControllerRole_LeftHand?1:role==TrackedControllerRole_RightHand?2:k_unTrackedDeviceIndexInvalid;
}
static ETrackedControllerRole GetControllerRoleForTrackedDeviceIndex(uint32_t i){
    return i==1?TrackedControllerRole_LeftHand:i==2?TrackedControllerRole_RightHand:TrackedControllerRole_Invalid;
}
static bool PollNextEvent(VREvent_t *e,uint32_t size){
    if(!e||size<4)return false;
    if(focusChanged&&!disconnected){
        VREvent_t event{};event.eventType=VREvent_InputFocusChanged;
        event.trackedDeviceIndex=k_unTrackedDeviceIndexInvalid;
        event.data.process.pid=GetCurrentSceneFocusProcess();
        event.data.process.oldPid=ShouldApplicationPause()?getpid():0;
        memcpy(e,&event,min<size_t>(size,sizeof event));focusChanged=false;return true;
    }
    if(quitSent||!disconnected)return false;
    memset(e,0,std::min<size_t>(size,sizeof *e));e->eventType=VREvent_Quit;quitSent=true;return true;
}
static bool PollNextEventWithPose(ETrackingUniverseOrigin o,VREvent_t* e,uint32_t n,TrackedDevicePose_t*p){
    if(p)*p=pose(0,o);return PollNextEvent(e,n);
}
static bool GetPlayAreaSize(float*w,float*h){
    if(!(spatial.flags&HasBounds))return false;
    if(w)*w=spatial.bounds.width;if(h)*h=spatial.bounds.height;return true;
}
static bool GetPlayAreaRect(HmdQuad_t* q){
    float w,h;if(!q||!GetPlayAreaSize(&w,&h))return false;
    for(int i=0;i<4;i++)q->vCorners[i]={{(i==0||i==3?-.5f:.5f)*w,0,(i<2?-.5f:.5f)*h}};
    return true;
}
static const char* GetRuntimeVersion(){return "Lumen 1.6.0";}
static EVRInitError SetSDKVersion(uint32_t,uint32_t,uint32_t){return VRInitError_None;}
static uint32_t GetStringTrackedDeviceProperty(uint32_t i,ETrackedDeviceProperty key,char *buf,uint32_t n,ETrackedPropertyError *err){
    if(err)*err=TrackedProp_Success;const char* v=nullptr;
    switch(key){
        case Prop_TrackingSystemName_String:v="oculus";break;
        case Prop_ModelNumber_String:v=i?"Oculus Touch":"Quest";break;
        case Prop_ManufacturerName_String:v="Meta";break;
        case Prop_RegisteredDeviceType_String:case Prop_SerialNumber_String:v=i==0?"Lumen-Quest":i==1?"Lumen-Left":"Lumen-Right";break;
        case Prop_ControllerType_String:v="oculus_touch";break;
        case Prop_InputProfilePath_String:v="{oculus}/input/touch_profile.json";break;
        case Prop_RenderModelName_String:v=i==0?"generic_hmd":i==1?"oculus_quest3_controller_left":"oculus_quest3_controller_right";break;
        default:if(err)*err=TrackedProp_UnknownProperty;if(n&&buf)*buf=0;return 0;
    }
    if(i>2){if(err)*err=TrackedProp_InvalidDevice;return 0;}
    auto size=copyText(v,buf,n);if(size>n&&err)*err=TrackedProp_BufferTooSmall;return size;
}
static float GetFloatTrackedDeviceProperty(uint32_t,ETrackedDeviceProperty key,ETrackedPropertyError *e){
    if(e)*e=TrackedProp_Success;
    if(key==Prop_DisplayFrequency_Float)return liveHz.load();
    if(key==Prop_UserIpdMeters_Float){auto d=current.eye[0].pose.position-current.eye[1].pose.position;return sqrtf(dot(d,d));}
    if(key==Prop_SecondsFromVsyncToPhotons_Float)return 1.f/liveHz.load();
    if(e)*e=TrackedProp_UnknownProperty;return 0;
}
static int32_t GetInt32TrackedDeviceProperty(uint32_t i,ETrackedDeviceProperty key,ETrackedPropertyError*e){
    if(e)*e=TrackedProp_Success;
    if(key==Prop_ControllerRoleHint_Int32)return GetControllerRoleForTrackedDeviceIndex(i);
    if(key==Prop_Axis0Type_Int32)return k_eControllerAxis_Joystick;
    if(key==Prop_Axis1Type_Int32||key==Prop_Axis2Type_Int32)return k_eControllerAxis_Trigger;
    if(e)*e=TrackedProp_UnknownProperty;return 0;
}
static bool GetBoolTrackedDeviceProperty(uint32_t,ETrackedDeviceProperty key,ETrackedPropertyError *e){
    if(e)*e=TrackedProp_Success;
    if(key==Prop_ContainsProximitySensor_Bool)return true;
    if(e)*e=TrackedProp_UnknownProperty;return false;
}
static uint64_t GetUint64TrackedDeviceProperty(uint32_t,ETrackedDeviceProperty key,ETrackedPropertyError*e){
    if(e)*e=TrackedProp_Success;
    if(key==Prop_SupportedButtons_Uint64)return ButtonMaskFromId(k_EButton_A)|ButtonMaskFromId(k_EButton_ApplicationMenu)|
        ButtonMaskFromId(k_EButton_Grip)|ButtonMaskFromId(k_EButton_Axis0)|ButtonMaskFromId(k_EButton_Axis1);
    if(e)*e=TrackedProp_UnknownProperty;return 0;
}
static float GetFloat(const char*,const char* key,EVRSettingsError *err){
    if(key&&strstr(key,"supersample")){if(err)*err=VRSettingsError_None;return 1;}
    if(err)*err=VRSettingsError_UnsetSettingHasNoDefault;return 0;
}
static bool GetControllerState(uint32_t index,VRControllerState_t*out,uint32_t n){
    if(!out||n<sizeof(*out)||index<1||index>2||!IsTrackedDeviceConnected(index))return false;
    *out={};auto& h=current.hand[index-1];out->unPacketNum=uint32_t(frame);if(ShouldApplicationPause())return true;
    out->rAxis[0]={h.x,h.y};out->rAxis[1]={h.trigger,0};out->rAxis[2]={h.squeeze,0};
    auto set=[&](EVRButtonId button,bool held){if(held)out->ulButtonPressed|=ButtonMaskFromId(button);};
    set(k_EButton_A,h.buttons&1);set(k_EButton_ApplicationMenu,h.buttons&2);
    set(k_EButton_Axis0,h.buttons&4);set(k_EButton_Axis1,h.trigger>.55f);set(k_EButton_Grip,h.squeeze>.55f);
    out->ulButtonTouched=out->ulButtonPressed;return true;
}
static bool GetControllerStateWithPose(ETrackingUniverseOrigin o,uint32_t i,VRControllerState_t*s,uint32_t n,TrackedDevicePose_t*p){
    if(p)*p=pose(i,o);return GetControllerState(i,s,n);
}
