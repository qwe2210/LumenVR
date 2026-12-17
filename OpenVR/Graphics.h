#pragma once
// Each submission owns a snapshot. A game may recycle the same texture
// immediately for its other eye, including a subregion of a stereo atlas.
static id<MTLTexture> images[maxLayers+1];
static XrRect2Di rects[2];
static unique_ptr<GLBridge> gl;
static uint32_t GetVulkanInstanceExtensionsRequired(char *buf,uint32_t n){return copyText("",buf,n);}
static uint32_t GetVulkanDeviceExtensionsRequired(VkPhysicalDevice_T*,char *buf,uint32_t n){
    return copyText("VK_EXT_metal_objects VK_KHR_portability_subset",buf,n);
}
static PFN_vkVoidFunction vkFunction(VkInstance instance,const char* name){
    auto proc=(PFN_vkGetInstanceProcAddr)dlsym(RTLD_DEFAULT,"vkGetInstanceProcAddr");
    return proc&&instance?proc(instance,name):nullptr;
}
static void GetOutputDevice(uint64_t *out,ETextureType api,VkInstance_T *inst){
    if(!out)return;
    *out=0;
    if(api==TextureType_Metal||api==TextureType_IOSurface)*out=(uintptr_t)(__bridge void*)gpu;
    if(api==TextureType_Vulkan){
        auto enumerate=(PFN_vkEnumeratePhysicalDevices)vkFunction(inst,"vkEnumeratePhysicalDevices");
        VkPhysicalDevice phys=nullptr;uint32_t count=1;
        if(enumerate&&enumerate(inst,&count,&phys)>=0&&count)*out=(uintptr_t)phys;
    }
}
static id<MTLTexture> vkTexture(const VRVulkanTextureData_t *v){
    if(!v->m_pDevice||!v->m_pQueue||!v->m_nImage||v->m_nSampleCount>1)return nil;
    auto get=(PFN_vkGetDeviceProcAddr)vkFunction(v->m_pInstance,"vkGetDeviceProcAddr");
    if(!get)return nil;
    auto wait=(PFN_vkQueueWaitIdle)get(v->m_pDevice,"vkQueueWaitIdle");
    auto exportObj=(PFN_vkExportMetalObjectsEXT)get(v->m_pDevice,"vkExportMetalObjectsEXT");
    if(!wait||!exportObj||wait(v->m_pQueue)!=VK_SUCCESS)return nil;
    VkExportMetalTextureInfoEXT obj{VK_STRUCTURE_TYPE_EXPORT_METAL_TEXTURE_INFO_EXT};
    obj.image=(VkImage)(uintptr_t)v->m_nImage;obj.plane=VK_IMAGE_ASPECT_PLANE_0_BIT;
    VkExportMetalObjectsInfoEXT info{VK_STRUCTURE_TYPE_EXPORT_METAL_OBJECTS_INFO_EXT,&obj};
    exportObj(v->m_pDevice,&info);
    return obj.mtlTexture;
}
static bool glSnapshot(int i,GLuint name,bool array,int layer,bool rb,EColorSpace space){
    CGLContextObj ctx=CGLGetCurrentContext();
    if(!ctx||!name||(rb&&array))return false;
    if(!gl||gl->app!=ctx){
        gl=make_unique<GLBridge>();
        if(!gl->init(ctx)){gl.reset();return false;}
    }
    if(!gl->finishApp())return false;
    ScopedCGL scope(gl->ctx);
    if(!scope.ok)return false;
    GLint w=0,h=0,fmt=0;
    if(rb){
        if(!glIsRenderbuffer(name))return false;
        glBindRenderbuffer(GL_RENDERBUFFER,name);
        glGetRenderbufferParameteriv(GL_RENDERBUFFER,GL_RENDERBUFFER_WIDTH,&w);
        glGetRenderbufferParameteriv(GL_RENDERBUFFER,GL_RENDERBUFFER_HEIGHT,&h);
        glGetRenderbufferParameteriv(GL_RENDERBUFFER,GL_RENDERBUFFER_INTERNAL_FORMAT,&fmt);
    }else{
        if(!glIsTexture(name))return false;
        auto target=array?GL_TEXTURE_2D_ARRAY:GL_TEXTURE_2D;
        glBindTexture(target,name);
        glGetTexLevelParameteriv(target,0,GL_TEXTURE_WIDTH,&w);
        glGetTexLevelParameteriv(target,0,GL_TEXTURE_HEIGHT,&h);
        glGetTexLevelParameteriv(target,0,GL_TEXTURE_INTERNAL_FORMAT,&fmt);
        glBindTexture(target,0);
    }
    XrRect2Di full{{0,0},{w,h}};
    bool gamma=space==ColorSpace_Gamma||(space==ColorSpace_Auto&&fmt!=GL_RGBA16F&&fmt!=GL_RGBA32F);
    if(glGetError()!=GL_NO_ERROR||w<=0||h<=0||!gl->copyEye(gpu,i,name,array,layer,gamma,full,rb))return false;
    glFinish();images[i]=gl->eyes[i].output;return true;
}
static EVRCompositorError snapshot(int i,id<MTLTexture> src,uint32_t slice,EColorSpace color){
    if(!src||src.sampleCount!=1||src.framebufferOnly||
        (src.textureType!=MTLTextureType2D&&src.textureType!=MTLTextureType2DArray))return VRCompositorError_InvalidTexture;
    if(src.device.registryID!=gpu.registryID)return VRCompositorError_TextureIsOnWrongDevice;
    if(src.textureType==MTLTextureType2D)slice=0;
    if(slice>=src.arrayLength)return VRCompositorError_IndexOutOfRange;
    MTLPixelFormat fmt=src.pixelFormat;
    switch(fmt){
        case MTLPixelFormatBGRA8Unorm:case MTLPixelFormatBGRA8Unorm_sRGB:
            fmt=color==ColorSpace_Linear?MTLPixelFormatBGRA8Unorm:MTLPixelFormatBGRA8Unorm_sRGB;break;
        case MTLPixelFormatRGBA8Unorm:case MTLPixelFormatRGBA8Unorm_sRGB:
            fmt=color==ColorSpace_Linear?MTLPixelFormatRGBA8Unorm:MTLPixelFormatRGBA8Unorm_sRGB;break;
        case MTLPixelFormatRGBA16Float:break;
        default:return VRCompositorError_TextureUsesUnsupportedFormat;
    }
    id<MTLTexture> dst=images[i];
    if(!dst||dst.iosurface||dst.width!=src.width||dst.height!=src.height||dst.pixelFormat!=fmt){
        auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt width:src.width height:src.height mipmapped:NO];
        d.usage=MTLTextureUsageShaderRead;d.storageMode=MTLStorageModePrivate;
        images[i]=dst=[gpu newTextureWithDescriptor:d];
    }
    if(!dst)return VRCompositorError_RequestFailed;
    auto cb=[encoder->queue commandBuffer];
    auto copy=[cb blitCommandEncoder];
    [copy copyFromTexture:src sourceSlice:slice sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
               sourceSize:MTLSizeMake(src.width,src.height,1) toTexture:dst destinationSlice:0
         destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
    [copy endEncoding];[cb commit];[cb waitUntilCompleted];
    return cb.status==MTLCommandBufferStatusCompleted?VRCompositorError_None:VRCompositorError_InvalidTexture;
}
static bool presentStereo();
static EVRCompositorError copyTexture(int i,const Texture_t* t,uint32_t layer,EVRSubmitFlags flags){
        if(!t||!t->handle)return VRCompositorError_InvalidTexture;
        if(t->eType==TextureType_OpenGL){
            if(!glSnapshot(i,GLuint(uintptr_t(t->handle)),flags&Submit_GlArrayTexture,layer,flags&Submit_GlRenderBuffer,t->eColorSpace))
                return VRCompositorError_InvalidTexture;
        }else{
            id<MTLTexture> src=nil;
            if(t->eType==TextureType_Metal)src=(__bridge id<MTLTexture>)t->handle;
            else if(t->eType==TextureType_Vulkan){
                src=vkTexture((const VRVulkanTextureData_t*)t->handle);
                if(flags&Submit_VulkanTextureWithArrayData)layer=((const VRVulkanTextureArrayData_t*)t->handle)->m_unArrayIndex;
            }else if(t->eType==TextureType_IOSurface){
                IOSurfaceRef surface=(IOSurfaceRef)t->handle;
                if(IOSurfaceGetPixelFormat(surface)!=kCVPixelFormatType_32BGRA)return VRCompositorError_TextureUsesUnsupportedFormat;
                auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:IOSurfaceGetWidth(surface) height:IOSurfaceGetHeight(surface) mipmapped:NO];
                src=[gpu newTextureWithDescriptor:d iosurface:surface plane:0];
            }else return VRCompositorError_TextureUsesUnsupportedFormat;
            auto err=snapshot(i,src,layer,t->eColorSpace);if(err)return err;
        }
        return VRCompositorError_None;
}
static EVRCompositorError SubmitWithArrayIndex(EVREye eye,const Texture_t *t,uint32_t layer,const VRTextureBounds_t *bounds,EVRSubmitFlags flags){
    @autoreleasepool {
        if(!encoder||disconnected)return VRCompositorError_DoNotHaveFocus;
        if(eye!=Eye_Left&&eye!=Eye_Right)return VRCompositorError_IndexOutOfRange;
        int i=int(eye);
        if(submitted[i])return VRCompositorError_AlreadySubmitted;
        if(!t||!t->handle)return VRCompositorError_InvalidTexture;
        if(flags&(Submit_LensDistortionAlreadyApplied|Submit_IsEgl))return VRCompositorError_RequestFailed;
        auto b=bounds?*bounds:VRTextureBounds_t{0,0,1,1};
        for(float v:{b.uMin,b.uMax,b.vMin,b.vMax})if(!(v>=0&&v<=1))return VRCompositorError_InvalidBounds;
        auto rc=copyTexture(i,t,layer,flags);if(rc)return rc;
        int w=int(images[i].width),h=int(images[i].height);
        int x=int(lroundf(w*b.uMin)),y=int(lroundf(h*b.vMin));
        int dx=int(lroundf(w*b.uMax))-x,dy=int(lroundf(h*b.vMax))-y;
        if(!dx||!dy)return VRCompositorError_InvalidBounds;
        rects[i]={{x,y},{dx,dy}};submitted[i]=true;
        if(submitted[0]&&submitted[1]&&!presentStereo()){
            disconnected=true;return VRCompositorError_RequestFailed;
        }
        return VRCompositorError_None;
    }
}
static EVRCompositorError Submit(EVREye e,const Texture_t*t,const VRTextureBounds_t*b,EVRSubmitFlags f){
    return SubmitWithArrayIndex(e,t,uint32_t(e),b,f);
}
