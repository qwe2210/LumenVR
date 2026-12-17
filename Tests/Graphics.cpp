// Standalone OpenXR client. Build once for CGL and once for MoltenVK.
// This deliberately uses the public loader, not the runtime's private symbols.
#ifdef LUMEN_TEST_VULKAN
#define XR_USE_GRAPHICS_API_VULKAN
#include <vulkan/vulkan.h>
#else
#define GL_SILENCE_DEPRECATION
#define XR_USE_GRAPHICS_API_OPENGL
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include "../Shared/LumenOpenGL.h"
#endif
#include <openxr/openxr_platform.h>
#include <array>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

#define CHECK(test) do{if(!(test)){fprintf(stderr,"%s failed at line %d\n",#test,__LINE__);exit(2);}}while(0)
#define XR(call) do{XrResult rc_=(call);if(XR_FAILED(rc_)){fprintf(stderr,"%s: %d at line %d\n",#call,rc_,__LINE__);exit(3);}}while(0)
#include "Swapchains.h"
#define LOAD(name) PFN_##name name=nullptr;XR(xrGetInstanceProcAddr(xr,#name,(PFN_xrVoidFunction*)&name));CHECK(name)

#include "../Shared/Math.h"
#include "Board.h"
#ifdef LUMEN_SPATIAL_TEST
#include "SpatialProbe.h"
#endif

struct BoardView {XrVector4f center,right,up,tangents;};
static_assert(sizeof(BoardView)==64);
struct Board {
    V center{},right{},up{};
    void place(const XrView* views){
        // Fix a single 2.10 x 1.36 m plane 1.85 m ahead in LOCAL space.
        const auto& l=views[0].pose;const auto& r=views[1].pose;
        Q a=l.orientation,b=r.orientation;
        float s=a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w<0?-1.f:1.f;
        Q q{a.x+s*b.x,a.y+s*b.y,a.z+s*b.z,a.w+s*b.w};
        float k=1.f/sqrtf(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
        q={q.x*k,q.y*k,q.z*k,q.w*k};
        center=(l.position+r.position)*.5f+rot(q,{0,0,-1.85f});
        right=rot(q,{1.05f,0,0});up=rot(q,{0,.68f,0});
    }
    BoardView project(const XrView& view,int frame) const {
        auto q=inv(view.pose).orientation;
        auto c=rot(q,center-view.pose.position),x=rot(q,right),y=rot(q,up);
        const auto& f=view.fov;
        return {{c.x,c.y,c.z,frame*.04f},{x.x,x.y,x.z,0},{y.x,y.y,y.z,0},
            {tanf(f.angleLeft),tanf(f.angleRight),tanf(f.angleDown),tanf(f.angleUp)}};
    }
};
struct Chain {
    XrSwapchain handle{};
#ifdef LUMEN_TEST_VULKAN
    std::vector<XrSwapchainImageVulkanKHR> images;
    std::vector<VkImageView> views;
    std::vector<VkFramebuffer> targets;
#else
    std::vector<XrSwapchainImageOpenGLKHR> images;
#endif
};
struct Graphics {
    int width=0,height=0,layers=1,margin=8;
    bool srgb=true;
    int64_t format=0;
#ifdef LUMEN_TEST_VULKAN
    const char* extensions[1]={XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME};
    XrGraphicsBindingVulkanKHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
    const XrSwapchainImageVulkanKHR emptyImage{XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR};
    VkDevice dev=nullptr;VkQueue queue=nullptr;
    VkPipeline pipeline=nullptr;VkPipelineLayout layout=nullptr;
    void createPipeline(){
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT,0,sizeof(BoardView)};
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.pushConstantRangeCount=1;li.pPushConstantRanges=&range;
        CHECK(vkCreatePipelineLayout(dev,&li,nullptr,&layout)==VK_SUCCESS);
        VkPipelineShaderStageCreateInfo stages[2]{};
        for(int i=0;i<2;++i){
            auto& stage=stages[i];stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stage.stage=i?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT;
            stage.pName="main";
            VkShaderModuleCreateInfo mod{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            mod.codeSize=i?sizeof(frag):sizeof(vert);mod.pCode=i?frag:vert;
            CHECK(vkCreateShaderModule(dev,&mod,nullptr,&stage.module)==VK_SUCCESS);
        }
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkViewport view{float(margin),float(margin),float(width),float(height),0,1};
        VkRect2D rect{{margin,margin},{uint32_t(width),uint32_t(height)}};
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount=vp.scissorCount=1;vp.pViewports=&view;vp.pScissors=&rect;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.lineWidth=1;rs.cullMode=VK_CULL_MODE_NONE;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState blend{};blend.colorWriteMask=15;
        VkPipelineColorBlendStateCreateInfo color{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        color.attachmentCount=1;color.pAttachments=&blend;
        VkGraphicsPipelineCreateInfo pc{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pc.stageCount=2;pc.pStages=stages;pc.pVertexInputState=&vi;pc.pInputAssemblyState=&ia;
        pc.pViewportState=&vp;pc.pRasterizationState=&rs;pc.pMultisampleState=&ms;pc.pColorBlendState=&color;
        pc.layout=layout;pc.renderPass=pass;
        CHECK(vkCreateGraphicsPipelines(dev,VK_NULL_HANDLE,1,&pc,nullptr,&pipeline)==VK_SUCCESS);
        for(auto& stage:stages)vkDestroyShaderModule(dev,stage.module,nullptr);
    }
    VkRenderPass pass=nullptr;VkCommandPool pool=nullptr;VkCommandBuffer buffers[2]{};
    void start(XrInstance xr,XrSystemId sys){
        LOAD(xrGetVulkanGraphicsRequirements2KHR);
        LOAD(xrCreateVulkanInstanceKHR);LOAD(xrGetVulkanGraphicsDevice2KHR);LOAD(xrCreateVulkanDeviceKHR);
        XrGraphicsRequirementsVulkanKHR needs{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
        XR(xrGetVulkanGraphicsRequirements2KHR(xr,sys,&needs));
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.apiVersion=VK_API_VERSION_1_1;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;
        VkResult v{};
        XrVulkanInstanceCreateInfoKHR make{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
        make.systemId=sys;make.pfnGetInstanceProcAddr=vkGetInstanceProcAddr;make.vulkanCreateInfo=&ci;
        XR(xrCreateVulkanInstanceKHR(xr,&make,&binding.instance,&v));CHECK(v==VK_SUCCESS);
        XrVulkanGraphicsDeviceGetInfoKHR pick{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR,nullptr,sys,binding.instance};
        XR(xrGetVulkanGraphicsDevice2KHR(xr,&pick,&binding.physicalDevice));
        uint32_t n=0;vkGetPhysicalDeviceQueueFamilyProperties(binding.physicalDevice,&n,nullptr);
        std::vector<VkQueueFamilyProperties> families(n);
        vkGetPhysicalDeviceQueueFamilyProperties(binding.physicalDevice,&n,families.data());
        uint32_t k=0;while(k<n&&!(families[k].queueFlags&VK_QUEUE_GRAPHICS_BIT))++k;
        CHECK(k<n);binding.queueFamilyIndex=k;
        float priority=1;
        VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        q.queueFamilyIndex=k;q.queueCount=1;q.pQueuePriorities=&priority;
        VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&q;
        XrVulkanDeviceCreateInfoKHR create{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
        create.systemId=sys;create.pfnGetInstanceProcAddr=vkGetInstanceProcAddr;
        create.vulkanPhysicalDevice=binding.physicalDevice;create.vulkanCreateInfo=&dc;
        XR(xrCreateVulkanDeviceKHR(xr,&create,&dev,&v));CHECK(v==VK_SUCCESS);
        binding.device=dev;vkGetDeviceQueue(dev,k,0,&queue);
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;pc.queueFamilyIndex=k;
        CHECK(vkCreateCommandPool(dev,&pc,nullptr,&pool)==VK_SUCCESS);
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool=pool;alloc.commandBufferCount=2;
        CHECK(vkAllocateCommandBuffers(dev,&alloc,buffers)==VK_SUCCESS);
        format=getenv("LUMEN_HALF_TEST")?VK_FORMAT_R16G16B16A16_SFLOAT:srgb?VK_FORMAT_R8G8B8A8_SRGB:VK_FORMAT_B8G8R8A8_UNORM;
        VkAttachmentDescription color{};
        color.format=(VkFormat)format;color.samples=VK_SAMPLE_COUNT_1_BIT;
        color.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;color.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        color.finalLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;color.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};sub.colorAttachmentCount=1;sub.pColorAttachments=&ref;
        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rp.attachmentCount=1;rp.pAttachments=&color;rp.subpassCount=1;rp.pSubpasses=&sub;
        CHECK(vkCreateRenderPass(dev,&rp,nullptr,&pass)==VK_SUCCESS);
    }
    void targets(Chain& chain){
        if(!pipeline)createPipeline();
        for(auto& image:chain.images)for(int layer=0;layer<layers;++layer){
            VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            v.image=image.image;v.viewType=VK_IMAGE_VIEW_TYPE_2D;v.format=(VkFormat)format;
            v.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,uint32_t(layer),1};
            VkImageView view;CHECK(vkCreateImageView(dev,&v,nullptr,&view)==VK_SUCCESS);
            chain.views.push_back(view);
            VkFramebufferCreateInfo f{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            f.renderPass=pass;f.attachmentCount=1;f.pAttachments=&view;
            f.width=width+margin*2;f.height=height+margin*2;f.layers=1;
            VkFramebuffer target;CHECK(vkCreateFramebuffer(dev,&f,nullptr,&target)==VK_SUCCESS);
            chain.targets.push_back(target);
        }
    }
    void draw(Chain& chain,int index,int eye,const BoardView& board){
        // Each eye has its own command buffer. Avoid a CPU stall between eyes.
        if(eye==0)CHECK(vkQueueWaitIdle(queue)==VK_SUCCESS);
        VkCommandBuffer cmd=buffers[eye];
        CHECK(vkResetCommandBuffer(cmd,0)==VK_SUCCESS);
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        CHECK(vkBeginCommandBuffer(cmd,&begin)==VK_SUCCESS);
        VkRenderPassBeginInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        render.renderPass=pass;render.framebuffer=chain.targets[index*layers+eye%layers];
        render.renderArea.extent={uint32_t(width+2*margin),uint32_t(height+2*margin)};
        VkClearValue black{};black.color={{.003f,.006f,.013f,1}};render.clearValueCount=1;render.pClearValues=&black;
        vkCmdBeginRenderPass(cmd,&render,VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
        vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof board,&board);
        vkCmdDraw(cmd,6,1,0,0);
        vkCmdEndRenderPass(cmd);CHECK(vkEndCommandBuffer(cmd)==VK_SUCCESS);
        VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};s.commandBufferCount=1;s.pCommandBuffers=&cmd;
        CHECK(vkQueueSubmit(queue,1,&s,nullptr)==VK_SUCCESS);
    }
    void cleanup(Chain& chain){
        CHECK(vkQueueWaitIdle(queue)==VK_SUCCESS);
        for(auto f:chain.targets)vkDestroyFramebuffer(dev,f,nullptr);
        for(auto v:chain.views)vkDestroyImageView(dev,v,nullptr);
    }
    void stop(){
        vkDestroyPipeline(dev,pipeline,nullptr);vkDestroyPipelineLayout(dev,layout,nullptr);
        vkDestroyCommandPool(dev,pool,nullptr);vkDestroyRenderPass(dev,pass,nullptr);
        vkDestroyDevice(dev,nullptr);vkDestroyInstance(binding.instance,nullptr);
    }
#else
    const char* extensions[2]={XR_KHR_OPENGL_ENABLE_EXTENSION_NAME,XR_LUMEN_OPENGL_CGL_EXTENSION_NAME};
    XrGraphicsBindingOpenGLCGLLUMEN binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_CGL_LUMEN};
    const XrSwapchainImageOpenGLKHR emptyImage{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR};
    GLuint fbo=0,program=0,vao=0;
    GLint locations[4]{};
    void createPipeline(){
        program=glCreateProgram();
        for(GLenum stage:{GL_VERTEX_SHADER,GL_FRAGMENT_SHADER}){
            auto shader=glCreateShader(stage);
            const char *code=stage==GL_VERTEX_SHADER?vert:frag;
            glShaderSource(shader,1,&code,nullptr);glCompileShader(shader);
            GLint compiled=0;glGetShaderiv(shader,GL_COMPILE_STATUS,&compiled);
            if(!compiled){char text[1024]={};glGetShaderInfoLog(shader,sizeof text,nullptr,text);fprintf(stderr,"%s",text);}
            CHECK(compiled);glAttachShader(program,shader);glDeleteShader(shader);
        }
        glLinkProgram(program);GLint linked=0;glGetProgramiv(program,GL_LINK_STATUS,&linked);CHECK(linked);
        const char* names[]={"u.center","u.right","u.up","u.f"};
        for(int i=0;i<4;i++){locations[i]=glGetUniformLocation(program,names[i]);CHECK(locations[i]>=0);}
        glGenVertexArrays(1,&vao);glBindVertexArray(vao);glUseProgram(program);
    }
    void start(XrInstance xr,XrSystemId sys){
        LOAD(xrGetOpenGLGraphicsRequirementsKHR);
        XrGraphicsRequirementsOpenGLKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
        XR(xrGetOpenGLGraphicsRequirementsKHR(xr,sys,&req));
        CGLPixelFormatAttribute attrs[]={kCGLPFAOpenGLProfile,(CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core,
            kCGLPFAAccelerated,(CGLPixelFormatAttribute)0};
        CGLPixelFormatObj pf=nullptr;GLint n=0;
        CHECK(CGLChoosePixelFormat(attrs,&pf,&n)==kCGLNoError&&pf);
        CHECK(CGLCreateContext(pf,nullptr,&binding.context)==kCGLNoError);
        CGLReleasePixelFormat(pf);
        CHECK(CGLSetCurrentContext(binding.context)==kCGLNoError);
        glGenFramebuffers(1,&fbo);createPipeline();
        format=getenv("LUMEN_HALF_TEST")?GL_RGBA16F:srgb?GL_SRGB8_ALPHA8:GL_RGBA8;
    }
    void targets(Chain&){}
    void draw(Chain& chain,int index,int eye,const BoardView& board){
        CHECK(CGLGetCurrentContext()==binding.context);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        GLuint name=chain.images[index].image;
        if(layers==2)glFramebufferTextureLayer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,name,0,eye);
        else glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,name,0);
        CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
        glViewport(margin,margin,width,height);glEnable(GL_FRAMEBUFFER_SRGB);
        glClearColor(.003f,.006f,.013f,1);glClear(GL_COLOR_BUFFER_BIT);
        glUniform4fv(locations[0],1,&board.center.x);glUniform4fv(locations[1],1,&board.right.x);
        glUniform4fv(locations[2],1,&board.up.x);glUniform4fv(locations[3],1,&board.tangents.x);
        glDrawArrays(GL_TRIANGLES,0,6);
        glFramebufferTexture(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,0,0);
        CHECK(glGetError()==GL_NO_ERROR);
    }
    void cleanup(Chain&){}
    void stop(){glDeleteProgram(program);glDeleteVertexArrays(1,&vao);glDeleteFramebuffers(1,&fbo);CGLSetCurrentContext(nullptr);CGLReleaseContext(binding.context);}
#endif
};

int main(int argc,char** argv){
    Graphics g;
    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i],"array"))g.layers=2;
        if(!strcmp(argv[i],"linear"))g.srgb=false;
    }
    XrInstanceCreateInfo create{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy(create.applicationInfo.applicationName,"Lumen calibration");
    create.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,34);
    create.enabledExtensionCount=std::size(g.extensions);create.enabledExtensionNames=g.extensions;
#ifndef LUMEN_TEST_VULKAN
    if(getenv("LUMEN_IMPLICIT_CGL"))create.enabledExtensionCount=1;
#endif
#ifdef LUMEN_SPATIAL_TEST
    std::vector<const char*> ext(std::begin(g.extensions),std::end(g.extensions));
    ext.push_back(XR_EXT_LOCAL_FLOOR_EXTENSION_NAME);
    create.enabledExtensionCount=ext.size();create.enabledExtensionNames=ext.data();
#endif
    std::vector<const char*> requested(create.enabledExtensionNames,create.enabledExtensionNames+create.enabledExtensionCount);
    if(getenv("LUMEN_LAYER_TEST")){
        requested.push_back(XR_KHR_COMPOSITION_LAYER_COLOR_SCALE_BIAS_EXTENSION_NAME);
        requested.push_back(XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME);
        requested.push_back(XR_KHR_LOCATE_SPACES_EXTENSION_NAME);
        create.enabledExtensionCount=requested.size();create.enabledExtensionNames=requested.data();
    }
    XrInstance xr;XR(xrCreateInstance(&create,&xr));
    XrSystemGetInfo info{XR_TYPE_SYSTEM_GET_INFO,nullptr,XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY};
    XrSystemId sys;XR(xrGetSystem(xr,&info,&sys));
    g.start(xr,sys);
    XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO,&g.binding,0,sys};
#ifndef LUMEN_TEST_VULKAN
    if(getenv("LUMEN_IMPLICIT_CGL"))sessionInfo.next=nullptr;
#endif
    XrSession session;XR(xrCreateSession(xr,&sessionInfo,&session));
    if(getenv("LUMEN_HALF_TEST")){
#ifdef LUMEN_TEST_VULKAN
        probeSwapchains(session,VK_FORMAT_R16G16B16A16_SFLOAT,VK_FORMAT_D32_SFLOAT);
#else
        probeSwapchains(session,GL_RGBA16F,GL_DEPTH_COMPONENT32F);
#endif
    }
    XrReferenceSpaceCreateInfo ref{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    ref.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;ref.poseInReferenceSpace.orientation.w=1;
    XrSpace space;XR(xrCreateReferenceSpace(session,&ref,&space));
#ifdef LUMEN_SPATIAL_TEST
    SpatialProbe probe;probe.start(xr,session);
#endif
    constexpr auto stereo=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    uint32_t n=0;
    XrViewConfigurationView cfg[2]={{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    XR(xrEnumerateViewConfigurationViews(xr,sys,stereo,2,&n,cfg));CHECK(n==2);
    g.width=cfg[0].recommendedImageRectWidth;g.height=cfg[0].recommendedImageRectHeight;
    XR(xrEnumerateSwapchainFormats(session,0,&n,nullptr));
    std::vector<int64_t> formats(n);XR(xrEnumerateSwapchainFormats(session,n,&n,formats.data()));
    bool found=false;for(auto f:formats)found|=f==g.format;CHECK(found);
    std::vector<Chain> chains(2/g.layers);
    for(auto& chain:chains){
        XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sc.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;sc.format=g.format;
        sc.width=g.width+g.margin*2;sc.height=g.height+g.margin*2;
        sc.sampleCount=sc.faceCount=sc.mipCount=1;sc.arraySize=g.layers;
        XR(xrCreateSwapchain(session,&sc,&chain.handle));
        XR(xrEnumerateSwapchainImages(chain.handle,0,&n,nullptr));CHECK(n>0);
        chain.images.resize(n,g.emptyImage);
        XR(xrEnumerateSwapchainImages(chain.handle,n,&n,(XrSwapchainImageBaseHeader*)chain.images.data()));
        g.targets(chain);
    }
    XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO,nullptr,stereo};
    XrEventDataBuffer evt{XR_TYPE_EVENT_DATA_BUFFER};
    bool ready=false;
    while(xrPollEvent(xr,&evt)==XR_SUCCESS){
        if(evt.type==XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED &&
           ((XrEventDataSessionStateChanged*)&evt)->state==XR_SESSION_STATE_READY)ready=true;
        evt={XR_TYPE_EVENT_DATA_BUFFER};
    }
    CHECK(ready);XR(xrBeginSession(session,&begin));
    Board board;
    for(int frame=0;;++frame){
        XrFrameState state{XR_TYPE_FRAME_STATE};XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
        auto rc=xrWaitFrame(session,&wait,&state);if(rc==XR_ERROR_SESSION_LOST)break;CHECK(rc==XR_SUCCESS);
        XrFrameBeginInfo f{XR_TYPE_FRAME_BEGIN_INFO};XR(xrBeginFrame(session,&f));
        XrViewLocateInfo loc{XR_TYPE_VIEW_LOCATE_INFO,nullptr,stereo,state.predictedDisplayTime,space};
        XrViewState vs{XR_TYPE_VIEW_STATE};XrView views[2]={{XR_TYPE_VIEW},{XR_TYPE_VIEW}};
        XR(xrLocateViews(session,&loc,&vs,2,&n,views));CHECK(n==2);
#ifdef LUMEN_SPATIAL_TEST
        probe.frame(session,space,state.predictedDisplayTime,frame);
#endif
        if(frame==0)board.place(views);
        XrCompositionLayerProjectionView proj[2]{};
        int eye=0;
        for(auto& chain:chains){
            uint32_t index=0;
            XrSwapchainImageAcquireInfo ac{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO,nullptr,XR_INFINITE_DURATION};
            XrSwapchainImageReleaseInfo re{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            XR(xrAcquireSwapchainImage(chain.handle,&ac,&index));XR(xrWaitSwapchainImage(chain.handle,&wi));
            for(int j=0;j<g.layers;++j,++eye){
                g.draw(chain,index,eye,board.project(views[eye],frame));
                auto& view=proj[eye];view.type=XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
                view.pose=views[eye].pose;view.fov=views[eye].fov;
                view.subImage={chain.handle,{{g.margin,g.margin},{g.width,g.height}},uint32_t(j)};
            }
            XR(xrReleaseSwapchainImage(chain.handle,&re));
        }
        XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION,nullptr,0,space,2,proj};
        auto* base=(const XrCompositionLayerBaseHeader*)&layer;
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO,nullptr,state.predictedDisplayTime,XR_ENVIRONMENT_BLEND_MODE_OPAQUE,1,&base};
        XrCompositionLayerColorScaleBiasKHR top{XR_TYPE_COMPOSITION_LAYER_COLOR_SCALE_BIAS_KHR,nullptr,{0,0,0,1},{0,.8f,.55f,0}};
        XrCompositionLayerColorScaleBiasKHR low{XR_TYPE_COMPOSITION_LAYER_COLOR_SCALE_BIAS_KHR,nullptr,{0,0,0,1},{1,.35f,0,0}};
        XrCompositionLayerQuad title{XR_TYPE_COMPOSITION_LAYER_QUAD,&top,0,space,XR_EYE_VISIBILITY_BOTH,
            proj[0].subImage,{{0,0,0,1},{0,.8f,-1.85f}},{1.16f,.165f}};
        XrCompositionLayerCylinderKHR hint{XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR,&low,0,space,XR_EYE_VISIBILITY_BOTH,
            proj[1].subImage,{{0,0,0,1},{0,-.69f,0}},1.5f,.86f,7.f};
        const XrCompositionLayerBaseHeader* stack[]={base,(const XrCompositionLayerBaseHeader*)&title,(const XrCompositionLayerBaseHeader*)&hint};
        if(getenv("LUMEN_LAYER_TEST")){
            if(!frame){
                PFN_xrLocateSpacesKHR locate{};
                XR(xrGetInstanceProcAddr(xr,"xrLocateSpacesKHR",(PFN_xrVoidFunction*)&locate));CHECK(locate);
                XrSpacesLocateInfo info{XR_TYPE_SPACES_LOCATE_INFO,nullptr,space,state.predictedDisplayTime,1,&space};
                XrSpaceLocationData data{};
                XrSpaceLocations locs{XR_TYPE_SPACE_LOCATIONS,nullptr,1,&data};
                XR(locate(session,&info,&locs));CHECK(data.locationFlags==15);
                fprintf(stderr,"KHR batch space OK\n");
            }
            end.layerCount=3;end.layers=stack;
            const int sample=lroundf(views[0].pose.position.z*10000);
            if(sample>=22&&sample<35)title.eyeVisibility=XR_EYE_VISIBILITY_LEFT;
            if(sample>=45&&sample<55){end.layers=stack+1;end.layerCount=2;}
            if(sample>=61&&sample<70)end.layerCount=1;
            if(sample>=70&&sample<90){
                // Draw opaque green and 50% premultiplied red over one another,
                // then reverse order. A stale base or incorrect alpha is visible.
                title.pose.position.y=0;title.size.height=.6f;
                hint.pose.position.y=0;hint.aspectRatio=2;
                top.colorScale={0,0,0,0};top.colorBias={0,1,0,1};
                low.colorScale={0,0,0,0};low.colorBias={.5f,0,0,.5f};
                if(sample>=80)std::swap(stack[1],stack[2]);
            }
        }
        auto result=xrEndFrame(session,&end);
        if(result==XR_ERROR_RUNTIME_FAILURE && frame>100)break;
        CHECK(result==XR_SUCCESS);
    }
    for(auto& chain:chains){g.cleanup(chain);XR(xrDestroySwapchain(chain.handle));}
#ifdef LUMEN_SPATIAL_TEST
    probe.close();
#endif
    XR(xrDestroySpace(space));XR(xrDestroySession(session));g.stop();XR(xrDestroyInstance(xr));
}
