#pragma once
#include "LayerArt.h"
struct DemoLayers {
    XrSwapchain atlas{};
    XrSpace head{};
    XrCompositionLayerQuad title{XR_TYPE_COMPOSITION_LAYER_QUAD};
    XrCompositionLayerCylinderKHR hint{XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR};
    XrCompositionLayerColorScaleBiasKHR tint{XR_TYPE_COMPOSITION_LAYER_COLOR_SCALE_BIAS_KHR};
    const XrCompositionLayerBaseHeader* stack[16]{};
    PFN_xrLocateSpaces locateMany{};
    void create(XrInstance xr,XrSession session,XrSpace local,Metal& gpu){
        XR(xrGetInstanceProcAddr(xr,"xrLocateSpaces",(PFN_xrVoidFunction*)&locateMany));CHECK(locateMany);
        XrReferenceSpaceCreateInfo ref{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        ref.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_VIEW;ref.poseInReferenceSpace=zeroPose;
        XR(xrCreateReferenceSpace(session,&ref,&head));
        XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sc.createFlags=XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT;
        sc.usageFlags=XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT|XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        sc.width=LayerArt::width;sc.height=LayerArt::height;
        sc.sampleCount=sc.faceCount=sc.mipCount=sc.arraySize=1;sc.format=MTLPixelFormatRGBA8Unorm_sRGB;
        XR(xrCreateSwapchain(session,&sc,&atlas));
        uint32_t n=0,idx=0;
        XrSwapchainImageMetalKHR image{XR_TYPE_SWAPCHAIN_IMAGE_METAL_KHR};
        XR(xrEnumerateSwapchainImages(atlas,1,&n,(XrSwapchainImageBaseHeader*)&image));CHECK(n==1);
        XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO,nullptr,XR_INFINITE_DURATION};
        XR(xrAcquireSwapchainImage(atlas,nullptr,&idx));XR(xrWaitSwapchainImage(atlas,&wait));
        LayerArt art(false);
        auto buf=[gpu.queue.device newBufferWithBytes:art.pixels.data() length:art.pixels.size() options:MTLResourceStorageModeShared];
        auto cb=[gpu.queue commandBuffer];auto copy=[cb blitCommandEncoder];
        [copy copyFromBuffer:buf sourceOffset:0 sourceBytesPerRow:4*sc.width sourceBytesPerImage:art.pixels.size()
                   sourceSize:MTLSizeMake(sc.width,sc.height,1) toTexture:(__bridge id<MTLTexture>)image.texture
             destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
        [copy endEncoding];[cb commit];[cb waitUntilCompleted];CHECK(cb.status==MTLCommandBufferStatusCompleted);
        XR(xrReleaseSwapchainImage(atlas,nullptr));
        title.space=local;hint.space=head;
        title.layerFlags=hint.layerFlags=XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT|XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;
        title.eyeVisibility=hint.eyeVisibility=XR_EYE_VISIBILITY_BOTH;
        title.subImage={atlas,{{0,0},{LayerArt::width,LayerArt::strip}},0};
        hint.subImage={atlas,{{0,LayerArt::strip},{LayerArt::width,LayerArt::strip}},0};
        title.size={1.16f,1.16f*LayerArt::strip/LayerArt::width};
        hint.pose=zeroPose;hint.pose.position.y=-.69f;
        hint.radius=1.5f;hint.centralAngle=.86f;hint.aspectRatio=float(LayerArt::width)/LayerArt::strip;
        hint.next=&tint;
    }
    void submit(XrSession session,XrSpace local,XrFrameEndInfo& end,int frame,bool down){
        XrSpace sources[]={head,local};
        XrSpacesLocateInfo info{XR_TYPE_SPACES_LOCATE_INFO,nullptr,local,end.displayTime,2,sources};
        XrSpaceLocationData locations[2];XrSpaceVelocityData velocities[2];
        XrSpaceVelocities v{XR_TYPE_SPACE_VELOCITIES,nullptr,2,velocities};
        XrSpaceLocations loc{XR_TYPE_SPACE_LOCATIONS,&v,2,locations};
        XR(locateMany(session,&info,&loc));CHECK((locations[0].locationFlags&3)==3);
        if(!frame)title.pose=mul(locations[0].pose,Pose{{0,0,0,1},{0,.8f,-1.85f}});
        tint.colorScale=down?XrColor4f{.25f,1,1,1}:XrColor4f{1,1,1,1};
        stack[0]=end.layers[0];stack[1]=(const XrCompositionLayerBaseHeader*)&title;
        stack[2]=(const XrCompositionLayerBaseHeader*)&hint;
        end.layerCount=3;end.layers=stack;
        if(!getenv("LUMEN_LAYER_TEST"))return;
        frame=int(lroundf(locations[0].pose.position.z*10000));
        if(!frame){
            CHECK(xrBeginFrame(session,nullptr)==XR_ERROR_CALL_ORDER_INVALID);
            end.layerCount=17;CHECK(xrEndFrame(session,&end)==XR_ERROR_LAYER_LIMIT_EXCEEDED);
            end.layerCount=3;hint.radius=-1;CHECK(xrEndFrame(session,&end)==XR_ERROR_LAYER_INVALID);hint.radius=1.5f;
            title.subImage.imageRect.offset.x=100;
            CHECK(xrEndFrame(session,&end)==XR_ERROR_SWAPCHAIN_RECT_INVALID);
            title.subImage.imageRect.offset.x=0;
            for(int j=3;j<16;++j)stack[j]=stack[1];
            end.layerCount=16;
            fprintf(stderr,"Batch poses, invalid bounds, radius, frame order and layer limit OK\n");
        }
        if(frame>=22&&frame<35)title.eyeVisibility=XR_EYE_VISIBILITY_LEFT;
        else title.eyeVisibility=XR_EYE_VISIBILITY_BOTH;
        if(frame>=45&&frame<55){end.layers=stack+1;end.layerCount=2;}
        if(frame>=61&&frame<70)end.layerCount=1;
    }
    void destroy(){XR(xrDestroySpace(head));XR(xrDestroySwapchain(atlas));}
};
