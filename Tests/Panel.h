#pragma once
// The two calibration clients share only projection math and Metal drawing.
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

// Vertex positions are in eye space after applying the inverse eye pose.
// Depth is constant in clip space for this single plane. A full 3D game
// should use its engine's near/far and depth convention.
static const char* shader = R"MSL(
#include <metal_stdlib>
using namespace metal;
struct BoardView { float4 center, right, up, f; };
struct Out { float4 position [[position]]; float4 chart; };
vertex Out project(uint i [[vertex_id]], constant BoardView& u [[buffer(0)]]) {
    float2 v = float2((i==1 || i==2 || i==4) ? 1.f : -1.f,
                      (i==0 || i==1 || i==3) ? 1.f : -1.f);
    float3 eye = u.center.xyz + u.right.xyz*v.x + u.up.xyz*v.y;
    float depth = -eye.z;
    float2 clip = (2.f*eye.xy - depth*(u.f.yw+u.f.xz)) / (u.f.yw-u.f.xz);
    return {float4(clip,depth*.5f,depth), float4(v.x,-v.y,u.center.w,u.right.w)};
}
float aa(float d){float w=max(fwidth(d),.0001f);return 1.f-smoothstep(-w,w,d);}
float rect(float2 p,float2 size){float2 q=abs(p)-size;return aa(max(q.x,q.y));}
fragment float4 paint(Out in [[stage_in]]) {
    float4 chart = in.chart;
    float2 p=chart.xy*float2(1.05f,.68f);
    float3 cyan=float3(.09f,.84f,.71f),ivory=float3(.91f,.97f,1.f);
    float d=length(p);
    float3 c=mix(float3(.012f,.026f,.057f),float3(.023f,.067f,.107f),1.f-smoothstep(0.f,1.15f,d));
    float2 b=abs(p)-float2(.975f,.605f);
    float edge=length(max(b,float2(0)))+min(max(b.x,b.y),0.f)-.056f;
    if(edge>.004f)discard_fragment();
    c=mix(c,float3(.085f,.22f,.33f),aa(abs(edge)-.0025f));
    // Both eyes see identical surface features. No screen-space eye offsets.
    c=mix(c,float3(.065f,.19f,.3f),aa(abs(d-.283f)-.0025f));
    c=mix(c,chart.w>.5f?float3(1.f,.51f,.02f):cyan,aa(abs(d-.131f)-.004f));
    c=mix(c,ivory,max(rect(p,float2(.064f,.009f)),rect(p,float2(.009f,.064f))));
    float2 a=p-float2(0.f,-.443f);
    float arrow=max(rect(a-float2(0,.026f),float2(.016f,.052f)),
                    aa(max(abs(a.x)-.94f*(a.y+.081f),a.y-.005f)));
    c=mix(c,cyan,arrow);
    c=mix(c,float3(1.f,.26f,.048f),rect(p-float2(-.805f,-.445f),float2(.066f,.047f)));
    c=mix(c,float3(.041f,.47f,.97f),rect(p-float2(.805f,-.445f),float2(.066f,.047f)));
    float2 rails=float2(abs(p.x)-.802f,p.y);
    c=mix(c,float3(.094f,.256f,.362f),rect(rails,float2(.002f,.258f)));
    c=mix(c,ivory,rect(rails,float2(.039f,.004f)));
    float k=floor((p.x+.4f)*10.f);
    float patchMask=rect(p-float2((k-3.5f)*.1f,.431f),float2(.043f,.027f));
    c=mix(c,float3(clamp((k+1.f)*.125f,0.f,1.f)),patchMask*rect(p-float2(0,.431f),float2(.4f,.04f)));
    c=mix(c,float3(.094f,.256f,.362f),rect(p-float2(0,.532f),float2(.394f,.0025f)));
    c=mix(c,cyan,rect(p-float2(.372f*sin(chart.z),.532f),float2(.022f,.012f)));
    return float4(c,1.f);
}

)MSL";

struct PanelRenderer {
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> pipeline;
    MTLPixelFormat format{};
    void preparePipeline(){
        NSError* error = nil;
        auto lib = [queue.device newLibraryWithSource:[NSString stringWithUTF8String:shader]
                                             options:nil error:&error];
        if (!lib) NSLog(@"%@",error);
        CHECK(lib);
        MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
        desc.vertexFunction = [lib newFunctionWithName:@"project"];
        desc.fragmentFunction = [lib newFunctionWithName:@"paint"];
        desc.colorAttachments[0].pixelFormat = format;
        pipeline = [queue.device newRenderPipelineStateWithDescriptor:desc error:&error];
        if (!pipeline) NSLog(@"%@",error);
        CHECK(pipeline);
    }
    id<MTLCommandBuffer> draw(id<MTLTexture> texture, const BoardView& board,int width=0,int height=0) {
        auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = texture;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        pass.colorAttachments[0].clearColor = MTLClearColorMake(.003,.006,.013,1);
        auto cmd = [queue commandBuffer];
        auto encoder = [cmd renderCommandEncoderWithDescriptor:pass];
        CHECK(encoder);
        if(width&&height)[encoder setViewport:MTLViewport{0,0,double(width),double(height),0,1}];
        [encoder setRenderPipelineState:pipeline];
        [encoder setVertexBytes:&board length:sizeof(board) atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        [encoder endEncoding];
        [cmd commit];return cmd;
    }
};
