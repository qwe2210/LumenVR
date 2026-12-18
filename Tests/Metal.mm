// Lumen 1.6, arm64 and x86_64. Build with Tests/build-metal.sh.
// Public OpenXR entry points only. This small, single-purpose program uses
// fatal diagnostics for setup errors. An engine should unwind its own resources.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#define XR_USE_GRAPHICS_API_METAL
#include <openxr/openxr_platform.h>
#include "../Shared/Math.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <unistd.h>

#define CHECK(test) do { if(!(test)){fprintf(stderr,"%s failed at line %d\n",#test,__LINE__); exit(2);} } while(0)
#define XR(call) do { XrResult r_=(call); if(XR_FAILED(r_)){fprintf(stderr,"%s: %d at line %d\n",#call,r_,__LINE__);exit(3);} } while(0)
#include "Swapchains.h"
constexpr auto stereo = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;

#include "Panel.h"

// Example action with two subaction paths. The ring turns gold on either trigger.
struct Input {
    XrActionSet set{};
    XrAction trigger{},pulse{};
    bool held[2]{};
    XrPath hands[2]{};
    bool pressed = false;
    void attach(XrInstance xr, XrSession session) {
        auto path = [&](const char* name) {
            XrPath p; XR(xrStringToPath(xr, name, &p)); return p;
        };
        hands[0] = path("/user/hand/left");
        hands[1] = path("/user/hand/right");
        XrActionSetCreateInfo group{XR_TYPE_ACTION_SET_CREATE_INFO};
        strcpy(group.actionSetName, "gameplay");
        strcpy(group.localizedActionSetName, "Gameplay");
        XR(xrCreateActionSet(xr, &group, &set));
        XrActionCreateInfo action{XR_TYPE_ACTION_CREATE_INFO};
        strcpy(action.actionName, "select");
        strcpy(action.localizedActionName, "Select");
        action.actionType = XR_ACTION_TYPE_FLOAT_INPUT;
        action.countSubactionPaths = 2;
        action.subactionPaths = hands;
        XR(xrCreateAction(set, &action, &trigger));
        strcpy(action.actionName,"feedback");strcpy(action.localizedActionName,"Feedback");
        action.actionType=XR_ACTION_TYPE_VIBRATION_OUTPUT;
        XR(xrCreateAction(set,&action,&pulse));
        XrActionSuggestedBinding paths[] = {
            {pulse,path("/user/hand/left/output/haptic")},
            {pulse,path("/user/hand/right/output/haptic")},
            {trigger, path("/user/hand/left/input/trigger/value")},
            {trigger, path("/user/hand/right/input/trigger/value")}
        };
        XrInteractionProfileSuggestedBinding bindings{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        bindings.interactionProfile = path("/interaction_profiles/oculus/touch_controller");
        bindings.countSuggestedBindings = 4;
        bindings.suggestedBindings = paths;
        XR(xrSuggestInteractionProfileBindings(xr, &bindings));
        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO, nullptr, 1, &set};
        XR(xrAttachSessionActionSets(session, &attach));
    }
    void update(XrSession session) {
        XrActiveActionSet active{set, XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO, nullptr, 1, &active};
        XrResult result = xrSyncActions(session, &sync);
        if (result == XR_SESSION_NOT_FOCUSED) {
            if(pressed||getenv("LUMEN_LAYER_TEST"))fprintf(stderr,"XR input suspended\n");
            pressed=held[0]=held[1]=false;return;
        }
        XR(result);
        bool down = false;
        for (auto hand : hands) {
            XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO, nullptr, trigger, hand};
            XrActionStateFloat state{XR_TYPE_ACTION_STATE_FLOAT};
            XR(xrGetActionStateFloat(session, &get, &state));
            int i=hand==hands[1];
            bool fire=state.isActive&&state.currentState>.55f;
            if(fire&&!held[i]){
                XrHapticActionInfo out{XR_TYPE_HAPTIC_ACTION_INFO,nullptr,pulse,hand};
                XrHapticVibration fx{XR_TYPE_HAPTIC_VIBRATION,nullptr,65000000,0,.45f};
                XR(xrApplyHapticFeedback(session,&out,(const XrHapticBaseHeader*)&fx));
            }
            held[i]=fire;down|=fire;
        }
        if (down && !pressed) fprintf(stderr, "Trigger pressed\n");
        pressed = down;
    }
};

struct Metal : PanelRenderer {
    XrSession createSession(XrInstance xr, XrSystemId sys) {
        PFN_xrGetMetalGraphicsRequirementsKHR getRequirements = nullptr;
        XR(xrGetInstanceProcAddr(xr, "xrGetMetalGraphicsRequirementsKHR",
                                 (PFN_xrVoidFunction*)&getRequirements));
        CHECK(getRequirements);
        XrGraphicsRequirementsMetalKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_METAL_KHR};
        XR(getRequirements(xr, sys, &req));
        id<MTLDevice> device = (__bridge id<MTLDevice>)req.metalDevice;
        queue = [device newCommandQueue];
        CHECK(queue);
        XrGraphicsBindingMetalKHR binding{XR_TYPE_GRAPHICS_BINDING_METAL_KHR};
        binding.commandQueue = (__bridge void*)queue;
        XrSessionCreateInfo info{XR_TYPE_SESSION_CREATE_INFO, &binding, 0, sys};
        XrSession session{};
        XR(xrCreateSession(xr, &info, &session));
        return session;
    }
    void prepare(XrSession session, bool srgb) {
        uint32_t count = 0;
        XR(xrEnumerateSwapchainFormats(session, 0, &count, nullptr));
        std::vector<int64_t> formats(count);
        XR(xrEnumerateSwapchainFormats(session, count, &count, formats.data()));
        format = getenv("LUMEN_HALF_TEST") ? MTLPixelFormatRGBA16Float : srgb ? MTLPixelFormatBGRA8Unorm_sRGB : MTLPixelFormatBGRA8Unorm;
        CHECK(std::find(formats.begin(), formats.end(), int64_t(format)) != formats.end());
        preparePipeline();
    }
};

struct EyeTarget {
    XrSwapchain chain{};
    XrExtent2Di size{};
    std::vector<XrSwapchainImageMetalKHR> images;
    void create(XrSession session, const XrViewConfigurationView& cfg, MTLPixelFormat fmt) {
        XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        sc.format = fmt;
        sc.width = cfg.recommendedImageRectWidth;
        sc.height = cfg.recommendedImageRectHeight;
        sc.arraySize = sc.faceCount = sc.sampleCount = sc.mipCount = 1;
        size = {int32_t(sc.width), int32_t(sc.height)};
        XR(xrCreateSwapchain(session, &sc, &chain));
        uint32_t n = 0;
        XR(xrEnumerateSwapchainImages(chain, 0, &n, nullptr));
        CHECK(n);
        images.resize(n, {XR_TYPE_SWAPCHAIN_IMAGE_METAL_KHR});
        XR(xrEnumerateSwapchainImages(chain, n, &n, (XrSwapchainImageBaseHeader*)images.data()));
    }
    XrCompositionLayerProjectionView render(Metal& gpu, const XrView& view, BoardView board,float scale) {
        uint32_t index = 0;
        XrSwapchainImageAcquireInfo ac{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, nullptr, XR_INFINITE_DURATION};
        XrSwapchainImageReleaseInfo re{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        XR(xrAcquireSwapchainImage(chain, &ac, &index));
        XR(xrWaitSwapchainImage(chain, &wi));
        XrExtent2Di renderSize{int(size.width*scale)&~1,int(size.height*scale)&~1};
        gpu.draw((__bridge id<MTLTexture>)images[index].texture, board,renderSize.width,renderSize.height);
        XR(xrReleaseSwapchainImage(chain, &re));
        XrCompositionLayerProjectionView p{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        p.pose = view.pose;
        p.fov = view.fov;
        p.subImage = {chain, {{0,0}, renderSize}, 0};
        return p;
    }
};

#ifdef LUMEN_LAYERS
#include "XRLayers.h"
#endif
int main(int argc, char** argv) {
    @autoreleasepool {
        if (!getenv("XR_RUNTIME_JSON") || !getenv("LUMEN_FD")) {
            fprintf(stderr, "Start via the Lumen application library or Tests/smoke.py\n");
            return 1;
        }
        const char* ext = XR_KHR_METAL_ENABLE_EXTENSION_NAME;
        uint32_t n = 0;
        XR(xrEnumerateInstanceExtensionProperties(nullptr, 0, &n, nullptr));
        std::vector<XrExtensionProperties> exts(n, {XR_TYPE_EXTENSION_PROPERTIES});
        XR(xrEnumerateInstanceExtensionProperties(nullptr, n, &n, exts.data()));
        CHECK(std::any_of(exts.begin(), exts.end(), [&](const auto& e){
            return !strcmp(e.extensionName, ext);
        }));
        XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
        strcpy(ci.applicationInfo.applicationName, "Lumen Metal");
        ci.applicationInfo.apiVersion = XR_MAKE_VERSION(1,0,34);
        ci.enabledExtensionCount = 1;
        ci.enabledExtensionNames = &ext;
        bool probeHands=getenv("LUMEN_JOINT_TEST");
        const char* jointExtensions[]={ext,XR_EXT_HAND_TRACKING_EXTENSION_NAME,XR_KHR_COMPOSITION_LAYER_DEPTH_EXTENSION_NAME};
        if(probeHands){ci.enabledExtensionCount=3;ci.enabledExtensionNames=jointExtensions;}
#ifdef LUMEN_LAYERS
        const char* all[]={ext,XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME,XR_KHR_COMPOSITION_LAYER_COLOR_SCALE_BIAS_EXTENSION_NAME};
        ci.enabledExtensionCount=3;ci.enabledExtensionNames=all;ci.applicationInfo.apiVersion=XR_MAKE_VERSION(1,1,0);
#endif
        XrInstance xr{};
        XR(xrCreateInstance(&ci, &xr));
        float (*scale)()=nullptr;
        if(getenv("LUMEN_DYNAMIC")&&atoi(getenv("LUMEN_DYNAMIC"))){
            XR(xrGetInstanceProcAddr(xr,"lumenRenderScale",(PFN_xrVoidFunction*)&scale));
            CHECK(scale&&scale()>0&&scale()<=1);
        }
        XrInstanceProperties props{XR_TYPE_INSTANCE_PROPERTIES};
        XR(xrGetInstanceProperties(xr, &props));
        fprintf(stderr, "Runtime: %s\n", props.runtimeName);
        XrSystemGetInfo info{XR_TYPE_SYSTEM_GET_INFO, nullptr, XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
        XrSystemId sys{};
        XR(xrGetSystem(xr, &info, &sys));
        Metal gpu{};
        XrSession session = gpu.createSession(xr, sys);
        if(getenv("LUMEN_HALF_TEST"))probeSwapchains(session,MTLPixelFormatRGBA16Float,MTLPixelFormatDepth32Float);
        PFN_xrCreateHandTrackerEXT createHand{};
        PFN_xrLocateHandJointsEXT locateHand{};
        PFN_xrDestroyHandTrackerEXT destroyHand{};
        XrHandTrackerEXT trackers[2]{};
        if(probeHands){
            XR(xrGetInstanceProcAddr(xr,"xrCreateHandTrackerEXT",(PFN_xrVoidFunction*)&createHand));
            XR(xrGetInstanceProcAddr(xr,"xrLocateHandJointsEXT",(PFN_xrVoidFunction*)&locateHand));
            XR(xrGetInstanceProcAddr(xr,"xrDestroyHandTrackerEXT",(PFN_xrVoidFunction*)&destroyHand));
            for(int j=0;j<2;j++){
                XrHandTrackerCreateInfoEXT c{XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT};
                c.hand=j?XR_HAND_RIGHT_EXT:XR_HAND_LEFT_EXT;c.handJointSet=XR_HAND_JOINT_SET_DEFAULT_EXT;
                XR(createHand(session,&c,&trackers[j]));
            }
            probeSwapchains(session,MTLPixelFormatRGB10A2Unorm,MTLPixelFormatDepth16Unorm);
        }
        Input input;
        input.attach(xr, session);
        XrReferenceSpaceCreateInfo ref{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        ref.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        ref.poseInReferenceSpace.orientation.w = 1;
        XrSpace space{};
        XR(xrCreateReferenceSpace(session, &ref, &space));
        gpu.prepare(session, !(argc > 1 && !strcmp(argv[1], "linear")));
        XrViewConfigurationView cfg[2] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
        XR(xrEnumerateViewConfigurationViews(xr, sys, stereo, 2, &n, cfg));
        CHECK(n == 2);
        EyeTarget targets[2];
        for (int i=0; i<2; ++i) targets[i].create(session, cfg[i], gpu.format);

#ifdef LUMEN_LAYERS
        DemoLayers layers;layers.create(xr,session,space,gpu);
#endif
        Board board;
        int frame = 0;
        bool running = false, quit = false;
        while (!quit) @autoreleasepool {
            for (;;) {
                XrEventDataBuffer evt{XR_TYPE_EVENT_DATA_BUFFER};
                XrResult poll = xrPollEvent(xr, &evt);
                if (poll == XR_EVENT_UNAVAILABLE) break;
                XR(poll);
                if (evt.type == XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {quit = true; break;}
                if (evt.type != XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
                auto state = ((XrEventDataSessionStateChanged*)&evt)->state;
                if (state == XR_SESSION_STATE_READY && !running) {
                    XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO, nullptr, stereo};
                    XR(xrBeginSession(session, &begin));
                    running = true;
                } else if (state == XR_SESSION_STATE_STOPPING) {
                    if (running) XR(xrEndSession(session));
                    running = false;
                } else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) {
                    quit = true;
                    break;
                }
            }
            if (quit) break;
            if (!running) {usleep(2000); continue;}
            XrFrameState state{XR_TYPE_FRAME_STATE};
            XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
            XrResult result = xrWaitFrame(session, &wait, &state);
            if (result == XR_ERROR_SESSION_LOST || result == XR_SESSION_LOSS_PENDING) break;
            XR(result);
            XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
            XR(xrBeginFrame(session, &begin));
            // The test-only app opts in to the PCM pipe. Feed deterministic
            // stereo samples to the loopback tests without capturing a user app.
            if(getenv("LUMEN_SOUND")){
                int16_t pcm[480*2];
                for(int n=0;n<480;n++){pcm[2*n]=n%48<24?96:-96;pcm[2*n+1]=-pcm[2*n];}
                int hz=std::max(1,int(llround(1e9/state.predictedDisplayPeriod)));
                int packets=((frame+1)*100)/hz-(frame*100)/hz;
                for(int n=0;n<packets;n++)fwrite(pcm,1,sizeof pcm,stdout);
                fflush(stdout);
            }
            input.update(session);
            if(probeHands)for(int j=0;j<2;++j){
                XrHandJointsLocateInfoEXT info{XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT,nullptr,space,state.predictedDisplayTime};
                XrHandJointLocationEXT joints[26]{};
                XrHandJointLocationsEXT result{XR_TYPE_HAND_JOINT_LOCATIONS_EXT,nullptr,0,26,joints};
                XR(locateHand(trackers[j],&info,&result));
                if(frame==15||frame==78){
                    CHECK(result.isActive&&joints[25].locationFlags==15);
                    CHECK(fabs(joints[25].pose.position.x-(j?.2f:-.2f))<.001f);
                    CHECK(fabs(joints[25].pose.position.y-.25f)<.001f);
                    fprintf(stderr,"Joint test active on hand %d at %d\n",j,int(frame));
                }
                if(frame==47){
                    CHECK(!result.isActive&&!joints[25].locationFlags);
                    fprintf(stderr,"Joint test cleared stale hand %d\n",j);
                }
            }
            XrCompositionLayerProjectionView proj[2]{};
            XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION, nullptr, 0, space, 2, proj};
            auto* base = (const XrCompositionLayerBaseHeader*)&layer;
            XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO, nullptr, state.predictedDisplayTime,
                               XR_ENVIRONMENT_BLEND_MODE_OPAQUE, 0, nullptr};
            if (state.shouldRender) {
                XrViewLocateInfo loc{XR_TYPE_VIEW_LOCATE_INFO, nullptr, stereo, state.predictedDisplayTime, space};
                XrViewState vs{XR_TYPE_VIEW_STATE};
                XrView views[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
                XR(xrLocateViews(session, &loc, &vs, 2, &n, views));
                constexpr auto valid = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
                if (n == 2 && (vs.viewStateFlags & valid) == valid) {
                    if (!frame) board.place(views);
                    for (int eye=0; eye<2; ++eye) {
                        auto b = board.project(views[eye], frame);
                        b.right.w = input.pressed ? 1.f : 0.f;
                        proj[eye] = targets[eye].render(gpu, views[eye], b,scale?scale():1.f);
                    }
                    end.layerCount = 1;
                    end.layers = &base;
#ifdef LUMEN_LAYERS
                    layers.submit(session,space,end,frame,input.pressed);
#endif
                    ++frame;
                }
            }
            result = xrEndFrame(session, &end);
            if (result == XR_ERROR_SESSION_LOST || result == XR_SESSION_LOSS_PENDING) break;
            XR(result);
        }
        auto done = [gpu.queue commandBuffer];
        [done commit];
        [done waitUntilCompleted];
#ifdef LUMEN_LAYERS
        layers.destroy();
#endif
        for (auto& target : targets) XR(xrDestroySwapchain(target.chain));
        XR(xrDestroySpace(space));
        if(probeHands)for(auto tracker:trackers)XR(destroyHand(tracker));
        XR(xrDestroySession(session));
        XR(xrDestroyAction(input.trigger));
        XR(xrDestroyAction(input.pulse));
        XR(xrDestroyActionSet(input.set));
        XR(xrDestroyInstance(xr));
        return 0;
    }
}
