#pragma once
#include "../Shared/LumenOpenGL.h"
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <OpenGL/CGLIOSurface.h>
#include <IOSurface/IOSurface.h>

// Never install private framebuffer bindings or raster state on the app's context.
struct ScopedCGL {
    CGLContextObj target, previous;
    bool ok=false,locked=false;
    explicit ScopedCGL(CGLContextObj ctx): target(ctx),previous(ctx?CGLGetCurrentContext():nullptr){
        if(!ctx)return;
        locked=CGLLockContext(ctx)==kCGLNoError;
        ok=locked && (previous==target || CGLSetCurrentContext(target)==kCGLNoError);
    }
    ~ScopedCGL(){
        if(ok && previous!=target)CGLSetCurrentContext(previous);
        if(locked)CGLUnlockContext(target);
    }
};
struct GLImages {
    CGLContextObj ctx=nullptr;
    GLuint names[3]{};
    bool create(CGLContextObj context,const XrSwapchainCreateInfo& c){
        ctx=context;
        ScopedCGL active(ctx);if(!active.ok)return false;
        GLenum kind=c.arraySize>1?GL_TEXTURE_2D_ARRAY:GL_TEXTURE_2D;
        bool depth=c.format==GL_DEPTH_COMPONENT32F;
        GLenum fmt=depth?GL_DEPTH_COMPONENT:GL_RGBA;
        GLenum type=depth||c.format==GL_RGBA16F?GL_FLOAT:GL_UNSIGNED_BYTE;
        int count=c.createFlags&XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT?1:3;
        glGenTextures(count,names);
        for(int j=0;j<count;j++){auto t=names[j];
            glBindTexture(kind,t);
            glTexParameteri(kind,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(kind,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(kind,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(kind,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            if(c.arraySize==1)glTexImage2D(kind,0,c.format,c.width,c.height,0,fmt,type,nullptr);
            else glTexImage3D(kind,0,c.format,c.width,c.height,c.arraySize,0,fmt,type,nullptr);
        }
        glBindTexture(kind,0);
        glFinish();
        return glGetError()==GL_NO_ERROR;
    }
    ~GLImages(){
        ScopedCGL active(ctx);if(active.ok)glDeleteTextures(3,names);
    }
};
// The rectangle texture is used only as a bridge to Metal. Applications get
// regular 2D textures or 2D arrays. No CPU readback or per-frame allocation.
struct GLTarget {
    GLuint rect=0;
    id<MTLTexture> output=nil;
    void clear(){if(rect)glDeleteTextures(1,&rect);rect=0;output=nil;}
    bool resize(CGLContextObj ctx,id<MTLDevice> gpu,int w,int h,bool srgb){
        auto fmt=srgb?MTLPixelFormatBGRA8Unorm_sRGB:MTLPixelFormatBGRA8Unorm;
        if(output && output.width==w && output.height==h && output.pixelFormat==fmt)return true;
        clear();
        NSDictionary *attrs=@{(id)kIOSurfaceWidth:@(w),(id)kIOSurfaceHeight:@(h),
            (id)kIOSurfaceBytesPerElement:@4,(id)kIOSurfacePixelFormat:@(kCVPixelFormatType_32BGRA)};
        auto surface=IOSurfaceCreate((__bridge CFDictionaryRef)attrs);
        if(!surface)return false;
        glGenTextures(1,&rect);glBindTexture(GL_TEXTURE_RECTANGLE,rect);
        glTexParameteri(GL_TEXTURE_RECTANGLE,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_RECTANGLE,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        auto err=CGLTexImageIOSurface2D(ctx,GL_TEXTURE_RECTANGLE,GL_RGBA,w,h,
            GL_BGRA,GL_UNSIGNED_INT_8_8_8_8_REV,surface,0);
        auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt width:w height:h mipmapped:NO];
        desc.storageMode=gpu.hasUnifiedMemory?MTLStorageModeShared:MTLStorageModeManaged;desc.usage=MTLTextureUsageShaderRead;
        if(err==kCGLNoError)output=[gpu newTextureWithDescriptor:desc iosurface:surface plane:0];
        CFRelease(surface);
        return output!=nil;
    }
};
struct GLBridge {
    CGLContextObj app=nullptr,ctx=nullptr;
    GLuint fb[2]{};
    GLTarget eyes[2*maxLayers];
    bool init(CGLContextObj source){
        if(!source || CGLGetCurrentContext()!=source)return false;
        auto pf=CGLGetPixelFormat(source);
        if(!pf || CGLCreateContext(pf,source,&ctx)!=kCGLNoError)return false;
        app=CGLRetainContext(source);
        ScopedCGL active(ctx);if(!active.ok)return false;
        GLint major=0,minor=0;
        glGetIntegerv(GL_MAJOR_VERSION,&major);glGetIntegerv(GL_MINOR_VERSION,&minor);
        if(major<3||(major==3&&minor<2))return false;
        glGenFramebuffers(2,fb);
        return glGetError()==GL_NO_ERROR;
    }
    // Draws submitted before xrEndFrame must be visible to the shared context.
    bool finishApp(){
        ScopedCGL active(app);if(!active.ok)return false;
        glFinish();return true;
    }
    bool copyEye(id<MTLDevice> gpu,int eye,GLuint name,bool array,int layer,bool srgb,XrRect2Di& r,bool renderbuffer=false){
        const int x=r.offset.x,y=r.offset.y,w=r.extent.width,h=r.extent.height;
        auto& dst=eyes[eye];
        if(!dst.resize(ctx,gpu,w,h,srgb))return false;
        glBindFramebuffer(GL_READ_FRAMEBUFFER,fb[0]);
        if(renderbuffer)glFramebufferRenderbuffer(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,name);
        else if(array)glFramebufferTextureLayer(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,name,0,layer);
        else glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,name,0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fb[1]);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_RECTANGLE,dst.rect,0);
        if(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE ||
           glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)return false;
        // The GL origin is bottom left. Do the single necessary flip in the blit.
        glDisable(GL_FRAMEBUFFER_SRGB);
        glBlitFramebuffer(x,y,x+w,y+h,0,h,w,0,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        glFramebufferTexture(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,0,0);
        r.offset={0,0};
        return glGetError()==GL_NO_ERROR;
    }
    ~GLBridge(){
        if(ctx){
            {ScopedCGL active(ctx);if(active.ok){
                glDeleteFramebuffers(2,fb);for(auto& t:eyes)t.clear();
            }}
            CGLReleaseContext(ctx);
        }
        if(app)CGLReleaseContext(app);
    }
};
