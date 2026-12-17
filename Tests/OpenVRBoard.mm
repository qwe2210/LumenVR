// Headset-safe world-locked calibration panel. No OpenXR loader or Lumen IPC.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <simd/simd.h>
#include <OpenVR/openvr.h>
#include "../Shared/Math.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(test) do{if(!(test)){fprintf(stderr,"%s failed at line %d\n",#test,__LINE__);exit(2);}}while(0)
#include "Panel.h"
#include "LayerArt.h"
using namespace vr;
static Pose transform(const HmdMatrix34_t& v){
    simd_float3x3 basis;
    for(int col=0;col<3;++col)basis.columns[col]=simd_make_float3(v.m[0][col],v.m[1][col],v.m[2][col]);
    auto q=simd_quaternion(basis).vector;
    return {{q.x,q.y,q.z,q.w},{v.m[0][3],v.m[1][3],v.m[2][3]}};
}
int main(){
    @autoreleasepool {
        EVRInitError error{};
        auto system=VR_Init(&error,VRApplication_Scene);
        if(!system){fprintf(stderr,"%s\n",VR_GetVRInitErrorAsEnglishDescription(error));return 1;}
        auto comp=VRCompositor();CHECK(comp);
        fprintf(stderr,"Runtime: %s\n",system->GetRuntimeVersion());
        uint32_t w,h;system->GetRecommendedRenderTargetSize(&w,&h);
        PanelRenderer gpu;gpu.queue=[MTLCreateSystemDefaultDevice() newCommandQueue];
        gpu.format=MTLPixelFormatBGRA8Unorm_sRGB;gpu.preparePipeline();
        auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:gpu.format width:w height:h mipmapped:NO];
        d.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;d.storageMode=MTLStorageModePrivate;
        id<MTLTexture> tex[2]={[gpu.queue.device newTextureWithDescriptor:d],[gpu.queue.device newTextureWithDescriptor:d]};
        auto overlay=VROverlay();CHECK(overlay);
        LayerArt art(true);
        VROverlayHandle_t panels[2]{};bool held[2]{};
        for(int i=0;i<2;++i){
            auto& handle=panels[i];
            const char* key=i?"lumen.hint":"lumen.title";
            CHECK(!overlay->CreateOverlay(key,key,&handle));
            VROverlayHandle_t found=0;CHECK(!overlay->FindOverlay(key,&found)&&found==handle);
            if(i)CHECK(!overlay->SetOverlayRaw(handle,art.pixels.data(),LayerArt::width,LayerArt::height,4));
            else{
                auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB
                                width:LayerArt::width height:LayerArt::height mipmapped:NO];
                id<MTLTexture> img=[gpu.queue.device newTextureWithDescriptor:desc];
                [img replaceRegion:MTLRegionMake2D(0,0,img.width,img.height) mipmapLevel:0
                         withBytes:art.pixels.data() bytesPerRow:4*img.width];
                Texture_t view{(__bridge void*)img,TextureType_Metal,ColorSpace_Gamma};
                CHECK(!overlay->SetOverlayTexture(handle,&view));
            }
            VRTextureBounds_t area{0,i*.5f,1,(i+1)*.5f};
            CHECK(!overlay->SetOverlayTextureBounds(handle,&area));
            CHECK(!overlay->SetOverlayWidthInMeters(handle,i?1.29f:1.16f));
            CHECK(!overlay->SetOverlaySortOrder(handle,i));
            if(i){
                HmdMatrix34_t t={{{1,0,0,0},{0,1,0,-.69f},{0,0,1,-1.5f}}};
                CHECK(!overlay->SetOverlayTransformTrackedDeviceRelative(handle,0,&t));
                CHECK(!overlay->SetOverlayCurvature(handle,.86f/(2*M_PI)));
            }
            CHECK(!overlay->ShowOverlay(handle)&&overlay->IsOverlayVisible(handle));
        }
        Board board;int frame=0;bool pressed=false;
        TrackedDevicePose_t samples[3]{};
        while(!comp->WaitGetPoses(samples,3,nullptr,0)){
            @autoreleasepool {
                if(!samples[0].bPoseIsValid)continue;
                bool down=false;
                for(uint32_t hand=1;hand<=2;++hand){
                    VRControllerState_t state{};
                    bool fire=system->GetControllerState(hand,&state,sizeof state)&&state.rAxis[1].x>.55f;
                    if(fire&&!held[hand-1])system->TriggerHapticPulse(hand,0,3900);
                    held[hand-1]=fire;down|=fire;
                }
                if(down&&!pressed)fprintf(stderr,"Trigger pressed\n");
                if(pressed!=down)CHECK(!overlay->SetOverlayColor(panels[1],down?.25f:1.f,1,1));
                pressed=down;
                if(getenv("LUMEN_LAYER_TEST")){
                    int sample=lroundf(samples[0].mDeviceToAbsoluteTracking.m[2][3]*10000);
                    for(int i=0;i<2;++i){
                        bool hidden=(!i&&sample>=22&&sample<35)||(sample>=61&&sample<70);
                        if(hidden)CHECK(!overlay->HideOverlay(panels[i]));
                        else CHECK(!overlay->ShowOverlay(panels[i]));
                    }
                    if(system->ShouldApplicationPause()){
                        CHECK(!system->IsInputAvailable()&&!pressed);
                        fprintf(stderr,"VR input suspended\n");
                    }
                }
                XrView views[2]{};
                auto head=transform(samples[0].mDeviceToAbsoluteTracking);
                for(int i=0;i<2;++i){
                    float l,r,t,b;auto side=EVREye(i);
                    system->GetProjectionRaw(side,&l,&r,&t,&b);
                    views[i].pose=mul(head,transform(system->GetEyeToHeadTransform(side)));
                    views[i].fov={atanf(l),atanf(r),atanf(b),atanf(t)};
                }
                if(!frame){
                    board.place(views);
                    auto m=samples[0].mDeviceToAbsoluteTracking;
                    for(int j=0;j<3;j++)m.m[j][3]+=.8f*m.m[j][1]-1.85f*m.m[j][2];
                    CHECK(!overlay->SetOverlayTransformAbsolute(panels[0],comp->GetTrackingSpace(),&m));
                    VROverlayIntersectionParams_t ray{};ray.eOrigin=comp->GetTrackingSpace();
                    for(int j=0;j<3;j++){ray.vSource.v[j]=m.m[j][3]+m.m[j][2];ray.vDirection.v[j]=-m.m[j][2];}
                    VROverlayIntersectionResults_t hit{};
                    CHECK(overlay->ComputeOverlayIntersection(panels[0],&ray,&hit)&&fabsf(hit.fDistance-1)<.001f);
                    fprintf(stderr,"Overlay intersection OK\n");
                }
                id<MTLCommandBuffer> done=nil;
                for(int i=0;i<2;++i){
                    auto params=board.project(views[i],frame);params.right.w=pressed?1:0;
                    done=gpu.draw(tex[i],params);
                }
                [done waitUntilCompleted];
                CHECK(done.status==MTLCommandBufferStatusCompleted);
                for(int i=0;i<2;++i){
                    Texture_t eye{(__bridge void*)tex[i],TextureType_Metal,ColorSpace_Gamma};
                    CHECK(comp->Submit(EVREye(i),&eye)==VRCompositorError_None);
                }
                ++frame;
            }
        }
        for(auto h:panels)CHECK(!overlay->DestroyOverlay(h));
        VR_Shutdown();
    }
}
