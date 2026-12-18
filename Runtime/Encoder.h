#pragma once
#import <CoreImage/CoreImage.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>
#import <VideoToolbox/VideoToolbox.h>
#include "../Shared/Wire.h"
#include <vector>
#include <atomic>
#include <mutex>
#include <chrono>
#include <algorithm>
#include <sys/socket.h>

struct Capture { Eye views[2]; };
static_assert(sizeof(Capture)==88);
#include "Native.h"
#include "Composition.h"
#include <memory>
struct Encoder {
#ifdef __x86_64__
    std::unique_ptr<nativeVideo::Bridge> bridge;
#endif
    Compositor compositor;
    id<MTLCommandQueue> queue;
    id<MTLComputePipelineState> pack;
    CVMetalTextureCacheRef cache=nullptr;
    VTCompressionSessionRef vt=nullptr;
    std::atomic<int> busy{0};
    std::atomic<bool> failed{false};
    std::mutex writer;
    int frame=0,lastRate=0,lastHz=initialHz;
    using Timer=std::chrono::steady_clock;
    struct Meta {Capture capture;Timer::time_point started;};
    std::atomic<uint32_t> dropped{0};
    const bool report=getenv("LUMEN_STATS")&&atoi(getenv("LUMEN_STATS"))==1;
    Timer::time_point previousReport{};
    CMTime pts=CMTimeMake(0,7200);
    bool sendPacket(const uint8_t* bytes,size_t length){
        // VideoToolbox callbacks and game haptic calls share one byte stream.
        std::lock_guard<std::mutex> serial(writer);
        for(size_t i=0;i<length;){
            auto r=send(fd,bytes+i,length-i,0);
            if(r<0 && errno==EINTR)continue;
            if(r<=0){failed=true;return false;}
            i+=r;
        }
        return true;
    }
    bool vibrate(const Rumble& r){
#ifdef __x86_64__
        if(bridge){
            std::lock_guard<std::mutex> serial(writer);
            return bridge->request({{},r,1});
        }
#endif
        uint32_t length=htonl(sizeof r);
        uint8_t packet[4+sizeof r];
        memcpy(packet,&length,4);memcpy(packet+4,&r,sizeof r);
        return sendPacket(packet,sizeof packet);
    }
    int fd=-1;
    ~Encoder(){
        if(vt){VTCompressionSessionCompleteFrames(vt,kCMTimeInvalid);VTCompressionSessionInvalidate(vt);CFRelease(vt);}
        if(cache)CFRelease(cache);
    }
    static void callback(void *ctx,void *ref,OSStatus status,VTEncodeInfoFlags flags,CMSampleBufferRef s) {
        auto &self=*(Encoder*)ctx;
        auto *meta=(Meta*)ref;
        if(!status && s) {
            auto now=Timer::now();
            if(self.report && now-self.previousReport>=std::chrono::milliseconds(500)){
                self.previousReport=now;
                uint32_t us=uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(now-meta->started).count());
                uint32_t sample[]={htonl(12),us,self.dropped.load(),uint32_t(liveMbps.load())};
                self.sendPacket((uint8_t*)sample,sizeof sample);
            }
            self.transmit(meta->capture,s);
        }
        else if(status) self.failed=true;
        else ++self.dropped;
        delete meta;
        --self.busy;
    }
    void transmit(Capture &cap,CMSampleBufferRef s) {
        std::vector<uint8_t> bytes(4+sizeof(cap));
        memcpy(bytes.data()+4,&cap,sizeof(cap));
        auto nal=[&](const uint8_t* p,size_t n){
            bytes.insert(bytes.end(),{0,0,0,1});
            bytes.insert(bytes.end(),p,p+n);
        };
        auto fmt=CMSampleBufferGetFormatDescription(s);
        auto attachments=CMSampleBufferGetSampleAttachmentsArray(s,false);
        bool key=!attachments||CFDictionaryGetValue((CFDictionaryRef)CFArrayGetValueAtIndex(attachments,0),kCMSampleAttachmentKey_NotSync)!=kCFBooleanTrue;
        if(key) for(int i=0;i<(wideHEVC?3:2);++i){
            const uint8_t *p;size_t len;
            auto rc=wideHEVC?CMVideoFormatDescriptionGetHEVCParameterSetAtIndex(fmt,i,&p,&len,nullptr,nullptr)
                            :CMVideoFormatDescriptionGetH264ParameterSetAtIndex(fmt,i,&p,&len,nullptr,nullptr);
            if(!rc)nal(p,len);
        }
        auto block=CMSampleBufferGetDataBuffer(s);
        size_t n=CMBlockBufferGetDataLength(block);
        std::vector<uint8_t> raw(n);
        if(CMBlockBufferCopyDataBytes(block,0,n,raw.data()))return;
        for(size_t pos=0;pos+4<=n;){
            uint32_t len;
            memcpy(&len,raw.data()+pos,4);len=ntohl(len);pos+=4;
            if(pos+len>n)return;
            nal(raw.data()+pos,len);pos+=len;
        }
        uint32_t length=htonl(bytes.size()-4);
        memcpy(bytes.data(),&length,4);
        sendPacket(bytes.data(),bytes.size());
    }
    bool init(id<MTLCommandQueue> q,int peer){
        queue=q;fd=peer;
        NSError *err=NULL;
        id<MTLLibrary> lib=[q.device newLibraryWithSource:@R"(
#include <metal_stdlib>
using namespace metal;
kernel void packEyes(texture2d<float,access::sample> src [[texture(0)]],
    texture2d<float,access::write> dst [[texture(1)]], constant float4 &rect [[buffer(0)]],
    constant uint &side [[buffer(1)]],constant uint &periphery [[buffer(2)]],uint2 p [[thread_position_in_grid]]){
    constexpr sampler samp(coord::pixel,filter::linear,address::clamp_to_edge);
    if(p.x>=dst.get_width()/2 || p.y>=dst.get_height())return;
    float2 extent=float2(dst.get_width()/2,dst.get_height());
    float2 texel=float2(p)+.5;
    if(periphery){
        float r=length(texel/extent-.5);
        texel=mix(texel,floor(texel*.5)*2.+1.,smoothstep(.26,.55,r));
    }
    float4 c=src.sample(samp,rect.xy+texel*rect.zw/extent);
    dst.write(float4(c.rgb,1),p+uint2(side*(dst.get_width()/2),0));
})" options:NULL error:&err];
        if(!lib){NSLog(@"%@",err);return false;}
        pack=[q.device newComputePipelineStateWithFunction:[lib newFunctionWithName:@"packEyes"] error:&err];
        if(!pack||CVMetalTextureCacheCreate(NULL,NULL,q.device,NULL,&cache))return false;
        NSDictionary *attrs=@{(id)kCVPixelBufferPixelFormatTypeKey:@(kCVPixelFormatType_32BGRA),
            (id)kCVPixelBufferMetalCompatibilityKey:@YES,(id)kCVPixelBufferIOSurfacePropertiesKey:@{}};
#ifdef __x86_64__
        if(wideHEVC){
            auto helper=std::make_unique<nativeVideo::Bridge>();
            if(helper->open(peer,attrs)){
                bridge=std::move(helper);
                return true;
            }
        }
#endif
        // On this Mac the low-latency bitrate controller halves throughput
        // for 4128-wide HEVC. Keep realtime, no B frames, and hardware encoding.
        // Rosetta's low latency AVC path can return blank YUV planes.
#ifdef __x86_64__
        bool useLowLatency=false;
#else
        // On Apple silicon the AVC low-latency rate controller can report
        // success but drop every 3840-wide frame at 90/120 Hz.
        bool useLowLatency=!wideHEVC&&initialHz==72;
#endif
        NSDictionary *spec=@{(id)kVTVideoEncoderSpecification_EnableLowLatencyRateControl:@(useLowLatency),
                             (id)kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder:@YES};
        if(VTCompressionSessionCreate(NULL,2*W,H,wideHEVC?kCMVideoCodecType_HEVC:kCMVideoCodecType_H264,(__bridge CFDictionaryRef)spec,
            (__bridge CFDictionaryRef)attrs,NULL,callback,this,&vt)){
            // Some Intel encoders cannot use low latency rate control or a
            // hardware-only profile. Let VideoToolbox negotiate the fallback.
            if(VTCompressionSessionCreate(NULL,2*W,H,wideHEVC?kCMVideoCodecType_HEVC:kCMVideoCodecType_H264,
                NULL,(__bridge CFDictionaryRef)attrs,NULL,callback,this,&vt))return false;
        }
        VTSessionSetProperty(vt,kVTCompressionPropertyKey_RealTime,kCFBooleanTrue);
        if(wideHEVC)VTSessionSetProperty(vt,kVTCompressionPropertyKey_PrioritizeEncodingSpeedOverQuality,kCFBooleanTrue);
        VTSessionSetProperty(vt,kVTCompressionPropertyKey_AllowFrameReordering,kCFBooleanFalse);
        VTSessionSetProperty(vt,kVTCompressionPropertyKey_AverageBitRate,(__bridge CFNumberRef)@(1000000*std::clamp(getenv("LUMEN_MBPS")?atoi(getenv("LUMEN_MBPS")):64,12,100)));
        VTSessionSetProperty(vt,kVTCompressionPropertyKey_ExpectedFrameRate,(__bridge CFNumberRef)@(initialHz));
        VTSessionSetProperty(vt,kVTCompressionPropertyKey_MaxKeyFrameInterval,(__bridge CFNumberRef)@(initialHz/2));
        return VTCompressionSessionPrepareToEncodeFrames(vt)==0;
    }
    bool encode(Capture cap,id<MTLTexture> __strong tex[2],XrRect2Di rect[2],const Scene* scene=nullptr){
        if(busy>=(liveHz.load()>72?4:3)){++dropped;return true;}
        CVPixelBufferRef pb=nullptr;
#ifdef __x86_64__
        if(bridge)pb=CVPixelBufferRetain(bridge->target);
        else
#endif
        if(CVPixelBufferPoolCreatePixelBuffer(NULL,VTCompressionSessionGetPixelBufferPool(vt),&pb))return false;
        CVMetalTextureRef out=nullptr;
        auto rc=CVMetalTextureCacheCreateTextureFromImage(NULL,cache,pb,NULL,getenv("LUMEN_VESPER")?MTLPixelFormatBGRA8Unorm:MTLPixelFormatBGRA8Unorm_sRGB,W*2,H,0,&out);
        if(rc){CFRelease(pb);return false;}
        id<MTLCommandBuffer> cb=[queue commandBuffer];
        if(scene){
            if(!compositor.draw(cb,CVMetalTextureGetTexture(out),cap.views,*scene)){CFRelease(out);CFRelease(pb);return false;}
        }else{
        id<MTLComputeCommandEncoder> ce=[cb computeCommandEncoder];
        [ce setComputePipelineState:pack];
        uint32_t fovea=foveaEnabled;
        [ce setBytes:&fovea length:4 atIndex:2];
        [ce setTexture:CVMetalTextureGetTexture(out) atIndex:1];
        for(unsigned i=0;i<2;i++){
            auto r=rect[i];float rr[]={float(r.offset.x),float(r.offset.y),float(r.extent.width),float(r.extent.height)};
            [ce setTexture:tex[i] atIndex:0];[ce setBytes:rr length:16 atIndex:0];[ce setBytes:&i length:4 atIndex:1];
            [ce dispatchThreadgroups:MTLSizeMake((W+15)/16,(H+15)/16,1) threadsPerThreadgroup:MTLSizeMake(16,16,1)];
        }
        [ce endEncoding];
        }
        [cb commit];[cb waitUntilCompleted];
        CFRelease(out);
        if(cb.status!=MTLCommandBufferStatusCompleted){CFRelease(pb);return false;}
        if(screenshotRequested.exchange(false)&&getenv("LUMEN_SHOTS")){
            // Copy one eye before an IOSurface is reused by the native encoder.
            CIImage *image=[CIImage imageWithCVPixelBuffer:pb];
            CGImageRef copy=[[CIContext context] createCGImage:image fromRect:CGRectMake(0,0,W,H)];
            if(copy)dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
                @autoreleasepool {
                    NSURL *folder=[NSURL fileURLWithPath:[NSString stringWithUTF8String:getenv("LUMEN_SHOTS")] isDirectory:YES];
                    NSURL *url=[folder URLByAppendingPathComponent:[NSUUID.UUID.UUIDString stringByAppendingString:@".png"]];
                    CGImageDestinationRef file=CGImageDestinationCreateWithURL((__bridge CFURLRef)url,CFSTR("public.png"),1,NULL);
                    if(file){CGImageDestinationAddImage(file,copy,NULL);CGImageDestinationFinalize(file);CFRelease(file);}
                    CGImageRelease(copy);
                }
            });
        }
#ifdef __x86_64__
        if(bridge){
            CFRelease(pb);
            std::lock_guard<std::mutex> serial(writer);
            return bridge->submit(cap);
        }
#endif
        return compress(cap,pb);
    }
    bool compress(Capture cap,CVPixelBufferRef pb){
        ++busy;
        int rate=liveMbps.load(), hz=liveHz.load();
        if(rate>=12&&rate<=100&&rate!=lastRate){
            if(!VTSessionSetProperty(vt,kVTCompressionPropertyKey_AverageBitRate,(__bridge CFNumberRef)@(rate*1000000)))lastRate=rate;
        }
        if(hz!=lastHz){
            VTSessionSetProperty(vt,kVTCompressionPropertyKey_ExpectedFrameRate,(__bridge CFNumberRef)@(hz));
            VTSessionSetProperty(vt,kVTCompressionPropertyKey_MaxKeyFrameInterval,(__bridge CFNumberRef)@(hz/2));
            lastHz=hz;
        }
        auto *meta=new Meta{cap,Timer::now()};
        CMTime duration=CMTimeMake(1,hz);
        NSDictionary* options=forceRecovery.exchange(false)?@{(id)kVTEncodeFrameOptionKey_ForceKeyFrame:@YES}:nil;
        OSStatus e=VTCompressionSessionEncodeFrame(vt,pb,pts,duration,(__bridge CFDictionaryRef)options,meta,NULL);
        ++frame;pts=CMTimeAdd(pts,duration);
        CFRelease(pb);
        if(e){delete meta;--busy;}
        return !e;
    }
};
