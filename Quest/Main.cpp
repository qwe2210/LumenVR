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
#include "Screen.h"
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
    jmethodID ambience,feedback,adjust;
    bool real=false;
    Eye latched[2]; float matrix[16]={};
    jmethodID tick,ui,clean,menuOpacity,posture;
    jmethodID desktopFrame,desktopPanel,performance,showMonitor,refresh;
    jfloatArray desktopValues;
    bool desktopOpen=false,showingStats=false;
    Refresh displayRate;
    int center=-1,owner=-1;
    Pose anchor=zeroPose;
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
    void readHands(Tracking& t,Spatial& m,XrTime time){
        menuDown=false;
        if(!focus)return;
        XrActiveActionSet active{actions,XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};sync.countActiveActionSets=1;sync.activeActionSets=&active;
        XR(xrSyncActions(session,&sync));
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
        XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};ci.next=&platform;ci.enabledExtensionCount=uint32_t(extensions.size());ci.enabledExtensionNames=extensions.data();
        auto title=(jstring)env->CallObjectMethod(activity,env->GetMethodID(env->GetObjectClass(activity),"applicationTitle","()Ljava/lang/String;"));
        const char* name=env->GetStringUTFChars(title,nullptr);
        snprintf(ci.applicationInfo.applicationName,sizeof(ci.applicationInfo.applicationName),"%s",name);
        env->ReleaseStringUTFChars(title,name);env->DeleteLocalRef(title);
        ci.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,34);
        auto created=xrCreateInstance(&ci,&instance);
        if(XR_FAILED(created)&&extensions.size()>2){
            LOG("Optional hand extensions rejected %d, retry Touch",created);
            reality.available=displayRate.enabled=optical.available=spatial.extFloor=false;ci.enabledExtensionCount=2;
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
        env->CallVoidMethod(activity,env->GetMethodID(cls,"init","(II)V"),(jint)painter.movie,(jint)painter.desktop);
        desktopValues=env->NewFloatArray(25);
        desktopFrame=env->GetMethodID(cls,"desktopFrame","([FZ)I");
        desktopPanel=env->GetMethodID(cls,"desktopPanel","(FFIFIIZZ)Landroid/graphics/Bitmap;");
        showMonitor=env->GetMethodID(cls,"showMonitor","()Z");
        performance=env->GetMethodID(cls,"performance","(Z)Landroid/graphics/Bitmap;");
        refresh=env->GetMethodID(cls,"refresh","(I)I");
        displayRate.init(instance,session);
        reality.init(instance,system);
        painter.environment.init(env,activity,cls);
        ambience=env->GetMethodID(cls,"ambience","(Z)I");
        feedback=env->GetMethodID(cls,"feedback","()I");
        adjust=env->GetMethodID(cls,"adjustScreen","(FFFF)V");
        clean=env->GetMethodID(cls,"clean","()V");
        ui=env->GetMethodID(cls,"panel","(IIZZZ)Landroid/graphics/Bitmap;");
        tick=env->GetMethodID(cls,"tick","([BZZ[F)[B");
        menuOpacity=env->GetMethodID(cls,"menuOpacity","()F");
        posture=env->GetMethodID(cls,"posture","()I");
        packet=env->NewByteArray(1+sizeof(Tracking14));transform=env->NewFloatArray(16);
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
    Manipulation drag;
    RoomMotion walk;
    RoomStick rightStick;
    Q panelYaw{0,0,0,1},desktopYaw{0,0,0,1},grabAxes{0,0,0,1};
    int menuRoll=0;
    bool travel=false;
    Orbit orbit;
    float interval=0;
    bool waitGrip[2]{},settingsVisible=false;
    Pose drawer=zeroPose;
    Contact touches[2];
    float panelWidth=1.94f;
    int side=-1,toolbarOwner=-1;
    bool manipulate(Tracking& tr,Pose& plane,Screen s,float& width,bool desktop){
        int mask=0,edge=0;
        V points[2]{};
        for(int i=0;i<2;++i){
            Hand& hand=tr.hand[i];if(!(hand.buttons&8))continue;
            Pose r=mul(inv(plane),hand.aim);V dir=rot(r.orientation,{0,0,-1});
            float u,v,t;
            bool hit=s.intersect(r.position,dir,u,v,t,.045f);
            bool bar=hit&&s.onMoveBar(u,v,desktop);
            bool body=hit&&v>=0&&v<=1;
            if(hand.squeeze<.32f)waitGrip[i]=false;
            bool grip=!waitGrip[i]&&!optical.shown[i]&&hand.squeeze>((drag.mask&(1<<i))?.32f:.56f);
            bool selecting=hand.trigger>.55f;
            bool was=drag.mask&(1<<i);
            // The desktop menu bar, window corners and scrollbars keep their normal clicks.
            bool rim=body&&(u<.025f||u>.975f)&&v>.22f&&v<.78f;
            bool handle=bar||(rim&&(!desktop||u<0||u>1));
            bool latch=was&&(dragPinch[i]?selecting:grip);
            if(!latch){
                if(!((grip&&(body||bar))||(handle&&selecting&&!prevClick[i])))continue;
                dragPinch[i]=!grip;
            }
            mask|=1<<i;
            if(rim&&dragPinch[i])edge=u>.5f?1:-1;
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
        drag.move(mask,points,edge,pos,width,desktop?.68f:.62f,desktop?3.6f:2.65f);
        if(drag.edge)return true;
        if(begin)orbit.arm=reach;
        float axis=rightStick.distanceAxis();
        if(!travel&&fabsf(tr.hand[0].y)>fabsf(axis))axis=tr.hand[0].y;
        float lower=desktop?.48f:.44f;
        float distance=orbit.update(reach,axis,interval,lower,desktop?3.8f:4.5f);
        if(mask==3){
            origin={};
            V mid=rot(grabAxes,(points[0]+points[1])*.5f)-head;
            direction=gestures::normalized(mid);
        }
        Q& yaw=desktop?desktopYaw:panelYaw;
        int roll=!desktop&&overlay?menuRoll:0;
        V axisPoint=(drag.reference-drag.pivot)*(width/drag.width);
        V local=rot(correctedYaw(zeroPose.orientation,roll),axisPoint);
        V center=head+Orbit::center(origin,direction,local,distance,lower);
        yaw=towardUser(center,head,yaw);
        plane.orientation=correctedYaw(yaw,roll);
        plane.position=center;
        return true;
    }
    bool dragPinch[2]{};
    void resizeHandles(Mesh& hud,Pose plane,Screen s,float u,float v){
        auto at=[&](float x,float y){return plane.position+rot(plane.orientation,s.at(x,y)+V{0,0,.004f});};
        auto bar=[&](float x,float y,float w,float h){
            hud.quad(at(x,y),at(x+w,y),at(x+w,y+h),at(x,y+h),{.56f,.92f,.85f});
        };
        if(v>.22f&&v<.78f&&(u<.075f||u>.925f))bar(u<.5f?-.015f:1.01f,.4f,.005f,.2f);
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
            drag.reset();touches[0].clear();touches[1].clear();
            panelWidth=overlay?1.54f:1.94f;
            first=false;panel=roomAnchor(tr.eye);panelYaw=panel.orientation;
            for(int i=0;i<2;++i)waitGrip[i]=tr.hand[i].squeeze>.32f;
            panel.position=panel.position+rot(panel.orientation,overlay?V{0,-.06f,-1.42f}:V{0,-.09f,-1.68f});
            if(held)held=now+10000000000LL;
        }
        auto point=[&](V a){return panel.position+rot(panel.orientation,a);};
        panel.orientation=correctedYaw(panelYaw,overlay?menuRoll:0);
        bool moving=manipulate(tr,panel,{panelWidth,panelWidth*.625f,0},panelWidth,false);
        walk.pin(panel,panelYaw,moving);
        float w=panelWidth*.5f,h=w*.625f;
        Vertex a={point({-w,h,0}),{0,0,-1}},b={point({w,h,0}),{1,0,-1}},c={point({w,-h,0}),{1,1,-1}},d={point({-w,-h,0}),{0,1,-1}};
        hud.data.insert(hud.data.end(),{a,b,c,a,c,d});
        Screen face{2*w,2*h,0};
        bool overBar=false,click=false;int x=-1,y=-1;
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
            resizeHandles(hud,panel,face,u,v);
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
        hud.moveBar(panel,face,overBar,moving&&!drag.edge);
        auto bitmap=env->CallObjectMethod(activity,ui,x,y,click,back,optical.shown[0]||optical.shown[1]);
        if(click)LOG("%s select via %s",overlay?"Game menu":"Room",optical.shown[0]||optical.shown[1]?"hands":"Touch");
        if(bitmap){painter.upload(env,bitmap);env->DeleteLocalRef(bitmap);}
    }

    void desk(Tracking& tr,Mesh& hud,const float* info){
        Pose head=tr.eye[0].pose;head.position=(head.position+tr.eye[1].pose.position)*.5f;
        if(first||center!=int(info[23])){
            drag.reset();touches[0].clear();touches[1].clear();toolbarOwner=-1;
            first=false;center=int(info[23]);
            anchor=roomAnchor(tr.eye);desktopYaw=anchor.orientation;
            settingsVisible=false;
            for(int i=0;i<2;++i)waitGrip[i]=tr.hand[i].squeeze>.32f;
            owner=-1;
            for(int i=0;i<2;++i)prevClick[i]=tr.hand[i].trigger>.55f||(tr.hand[i].buttons&1);
        }
        Screen s={info[16],info[17],info[21]};
        const bool editing=int(info[22])==512;
        if(editing!=settingsVisible){
            settingsVisible=editing;
            if(editing)drawer=settingsAnchor(roomAnchor(tr.eye));
            drag.reset();touches[0].clear();touches[1].clear();
            owner=toolbarOwner=-1;
            for(int i=0;i<2;++i)waitGrip[i]=tr.hand[i].squeeze>.32f;
        }
        // Opening the larger keyboard still makes room for the keys.
        // Adjusting the desktop never pushes the tools out from under a ray.
        float shift=info[22]>600?.43f:.085f;
        V pos={info[20],info[19]+shift,-info[18]};
        auto place=[&](){return Pose{desktopYaw,anchor.position+rot(anchor.orientation,pos)};};
        Pose plane=place();
        float width=s.w;
        bool moving=!editing&&toolbarOwner<0&&manipulate(tr,plane,s,width,true);
        walk.pin(anchor,desktopYaw,moving);
        if(!moving)plane=place();
        if(moving){
            // Rebase the sliders on the new heading. Clamping in the old
            // heading would keep the screen on the original front wall.
            if(!drag.edge)anchor={desktopYaw,head.position};
            pos=mul(inv(anchor),plane).position;
            owner=toolbarOwner=-1;
            pos.x=std::clamp(pos.x,-1.3f,1.3f);
            pos.y=std::clamp(pos.y,shift-.95f,shift+1.2f);
            pos.z=std::clamp(pos.z,-3.8f,-.48f);
            env->CallVoidMethod(activity,adjust,width,-pos.z,pos.x,pos.y-shift);
            // Render against the pose just sampled, without a JNI round trip next frame.
            s.h*=width/s.w;s.w=width;plane=place();
        }
        painter.toolbarAlpha=info[24];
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
        strip(plane,s,0,1,1,editing?-3:-2);
        // Use the very same surface for drawing, touch and ray hit testing.
        if(editing){s={1.38f,1.38f*info[22]/1440.f,0};plane=drawer;}
        float start=editing?0:s.toolbarV(),end=editing?1:start+info[22]*s.w/(1440.f*s.h);
        strip(plane,s,start,end,info[22]/900,-1);
        auto point=[&](V a){return plane.position+rot(plane.orientation,a);};
        int px=-1,py=-1,button=0;float x=-1,y=-1,wheel=0;
        bool overBar=false,tap=false,toolbarDown=false;
        for(int i=0;i<2;++i){
            optical.draw(hud,i,head.position);
            auto& hand=tr.hand[i];
            bool down=hand.trigger>.55f||(hand.buttons&1);
            bool tapped=down&&!prevClick[i];prevClick[i]=down;
            if(!(hand.buttons&8)){
                if(owner==i)owner=-1;
                if(toolbarOwner==i)toolbarOwner=-1;
                touches[i].clear();continue;
            }
            Pose r=mul(inv(plane),hand.aim);V dir=rot(r.orientation,{0,0,-1});
            float u,v,t;
            bool near=fingertip(i,plane,s,u,v,tapped,down);
            if(toolbarOwner==i&&!down)toolbarOwner=-1;
            if(owner==i&&!down)owner=-1;
            bool captured=editing&&toolbarOwner==i&&down;
            if(captured)toolbarDown=true;
            if(!near&&!s.intersect(r.position,dir,u,v,t,captured?1.f:.045f))continue;
            if(captured){
                u=std::clamp(u,0.f,1.f);v=std::clamp(v,0.f,1.f);
            }
            if(v<-.075f||v>end)continue;
            if(!editing){
                overBar|=s.onMoveBar(u,v,true);
                resizeHandles(hud,plane,s,u,v);
            }
            V p=s.at(u,v)+V{0,0,.008f};
            V tint=down?V{1,.74,.28}:V{.51,1,.85};
            V dx={.0012f,0,0};
            if(!near)hud.quad(hand.aim.position-dx,hand.aim.position+dx,point(p)+dx,point(p)-dx,tint*.65f);
            auto circle=[&](int k,float radius){return point(p+V{cosf(k*.314159f)*radius,sinf(k*.314159f)*radius,0});};
            for(int k=0;k<20;k++)hud.quad(circle(k,.010),circle(k+1,.010),circle(k+1,.006),circle(k,.006),tint);
            if(u<0||u>1||v<0||moving||(owner>=0&&owner!=i)||(toolbarOwner>=0&&toolbarOwner!=i))continue;
            if(v>=start&&owner<0){
                if(tapped){side=i;toolbarOwner=i;tap=true;}
                if(px<0||toolbarOwner==i||near){px=int(1440*u);py=int(info[22]*(v-start)/(end-start));toolbarDown=down;}
            }else if(!editing&&v<=1&&!tap&&toolbarOwner<0){
                if(tapped)owner=i;
                x=u;y=v;button=owner==i?1:0;wheel=i?rightStick.wheel():(travel?0:hand.y);
            }
        }
        if(!editing)hud.moveBar(plane,s,overBar,moving&&!drag.edge);
        auto bmp=env->CallObjectMethod(activity,desktopPanel,x,y,button,wheel,px,py,(jboolean)tap,(jboolean)toolbarDown);
        if(bmp){painter.upload(env,bmp);env->DeleteLocalRef(bmp);}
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
            Tracking14 sample{};auto& t=sample.input;for(int i=0;i<2;i++)t.eye[i]={views[i].pose,views[i].fov};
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
            env->SetByteArrayRegion(packet,1,sizeof sample,(jbyte*)&sample);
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
            bool workspace=env->CallIntMethod(activity,desktopFrame,desktopValues,(jboolean)focus);
            if(desktopOpen!=workspace){first=true;desktopOpen=workspace;}
            int prefs=env->CallIntMethod(activity,ambience,(jboolean)reality.available);
            int room=prefs&3;
            menuRoll=((prefs>>8)&255)-12;
            bool interior=!playing&&room<2;
            travel=interior&&(prefs&4)&&focus&&!overlay;
            interval=walk.last&&end.displayTime>walk.last?float(end.displayTime-walk.last)*1e-9f:0;
            bool canMove=travel&&(!workspace||(owner<0&&toolbarOwner<0&&!settingsVisible));
            auto& right=t.hand[1];
            int turn=rightStick.read(right.x,right.y,canMove&&!optical.shown[1]);
            walk.step(roomAnchor(t.eye),t.hand[0].x,t.hand[0].y,end.displayTime,interior,
                      canMove&&!optical.shown[0],turn);
            painter.environment.roomFromTracking=walk.pose();
            real=reality.enable(session,!playing&&room==3&&focus);
            painter.environment.mode=room==3&&!real?2:room;
            painter.environment.lift=sample.space.flags&HasFloor?sample.space.floorY+1.58f:0;
            painter.panelAlpha=1;painter.toolbarAlpha=1;
            bool stats=env->CallBooleanMethod(activity,showMonitor);
            if(workspace){
                float values[25];env->GetFloatArrayRegion(desktopValues,0,25,values);
                memcpy(painter.deskMatrix,values,sizeof painter.deskMatrix);
                desk(t,hud,values);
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
