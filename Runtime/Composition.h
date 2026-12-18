#pragma once
#include "../Shared/Math.h"
#include <vector>
#include <algorithm>
#include <cmath>

// Layers are composited in submission order, in linear light, directly into
// the side-by-side video buffer. Textures stay alive through GPU completion.
constexpr unsigned maxLayers=16;
struct Surface {
    enum Shape { Projection, Quad, Cylinder } shape=Projection;
    id<MTLTexture> texture=nil;
    XrRect2Di crop{};
    Pose world=zeroPose;
    XrFovf fov{};
    float width=0,height=0,radius=0,arc=0;
    bool useAlpha=false,straight=false,infinite=false;
    XrColor4f scale{1,1,1,1},bias{};
};
struct Scene {
    std::vector<Surface> eyes[2];
    id<MTLTexture> depth[2]{};
    XrRect2Di depthRect[2]{};
    XrVector4f range[2]{};
};
static XrVector4f slopes(XrFovf f){
    return {tanf(f.angleLeft),tanf(f.angleRight),tanf(f.angleDown),tanf(f.angleUp)};
}
struct Compositor {
    struct Params {
        XrVector4f depthRect,depthRange,target;
        Q q;
        XrVector4f offset,frustum,source,region,geometry;
        XrColor4f scale,bias;
        uint32_t shape,alpha,straight,reserved;
    };
    static_assert(sizeof(Params)==192);
    id<MTLRenderPipelineState> pipelines[2];
    bool prepare(id<MTLDevice> gpu,MTLPixelFormat fmt){
        auto &pipeline=pipelines[fmt==MTLPixelFormatBGRA8Unorm_sRGB];
        if(pipeline)return true;
        NSError *err=nil;
        auto lib=[gpu newLibraryWithSource:@R"MSL(
#include <metal_stdlib>
using namespace metal;
struct Params {
    float4 depthRect,depthRange,target;
    float4 q,offset,frustum,source,region,geometry,scale,bias;
    uint shape,alpha,straight,reserved;
};
struct Vertex {float4 position [[position]];float2 uv;};
vertex Vertex place(uint vertexID [[vertex_id]],constant Params &p [[buffer(0)]],
                    constant uint &steps [[buffer(1)]]){
    // Strip of two vertices per column. A curved panel is tessellated along
    // its actual arc, not bent as a 2D screen-space effect.
    float2 uv=float2(float(vertexID>>1)/float(steps),float(vertexID&1));
    float3 pos;
    if(p.shape==0){
        pos=float3(mix(p.source.x,p.source.y,uv.x),mix(p.source.w,p.source.z,uv.y),-1.f);
    }else if(p.shape==1){
        pos=float3((uv.x-.5f)*p.geometry.x,(.5f-uv.y)*p.geometry.y,0.f);
    }else{
        float a=(uv.x-.5f)*p.geometry.w;
        pos=float3(sin(a)*p.geometry.z,(.5f-uv.y)*p.geometry.y,-cos(a)*p.geometry.z);
    }
    float3 eye=pos + 2.f*cross(p.q.xyz,cross(p.q.xyz,pos)+p.q.w*pos) + p.offset.xyz;
    float depth=-eye.z;
    float4 f=p.frustum;
    float2 clip=(2.f*eye.xy-depth*(f.yw+f.xz))/(f.yw-f.xz);
    return {float4(clip,depth*.5f,depth),uv};
}
fragment float4 paint(Vertex v [[stage_in]],constant Params &p [[buffer(0)]],
                      texture2d<float> image [[texture(0)]],depth2d<float> depth [[texture(1)]]){
    if(p.target.w>0.){
        constexpr sampler nearest(coord::pixel,filter::nearest,address::clamp_to_edge);
        float2 uv=(v.position.xy-float2(p.target.z,0.))/p.target.xy;
        float z=depth.sample(nearest,p.depthRect.xy+uv*p.depthRect.zw);
        float t=clamp((z-p.depthRange.x)*p.depthRange.y,0.f,1.f);
        // Fragment w is reciprocal eye-space distance. Works for reverse-Z too.
        if(mix(p.depthRange.z,p.depthRange.w,t)>v.position.w+.0001f)discard_fragment();
    }
    constexpr sampler filtering(coord::pixel,filter::linear,address::clamp_to_edge);
    float2 a=p.region.xy,b=a+p.region.zw;
    float2 pixel=clamp(mix(a,b,v.uv),min(a,b)+.5f,max(a,b)-.5f);
    if(p.reserved && !p.shape){
        float2 coarse=a+floor((pixel-a)*.5)*2.+1.;
        pixel=mix(pixel,coarse,smoothstep(.26,.55,length(v.uv-.5)));
    }
    float4 c=image.sample(filtering,pixel);
    if(!p.alpha)c.a=1;
    else if(p.straight)c.rgb*=c.a;
    return c*p.scale+p.bias;
}
)MSL" options:nil error:&err];
        if(!lib){NSLog(@"Lumen compositor: %@",err);return false;}
        auto d=[MTLRenderPipelineDescriptor new];
        d.vertexFunction=[lib newFunctionWithName:@"place"];
        d.fragmentFunction=[lib newFunctionWithName:@"paint"];
        auto a=d.colorAttachments[0];a.pixelFormat=fmt;a.blendingEnabled=YES;
        a.sourceRGBBlendFactor=MTLBlendFactorOne;a.destinationRGBBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
        a.sourceAlphaBlendFactor=MTLBlendFactorOne;a.destinationAlphaBlendFactor=MTLBlendFactorOneMinusSourceAlpha;
        pipeline=[gpu newRenderPipelineStateWithDescriptor:d error:&err];
        if(!pipeline)NSLog(@"Lumen compositor: %@",err);
        return pipeline!=nil;
    }
    bool draw(id<MTLCommandBuffer> cb,id<MTLTexture> dst,const Eye* eyes,const Scene& layers){
        if(!prepare(dst.device,dst.pixelFormat))return false;
        auto pass=[MTLRenderPassDescriptor renderPassDescriptor];
        auto out=pass.colorAttachments[0];out.texture=dst;out.loadAction=MTLLoadActionClear;
        out.storeAction=MTLStoreActionStore;out.clearColor=MTLClearColorMake(0,0,0,1);
        auto render=[cb renderCommandEncoderWithDescriptor:pass];if(!render)return false;
        [render setRenderPipelineState:pipelines[dst.pixelFormat==MTLPixelFormatBGRA8Unorm_sRGB]];
        for(unsigned i=0;i<2;++i){
            MTLViewport viewport={double(i*W),0,double(W),double(H),0,1};
            [render setViewport:viewport];[render setScissorRect:MTLScissorRect{size_t(i*W),0,size_t(W),size_t(H)}];
            bool projected=false;
            [render setFragmentTexture:layers.depth[i] atIndex:1];
            for(const auto& layer:layers.eyes[i]){
                auto pose=mul(inv(eyes[i].pose),layer.world);
                auto r=layer.crop;
                Params p{};
                if(projected&&layers.depth[i]&&layer.shape!=Surface::Projection&&!layer.infinite){
                    auto d=layers.depthRect[i];
                    p.depthRect={float(d.offset.x),float(d.offset.y),float(d.extent.width),float(d.extent.height)};
                    p.depthRange=layers.range[i];p.target={float(W),float(H),float(i*W),1};
                }
                if(layer.shape==Surface::Projection)projected=true;
                p.q=pose.orientation;
                if(layer.shape!=Surface::Projection&&!layer.infinite)
                    p.offset={pose.position.x,pose.position.y,pose.position.z,0};
                p.frustum=slopes(eyes[i].fov);p.source=slopes(layer.fov);
                p.region={float(r.offset.x),float(r.offset.y),float(r.extent.width),float(r.extent.height)};
                p.geometry={layer.width,layer.height,layer.radius,layer.arc};
                p.reserved=foveaEnabled;p.shape=layer.shape;p.alpha=layer.useAlpha;p.straight=layer.straight;
                p.scale=layer.scale;p.bias=layer.bias;
                uint32_t steps=layer.shape==Surface::Cylinder?std::max(4u,uint32_t(ceilf(layer.arc*40))):1u;
                [render setVertexBytes:&p length:sizeof p atIndex:0];[render setVertexBytes:&steps length:4 atIndex:1];
                [render setFragmentBytes:&p length:sizeof p atIndex:0];[render setFragmentTexture:layer.texture atIndex:0];
                [render drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:2*(steps+1)];
            }
        }
        [render endEncoding];return true;
    }
};
