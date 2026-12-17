#define GL_SILENCE_DEPRECATION
#define XR_USE_GRAPHICS_API_OPENGL
#define XR_USE_GRAPHICS_API_VULKAN
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_METAL_EXT
#define VR_API_EXPORT
#include <vulkan/vulkan.h>
#include <openxr/openxr_platform.h>
#include <OpenVR/openvr.h>
#include <OpenVR/ivrclientcore.h>
#include "../Runtime/Encoder.h"
#include "../Runtime/Spatial.h"
#include "../Runtime/OpenGL.h"
#include <thread>
#include <simd/simd.h>
#include <deque>
#include <chrono>
#include <map>
#include <string>
#include <memory>
#include <dlfcn.h>
#include <unistd.h>
using namespace std;
using Clock=chrono::steady_clock;
static XrTime now(){return chrono::duration_cast<chrono::nanoseconds>(Clock::now().time_since_epoch()).count();}
#include "../Runtime/Tracking.h"

namespace ops {
using namespace vr;
#include "System.h"
#include "Graphics.h"
#include "Overlay.h"
#include "Input.h"
}
#include "generated.inc"
namespace vr {
static uint32_t token;
static bool present(){
    const char* s=getenv("LUMEN_FD");int type=0;socklen_t n=sizeof type;
    return s&&!strcmp(s,"27")&&getsockopt(27,SOL_SOCKET,SO_TYPE,&type,&n)==0&&type==SOCK_STREAM;
}
struct Client final:IVRClientCore {
    EVRInitError Init(EVRApplicationType type,const char*) override {
        @autoreleasepool {
            lock_guard<recursive_mutex> lock(ops::state);
            if(ops::encoder)return VRInitError_None;
            if(!present())return VRInitError_Init_HmdNotFound;
            ipc=27;
            int noSignal=1;setsockopt(ipc,SOL_SOCKET,SO_NOSIGPIPE,&noSignal,sizeof noSignal);
            for(int i=0;i<2;++i){
                current.eye[i]={zeroPose,{-.83f,.83f,.83f,-.83f}};
                current.eye[i].pose.position.x=i?.032f:-.032f;
            }
            if(!drainTracking())return VRInitError_Init_HmdNotFound;
            previous=current;
            ops::gpu=MTLCreateSystemDefaultDevice();
            auto enc=make_unique<Encoder>();
            if(!ops::gpu||!enc->init([ops::gpu newCommandQueue],ipc))return VRInitError_Init_Internal;
            ops::encoder=std::move(enc);
            ops::origin=TrackingUniverseStanding;ops::seat=zeroPose;
            ops::focusChanged=ops::disconnected=ops::quitSent=false;ops::frame=ops::deadline=0;
            ops::ClearLastSubmittedFrame();++token;
            return VRInitError_None;
        }
    }
    void Cleanup() override {
        lock_guard<recursive_mutex> lock(ops::state);
        ops::encoder.reset();ops::overlays.clear();for(auto& t:ops::images)t=nil;ops::gl.reset();ops::gpu=nil;
        ops::inputs={};ops::disconnected=true;++token;
    }
    EVRInitError IsInterfaceVersionValid(const char* key) override {
        return tables::lookup(key)?VRInitError_None:VRInitError_Init_InterfaceNotFound;
    }
    void *GetGenericInterface(const char* key,EVRInitError* err) override {
        lock_guard<recursive_mutex> lock(ops::state);
        void* p=ops::encoder?tables::lookup(key):nullptr;
        if(err)*err=p?VRInitError_None:ops::encoder?VRInitError_Init_InterfaceNotFound:VRInitError_Init_NotInitialized;
        return p;
    }
    bool BIsHmdPresent() override {return present();}
    const char* GetEnglishStringForHmdError(EVRInitError e) override {
        switch(e){
            case VRInitError_None:return "OK";
            case VRInitError_Init_InterfaceNotFound:return "OpenVR interface not implemented by Lumen";
            case VRInitError_Init_HmdNotFound:return "Launch the game from Lumen with a connected headset";
            default:return "Lumen OpenVR initialization failed";
        }
    }
    const char* GetIDForVRInitError(EVRInitError e) override {
        return !e?"VRInitError_None":e==VRInitError_Init_InterfaceNotFound?"VRInitError_Init_InterfaceNotFound":
            e==VRInitError_Init_HmdNotFound?"VRInitError_Init_HmdNotFound":"VRInitError_Init_Internal";
    }
};
static Client client;
// Both entry paths share the same implementation. No Steam installation,
// application-specific patches, or changes to the user's global runtime.
VR_INTERFACE void *VRClientCoreFactory(const char* name,int* err){
    bool ok=name&&!strcmp(name,IVRClientCore_Version);
    if(err)*err=ok?0:1;return ok?&client:nullptr;
}
VR_INTERFACE uint32_t VR_InitInternal2(EVRInitError* error,EVRApplicationType type,const char* startup){
    auto e=client.Init(type,startup);if(error)*error=e;return e?0:token;
}
VR_INTERFACE uint32_t VR_InitInternal(EVRInitError* e,EVRApplicationType type){return VR_InitInternal2(e,type,nullptr);}
VR_INTERFACE void VR_ShutdownInternal(){client.Cleanup();}
VR_INTERFACE void* VR_GetGenericInterface(const char* key,EVRInitError* error){return client.GetGenericInterface(key,error);}
VR_INTERFACE uint32_t VR_GetInitToken(){return token;}
VR_INTERFACE bool VR_IsInterfaceVersionValid(const char* key){return client.IsInterfaceVersionValid(key)==VRInitError_None;}
VR_INTERFACE bool VR_IsHmdPresent(){return present();}
VR_INTERFACE bool VR_IsRuntimeInstalled(){return present();}
VR_INTERFACE const char* VR_RuntimePath(){auto root=getenv("VR_OVERRIDE");return root?root:"";}
VR_INTERFACE bool VR_GetRuntimePath(char* path,uint32_t n,uint32_t* needed){
    auto size=ops::copyText(VR_RuntimePath(),path,n);if(needed)*needed=size;return size>1&&n>=size;
}
VR_INTERFACE const char* VR_GetVRInitErrorAsSymbol(EVRInitError e){return client.GetIDForVRInitError(e);}
VR_INTERFACE const char* VR_GetVRInitErrorAsEnglishDescription(EVRInitError e){return client.GetEnglishStringForHmdError(e);}
VR_INTERFACE const char* VR_GetStringForHmdError(EVRInitError e){return client.GetEnglishStringForHmdError(e);}
}
