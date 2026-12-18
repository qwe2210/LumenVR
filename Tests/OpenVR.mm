// An independent OpenVR app. It has no Lumen headers or IPC knowledge.
#define GL_SILENCE_DEPRECATION
#import <Metal/Metal.h>
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <OpenVR/openvr.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <vulkan/vulkan.h>
using namespace vr;
struct VkTest {
    VkInstance instance{};VkDevice device{};VkPhysicalDevice gpu{};VkQueue queue{};
    VkImage image[2]{};VkDeviceMemory mem[2]{};VRVulkanTextureData_t desc[2]{};
    void init(IVRSystem* system){
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_1;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;
        assert(!vkCreateInstance(&ci,nullptr,&instance));
        uint64_t out=0;system->GetOutputDevice(&out,TextureType_Vulkan,instance);
        gpu=(VkPhysicalDevice)out;assert(gpu);
        float p=1;
        VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};q.pQueuePriorities=&p;q.queueCount=1;
        VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&q;
        const char* exts[]={"VK_EXT_metal_objects","VK_KHR_portability_subset"};
        dc.enabledExtensionCount=2;dc.ppEnabledExtensionNames=exts;
        assert(!vkCreateDevice(gpu,&dc,nullptr,&device));vkGetDeviceQueue(device,0,0,&queue);
        VkPhysicalDeviceMemoryProperties props;vkGetPhysicalDeviceMemoryProperties(gpu,&props);
        for(int i=0;i<2;++i){
            VkExportMetalObjectCreateInfoEXT exportInfo{VK_STRUCTURE_TYPE_EXPORT_METAL_OBJECT_CREATE_INFO_EXT};
            exportInfo.exportObjectType=VK_EXPORT_METAL_OBJECT_TYPE_METAL_TEXTURE_BIT_EXT;
            VkImageCreateInfo c{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,&exportInfo};
            c.imageType=VK_IMAGE_TYPE_2D;c.extent={64,64,1};c.format=VK_FORMAT_R8G8B8A8_UNORM;c.arrayLayers=c.mipLevels=1;
            c.samples=VK_SAMPLE_COUNT_1_BIT;c.tiling=VK_IMAGE_TILING_LINEAR;c.initialLayout=VK_IMAGE_LAYOUT_PREINITIALIZED;
            c.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
            assert(!vkCreateImage(device,&c,nullptr,&image[i]));
            VkMemoryRequirements req{};vkGetImageMemoryRequirements(device,image[i],&req);
            VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};a.allocationSize=req.size;
            const auto flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            for(;a.memoryTypeIndex<props.memoryTypeCount;++a.memoryTypeIndex){
                if((req.memoryTypeBits&(1u<<a.memoryTypeIndex))&&(props.memoryTypes[a.memoryTypeIndex].propertyFlags&flags)==flags)break;
            }
            assert(a.memoryTypeIndex<props.memoryTypeCount&&!vkAllocateMemory(device,&a,nullptr,&mem[i]));
            assert(!vkBindImageMemory(device,image[i],mem[i],0));
            VkImageSubresource sub{VK_IMAGE_ASPECT_COLOR_BIT};VkSubresourceLayout l{};
            vkGetImageSubresourceLayout(device,image[i],&sub,&l);
            void *data;assert(!vkMapMemory(device,mem[i],0,VK_WHOLE_SIZE,0,&data));
            for(int y=0;y<64;y++)for(int x=0;x<64;x++)((uint32_t*)((char*)data+l.offset+y*l.rowPitch))[x]=i?0xffff0000:0xff0000ff;
            vkUnmapMemory(device,mem[i]);
            desc[i]={(uint64_t)image[i],device,gpu,instance,queue,0,64,64,c.format,1};
        }
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        VkCommandPool pool;assert(!vkCreateCommandPool(device,&poolInfo,nullptr,&pool));
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};alloc.commandPool=pool;alloc.commandBufferCount=1;
        VkCommandBuffer cmd;assert(!vkAllocateCommandBuffers(device,&alloc,&cmd));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};assert(!vkBeginCommandBuffer(cmd,&begin));
        for(auto im:image){
            VkImageMemoryBarrier bar{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            bar.srcAccessMask=VK_ACCESS_HOST_WRITE_BIT;bar.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
            bar.oldLayout=VK_IMAGE_LAYOUT_PREINITIALIZED;bar.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            bar.image=im;bar.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_HOST_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&bar);
        }
        assert(!vkEndCommandBuffer(cmd));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
        assert(!vkQueueSubmit(queue,1,&submit,nullptr));assert(!vkQueueWaitIdle(queue));vkDestroyCommandPool(device,pool,nullptr);
    }
    ~VkTest(){
        if(!device)return;
        for(int i=0;i<2;i++){vkDestroyImage(device,image[i],nullptr);vkFreeMemory(device,mem[i],nullptr);}
        vkDestroyDevice(device,nullptr);vkDestroyInstance(instance,nullptr);
    }
};
int main(int argc,char**argv){
    @autoreleasepool {
        EVRInitError e{};
        auto system=VR_Init(&e,VRApplication_Scene);
        if(!system){fprintf(stderr,"OpenVR init: %d %s\n",e,VR_GetVRInitErrorAsEnglishDescription(e));return 2;}
        auto comp=VRCompositor();auto input=VRInput();assert(comp&&input&&VR_IsHmdPresent());
        uint32_t w=0,h=0;system->GetRecommendedRenderTargetSize(&w,&h);assert(w&&h);
        for(auto ver:{"FnTable:IVRSystem_019","FnTable:IVRSystem_020","FnTable:IVRSystem_021","FnTable:IVRSystem_022","FnTable:IVRSystem_023","FnTable:IVRSystem_026"}){
            auto table=(void**)VR_GetGenericInterface(ver,&e);assert(table&&!e);
            uint32_t a=0,b=0;((void(*)(uint32_t*,uint32_t*))table[0])(&a,&b);assert(a==w&&b==h);
        }
        auto compat=(void**)VR_GetGenericInterface("FnTable:IVRCompositor_022",&e);
        assert(compat&&!e);
        using LegacySubmit=EVRCompositorError(*)(EVREye,const Texture_t*,const VRTextureBounds_t*,EVRSubmitFlags);
        auto submit=(LegacySubmit)compat[5];
        assert(!VR_GetGenericInterface("IVRSystem_999",&e)&&e);
        assert(!input->SetActionManifestPath(argv[2]));
        VRActiveActionSet_t set{};VRActionHandle_t fire{},pull{},aim{},buzz{},skeleton{};VRInputValueHandle_t hand{};
        assert(!input->GetActionSetHandle("/actions/play",&set.ulActionSet));
        assert(!input->GetActionHandle("/actions/play/in/Fire",&fire));
        assert(!input->GetActionHandle("/actions/play/in/Pull",&pull));
        assert(!input->GetActionHandle("/actions/play/in/Aim",&aim));
        assert(!input->GetActionHandle("/actions/play/out/pulse",&buzz));
        assert(!input->GetInputSourceHandle("/user/hand/right",&hand));
        assert(!input->GetActionHandle("/actions/play/in/Hand",&skeleton));
        uint32_t bones=0;BoneIndex_t parents[31]{};
        assert(!input->GetBoneCount(skeleton,&bones)&&bones==31);
        assert(!input->GetBoneHierarchy(skeleton,parents,31)&&parents[0]==-1&&parents[7]==6);
        int observed=0;
        Texture_t eyes[2]{};id<MTLTexture> tex[2];CGLContextObj ctx=nullptr;GLuint names[2];VkTest vk;
        bool vulkan=!strcmp(argv[1],"Vulkan"),opengl=!strcmp(argv[1],"OpenGL");
        if(vulkan)vk.init(system);
        if(opengl){
            CGLPixelFormatAttribute attrs[]={kCGLPFAOpenGLProfile,(CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core,kCGLPFAAccelerated,(CGLPixelFormatAttribute)0};
            CGLPixelFormatObj fmt;GLint n=0;assert(!CGLChoosePixelFormat(attrs,&fmt,&n));
            assert(!CGLCreateContext(fmt,nullptr,&ctx));CGLReleasePixelFormat(fmt);CGLSetCurrentContext(ctx);glGenTextures(2,names);
        }
        for(int i=0;i<2;i++){
            uint32_t pixels[64*64];for(auto& x:pixels)x=i?0xffff0000:0xff0000ff;
            if(opengl){
                glBindTexture(GL_TEXTURE_2D,names[i]);
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,64,64,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
                eyes[i]={(void*)(uintptr_t)names[i],TextureType_OpenGL,ColorSpace_Gamma};
            }else if(vulkan)eyes[i]={&vk.desc[i],TextureType_Vulkan,ColorSpace_Gamma};
            else{
                auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:64 height:64 mipmapped:NO];
                tex[i]=[MTLCreateSystemDefaultDevice() newTextureWithDescriptor:desc];
                [tex[i] replaceRegion:MTLRegionMake2D(0,0,64,64) mipmapLevel:0 withBytes:pixels bytesPerRow:256];
                eyes[i]={(__bridge void*)tex[i],TextureType_Metal,ColorSpace_Gamma};
            }
        }
        auto layers=VROverlay();assert(layers);
        VROverlayHandle_t panel=0;
        assert(!layers->CreateOverlay("lumen.probe","Texture probe",&panel));
        for(auto ver:{"FnTable:IVROverlay_024","FnTable:IVROverlay_026","FnTable:IVROverlay_027","FnTable:IVROverlay_028"}){
            auto table=(void**)VR_GetGenericInterface(ver,&e);assert(table&&!e);
            using Find=EVROverlayError(*)(const char*,VROverlayHandle_t*);
            VROverlayHandle_t found=0;
            assert(!((Find)table[0])("lumen.probe",&found)&&found==panel);
        }
        HmdMatrix34_t t={{{1,0,0,0},{0,1,0,.62f},{0,0,1,-1.4f}}};
        assert(!layers->SetOverlayTransformTrackedDeviceRelative(panel,0,&t));
        assert(!layers->SetOverlayWidthInMeters(panel,.75f));
        assert(!layers->SetOverlayTexture(panel,&eyes[0]));
        uint32_t tw=0,th=0;
        assert(!layers->GetOverlayTextureSize(panel,&tw,&th)&&tw==64&&th==64);
        assert(!layers->ShowOverlay(panel));
        bool fired=false;unsigned frames=0;
        TrackedDevicePose_t poses[3];
        while(!comp->WaitGetPoses(poses,3,nullptr,0)){
            assert(poses[0].bPoseIsValid);
            assert(!input->UpdateActionState(&set,sizeof set,1));
            InputSkeletalActionData_t handState{};
            assert(!input->GetSkeletalActionData(skeleton,&handState,sizeof handState));
            VRBoneTransform_t fingers[31]{};
            auto status=input->GetSkeletalBoneData(skeleton,VRSkeletalTransformSpace_Model,VRSkeletalMotionRange_WithoutController,fingers,31);
            if(handState.bActive){
                assert(!status&&handState.activeOrigin==hand);
                assert(fingers[7].position.v[1]>.069f&&fingers[7].position.v[1]<.071f);
                assert(!input->GetSkeletalBoneData(skeleton,VRSkeletalTransformSpace_Parent,VRSkeletalMotionRange_WithoutController,fingers,31));
                assert(fingers[7].position.v[1]>.009f&&fingers[7].position.v[1]<.011f);
                if(observed==0||observed==2)observed++;
            }else{
                assert(status==VRInputError_NoData);
                if(observed==1)observed++;
            }
            InputDigitalActionData_t d{};InputAnalogActionData_t a{};InputPoseActionData_t p{};
            assert(!input->GetDigitalActionData(fire,&d,sizeof d,hand));
            assert(!input->GetAnalogActionData(pull,&a,sizeof a,hand));
            assert(!input->GetPoseActionDataForNextFrame(aim,TrackingUniverseStanding,&p,sizeof p,hand));
            if(d.bState&&d.bChanged){
                VRControllerState_t state{};assert(system->GetControllerState(2,&state,sizeof state));
                assert(d.bActive&&a.x>.9f&&p.pose.bPoseIsValid&&state.rAxis[1].x>.9f);
                for(auto ver:{"FnTable:IVRInput_004","FnTable:IVRInput_005","FnTable:IVRInput_006",
                              "FnTable:IVRInput_007","FnTable:IVRInput_010","FnTable:IVRInput_011"}){
                    auto table=(void**)VR_GetGenericInterface(ver,&e);assert(table&&!e);
                    using Read=EVRInputError(*)(VRActionHandle_t,InputDigitalActionData_t*,uint32_t,VRInputValueHandle_t);
                    InputDigitalActionData_t check{};
                    assert(!((Read)table[5])(fire,&check,sizeof check,hand)&&check.bState&&check.bChanged);
                }
                assert(poses[2].vVelocity.v[0]==5.f);
                float w=0,h=0;assert(VRChaperone()->GetPlayAreaSize(&w,&h)&&w==2&&h==3);
                system->TriggerHapticPulse(1,0,1500);
                assert(!input->TriggerHapticVibrationAction(buzz,0,.125f,80,.5f,hand));
                fired=true;
            }
            VRTextureBounds_t bounds{0,0,1,1};
            assert(!comp->Submit(Eye_Left,eyes,&bounds));
            assert(comp->Submit(Eye_Left,eyes)==VRCompositorError_AlreadySubmitted);
            if(frames%2)assert(!submit(Eye_Right,eyes+1,nullptr,Submit_Default));
            else assert(!comp->Submit(Eye_Right,eyes+1));
            if(frames==38)assert(!layers->HideOverlay(panel));
            frames++;
        }
        assert(!layers->ClearOverlayTexture(panel)&&!layers->DestroyOverlay(panel));
        VR_Shutdown();
        if(ctx){glDeleteTextures(2,names);CGLSetCurrentContext(nullptr);CGLReleaseContext(ctx);}
        assert(observed==3&&fired&&frames>=100);fprintf(stderr,"OpenVR %s: pose, actions, legacy controls, ABI OK\n",argv[1]);
    }
}
