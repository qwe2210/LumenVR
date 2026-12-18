#include <jni.h>
#include <android/log.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <atomic>
#include <unistd.h>
#include <cstring>
#include <algorithm>
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_OPENGL_ES
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO,"Lumen",__VA_ARGS__)
#define XR(x) do { XrResult result_=(x);if(XR_FAILED(result_)){LOG("%s failed %d @%d",#x,result_,__LINE__);throw 1;} }while(0)
#include "Room.h"
#include "Refresh.h"
#include "Panels.h"
#include "RoomMotion.h"
#include "Hands.h"
#include "Spatial.h"
static std::atomic<int> targetSize{(1920<<16)|1920};
extern "C" JNIEXPORT void JNICALL Java_studio_lumen_bridge_Lumen_dimensions(JNIEnv*,jobject,jint w,jint h){
    if(w>0&&w<=2064&&h>0&&h<=2208)targetSize.store((w<<16)|h);
}

static std::atomic<int> life{0};
struct App{
    JNIEnv* env; jobject activity;
    XrInstance instance{}; XrSession session{};XrSystemId system{};XrSpace local{};
    XrActionSet actions{};XrPath hands[2]{};
    XrAction aim,grip,trigger,squeeze,stick,primary,second,thumb,menuButton,haptic;
    XrSpace pointers[2]{},grips[2]{};
    XrSwapchain chain[2]{};
    std::vector<XrSwapchainImageOpenGLESKHR> buffers[2];
    EGLDisplay display{};EGLConfig config{};EGLContext context{};EGLSurface surface{};
    int width,height;
    bool running=false,focus=false,ended=false,first=true,prevClick[2]{},prevB=false;
    int64_t held=0; Pose panel=zeroPose;
    Hands optical;
    SpatialTracking spatial;
    bool streaming=false,overlay=false,menuDown=false,prevMenu=false,ending=false;
    XrTime roomFadeStart=0;
    Painter painter;
    Reality reality;
    jmethodID imageStyle,ambience,feedback,adjust;
    bool real=false;
    Eye latched[2]; float matrix[16]={};
    jmethodID tick,ui,clean,menuOpacity,posture;
    jmethodID desktopFrame,desktopPanel,performance,showMonitor,refresh;
    jfloatArray desktopValues;
    bool desktopOpen=false,showingStats=false;
    Refresh displayRate;
    int owner=-1;
    jbyteArray packet;jfloatArray transform;
    XrPath path(const char *s){XrPath p;XR(xrStringToPath(instance,s,&p));return p;}
    void inputs(){
        hands[0]=path("/user/hand/left");hands[1]=path("/user/hand/right");
        XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
        strcpy(set.actionSetName,"lumen");strcpy(set.localizedActionSetName,"Lumen");
        XR(xrCreateActionSet(instance,&set,&actions));
        std::vector<XrActionSuggestedBinding> bindings;
        auto create=[&](XrAction& a,XrActionType type,const char *name,const char *left,const char *right=nullptr,int sides=2){
            XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
            strcpy(info.actionName,name);strcpy(info.localizedActionName,name);
            info.countSubactionPaths=sides;info.subactionPaths=hands;info.actionType=type;
            XR(xrCreateAction(actions,&info,&a));
            char s[120];
            for(int i=0;i<sides;i++){
                snprintf(s,sizeof s,"/user/hand/%s/%s/%s",i?"right":"left",type==XR_ACTION_TYPE_VIBRATION_OUTPUT?"output":"input",i&&right?right:left);
                bindings.push_back({a,path(s)});
            }
        };
        create(haptic,XR_ACTION_TYPE_VIBRATION_OUTPUT,"rumble","haptic");
        create(aim,XR_ACTION_TYPE_POSE_INPUT,"aim","aim/pose");
        create(grip,XR_ACTION_TYPE_POSE_INPUT,"grip","grip/pose");
        create(trigger,XR_ACTION_TYPE_FLOAT_INPUT,"trigger","trigger/value");
        create(squeeze,XR_ACTION_TYPE_FLOAT_INPUT,"squeeze","squeeze/value");
        create(stick,XR_ACTION_TYPE_VECTOR2F_INPUT,"stick","thumbstick");
        create(primary,XR_ACTION_TYPE_BOOLEAN_INPUT,"primary","x/click","a/click");
        create(second,XR_ACTION_TYPE_BOOLEAN_INPUT,"secondary","y/click","b/click");
        create(thumb,XR_ACTION_TYPE_BOOLEAN_INPUT,"thumb","thumbstick/click");
        // Oculus Touch exposes menu/click only on the left controller.
        create(menuButton,XR_ACTION_TYPE_BOOLEAN_INPUT,"menu","menu/click",nullptr,1);
        XrInteractionProfileSuggestedBinding sug{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        sug.interactionProfile=path("/interaction_profiles/oculus/touch_controller");
        sug.countSuggestedBindings=bindings.size();sug.suggestedBindings=bindings.data();
        XR(xrSuggestInteractionProfileBindings(instance,&sug));
        for(int i=0;i<2;i++){
            XrActionSpaceCreateInfo s{XR_TYPE_ACTION_SPACE_CREATE_INFO};s.subactionPath=hands[i];s.poseInActionSpace=zeroPose;
            s.action=aim;XR(xrCreateActionSpace(session,&s,&pointers[i]));
            s.action=grip;XR(xrCreateActionSpace(session,&s,&grips[i]));
        }
        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
        attach.countActionSets=1;attach.actionSets=&actions;
        XR(xrAttachSessionActionSets(session,&attach));
    }
    bool batterySupported=false;
    XrTime sampleBattery=0;
    jmethodID batteryChanged;
    void readHands(Tracking& t,Spatial& m,XrTime time){
        menuDown=false;
        if(!focus)return;
        XrActiveActionSet active{actions,XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};sync.countActiveActionSets=1;sync.activeActionSets=&active;
        XR(xrSyncActions(session,&sync));
        if(batterySupported&&time>=sampleBattery){
            sampleBattery=time+15000000000LL;
            int battery[2]={-1,-1};
            for(int i=0;i<2;++i){
                XrBatteryStateDisplayEXT state{XR_TYPE_BATTERY_STATE_DISPLAY_EXT};
                XrInteractionProfileState p{XR_TYPE_INTERACTION_PROFILE_STATE,&state};
                if(XR_SUCCEEDED(xrGetCurrentInteractionProfile(session,hands[i],&p))&&
                   (state.stateFlags&XR_BATTERY_STATE_DISPLAY_STATE_VALID_BIT_EXT)&&
                   !(state.stateFlags&XR_BATTERY_STATE_DISPLAY_STATE_NO_BATTERY_BIT_EXT)&&
                   state.batteryLevel>=0&&state.batteryLevel<=1)battery[i]=int(state.batteryLevel*100+.5f);
            }
            env->CallVoidMethod(activity,batteryChanged,battery[0],battery[1]);
        }
        for(int i=0;i<2;i++){
            auto &h=t.hand[i];
            XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};get.subactionPath=hands[i];
            auto button=[&](XrAction a){get.action=a;XrActionStateBoolean b{XR_TYPE_ACTION_STATE_BOOLEAN};xrGetActionStateBoolean(session,&get,&b);return b.isActive&&b.currentState;};
            if(!i)menuDown=button(menuButton);
            auto value=[&](XrAction a){get.action=a;XrActionStateFloat f{XR_TYPE_ACTION_STATE_FLOAT};xrGetActionStateFloat(session,&get,&f);return f.currentState;};
            h.buttons=button(primary)|button(second)<<1|button(thumb)<<2;
            h.trigger=value(trigger);h.squeeze=value(squeeze);
            XrActionStateVector2f v{XR_TYPE_ACTION_STATE_VECTOR2F};get.action=stick;xrGetActionStateVector2f(session,&get,&v);
            h.x=v.currentState.x;h.y=v.currentState.y;
            if(spatial.locate(pointers[i],local,time,h.aim,m.aim[i]))h.buttons|=8;
            if(spatial.locate(grips[i],local,time,h.grip,m.grip[i]))h.buttons|=16;
        }
    }
    void init(){
        JavaVM* vm;env->GetJavaVM(&vm);
        PFN_xrInitializeLoaderKHR loader=nullptr;
        XR(xrGetInstanceProcAddr(nullptr,"xrInitializeLoaderKHR",(PFN_xrVoidFunction*)&loader));
        XrLoaderInitInfoAndroidKHR android{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};android.applicationVM=vm;android.applicationContext=activity;
        XR(loader((XrLoaderInitInfoBaseHeaderKHR*)&android));
        XrInstanceCreateInfoAndroidKHR platform{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
        platform.applicationVM=vm;platform.applicationActivity=activity;
        std::vector<const char*> extensions={XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME,XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME};
        optical.extensions(extensions);spatial.extensions(extensions);displayRate.extensions(extensions);reality.extensions(extensions);
        uint32_t extCount=0;
        if(XR_SUCCEEDED(xrEnumerateInstanceExtensionProperties(nullptr,0,&extCount,nullptr))){
            std::vector<XrExtensionProperties> exts(extCount,{XR_TYPE_EXTENSION_PROPERTIES});
            if(XR_SUCCEEDED(xrEnumerateInstanceExtensionProperties(nullptr,extCount,&extCount,exts.data())))
                for(auto& e:exts)if(!strcmp(e.extensionName,XR_EXT_INTERACTION_PROFILE_BATTERY_STATE_DISPLAY_EXTENSION_NAME)){
                    extensions.push_back(XR_EXT_INTERACTION_PROFILE_BATTERY_STATE_DISPLAY_EXTENSION_NAME);
                    batterySupported=true;
                }
        }
        LOG("Controller battery reporting available=%d",batterySupported);
        XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};ci.next=&platform;ci.enabledExtensionCount=uint32_t(extensions.size());ci.enabledExtensionNames=extensions.data();
        auto title=(jstring)env->CallObjectMethod(activity,env->GetMethodID(env->GetObjectClass(activity),"applicationTitle","()Ljava/lang/String;"));
        const char* name=env->GetStringUTFChars(title,nullptr);
        snprintf(ci.applicationInfo.applicationName,sizeof(ci.applicationInfo.applicationName),"%s",name);
        env->ReleaseStringUTFChars(title,name);env->DeleteLocalRef(title);
        ci.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,34);
        auto created=xrCreateInstance(&ci,&instance);
        if(XR_FAILED(created)&&extensions.size()>2){
            LOG("Optional hand extensions rejected %d, retry Touch",created);
            batterySupported=reality.available=displayRate.enabled=optical.available=spatial.extFloor=false;ci.enabledExtensionCount=2;
            XR(xrCreateInstance(&ci,&instance));
        }else XR(created);
        XrSystemGetInfo sg{XR_TYPE_SYSTEM_GET_INFO};sg.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XR(xrGetSystem(instance,&sg,&system));
        PFN_xrGetOpenGLESGraphicsRequirementsKHR req;
        XR(xrGetInstanceProcAddr(instance,"xrGetOpenGLESGraphicsRequirementsKHR",(PFN_xrVoidFunction*)&req));
        XrGraphicsRequirementsOpenGLESKHR caps{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
        XR(req(instance,system,&caps));
        display=eglGetDisplay(EGL_DEFAULT_DISPLAY);eglInitialize(display,nullptr,nullptr);
        EGLint attrs[]={EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_NONE};
        EGLint n=0;if(!eglChooseConfig(display,attrs,&config,1,&n)||!n)throw 1;
        EGLint attr[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
        context=eglCreateContext(display,config,EGL_NO_CONTEXT,attr);
        EGLint pbuf[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
        surface=eglCreatePbufferSurface(display,config,pbuf);
        if(!eglMakeCurrent(display,surface,surface,context))throw 1;
        XrGraphicsBindingOpenGLESAndroidKHR bind{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
        bind.display=display;bind.config=config;bind.context=context;
        XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};sessionInfo.next=&bind;sessionInfo.systemId=system;
        XR(xrCreateSession(instance,&sessionInfo,&session));
        XrReferenceSpaceCreateInfo sp{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        sp.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;sp.poseInReferenceSpace=zeroPose;
        XR(xrCreateReferenceSpace(session,&sp,&local));inputs();spatial.init(session);optical.init(instance,system,session);
        uint32_t count=0;
        XrViewConfigurationView views[2]={{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};
        XR(xrEnumerateViewConfigurationViews(instance,system,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,2,&count,views));
        width=std::min({2064u,views[0].maxImageRectWidth,views[1].maxImageRectWidth});
        height=std::min({2208u,views[0].maxImageRectHeight,views[1].maxImageRectHeight});
        XR(xrEnumerateSwapchainFormats(session,0,&count,nullptr));std::vector<int64_t> formats(count);
        XR(xrEnumerateSwapchainFormats(session,count,&count,formats.data()));
        int64_t format=GL_SRGB8_ALPHA8;
        for(auto f:formats)if(f==GL_RGBA8)format=f;
        for(int i=0;i<2;i++){
            XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
            sc.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
            sc.format=format;sc.sampleCount=sc.faceCount=sc.arraySize=sc.mipCount=1;sc.width=width;sc.height=height;
            XR(xrCreateSwapchain(session,&sc,&chain[i]));
            XR(xrEnumerateSwapchainImages(chain[i],0,&count,nullptr));
            buffers[i].resize(count,{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
            XR(xrEnumerateSwapchainImages(chain[i],count,&count,(XrSwapchainImageBaseHeader*)buffers[i].data()));
        }
        painter.init(width,height);
        auto cls=env->GetObjectClass(activity);
        env->CallVoidMethod(activity,env->GetMethodID(cls,"init","(IIII)V"),(jint)painter.movie,(jint)painter.desktop,(jint)painter.panels[1],(jint)painter.panels[2]);
        desktopValues=env->NewFloatArray(90);
        desktopFrame=env->GetMethodID(cls,"desktopFrame","([FZ)I");
        desktopPanel=env->GetMethodID(cls,"desktopPanel","(IFFIFIIZ)Landroid/graphics/Bitmap;");
        showMonitor=env->GetMethodID(cls,"showMonitor","()Z");
        performance=env->GetMethodID(cls,"performance","(Z)Landroid/graphics/Bitmap;");
        refresh=env->GetMethodID(cls,"refresh","(I)I");
        displayRate.init(instance,session);
        reality.init(instance,system);
        painter.environment.init(env,activity,cls);
        batteryChanged=env->GetMethodID(cls,"batteryChanged","(II)V");
        imageStyle=env->GetMethodID(cls,"imageStyle","()I");
        ambience=env->GetMethodID(cls,"ambience","(Z)I");
        feedback=env->GetMethodID(cls,"feedback","()I");
        adjust=env->GetMethodID(cls,"adjustScreen","(IFFFF)V");
        clean=env->GetMethodID(cls,"clean","()V");
        ui=env->GetMethodID(cls,"panel","(IIZZZ)Landroid/graphics/Bitmap;");
        tick=env->GetMethodID(cls,"tick","([BZZ[F)[B");
        menuOpacity=env->GetMethodID(cls,"menuOpacity","()F");
        posture=env->GetMethodID(cls,"posture","()I");
        packet=env->NewByteArray(1+sizeof(Tracking19));transform=env->NewFloatArray(16);
        LOG("Room ready %dx%d format=%lld",width,height,(long long)format);
    }
    void events(){
        for(;;){
            XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
            if(xrPollEvent(instance,&event)!=XR_SUCCESS)return;
            if(event.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING){ended=true;return;}
            if(event.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING){
                first=true;spatial.changedAt=std::max<XrTime>(1,((XrEventDataReferenceSpaceChangePending*)&event)->changeTime);
            }
            if(event.type!=XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)continue;
            auto s=((XrEventDataSessionStateChanged*)&event)->state;
            LOG("XR state %d",s);focus=s==XR_SESSION_STATE_FOCUSED;
            if(!focus&&running)spatial.rumble(session,haptic,hands,false,optical.shown);
            if(s==XR_SESSION_STATE_READY){
                XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};begin.primaryViewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                XR(xrBeginSession(session,&begin));running=true;first=true;
            }
            if(s==XR_SESSION_STATE_STOPPING){reality.close();running=false;XR(xrEndSession(session));}
            if(s==XR_SESSION_STATE_EXITING||s==XR_SESSION_STATE_LOSS_PENDING)ended=true;
        }
    }
    PanelGrip homeGrip,windowGrips[3];
    RoomMotion walk;
    RoomStick rightStick;
    Q panelYaw{0,0,0,1};
    int menuRoll=0;
    bool travel=false,continuousArmed=false;
    float interval=0;
    bool waitGrip[2]{};
    Contact touches[2];
    float panelWidth=1.94f;
    int side=-1;
    bool manipulate(Tracking& tr,Pose& plane,Screen s,float& width,bool desktop,
                    PanelGrip& state,Q& yaw,int allowed=3,bool independent=false){
        auto& drag=state.drag;auto& orbit=state.orbit;
        auto& grabAxes=state.axes;auto& dragPinch=state.pinch;
        if(state.corner.hand>=0){
            int i=state.corner.hand;
            auto& hand=tr.hand[i];
            if((allowed&(1<<i))&&(hand.buttons&8)&&hand.trigger>.55f){
                state.corner.update(hand.aim,width,desktop?.68f:.62f,desktop?3.6f:2.65f);
                return true;
            }
            state.corner.hand=-1;
        }
        int mask=0;
        V points[2]{};
        for(int i=0;i<2;++i){
            Hand& hand=tr.hand[i];if(!(allowed&(1<<i))||!(hand.buttons&8))continue;
            Pose r=mul(inv(plane),hand.aim);V dir=rot(r.orientation,{0,0,-1});
            float u,v,t;
            bool hit=s.intersect(r.position,dir,u,v,t,.12f);
            bool bar=hit&&s.onMoveBar(u,v,desktop);
            bool body=hit&&u>=0&&u<=1&&v>=0&&v<=1;
            if(hand.squeeze<.32f)waitGrip[i]=false;
            bool grip=!waitGrip[i]&&!optical.shown[i]&&hand.squeeze>((drag.mask&(1<<i))?.32f:.56f);
            bool selecting=hand.trigger>.55f;
            bool was=drag.mask&(1<<i);
            if(!drag.mask&&!mask&&hit&&topRight(s,u,v)&&selecting&&!prevClick[i]){
                state.corner.begin(i,hand.aim,plane,s);
                if(state.corner.hand>=0)return true;
            }
            bool latch=was&&(dragPinch[i]?selecting:grip);
            if(!latch){
                if(!((grip&&(body||bar))||(bar&&selecting&&!prevClick[i])))continue;
                dragPinch[i]=!grip;
            }
            mask|=1<<i;
        }
        if(!mask){drag.reset();return false;}
        bool begin=drag.mask!=mask;
        V head=(tr.eye[0].pose.position+tr.eye[1].pose.position)*.5f;
        if(begin){
            grabAxes=plane.orientation;
            orbit.distance=Manipulation::length(plane.position-head);
        }
        Q fromWorld=inv({grabAxes,{}}).orientation;
        float reach=0;
        V origin{},direction{};
        for(int i=0;i<2;++i)if(mask&(1<<i)){
            Pose ray=tr.hand[i].aim;
            origin=ray.position-head;
            direction=rot(ray.orientation,{0,0,-1});
            reach+=Manipulation::length(origin)*(mask==3?.5f:1.f);
            if(begin){
                Pose localRay=mul(inv(plane),ray);
                float u,v,t;
                orbit.radii[i]=s.intersect(localRay.position,rot(localRay.orientation,{0,0,-1}),u,v,t,.2f)
                    ?Manipulation::length(origin+direction*t):orbit.distance;
            }
            V hit=head+Orbit::hit(origin,direction,orbit.radii[i]);
            points[i]=rot(fromWorld,hit);
        }
        V pos=rot(fromWorld,plane.position);
        drag.move(mask,points,pos,width,desktop?.68f:.62f,desktop?3.6f:2.65f);
        if(begin)orbit.arm=reach;
        float axis=independent&&!(mask&2)?0:rightStick.distanceAxis();
        if(!independent&&!travel&&fabsf(tr.hand[0].y)>fabsf(axis))axis=tr.hand[0].y;
        float lower=desktop?.48f:.44f;
        float distance=orbit.update(reach,axis,interval,lower,desktop?3.8f:4.5f);
        if(mask==3){
            origin={};
            V mid=rot(grabAxes,(points[0]+points[1])*.5f)-head;
            direction=gestures::normalized(mid);
        }
        int roll=!desktop&&overlay?menuRoll:0;
        V axisPoint=(drag.reference-drag.pivot)*(width/drag.width);
        V local=rot(correctedYaw(zeroPose.orientation,roll),axisPoint);
        V center=head+Orbit::center(origin,direction,local,distance,lower);
        yaw=towardUser(center,head,yaw);
        plane.orientation=correctedYaw(yaw,roll);
        plane.position=center;
        return true;
    }
    void resizeHandle(Mesh& hud,Pose plane,Screen s,bool hot){
        // Keep both strokes outside the content at every aspect ratio.
        auto at=[&](float x,float y){return plane.position+rot(plane.orientation,s.at(1+x/s.w,-y/s.h)+V{0,0,.004f});};
        float a=std::clamp(s.w*.016f,.020f,.043f);
        float b=hot?.25f*a:.17f*a;
        V tint=hot?V{.53f,1,.86f}:V{.51f,.63f,.73f};
        auto bar=[&](float x,float y,float w,float h){
            hud.quad(at(x,y),at(x+w,y),at(x+w,y-h),at(x,y-h),tint);
        };
        bar(-a,a,2*a,b);bar(a-b,a-b,b,2*a-b);
    }
    bool fingertip(int i,Pose plane,Screen s,float& u,float& v,bool& pressed,bool& down){
        auto& joint=optical.joints[i][XR_HAND_JOINT_INDEX_TIP_EXT];
        if(!optical.shown[i]||!gestures::valid(joint)){touches[i].clear();return false;}
        V p=mul(inv(plane),joint.pose).position;
        u=.5f+p.x/s.w;v=.5f-p.y/s.h;
        float z=p.z;
        if(s.curve>=.001f){
            float r=s.w/(2*s.curve);
            u=.5f+atan2f(p.x,r-p.z)/(2*s.curve);
            z=r-hypotf(p.x,r-p.z);
        }
        if(u<0||u>1||v<0||v>2.6f||z>.11f||z<-.065f){touches[i].clear();return false;}
        pressed=touches[i].step(z);down=touches[i].pressed;
        return true;
    }
    void respond(){
        int flags=env->CallIntMethod(activity,feedback);
        if(flags&2)first=true;
        if(!overlay&&!desktopOpen){
            float k=float((flags>>8)&255)/255.f;
            painter.toolbarAlpha=.38f+.62f*k*k*(3.f-2.f*k);
        }
        if((flags&1)&&side>=0&&focus&&!optical.shown[side]){
            XrHapticActionInfo h{XR_TYPE_HAPTIC_ACTION_INFO,nullptr,haptic,hands[side]};
            XrHapticVibration pulse{XR_TYPE_HAPTIC_VIBRATION,nullptr,16000000,XR_FREQUENCY_UNSPECIFIED,.22f};
            xrApplyHapticFeedback(session,&h,(const XrHapticBaseHeader*)&pulse);
        }
        side=-1;
    }
    void controls(Tracking& tr,XrTime now,Mesh& hud,bool back){
        Pose head=tr.eye[0].pose;head.position=(head.position+tr.eye[1].pose.position)*.5;
        if(first||(held && now-held>700000000)){
            homeGrip.reset();touches[0].clear();touches[1].clear();
            panelWidth=overlay?1.54f:1.94f;
            first=false;panel=roomAnchor(tr.eye);panelYaw=panel.orientation;
            for(int i=0;i<2;++i)waitGrip[i]=tr.hand[i].squeeze>.32f;
            panel.position=panel.position+rot(panel.orientation,overlay?V{0,-.06f,-1.42f}:V{0,-.09f,-1.68f});
            if(held)held=now+10000000000LL;
        }
        auto point=[&](V a){return panel.position+rot(panel.orientation,a);};
        panel.orientation=correctedYaw(panelYaw,overlay?menuRoll:0);
        bool moving=manipulate(tr,panel,{panelWidth,panelWidth*.625f,0},panelWidth,false,homeGrip,panelYaw);
        walk.pin(panel,panelYaw,moving);
        float w=panelWidth*.5f,h=w*.625f;
        Vertex a={point({-w,h,0}),{0,0,-1}},b={point({w,h,0}),{1,0,-1}},c={point({w,-h,0}),{1,1,-1}},d={point({-w,-h,0}),{0,1,-1}};
        hud.data.insert(hud.data.end(),{a,b,c,a,c,d});
        Screen face{2*w,2*h,0};
        bool overBar=false,overCorner=false,click=false;int x=-1,y=-1;
        for(int i=0;i<2;i++){
            optical.draw(hud,i,head.position);
            Hand hand=tr.hand[i];bool down=hand.trigger>.55||(hand.buttons&1);
            bool tapped=down&&!prevClick[i];prevClick[i]=down;
            if(!(hand.buttons&8))continue;
            auto r=mul(inv(panel),hand.aim);V dir=rot(r.orientation,{0,0,-1});
            float u,v;
            bool near=fingertip(i,panel,face,u,v,tapped,down);
            if(!near&&dir.z>-.03)continue;
            float t=near?0:-r.position.z/dir.z;if(t<0||t>5)continue;
            V p=near?V{(u-.5f)*2*w,(.5f-v)*2*h,0}:r.position+dir*t;p.z=.012;
            u=.5f+p.x/face.w;v=.5f-p.y/face.h;
            overBar|=face.onMoveBar(u,v,false);
            overCorner|=topRight(face,u,v);
            V color=down?V{1,.74,.28}:V{.51,1,.85};
            V dx={.002f,0,0};
            if(!near)hud.quad(hand.aim.position-dx,hand.aim.position+dx,point(p)+dx,point(p)-dx,color*.8f);
            for(int j=0;j<20;j++){
                auto ring=[&](int k,float radius){return point(p+V{cosf(k*.314159f)*radius,sinf(k*.314159f)*radius,0});};
                hud.quad(ring(j,.019),ring(j+1,.019),ring(j+1,.013),ring(j,.013),color);
            }
            if(optical.shown[i]&&optical.progress[i]>0){
                auto arc=[&](int k,float r){return point(p+V{sinf(k*.15708f)*r,cosf(k*.15708f)*r,.001f});};
                for(int k=0;k<int(optical.progress[i]*40);k++)hud.quad(arc(k,.026f),arc(k+1,.026f),arc(k+1,.021f),arc(k,.021f),{1,.72f,.32f});
            }
            if(!moving&&!click&&fabsf(p.x)<=w&&fabsf(p.y)<=h&&(x<0||tapped||near)){click=tapped;if(tapped)side=i;x=int(720*(p.x/w+1));y=int(450*(1-p.y/h));}
        }
        resizeHandle(hud,panel,face,overCorner||homeGrip.corner.hand>=0);
        hud.moveBar(panel,face,overBar,moving&&homeGrip.corner.hand<0);
        auto bitmap=env->CallObjectMethod(activity,ui,x,y,click,back,optical.shown[0]||optical.shown[1]);
        if(click)LOG("%s select via %s",overlay?"Game menu":"Room",optical.shown[0]||optical.shown[1]?"hands":"Touch");
        if(bitmap){painter.upload(env,bitmap);env->DeleteLocalRef(bitmap);}
    }

    Pose screenAnchors[3]{};
    Q screenYaws[3]{};
    int centers[3]={-1,-1,-1};
    int pointerSlot=-1,contactSlot[2]{-1,-1};
    bool wasPinned=false;
    void desk(Tracking& tr,Mesh& hud,const float* all,bool pinned,int pinSlot){
        V head=(tr.eye[0].pose.position+tr.eye[1].pose.position)*.5f;
        if(first||pinned!=wasPinned){
            first=false;wasPinned=pinned;owner=pointerSlot=-1;
            for(auto& g:windowGrips)g.reset();
            for(int i=0;i<2;++i){
                touches[i].clear();contactSlot[i]=-1;
                waitGrip[i]=tr.hand[i].squeeze>.32f;
                prevClick[i]=tr.hand[i].trigger>.55f||(tr.hand[i].buttons&1);
            }
        }
        PanelGeometry panels[3]{};
        for(int k=0;k<3;++k){
            const auto v=all+30*k;
            if(v[16]<=0){
                windowGrips[k].reset();
                if(pointerSlot==k)owner=pointerSlot=-1;
                continue;
            }
            auto& anchor=screenAnchors[k];auto& yaw=screenYaws[k];
            if(centers[k]!=int(v[23])){
                centers[k]=int(v[23]);windowGrips[k].reset();
                anchor=roomAnchor(tr.eye);
                if(k)anchor=mul(anchor,Pose{RoomMotion::yaw(k==1?2:-2),{}});
                yaw=anchor.orientation;
            }else walk.pin(anchor,yaw,windowGrips[k].mask()!=0);
            Pose plane{yaw,anchor.position+rot(anchor.orientation,{v[20],v[19]+.085f,-v[18]})};
            panels[k]={plane,{v[16],v[17],v[21]},v[22],v};
            painter.alphas[k]=v[24];painter.aspect[k]=v[29];
            for(int i=0;i<4;i++)painter.rounded[k][i]=v[25+i];
        }
        auto strip=[&](Pose pose,Screen surface,float start,float end,float crop,float tag){
            auto vertex=[&](float u,float v){
                auto p=pose.position+rot(pose.orientation,surface.at(u,v?end:start));
                return Vertex{p,{u,v*crop,tag}};
            };
            int n=surface.curve<.001f?1:80;
            for(int i=0;i<n;++i){
                float a=float(i)/n,b=float(i+1)/n;
                auto l=vertex(a,0),r=vertex(b,0),x=vertex(a,1),y=vertex(b,1);
                hud.data.insert(hud.data.end(),{l,r,y,l,y,x});
            }
        };
        if(pinned){
            auto s=panels[pinSlot].surface;
            if(s.w>0)strip(mul(roomAnchor(tr.eye),Pose{RoomMotion::yaw(-.6f),{.56f,.29f,-1.47f}}),
                           Screen{.54f,.54f*s.h/s.w,0},0,1,1,-2-pinSlot);
            return;
        }
        // Capture belongs to a hand, not to the whole workspace. Crossing
        // a nearer panel during a drag must never transfer that drag.
        PanelHit hits[2]{};
        int allowed[3]{},picked[2]{-1,-1};
        bool down[2]{},tap[2]{};
        for(int i=0;i<2;++i){
            auto& hand=tr.hand[i];
            optical.draw(hud,i,head);
            if(hand.squeeze<.32f)waitGrip[i]=false;
            if(!focus||!(hand.buttons&8)){
                if(owner==i)owner=pointerSlot=-1;
                touches[i].clear();contactSlot[i]=-1;continue;
            }
            int lock=owner==i?pointerSlot:-1;
            for(int k=0;k<3;k++)if(windowGrips[k].mask()&(1<<i))lock=k;
            auto& tip=optical.joints[i][XR_HAND_JOINT_INDEX_TIP_EXT];
            auto pt=optical.shown[i]&&gestures::valid(tip)?&tip.pose.position:nullptr;
            for(int k=0;k<3;k++)if(lock<0||lock==k)panels[k].consider(k,hand.aim,pt,hits[i]);
            auto& h=hits[i];
            down[i]=hand.trigger>.55f||(hand.buttons&1);
            tap[i]=down[i]&&!prevClick[i];
            if(!h.near||contactSlot[i]!=h.slot)touches[i].clear();
            contactSlot[i]=h.near?h.slot:-1;
            if(h.near&&hand.trigger<=.55f){
                tap[i]=touches[i].step(h.depth);
                down[i]=touches[i].pressed;
            }
            if(owner==i&&(!down[i]||h.slot<0||!panels[h.slot].inside(h.u,h.v)))owner=pointerSlot=-1;
            picked[i]=lock>=0?lock:h.slot;
            if(picked[i]>=0&&owner!=i)allowed[picked[i]]|=1<<i;
        }
        bool independent=picked[0]>=0&&picked[1]>=0&&picked[0]!=picked[1]&&
            (tr.hand[1].squeeze>.32f||down[1]||windowGrips[picked[1]].mask());
        bool moving[3]{};
        for(int k=0;k<3;k++){
            auto& p=panels[k];if(!p.info)continue;
            auto& s=p.surface;auto& plane=p.pose;
            auto& yaw=screenYaws[k];auto& anchor=screenAnchors[k];auto& grip=windowGrips[k];
            float width=s.w;
            moving[k]=manipulate(tr,plane,s,width,true,grip,yaw,allowed[k],independent);
            if(moving[k]&&grip.corner.hand>=0){
                // Only width changes. Avoid round-tripping the anchor through
                // tracking-space transforms or clamping a new translation.
                env->CallVoidMethod(activity,adjust,(jint)k,width,p.info[18],p.info[20],p.info[19]);
                s.h*=width/s.w;s.w=width;
            }else if(moving[k]){
                anchor={yaw,head};
                V pos=mul(inv(anchor),plane).position;
                pos.x=std::clamp(pos.x,-1.3f,1.3f);
                pos.y=std::clamp(pos.y,.085f-.95f,.085f+1.2f);
                pos.z=std::clamp(pos.z,-3.8f,-.48f);
                env->CallVoidMethod(activity,adjust,(jint)k,width,-pos.z,pos.x,pos.y-.085f);
                s.h*=width/s.w;s.w=width;
                plane.position=anchor.position+rot(anchor.orientation,pos);
            }
            strip(plane,s,0,1,1,-2-k);
            strip(plane,s,p.start(),p.end(),p.tools/900.f,-6-k);
            bool bar=false,corner=false;
            for(auto& h:hits)if(h.slot==k){
                bar|=s.onMoveBar(h.u,h.v,true);corner|=topRight(s,h.u,h.v);
            }
            hud.moveBar(plane,s,bar,moving[k]&&grip.corner.hand<0);
            resizeHandle(hud,plane,s,corner||grip.corner.hand>=0);
        }
        // macOS has one cursor. A press takes precedence over hover, and
        // an active mouse drag stays with its original hand and stream.
        int pointer=-1,rank=0;
        int tools[3]{-1,-1,-1};
        for(int i=0;i<2;++i){
            auto& h=hits[i];int k=h.slot;prevClick[i]=down[i];
            if(k<0)continue;
            auto& p=panels[k];auto& hand=tr.hand[i];
            auto point=[&](V a){return p.pose.position+rot(p.pose.orientation,a);};
            V v=p.surface.at(h.u,h.v)+V{0,0,.008f};
            V tint=down[i]?V{1,.74,.28}:V{.51,1,.85};
            V dx={.0012f,0,0};
            if(!h.near)hud.quad(hand.aim.position-dx,hand.aim.position+dx,point(v)+dx,point(v)-dx,tint*.65f);
            auto ring=[&](int j,float r){return point(v+V{cosf(j*.314159f)*r,sinf(j*.314159f)*r,0});};
            for(int j=0;j<20;j++)hud.quad(ring(j,.010),ring(j+1,.010),ring(j+1,.006),ring(j,.006),tint);
            if(moving[k])continue;
            if(h.v>=p.start()&&h.v<=p.end()&&h.u>=0&&h.u<=1){
                if(tools[k]<0||tap[i])tools[k]=i;
            }else if(p.inside(h.u,h.v)&&(owner<0||owner==i)){
                int priority=owner==i?6:tap[i]?5:h.near?4:i==1?3:2;
                if(priority>rank){rank=priority;pointer=i;}
            }
        }
        if(pointer>=0&&tap[pointer]){owner=pointer;pointerSlot=hits[pointer].slot;}
        for(int k=0;k<3;k++){
            auto& p=panels[k];if(!p.info)continue;
            int px=-1,py=-1,button=0;float x=-1,y=-1,wheel=0;
            bool click=false;
            if(tools[k]>=0){
                int i=tools[k];auto& h=hits[i];
                px=int(1440*h.u);py=int(p.tools*(h.v-p.start())/(p.end()-p.start()));
                click=tap[i];if(click)side=i;
            }
            if(pointer>=0&&hits[pointer].slot==k){
                x=hits[pointer].u;y=hits[pointer].v;button=owner==pointer?1:0;
                wheel=pointer?rightStick.wheel():(travel?0:tr.hand[0].y);
            }
            auto bmp=env->CallObjectMethod(activity,desktopPanel,(jint)k,x,y,button,wheel,px,py,(jboolean)click);
            if(bmp){painter.upload(env,bmp,k);env->DeleteLocalRef(bmp);}
        }
    }
    void displayStats(Mesh& hud){
        auto bmp=env->CallObjectMethod(activity,performance,(jboolean)!showingStats);
        if(bmp){painter.upload(env,bmp);env->DeleteLocalRef(bmp);}
        auto head=latched[0].pose;
        head.position=(head.position+latched[1].pose.position)*.5f;
        auto at=[&](float u,float v){return Vertex{head.position+rot(head.orientation,{(u-.5f)*1.12f,.86f-v*.131f,-1.62f}),{u,v,-1}};};
        auto a=at(0,0),b=at(1,0),c=at(1,1),d=at(0,1);
        hud.data.insert(hud.data.end(),{a,b,c,a,c,d});
    }
    void frame(){
        XrFrameState fs{XR_TYPE_FRAME_STATE};XR(xrWaitFrame(session,nullptr,&fs));XR(xrBeginFrame(session,nullptr));
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};end.displayTime=fs.predictedDisplayTime;end.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};layer.space=local;
        XrCompositionLayerProjectionView images[2]={{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
        auto base=(const XrCompositionLayerBaseHeader*)&layer;
        const XrCompositionLayerBaseHeader* layers[2]{};
        XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};info.viewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;info.space=local;info.displayTime=end.displayTime;
        XrView views[2]={{XR_TYPE_VIEW},{XR_TYPE_VIEW}};uint32_t count;XrViewState state{XR_TYPE_VIEW_STATE};
        XR(xrLocateViews(session,&info,&state,2,&count,views));
        int desired=env->CallIntMethod(activity,refresh,displayRate.actual);
        displayRate.tick(session,desired,end.displayTime,fs.predictedDisplayPeriod,focus);
        if(fs.shouldRender && count==2 && (state.viewStateFlags&3)==3){
            Tracking19 full{};auto& sample=full.prefix;auto& t=sample.input;for(int i=0;i<2;i++)t.eye[i]={views[i].pose,views[i].fov};
            spatial.before(end.displayTime);readHands(t,sample.space,end.displayTime);
            bool wasInGame=streaming||overlay;
            optical.update(t,local,end.displayTime,focus,wasInGame);
            bool b=t.hand[1].buttons&2,back=(b&&!prevB)||(desktopOpen&&optical.back);
            bool toggle=(menuDown&&!prevMenu)||(wasInGame&&optical.back);
            prevB=b;prevMenu=menuDown;
            if(!wasInGame&&back)held=end.displayTime;
            if(!b||wasInGame)held=0;
            if(optical.center)first=true;
            spatial.gather(session,local,end.displayTime,sample,optical.shown,env->CallIntMethod(activity,posture));
            for(int i=0;i<2;++i)if(optical.shown[i]&&focus){
                for(int j=0;j<26;++j){
                    auto &s=optical.joints[i][j];
                    full.fingers.hands[i][j]={s.pose,s.radius,uint32_t(s.locationFlags&15)};
                }
            }
            env->SetByteArrayRegion(packet,1,sizeof full,(jbyte*)&full);
            auto meta=(jbyteArray)env->CallObjectMethod(activity,tick,packet,(jboolean)toggle,(jboolean)back,transform);
            bool playing=meta!=nullptr;
            float fade=env->CallFloatMethod(activity,menuOpacity);
            bool show=fade!=0.f;
            spatial.rumble(session,haptic,hands,playing&&focus&&!show,optical.shown);
            if(ending&&!show&&!playing)roomFadeStart=end.displayTime;
            ending=fade<0;
            float roomLight=1;
            if(roomFadeStart){
                float k=std::clamp(float(end.displayTime-roomFadeStart)/220000000.f,0.f,1.f);
                roomLight=k*k*(3.f-2.f*k);
                if(k>=1||playing)roomFadeStart=0;
            }
            if(show!=overlay||playing!=streaming){
                // Opening while holding the trigger must not select a button.
                for(int i=0;i<2;++i)prevClick[i]=t.hand[i].trigger>.55f||(t.hand[i].buttons&1);
                first=true;held=0;
            }
            overlay=show;
            int size=targetSize.load();
            int vw=std::min(width,playing?size>>16:1920);
            int vh=std::min(height,playing?size&65535:1920);
            if(playing!=streaming){
                streaming=playing;
                LOG("Present %s %dx%d per eye",playing?"stream":"room",vw,vh);
            }
            Mesh hud;
            if(playing){
                if(env->GetArrayLength(meta)==88){
                    env->GetByteArrayRegion(meta,0,88,(jbyte*)latched);env->GetFloatArrayRegion(transform,0,16,matrix);
                }
                env->DeleteLocalRef(meta);
            }
            int presentation=env->CallIntMethod(activity,desktopFrame,desktopValues,(jboolean)focus);
            bool workspace=presentation!=0;
            if(desktopOpen!=workspace){first=true;desktopOpen=workspace;}
            int prefs=env->CallIntMethod(activity,ambience,(jboolean)reality.available);
            int room=prefs&3;
            menuRoll=((prefs>>8)&255)-12;
            bool interior=!playing&&room<2;
            travel=interior&&(prefs&4)&&focus&&!overlay;
            interval=walk.last&&end.displayTime>walk.last?float(end.displayTime-walk.last)*1e-9f:0;
            bool canMove=travel&&(!workspace||owner<0);
            auto& right=t.hand[1];
            walk.walkSpeed=1.0f+.7f*((prefs>>16)&3);
            int kind=(prefs>>18)&3;
            bool turning=canMove&&!optical.shown[1];
            float turn=rightStick.read(right.x,right.y,turning)*(.5f+.5f*kind);
            if(kind==3){
                if(!turning||rightStick.axis==RoomStick::Vertical)continuousArmed=false;
                else if(hypotf(right.x,right.y)<.18f)continuousArmed=true;
                turn=continuousArmed&&fabsf(right.x)>.23f&&fabsf(right.x)>fabsf(right.y)
                    ?-right.x*std::clamp(interval,0.f,.032f)*2.6f:0;
            }else continuousArmed=false;
            painter.style=playing?env->CallIntMethod(activity,imageStyle):0;
            walk.step(roomAnchor(t.eye),t.hand[0].x,t.hand[0].y,end.displayTime,interior,
                      canMove&&!optical.shown[0],turn);
            painter.environment.roomFromTracking=walk.pose();
            real=reality.enable(session,!playing&&room==3&&focus);
            painter.environment.mode=room==3&&!real?2:room;
            painter.environment.lift=sample.space.flags&HasFloor?sample.space.floorY+1.58f:0;
            painter.panelAlpha=1;painter.toolbarAlpha=1;
            bool stats=env->CallBooleanMethod(activity,showMonitor);
            if(workspace){
                float values[90];env->GetFloatArrayRegion(desktopValues,0,90,values);
                for(int j=0;j<3;++j)memcpy(painter.deskMatrix[j],values+30*j,sizeof painter.deskMatrix[j]);
                desk(t,hud,values,(presentation&8)!=0,(presentation&3)-1);
            }else if(!playing||overlay)controls(t,end.displayTime,hud,!wasInGame&&!overlay&&(back||optical.back));
            else if(stats)displayStats(hud);
            if(workspace||!playing||overlay)respond();
            showingStats=stats;
            if(env->ExceptionCheck()){env->ExceptionDescribe();throw 2;}
            for(int i=0;i<2;i++){
                uint32_t index;XR(xrAcquireSwapchainImage(chain[i],nullptr,&index));
                XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};wait.timeout=XR_INFINITE_DURATION;
                XR(xrWaitSwapchainImage(chain[i],&wait));
                Eye eye=playing&&!overlay?latched[i]:t.eye[i];
                painter.render(buffers[i][index].image,eye,hud,playing,i,matrix,vw,vh,playing&&overlay?&latched[i]:nullptr,fade,roomLight);
                XR(xrReleaseSwapchainImage(chain[i],nullptr));
                images[i].pose=eye.pose;images[i].fov=eye.fov;
                images[i].subImage={chain[i],{{0,0},{vw,vh}},0};
            }
            layer.viewCount=2;layer.views=images;
            if(real){
                layer.layerFlags=XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
                layers[end.layerCount++]=(const XrCompositionLayerBaseHeader*)&reality.layer;
            }
            layers[end.layerCount++]=base;end.layers=layers;
        }else spatial.rumble(session,haptic,hands,false,optical.shown);
        XR(xrEndFrame(session,&end));
    }
    void run(){
        while(life==0)usleep(15000);if(life<0)return;
        init();
        while(life>=0&&!ended){events();if(running&&!ended)frame();else usleep(10000);}
    }
    ~App(){
        if(clean)env->CallVoidMethod(activity,clean);
        reality.close();optical.close();
        if(session)xrDestroySession(session);if(instance)xrDestroyInstance(instance);
        if(display){eglMakeCurrent(display,0,0,0);eglDestroySurface(display,surface);eglDestroyContext(display,context);eglTerminate(display);}
    }
};
extern "C" JNIEXPORT void JNICALL Java_studio_lumen_bridge_Lumen_lifecycle(JNIEnv*,jobject,jint state){life=state;}
extern "C" JNIEXPORT void JNICALL Java_studio_lumen_bridge_Lumen_loop(JNIEnv* env,jobject activity){
    App app{env,activity};
    try{app.run();}catch(...){LOG("Stopped after XR failure");}
}
