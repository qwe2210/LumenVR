#define GL_SILENCE_DEPRECATION
#define XR_USE_GRAPHICS_API_OPENGL
#define XR_USE_GRAPHICS_API_VULKAN
#define XR_USE_GRAPHICS_API_METAL
#define VK_NO_PROTOTYPES
#define VK_USE_PLATFORM_METAL_EXT
#include <vulkan/vulkan.h>
#define XR_EXTENSION_PROTOTYPES
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>
#include "../Shared/Math.h"
#include "Encoder.h"
#include "Spatial.h"
#include "OpenGL.h"
#include "Vulkan.h"
#include <set>
#include <chrono>
#include <thread>
#include <deque>
#include <algorithm>
#include <string>
#include <memory>
#include <map>
#include <unistd.h>
#include <fcntl.h>

// Experimental single-process, single-session subset of OpenXR 1.0 and 1.1.
struct XrInstance_T{} instance;
struct XrSession_T{} session;
struct XrActionSet_T {uint32_t priority=0,mask=0;bool attached=false;};
struct Reading {
    bool active=false,changed=false;
    float x=0,y=0;
    XrTime time=0;
};
struct XrAction_T {
    XrActionSet owner;
    std::string source[2];
    XrActionType type;
    Reading data[3]{}; // left, right, and aggregate
};
static std::set<XrActionSet> groups;
static std::set<XrAction> actions;
static bool attached=false,running=false,waiting=false,begun=false,stopping=false,menuFocus=false;
struct XrSpace_T {Pose offset; XrReferenceSpaceType type; int hand=-1;bool grip=false;};
enum class API {none,metal,vulkan,opengl};
static API graphics=API::none;
static std::unique_ptr<GLBridge> gl;
struct XrSwapchain_T {
    std::unique_ptr<VulkanImages> vulkan;
    std::unique_ptr<GLImages> opengl;
    id<MTLTexture> tex[3]{};
    int next=0,released=-1,count=3;
    bool depth=false,waited=false;
    std::deque<int> acquired;
    unsigned width=0,height=0,layers=0;
    int64_t format=0;
};
static std::set<XrSwapchain> chains;
static std::set<XrSpace> spaces;
static bool core11=false;
static float renderScale=1;
static int lateFrames=0,clearFrames=0;
using namespace std;
using Clock=chrono::steady_clock;
static vector<string> paths{""};
static deque<XrSessionState> events;
static unique_ptr<Encoder> encoder;
static id<MTLDevice> device;
static Clock::time_point deadline;
static XrTime now(){return chrono::duration_cast<chrono::nanoseconds>(Clock::now().time_since_epoch()).count();}
#include "Tracking.h"
static constexpr auto stereo=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;

static constexpr int64_t metalFormats[]={81,71,80,70,MTLPixelFormatRGBA16Float,MTLPixelFormatRGB10A2Unorm,MTLPixelFormatDepth16Unorm,MTLPixelFormatDepth32Float};
static constexpr int64_t vkFormats[]={VK_FORMAT_B8G8R8A8_SRGB,VK_FORMAT_R8G8B8A8_SRGB,VK_FORMAT_B8G8R8A8_UNORM,VK_FORMAT_R8G8B8A8_UNORM,VK_FORMAT_R16G16B16A16_SFLOAT,VK_FORMAT_D32_SFLOAT};
static constexpr int64_t glFormats[]={GL_SRGB8_ALPHA8,GL_RGBA8,GL_RGBA16F,GL_DEPTH_COMPONENT32F};
struct Extension { const char *name;uint32_t version;bool enabled=false; };
static Extension extensions[]={
    {XR_EXT_HAND_TRACKING_EXTENSION_NAME,XR_EXT_hand_tracking_SPEC_VERSION},
    {XR_KHR_COMPOSITION_LAYER_DEPTH_EXTENSION_NAME,XR_KHR_composition_layer_depth_SPEC_VERSION},
    {XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME,XR_KHR_composition_layer_cylinder_SPEC_VERSION},
    {XR_KHR_COMPOSITION_LAYER_COLOR_SCALE_BIAS_EXTENSION_NAME,XR_KHR_composition_layer_color_scale_bias_SPEC_VERSION},
    {XR_KHR_LOCATE_SPACES_EXTENSION_NAME,XR_KHR_locate_spaces_SPEC_VERSION},
    {XR_EXT_LOCAL_FLOOR_EXTENSION_NAME,XR_EXT_local_floor_SPEC_VERSION},
    {XR_KHR_METAL_ENABLE_EXTENSION_NAME,XR_KHR_metal_enable_SPEC_VERSION},
    {XR_KHR_VULKAN_ENABLE_EXTENSION_NAME,XR_KHR_vulkan_enable_SPEC_VERSION},
    {XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME,XR_KHR_vulkan_enable2_SPEC_VERSION},
    {XR_KHR_OPENGL_ENABLE_EXTENSION_NAME,XR_KHR_opengl_enable_SPEC_VERSION},
    {XR_LUMEN_OPENGL_CGL_EXTENSION_NAME,XR_LUMEN_opengl_cgl_SPEC_VERSION}
};
static bool enabled(const char* name){
    for(auto& ext:extensions)if(!strcmp(ext.name,name))return ext.enabled;
    return false;
}
static bool vulkanEnabled(){return enabled(XR_KHR_VULKAN_ENABLE_EXTENSION_NAME)||enabled(XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME);}
static bool glEnabled(){return enabled(XR_KHR_OPENGL_ENABLE_EXTENSION_NAME);}
struct XrHandTrackerEXT_T {int side;};
static set<XrHandTrackerEXT> trackers;
static void freeSession(){
    for(auto h:trackers)delete h;
    trackers.clear();fingers={};renderScale=1;lateFrames=clearFrames=0;
    feedbackReady=false;encoder.reset();roomEvents=0;
    attached=running=waiting=begun=stopping=menuFocus=false;
    for(auto g:groups){g->attached=false;g->mask=0;}
    for(auto a:actions)for(auto& r:a->data)r={};
    for(auto s:spaces)delete s;
    spaces.clear();
    for(auto chain:chains)delete chain;
    chains.clear();gl.reset();events.clear();graphics=API::none;
    vk.logical=nullptr;vk.queue=nullptr;
}
static const int64_t *formats(uint32_t& count){
    switch(graphics){
        case API::vulkan:count=std::size(vkFormats);return vkFormats;
        case API::opengl:count=std::size(glFormats);return glFormats;
        default:count=std::size(metalFormats);return metalFormats;
    }
}
static bool initialized=false;
static string path(XrPath p){return p<paths.size()?paths[p]:"";}
static int side(XrPath p,XrAction a){return p?int(path(p).find("/right")!=string::npos):(!a->source[1].empty());}
static Located sample(XrSpace s){
    return locate(current,spatial,s->type,s->hand,s->grip,s->offset);
}
static Pose base(XrSpace s){return sample(s).pose;}
static bool hasSpace(XrReferenceSpaceType t){
    return t==XR_REFERENCE_SPACE_TYPE_LOCAL||t==XR_REFERENCE_SPACE_TYPE_VIEW||t==XR_REFERENCE_SPACE_TYPE_STAGE||
           (t==XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT&&(core11||enabled(XR_EXT_LOCAL_FLOOR_EXTENSION_NAME)));
}
template<class T> XrResult enumerate(uint32_t cap,uint32_t *n,T *out,initializer_list<T> data){
    *n=data.size();if(!cap)return XR_SUCCESS;if(cap<*n)return XR_ERROR_SIZE_INSUFFICIENT;
    copy(data.begin(),data.end(),out);return XR_SUCCESS;
}
XrResult xrEnumerateInstanceExtensionProperties(const char* layer,uint32_t cap,uint32_t*n,XrExtensionProperties* out){
    if(layer)return XR_ERROR_API_LAYER_NOT_PRESENT;
    if(!n||(cap&&!out))return XR_ERROR_VALIDATION_FAILURE;
    *n=std::size(extensions);if(!cap)return XR_SUCCESS;
    if(cap<*n)return XR_ERROR_SIZE_INSUFFICIENT;
    for(uint32_t j=0;j<*n;j++){
        out[j].type=XR_TYPE_EXTENSION_PROPERTIES;
        strcpy(out[j].extensionName,extensions[j].name);
        out[j].extensionVersion=extensions[j].version;
    }
    return XR_SUCCESS;
}
XrResult xrCreateInstance(const XrInstanceCreateInfo* info,XrInstance* out){
    if(initialized)return XR_ERROR_LIMIT_REACHED;
    if(!getenv("LUMEN_FD")||strcmp(getenv("LUMEN_FD"),"27"))return XR_ERROR_INITIALIZATION_FAILED;
    for(auto& ext:extensions){
        ext.enabled=false;
        for(uint32_t j=0;j<info->enabledExtensionCount;j++)
            if(!strcmp(info->enabledExtensionNames[j],ext.name))ext.enabled=true;
    }
    core11=info->applicationInfo.apiVersion>=XR_MAKE_VERSION(1,1,0);
    received=0;previous={};current={};partial={};spatial={};haveSample=false;sampleAt=0;
    ipc=27;
    int type=0;socklen_t len=sizeof type;
    if(getsockopt(ipc,SOL_SOCKET,SO_TYPE,&type,&len)||type!=SOCK_STREAM)return XR_ERROR_INITIALIZATION_FAILED;
    fcntl(ipc,F_SETFD,FD_CLOEXEC);
    device=MTLCreateSystemDefaultDevice();if(!device)return XR_ERROR_INITIALIZATION_FAILED;
    *out=&instance;initialized=true;return XR_SUCCESS;
}
XrResult xrDestroyInstance(XrInstance){freeSession();
    for(auto a:actions)delete a;
    for(auto g:groups)delete g;
    actions.clear();groups.clear();paths={""};vk={};device=nil;initialized=false;return XR_SUCCESS;}
XrResult xrGetInstanceProperties(XrInstance,XrInstanceProperties* p){strcpy(p->runtimeName,"Lumen");p->runtimeVersion=XR_MAKE_VERSION(1,9,0);return XR_SUCCESS;}
XrResult xrGetSystem(XrInstance,const XrSystemGetInfo* i,XrSystemId* out){
    if(i->formFactor!=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY)return XR_ERROR_FORM_FACTOR_UNSUPPORTED;
    *out=1;return XR_SUCCESS;
}
XrResult xrGetSystemProperties(XrInstance,XrSystemId,XrSystemProperties* p){
    if(enabled(XR_EXT_HAND_TRACKING_EXTENSION_NAME))
        for(auto *n=(XrBaseOutStructure*)p->next;n;n=n->next)
            if(n->type==XR_TYPE_SYSTEM_HAND_TRACKING_PROPERTIES_EXT)
                ((XrSystemHandTrackingPropertiesEXT*)n)->supportsHandTracking=XR_TRUE;
    p->systemId=1;p->vendorId=0;strcpy(p->systemName,"Lumen Quest");p->graphicsProperties={4096,4096,maxLayers};p->trackingProperties={1,1};return XR_SUCCESS;
}
XrResult xrGetMetalGraphicsRequirementsKHR(XrInstance,XrSystemId,XrGraphicsRequirementsMetalKHR* p){p->metalDevice=(__bridge void*)device;return XR_SUCCESS;}
XrResult xrGetVulkanGraphicsRequirementsKHR(XrInstance,XrSystemId,XrGraphicsRequirementsVulkanKHR* p){
    if(!p)return XR_ERROR_VALIDATION_FAILURE;
    p->minApiVersionSupported=XR_MAKE_VERSION(1,0,0);
    p->maxApiVersionSupported=XR_MAKE_VERSION(1,4,0);return XR_SUCCESS;
}
XrResult xrGetVulkanGraphicsRequirements2KHR(XrInstance i,XrSystemId id,XrGraphicsRequirementsVulkanKHR* p){
    return xrGetVulkanGraphicsRequirementsKHR(i,id,p);
}
XrResult xrGetOpenGLGraphicsRequirementsKHR(XrInstance,XrSystemId,XrGraphicsRequirementsOpenGLKHR* p){
    if(!p)return XR_ERROR_VALIDATION_FAILURE;
    p->minApiVersionSupported=XR_MAKE_VERSION(3,2,0);
    p->maxApiVersionSupported=XR_MAKE_VERSION(4,1,0);return XR_SUCCESS;
}
XrResult xrEnumerateViewConfigurations(XrInstance,XrSystemId,uint32_t c,uint32_t*n,XrViewConfigurationType*o){return enumerate(c,n,o,{stereo});}
XrResult xrGetViewConfigurationProperties(XrInstance,XrSystemId,XrViewConfigurationType type,XrViewConfigurationProperties*o){o->viewConfigurationType=type;o->fovMutable=false;return XR_SUCCESS;}
XrResult xrEnumerateViewConfigurationViews(XrInstance,XrSystemId,XrViewConfigurationType,uint32_t cap,uint32_t*n,XrViewConfigurationView*o){
    *n=2;if(!cap)return XR_SUCCESS;if(cap<2)return XR_ERROR_SIZE_INSUFFICIENT;
    for(int i=0;i<2;++i)o[i]={XR_TYPE_VIEW_CONFIGURATION_VIEW,o[i].next,uint32_t(W),4096,uint32_t(H),4096,1,1};
    return XR_SUCCESS;
}
XrResult xrEnumerateEnvironmentBlendModes(XrInstance,XrSystemId,XrViewConfigurationType,uint32_t c,uint32_t*n,XrEnvironmentBlendMode*o){return enumerate(c,n,o,{XR_ENVIRONMENT_BLEND_MODE_OPAQUE});}
XrResult xrCreateSession(XrInstance,const XrSessionCreateInfo* info,XrSession* out){
    if(graphics!=API::none)return XR_ERROR_LIMIT_REACHED;
    if(!info||!out)return XR_ERROR_VALIDATION_FAILURE;
    API selected=API::none;id<MTLCommandQueue> q=nil;
    unique_ptr<GLBridge> bridge;
    for(auto *b=(const XrBaseInStructure*)info->next;b;b=b->next){
        if(b->type==XR_TYPE_GRAPHICS_BINDING_METAL_KHR && enabled(XR_KHR_METAL_ENABLE_EXTENSION_NAME)){
            q=(__bridge id<MTLCommandQueue>)((const XrGraphicsBindingMetalKHR*)b)->commandQueue;
            selected=API::metal;break;
        }
        if(b->type==XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR && vulkanEnabled()){
            if(!vk.attach(*(const XrGraphicsBindingVulkanKHR*)b))return XR_ERROR_GRAPHICS_DEVICE_INVALID;
            q=[device newCommandQueue];selected=API::vulkan;break;
        }
        if(b->type==XR_TYPE_GRAPHICS_BINDING_OPENGL_CGL_LUMEN && glEnabled()){
            bridge=make_unique<GLBridge>();
            if(!bridge->init(((const XrGraphicsBindingOpenGLCGLLUMEN*)b)->context))return XR_ERROR_GRAPHICS_DEVICE_INVALID;
            q=[device newCommandQueue];selected=API::opengl;break;
        }
    }
    // A macOS port without the optional CGL binding can supply its current
    // context when OpenGL is its only enabled graphics API.
    if(!info->next&&glEnabled()&&!vulkanEnabled()&&!enabled(XR_KHR_METAL_ENABLE_EXTENSION_NAME)&&CGLGetCurrentContext()){
        bridge=make_unique<GLBridge>();
        if(!bridge->init(CGLGetCurrentContext()))return XR_ERROR_GRAPHICS_DEVICE_INVALID;
        q=[device newCommandQueue];selected=API::opengl;
    }
    if(!q||q.device.registryID!=device.registryID)return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    int on=1;setsockopt(ipc,SOL_SOCKET,SO_NOSIGPIPE,&on,4);
    timeval tm{1,0};setsockopt(ipc,SOL_SOCKET,SO_SNDTIMEO,&tm,sizeof tm);
    auto enc=make_unique<Encoder>();if(!enc->init(q,ipc))return XR_ERROR_INITIALIZATION_FAILED;
    encoder=std::move(enc);gl=std::move(bridge);graphics=selected;
    for(int i=0;i<2;i++){current.eye[i]={zeroPose,{-.83,.83,.83,-.83}};current.eye[i].pose.position.x=i?.032:-.032;}
    if(!drainTracking()){freeSession();return XR_ERROR_SESSION_LOST;}
    events={XR_SESSION_STATE_IDLE,XR_SESSION_STATE_READY};*out=&session;return XR_SUCCESS;
}
XrResult xrDestroySession(XrSession){freeSession();return XR_SUCCESS;}
XrResult xrBeginSession(XrSession,const XrSessionBeginInfo* begin){
    if(running)return XR_ERROR_SESSION_RUNNING;
    if(!begin||begin->primaryViewConfigurationType!=stereo)return XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
    running=true;menuFocus=spatial.flags&MenuFocus;
    events={XR_SESSION_STATE_SYNCHRONIZED,XR_SESSION_STATE_VISIBLE};
    if(!menuFocus)events.push_back(XR_SESSION_STATE_FOCUSED);
    deadline=Clock::now();return XR_SUCCESS;
}
XrResult xrEndSession(XrSession){if(!running)return XR_ERROR_SESSION_NOT_RUNNING;running=stopping=waiting=begun=false;events={XR_SESSION_STATE_IDLE,XR_SESSION_STATE_EXITING};return XR_SUCCESS;}
XrResult xrRequestExitSession(XrSession){if(!running)return XR_ERROR_SESSION_NOT_RUNNING;stopping=true;events={XR_SESSION_STATE_VISIBLE,XR_SESSION_STATE_SYNCHRONIZED,XR_SESSION_STATE_STOPPING};return XR_SUCCESS;}
XrResult xrPollEvent(XrInstance,XrEventDataBuffer* buffer){
    if(events.empty()){
        while(roomEvents){
            auto bit=roomEvents&-roomEvents;roomEvents&=~bit;
            auto type=bit==1?XR_REFERENCE_SPACE_TYPE_LOCAL:bit==2?XR_REFERENCE_SPACE_TYPE_STAGE:XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT;
            if(!hasSpace(type))continue;
            *(XrEventDataReferenceSpaceChangePending*)buffer={XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING,nullptr,&session,type,now(),XR_FALSE,zeroPose};
            return XR_SUCCESS;
        }
        return XR_EVENT_UNAVAILABLE;
    }
    *(XrEventDataSessionStateChanged*)buffer={XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED,nullptr,&session,events.front(),now()};
    events.pop_front();return XR_SUCCESS;
}
XrResult xrEnumerateReferenceSpaces(XrSession,uint32_t c,uint32_t*n,XrReferenceSpaceType*o){
    if(hasSpace(XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT))
        return enumerate(c,n,o,{XR_REFERENCE_SPACE_TYPE_VIEW,XR_REFERENCE_SPACE_TYPE_LOCAL,XR_REFERENCE_SPACE_TYPE_STAGE,XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT});
    return enumerate(c,n,o,{XR_REFERENCE_SPACE_TYPE_VIEW,XR_REFERENCE_SPACE_TYPE_LOCAL,XR_REFERENCE_SPACE_TYPE_STAGE});
}
XrResult xrCreateReferenceSpace(XrSession,const XrReferenceSpaceCreateInfo*i,XrSpace*o){
    if(!hasSpace(i->referenceSpaceType))return XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
    if(!goodPose(i->poseInReferenceSpace))return XR_ERROR_POSE_INVALID;
    *o=new XrSpace_T{i->poseInReferenceSpace,i->referenceSpaceType};spaces.insert(*o);return XR_SUCCESS;
}
XrResult xrGetReferenceSpaceBoundsRect(XrSession,XrReferenceSpaceType t,XrExtent2Df*o){
    if(!o)return XR_ERROR_VALIDATION_FAILURE;
    *o={};
    if(!hasSpace(t))return XR_ERROR_REFERENCE_SPACE_UNSUPPORTED;
    if(t!=XR_REFERENCE_SPACE_TYPE_STAGE||!(spatial.flags&HasBounds))return XR_SPACE_BOUNDS_UNAVAILABLE;
    *o=spatial.bounds;return XR_SUCCESS;
}
XrResult xrCreateActionSpace(XrSession,const XrActionSpaceCreateInfo*i,XrSpace*o){
    if(!i||!o||!actions.count(i->action))return XR_ERROR_HANDLE_INVALID;
    if(i->action->type!=XR_ACTION_TYPE_POSE_INPUT)return XR_ERROR_ACTION_TYPE_MISMATCH;
    if(!goodPose(i->poseInActionSpace))return XR_ERROR_POSE_INVALID;
    int h=side(i->subactionPath,i->action);
    *o=new XrSpace_T{i->poseInActionSpace,XR_REFERENCE_SPACE_TYPE_LOCAL,h,i->action->source[h].find("grip")!=string::npos};spaces.insert(*o);return XR_SUCCESS;
}
XrResult xrLocateSpace(XrSpace s,XrSpace ref,XrTime,XrSpaceLocation*o){
    if(!spaces.count(s)||!spaces.count(ref)||!o)return XR_ERROR_VALIDATION_FAILURE;
    auto a=sample(s),b=sample(ref);
    o->locationFlags=a.valid&&b.valid?15:0;
    o->pose=o->locationFlags?mul(inv(b.pose),a.pose):zeroPose;
    for(auto* ext=(XrBaseOutStructure*)o->next;ext;ext=ext->next){
        if(ext->type!=XR_TYPE_SPACE_VELOCITY)continue;
        auto& v=*(XrSpaceVelocity*)ext;
        Motion r=relativeMotion(a,b);
        v.velocityFlags=r.valid;v.linearVelocity=r.linear;v.angularVelocity=r.angular;
    }
    return XR_SUCCESS;
}
XrResult xrLocateSpaces(XrSession,const XrSpacesLocateInfo* i,XrSpaceLocations* out){
    if(!i||!out||!i->spaceCount||!i->spaces||!out->locations||i->spaceCount!=out->locationCount)return XR_ERROR_VALIDATION_FAILURE;
    if(i->time<=0)return XR_ERROR_TIME_INVALID;
    if(!spaces.count(i->baseSpace))return XR_ERROR_HANDLE_INVALID;
    XrSpaceVelocities* velocities=nullptr;
    for(auto n=(XrBaseOutStructure*)out->next;n;n=n->next)
        if(n->type==XR_TYPE_SPACE_VELOCITIES)velocities=(XrSpaceVelocities*)n;
    if(velocities&&(!velocities->velocities||velocities->velocityCount!=i->spaceCount))return XR_ERROR_VALIDATION_FAILURE;
    auto b=sample(i->baseSpace);
    for(uint32_t k=0;k<i->spaceCount;k++){
        if(!spaces.count(i->spaces[k]))return XR_ERROR_HANDLE_INVALID;
        auto a=sample(i->spaces[k]);
        bool valid=a.valid&&b.valid;
        out->locations[k]={valid?15ull:0ull,valid?mul(inv(b.pose),a.pose):zeroPose};
        if(velocities){auto v=relativeMotion(a,b);velocities->velocities[k]={v.valid,v.linear,v.angular};}
    }
    return XR_SUCCESS;
}
XrResult xrDestroySpace(XrSpace s){if(!spaces.erase(s))return XR_ERROR_HANDLE_INVALID;delete s;return XR_SUCCESS;}
XrResult xrEnumerateSwapchainFormats(XrSession,uint32_t cap,uint32_t*n,int64_t*o){
    if(!n||(cap&&!o))return XR_ERROR_VALIDATION_FAILURE;
    auto values=formats(*n);if(!cap)return XR_SUCCESS;
    if(cap<*n)return XR_ERROR_SIZE_INSUFFICIENT;
    copy_n(values,*n,o);return XR_SUCCESS;
}
XrResult xrCreateSwapchain(XrSession,const XrSwapchainCreateInfo*i,XrSwapchain*o){
    if(!i||!o)return XR_ERROR_VALIDATION_FAILURE;
    if(i->arraySize<1||i->arraySize>2||i->faceCount!=1||i->sampleCount!=1||i->mipCount!=1||!i->width||!i->height||i->width>4096||i->height>4096)return XR_ERROR_FEATURE_UNSUPPORTED;
    uint32_t n=0;auto values=formats(n);
    if(find(values,values+n,i->format)==values+n)return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    auto sc=make_unique<XrSwapchain_T>();
    if(i->createFlags&XR_SWAPCHAIN_CREATE_PROTECTED_CONTENT_BIT)return XR_ERROR_FEATURE_UNSUPPORTED;
    sc->count=i->createFlags&XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT?1:3;
    sc->depth=i->format==values[n-1]||(graphics==API::metal&&i->format==MTLPixelFormatDepth16Unorm);
    if((sc->depth&&(i->usageFlags&XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT))||
       (!sc->depth&&(i->usageFlags&XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT)))return XR_ERROR_SWAPCHAIN_FORMAT_UNSUPPORTED;
    sc->width=i->width;sc->height=i->height;sc->layers=i->arraySize;sc->format=i->format;
    if(graphics==API::vulkan){
        sc->vulkan=make_unique<VulkanImages>();
        if(!sc->vulkan->create(*i,device,sc->tex))return XR_ERROR_RUNTIME_FAILURE;
    }else if(graphics==API::opengl){
        sc->opengl=make_unique<GLImages>();
        if(!sc->opengl->create(gl->ctx,*i))return XR_ERROR_RUNTIME_FAILURE;
    }else{
        auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:(MTLPixelFormat)i->format width:i->width height:i->height mipmapped:NO];
        d.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead|MTLTextureUsagePixelFormatView;
        if(!sc->depth&&(i->usageFlags&XR_SWAPCHAIN_USAGE_UNORDERED_ACCESS_BIT))d.usage|=MTLTextureUsageShaderWrite;
        d.storageMode=MTLStorageModePrivate;
        if(i->arraySize>1){d.textureType=MTLTextureType2DArray;d.arrayLength=i->arraySize;}
        for(int j=0;j<sc->count;j++){auto& t=sc->tex[j];t=[device newTextureWithDescriptor:d];if(!t)return XR_ERROR_OUT_OF_MEMORY;}
    }
    *o=sc.release();chains.insert(*o);return XR_SUCCESS;
}
XrResult xrDestroySwapchain(XrSwapchain s){
    if(!chains.erase(s))return XR_ERROR_HANDLE_INVALID;
    delete s;return XR_SUCCESS;
}
XrResult xrEnumerateSwapchainImages(XrSwapchain s,uint32_t cap,uint32_t*n,XrSwapchainImageBaseHeader*o){
    if(!n||(cap&&!o))return XR_ERROR_VALIDATION_FAILURE;
    if(!chains.count(s))return XR_ERROR_HANDLE_INVALID;
    *n=s->count;if(!cap)return XR_SUCCESS;if(cap<*n)return XR_ERROR_SIZE_INSUFFICIENT;
    for(int j=0;j<s->count;j++){
        if(s->vulkan){
            auto& target=((XrSwapchainImageVulkanKHR*)o)[j];
            if(target.type!=XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR)return XR_ERROR_VALIDATION_FAILURE;
            target.image=s->vulkan->images[j];
        }else if(s->opengl){
            auto& target=((XrSwapchainImageOpenGLKHR*)o)[j];
            if(target.type!=XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR)return XR_ERROR_VALIDATION_FAILURE;
            target.image=s->opengl->names[j];
        }else {
            auto& target=((XrSwapchainImageMetalKHR*)o)[j];
            if(target.type!=XR_TYPE_SWAPCHAIN_IMAGE_METAL_KHR)return XR_ERROR_VALIDATION_FAILURE;
            target.texture=(__bridge void*)s->tex[j];
        }
    }
    return XR_SUCCESS;
}
XrResult xrAcquireSwapchainImage(XrSwapchain s,const XrSwapchainImageAcquireInfo*,uint32_t*o){
    if(!chains.count(s))return XR_ERROR_HANDLE_INVALID;
    if(!o)return XR_ERROR_VALIDATION_FAILURE;
    if(s->acquired.size()>=s->count||(s->count==1&&s->released>=0))return XR_ERROR_CALL_ORDER_INVALID;
    *o=s->next;s->acquired.push_back(*o);s->next=(s->next+1)%s->count;return XR_SUCCESS;
}
XrResult xrWaitSwapchainImage(XrSwapchain s,const XrSwapchainImageWaitInfo*){
    if(!chains.count(s))return XR_ERROR_HANDLE_INVALID;
    if(s->acquired.empty()||s->waited)return XR_ERROR_CALL_ORDER_INVALID;
    s->waited=true;return XR_SUCCESS;
}
XrResult xrReleaseSwapchainImage(XrSwapchain s,const XrSwapchainImageReleaseInfo*){
    if(!chains.count(s))return XR_ERROR_HANDLE_INVALID;
    if(!s->waited||s->acquired.empty())return XR_ERROR_CALL_ORDER_INVALID;
    s->released=s->acquired.front();s->acquired.pop_front();s->waited=false;return XR_SUCCESS;
}
XrResult xrWaitFrame(XrSession,const XrFrameWaitInfo*,XrFrameState* o){
    if(!running)return XR_ERROR_SESSION_NOT_RUNNING;
    if(!o)return XR_ERROR_VALIDATION_FAILURE;
    if(waiting)return XR_ERROR_CALL_ORDER_INVALID;
    const int64_t period=1000000000/liveHz.load();
    deadline=max(deadline+chrono::nanoseconds(period),Clock::now());
    this_thread::sleep_until(deadline);
    previous=current;
    if(!drainTracking()||encoder->failed)return XR_ERROR_SESSION_LOST;
    waiting=true;
    if(!stopping&&menuFocus!=bool(spatial.flags&MenuFocus)){
        menuFocus=spatial.flags&MenuFocus;
        events.push_back(menuFocus?XR_SESSION_STATE_VISIBLE:XR_SESSION_STATE_FOCUSED);
    }
    o->predictedDisplayTime=now()+period;o->predictedDisplayPeriod=period;o->shouldRender=!stopping;return XR_SUCCESS;
}
XrResult xrBeginFrame(XrSession,const XrFrameBeginInfo*){
    if(!running)return XR_ERROR_SESSION_NOT_RUNNING;
    if(!waiting)return XR_ERROR_CALL_ORDER_INVALID;
    waiting=false;bool discard=begun;begun=true;
    return discard?XR_FRAME_DISCARDED:XR_SUCCESS;
}
XrResult xrLocateViews(XrSession,const XrViewLocateInfo* i,XrViewState* state,uint32_t cap,uint32_t*n,XrView* views){
    *n=2;state->viewStateFlags=sample(i->space).valid?15:0;if(!cap)return XR_SUCCESS;if(cap<2)return XR_ERROR_SIZE_INSUFFICIENT;
    for(int k=0;k<2;k++){views[k].pose=mul(inv(base(i->space)),current.eye[k].pose);views[k].fov=current.eye[k].fov;}
    return XR_SUCCESS;
}
#include "Joints.h"
#include "Layers.h"
XrResult xrEndFrame(XrSession,const XrFrameEndInfo*end){
    if(!running)return XR_ERROR_SESSION_NOT_RUNNING;
    if(!begun)return XR_ERROR_CALL_ORDER_INVALID;
    if(!end)return XR_ERROR_VALIDATION_FAILURE;
    if(end->displayTime<=0)return XR_ERROR_TIME_INVALID;
    auto r=composeFrame(end);
    if(dynamicEnabled&&XR_SUCCEEDED(r)){
        // Apps opting in can vary the sub-image extent within a fixed swapchain.
        bool late=now()>end->displayTime;
        lateFrames=late?lateFrames+1:0;clearFrames=late?0:clearFrames+1;
        if(lateFrames>=4){renderScale=max(.65f,renderScale-.05f);lateFrames=0;}
        if(clearFrames>=90){renderScale=min(1.f,renderScale+.025f);clearFrames=0;}
    }
    if(XR_SUCCEEDED(r))begun=false;
    return r;
}
XrResult xrStringToPath(XrInstance,const char*s,XrPath*o){
    auto it=find(paths.begin(),paths.end(),s);*o=it-paths.begin();if(it==paths.end())paths.push_back(s);return XR_SUCCESS;
}
XrResult xrPathToString(XrInstance,XrPath id,uint32_t cap,uint32_t*n,char*o){
    if(!id||id>=paths.size())return XR_ERROR_PATH_INVALID;
    *n=paths[id].size()+1;
    if(!cap)return XR_SUCCESS;if(cap<*n)return XR_ERROR_SIZE_INSUFFICIENT;
    strcpy(o,paths[id].c_str());return XR_SUCCESS;
}
XrResult xrCreateActionSet(XrInstance,const XrActionSetCreateInfo* info,XrActionSet*o){
    if(!info||!o)return XR_ERROR_VALIDATION_FAILURE;
    *o=new XrActionSet_T{info->priority};groups.insert(*o);return XR_SUCCESS;
}
XrResult xrDestroyActionSet(XrActionSet g){
    if(!groups.erase(g))return XR_ERROR_HANDLE_INVALID;
    for(auto it=actions.begin();it!=actions.end();){
        auto a=*it;
        if(a->owner==g){it=actions.erase(it);delete a;}else ++it;
    }
    delete g;return XR_SUCCESS;
}
XrResult xrCreateAction(XrActionSet g,const XrActionCreateInfo* info,XrAction*o){
    if(!groups.count(g))return XR_ERROR_HANDLE_INVALID;
    if(g->attached)return XR_ERROR_ACTIONSETS_ALREADY_ATTACHED;
    if(!info||!o)return XR_ERROR_VALIDATION_FAILURE;
    *o=new XrAction_T{};(*o)->type=info->actionType;(*o)->owner=g;actions.insert(*o);return XR_SUCCESS;
}
XrResult xrDestroyAction(XrAction a){
    if(!actions.erase(a))return XR_ERROR_HANDLE_INVALID;
    delete a;return XR_SUCCESS;
}
XrResult xrSuggestInteractionProfileBindings(XrInstance,const XrInteractionProfileSuggestedBinding*i){
    auto profile=path(i->interactionProfile);
    // Core profiles for other devices are legal suggestions but are never selected.
    if(profile=="/interaction_profiles/htc/vive_controller" || profile=="/interaction_profiles/valve/index_controller" ||
       profile=="/interaction_profiles/microsoft/motion_controller")return XR_SUCCESS;
    if(profile!="/interaction_profiles/oculus/touch_controller"&&profile!="/interaction_profiles/khr/simple_controller")return XR_ERROR_PATH_UNSUPPORTED;
    for(unsigned j=0;j<i->countSuggestedBindings;j++){
        auto v=i->suggestedBindings[j];if(!actions.count(v.action))return XR_ERROR_HANDLE_INVALID;auto& dest=v.action->source[side(v.binding,v.action)];
        if(dest.empty()||profile.find("oculus")!=string::npos)dest=path(v.binding);
    }
    return XR_SUCCESS;
}
XrResult xrAttachSessionActionSets(XrSession,const XrSessionActionSetsAttachInfo* info){
    if(attached)return XR_ERROR_ACTIONSETS_ALREADY_ATTACHED;
    if(!info||!info->countActionSets||!info->actionSets)return XR_ERROR_VALIDATION_FAILURE;
    for(uint32_t j=0;j<info->countActionSets;j++)if(!groups.count(info->actionSets[j]))return XR_ERROR_HANDLE_INVALID;
    for(uint32_t j=0;j<info->countActionSets;j++)info->actionSets[j]->attached=true;
    attached=true;return XR_SUCCESS;
}
XrResult xrGetCurrentInteractionProfile(XrSession,XrPath,XrInteractionProfileState*o){
    if(!attached)return XR_ERROR_ACTIONSET_NOT_ATTACHED;
    return xrStringToPath(&instance,"/interaction_profiles/oculus/touch_controller",&o->interactionProfile);
}
static float value(const Hand& h,const string& name){
    auto match=[&](const char*s){return name.find(s)!=string::npos;};
    if(match("trigger")||match("select"))return h.trigger;
    if(match("squeeze"))return h.squeeze;
    if(match("thumbstick/x"))return h.x;if(match("thumbstick/y"))return h.y;
    if(match("thumbstick/click"))return (h.buttons>>2)&1;
    if(match("/a/")||match("/x/"))return h.buttons&1;
    if(match("/b/")||match("/y/"))return (h.buttons>>1)&1;
    return 0;
}
static int handIndex(XrPath p){
    if(!p)return 2;
    auto s=path(p);
    return s=="/user/hand/left"?0:s=="/user/hand/right"?1:-1;
}
static void commitReading(Reading& dst,Reading v,XrTime time){
    v.changed=v.active&&dst.active&&(v.x!=dst.x||v.y!=dst.y);
    v.time=!v.active?0:v.changed||!dst.active?time:dst.time;
    dst=v;
}
XrResult xrSyncActions(XrSession,const XrActionsSyncInfo* info){
    if(!info||(info->countActiveActionSets&&!info->activeActionSets))return XR_ERROR_VALIDATION_FAILURE;
    if(!attached)return XR_ERROR_ACTIONSET_NOT_ATTACHED;
    for(uint32_t j=0;j<info->countActiveActionSets;j++){
        auto v=info->activeActionSets[j];
        if(!groups.count(v.actionSet))return XR_ERROR_HANDLE_INVALID;
        if(!v.actionSet->attached)return XR_ERROR_ACTIONSET_NOT_ATTACHED;
        if(handIndex(v.subactionPath)<0)return XR_ERROR_PATH_UNSUPPORTED;
    }
    for(auto g:groups)g->mask=0;
    bool focused=running&&!menuFocus&&!stopping;
    if(focused)for(uint32_t j=0;j<info->countActiveActionSets;j++){
        auto v=info->activeActionSets[j];int index=handIndex(v.subactionPath);
        v.actionSet->mask|=index==2?3u:(1u<<index);
    }
    // Only the highest-priority active sets may consume a shared source.
    map<string,uint32_t> priority;
    for(auto a:actions)for(int j=0;j<2;j++)if((a->owner->mask&(1u<<j))&&!a->source[j].empty()){
        auto& winner=priority[a->source[j]];winner=max(winner,a->owner->priority);
    }
    const auto t=sampleAt?sampleAt:now();
    for(auto a:actions){
        Reading agg{};
        for(int j=0;j<2;j++){
            auto& binding=a->source[j];const auto& h=current.hand[j];Reading v{};
            v.active=(a->owner->mask&(1u<<j))&&!binding.empty()&&(h.buttons&24)&&priority[binding]==a->owner->priority;
            if(v.active){
                if(a->type==XR_ACTION_TYPE_VECTOR2F_INPUT){v.x=h.x;v.y=h.y;}
                else if(a->type==XR_ACTION_TYPE_POSE_INPUT)v.active=h.buttons&(binding.find("grip")!=string::npos?16:8);
                else {v.x=value(h,binding);if(a->type==XR_ACTION_TYPE_BOOLEAN_INPUT)v.x=v.x>.5f;}
            }
            commitReading(a->data[j],v,t);
            if(v.active&&(!agg.active||v.x*v.x+v.y*v.y>agg.x*agg.x+agg.y*agg.y))agg=v;
        }
        commitReading(a->data[2],agg,t);
    }
    return focused?XR_SUCCESS:XR_SESSION_NOT_FOCUSED;
}
static XrResult readValue(const XrActionStateGetInfo* i,XrActionType type,Reading& v){
    if(!i||!actions.count(i->action))return XR_ERROR_HANDLE_INVALID;
    if(i->action->type!=type)return XR_ERROR_ACTION_TYPE_MISMATCH;
    if(!i->action->owner->attached)return XR_ERROR_ACTIONSET_NOT_ATTACHED;
    int index=handIndex(i->subactionPath);
    if(index<0)return XR_ERROR_PATH_UNSUPPORTED;
    v=i->action->data[index];return XR_SUCCESS;
}
XrResult xrGetActionStateBoolean(XrSession,const XrActionStateGetInfo*i,XrActionStateBoolean*o){
    Reading v;auto rc=readValue(i,XR_ACTION_TYPE_BOOLEAN_INPUT,v);if(XR_FAILED(rc))return rc;
    o->isActive=v.active;o->currentState=v.x!=0;o->changedSinceLastSync=v.changed;o->lastChangeTime=v.time;return XR_SUCCESS;
}
XrResult xrGetActionStateFloat(XrSession,const XrActionStateGetInfo*i,XrActionStateFloat*o){
    Reading v;auto rc=readValue(i,XR_ACTION_TYPE_FLOAT_INPUT,v);if(XR_FAILED(rc))return rc;
    o->isActive=v.active;o->currentState=v.x;o->changedSinceLastSync=v.changed;o->lastChangeTime=v.time;return XR_SUCCESS;
}
XrResult xrGetActionStateVector2f(XrSession,const XrActionStateGetInfo*i,XrActionStateVector2f*o){
    Reading v;auto rc=readValue(i,XR_ACTION_TYPE_VECTOR2F_INPUT,v);if(XR_FAILED(rc))return rc;
    o->isActive=v.active;o->currentState={v.x,v.y};o->changedSinceLastSync=v.changed;o->lastChangeTime=v.time;return XR_SUCCESS;
}
XrResult xrGetActionStatePose(XrSession,const XrActionStateGetInfo*i,XrActionStatePose*o){
    Reading v;auto rc=readValue(i,XR_ACTION_TYPE_POSE_INPUT,v);if(XR_FAILED(rc))return rc;
    o->isActive=v.active;return XR_SUCCESS;
}
XrResult xrEnumerateBoundSourcesForAction(XrSession,const XrBoundSourcesForActionEnumerateInfo*i,uint32_t cap,uint32_t*n,XrPath*out){
    *n=0;for(auto &v:i->action->source)if(!v.empty()){if(*n<cap)xrStringToPath(&instance,v.c_str(),out+*n);++*n;}
    return cap&&cap<*n?XR_ERROR_SIZE_INSUFFICIENT:XR_SUCCESS;
}
XrResult xrGetInputSourceLocalizedName(XrSession,const XrInputSourceLocalizedNameGetInfo*i,uint32_t c,uint32_t*n,char*o){return xrPathToString(&instance,i->sourcePath,c,n,o);}
static XrResult feedback(const XrHapticActionInfo* info,Rumble pulse){
    if(!info||!actions.count(info->action))return XR_ERROR_HANDLE_INVALID;
    if(menuFocus)return XR_SESSION_NOT_FOCUSED;
    if(info->action->type!=XR_ACTION_TYPE_VIBRATION_OUTPUT)return XR_ERROR_ACTION_TYPE_MISMATCH;
    string restrictTo=path(info->subactionPath);
    if(info->subactionPath&&restrictTo!="/user/hand/left"&&restrictTo!="/user/hand/right")return XR_ERROR_PATH_UNSUPPORTED;
    for(int i=0;i<2;i++){
        string hand=i?"/user/hand/right":"/user/hand/left";
        if((!info->subactionPath||restrictTo==hand)&&info->action->source[i]==hand+"/output/haptic")pulse.mask|=1u<<i;
    }
    if(!encoder)return XR_ERROR_SESSION_NOT_RUNNING;
    if(!pulse.mask||!feedbackReady)return XR_SUCCESS;
    return encoder->vibrate(pulse)?XR_SUCCESS:XR_ERROR_SESSION_LOST;
}
XrResult xrApplyHapticFeedback(XrSession,const XrHapticActionInfo* info,const XrHapticBaseHeader* header){
    if(!header||header->type!=XR_TYPE_HAPTIC_VIBRATION)return XR_ERROR_VALIDATION_FAILURE;
    auto v=(const XrHapticVibration*)header;
    if(!isfinite(v->amplitude)||!isfinite(v->frequency)||v->frequency<0||
       (v->duration<=0&&v->duration!=XR_MIN_HAPTIC_DURATION))return XR_ERROR_VALIDATION_FAILURE;
    auto us=v->duration==XR_MIN_HAPTIC_DURATION?1u:(uint32_t)clamp<XrDuration>(v->duration/1000,2,2000000);
    return feedback(info,{0,clamp(v->amplitude,0.f,1.f),min(v->frequency,10000.f),us});
}
XrResult xrStopHapticFeedback(XrSession,const XrHapticActionInfo* info){return feedback(info,{});}
XrResult xrResultToString(XrInstance,XrResult r,char*out){snprintf(out,XR_MAX_RESULT_STRING_SIZE,"XrResult %d",r);return XR_SUCCESS;}
XrResult xrStructureTypeToString(XrInstance,XrStructureType t,char*out){snprintf(out,XR_MAX_STRUCTURE_NAME_SIZE,"XrStructureType %d",t);return XR_SUCCESS;}
extern "C" __attribute__((visibility("default"))) float lumenRenderScale(){return renderScale;}
XrResult xrGetInstanceProcAddr(XrInstance,const char*name,PFN_xrVoidFunction*out){
    *out=nullptr;
#define PROC(x) if(!strcmp(#x,name)){*out=(PFN_xrVoidFunction)x;return XR_SUCCESS;}
#include "Functions.inc"
    if(enabled(XR_EXT_HAND_TRACKING_EXTENSION_NAME)){
        PROC(xrCreateHandTrackerEXT) PROC(xrDestroyHandTrackerEXT) PROC(xrLocateHandJointsEXT)
    }
    if(!strcmp(name,"lumenRenderScale")){*out=(PFN_xrVoidFunction)lumenRenderScale;return XR_SUCCESS;}
    if(core11){PROC(xrLocateSpaces)}
    if(enabled(XR_KHR_LOCATE_SPACES_EXTENSION_NAME)&&!strcmp(name,"xrLocateSpacesKHR")){
        *out=(PFN_xrVoidFunction)xrLocateSpaces;return XR_SUCCESS;
    }
    if(enabled(XR_KHR_METAL_ENABLE_EXTENSION_NAME)){PROC(xrGetMetalGraphicsRequirementsKHR)}
    if(glEnabled()){PROC(xrGetOpenGLGraphicsRequirementsKHR)}
    if(enabled(XR_KHR_VULKAN_ENABLE_EXTENSION_NAME)){
        PROC(xrGetVulkanInstanceExtensionsKHR)
        PROC(xrGetVulkanDeviceExtensionsKHR)
        PROC(xrGetVulkanGraphicsDeviceKHR)
        PROC(xrGetVulkanGraphicsRequirementsKHR)
    }
    if(enabled(XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME)){
        PROC(xrCreateVulkanInstanceKHR)
        PROC(xrCreateVulkanDeviceKHR)
        PROC(xrGetVulkanGraphicsDevice2KHR)
        PROC(xrGetVulkanGraphicsRequirements2KHR)
    }
    return XR_ERROR_FUNCTION_UNSUPPORTED;
}
extern "C" __attribute__((visibility("default"))) XrResult xrNegotiateLoaderRuntimeInterface(const XrNegotiateLoaderInfo*i,XrNegotiateRuntimeRequest*o){
    if(i->minInterfaceVersion>1||i->maxInterfaceVersion<1)return XR_ERROR_INITIALIZATION_FAILED;
    o->runtimeInterfaceVersion=1;o->runtimeApiVersion=std::min(i->maxApiVersion,XrVersion(XR_MAKE_VERSION(1,1,0)));
    o->getInstanceProcAddr=xrGetInstanceProcAddr;return XR_SUCCESS;
}
