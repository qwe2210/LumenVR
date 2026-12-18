#pragma once
// Convert a released image to a retained 2D Metal texture. Each GL image
// gets an independent blit target until both eyes have finished reading it.
static XrResult resolveImage(const XrSwapchainSubImage& sub,unsigned slot,Surface& out){
    auto s=sub.swapchain;
    if(!chains.count(s)||s->depth||s->released<0)return XR_ERROR_LAYER_INVALID;
    auto& area=sub.imageRect;
    if(sub.imageArrayIndex>=s->layers||area.offset.x<0||area.offset.y<0||
       area.extent.width<1||area.extent.height<1||
       int64_t(area.offset.x)+area.extent.width>s->width||
       int64_t(area.offset.y)+area.extent.height>s->height)return XR_ERROR_SWAPCHAIN_RECT_INVALID;
    out.crop=area;
    if(gl){
        if(!gl->copyEye(device,slot,s->opengl->names[s->released],s->layers>1,
            sub.imageArrayIndex,s->format==GL_SRGB8_ALPHA8,out.crop))return XR_ERROR_RUNTIME_FAILURE;
        out.texture=gl->eyes[slot].output;
    }else{
        id<MTLTexture> tex=s->tex[s->released];
        if(tex.textureType==MTLTextureType2DArray)
            tex=[tex newTextureViewWithPixelFormat:tex.pixelFormat textureType:MTLTextureType2D
                levels:NSMakeRange(0,1) slices:NSMakeRange(sub.imageArrayIndex,1)];
        out.texture=tex;
    }
    return out.texture?XR_SUCCESS:XR_ERROR_RUNTIME_FAILURE;
}
static bool validFov(XrFovf f){
    auto t=slopes(f);
    return isfinite(t.x)&&isfinite(t.y)&&isfinite(t.z)&&isfinite(t.w)&&t.x<t.y&&t.z<t.w;
}
static XrResult composeFrame(const XrFrameEndInfo* end){
    if(end->environmentBlendMode!=XR_ENVIRONMENT_BLEND_MODE_OPAQUE)return XR_ERROR_ENVIRONMENT_BLEND_MODE_UNSUPPORTED;
    if(!end->layerCount)return XR_SUCCESS;
    if(end->layerCount>maxLayers)return XR_ERROR_LAYER_LIMIT_EXCEEDED;
    if(!end->layers)return XR_ERROR_VALIDATION_FAILURE;
    @autoreleasepool {
        if(graphics==API::vulkan&&vk.wait(vk.queue)!=VK_SUCCESS)return XR_ERROR_RUNTIME_FAILURE;
        if(gl&&!gl->finishApp())return XR_ERROR_RUNTIME_FAILURE;
        ScopedCGL scope(gl?gl->ctx:nullptr);if(gl&&!scope.ok)return XR_ERROR_RUNTIME_FAILURE;
        Capture cap{current.eye[0],current.eye[1]};
        Scene scene;
        bool firstProjection=true;
        bool fast=end->layerCount==1;
        for(uint32_t index=0;index<end->layerCount;index++){
            const auto* layer=end->layers[index];
            if(!layer||!spaces.count(layer->space))return XR_ERROR_LAYER_INVALID;
            auto origin=sample(layer->space);
            Surface common;
            common.useAlpha=layer->layerFlags&XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
            common.straight=layer->layerFlags&XR_COMPOSITION_LAYER_UNPREMULTIPLIED_ALPHA_BIT;
            if(common.useAlpha)fast=false;
            for(auto* ext=(const XrBaseInStructure*)layer->next;ext;ext=ext->next){
                if(ext->type!=XR_TYPE_COMPOSITION_LAYER_COLOR_SCALE_BIAS_KHR)continue;
                if(!enabled(XR_KHR_COMPOSITION_LAYER_COLOR_SCALE_BIAS_EXTENSION_NAME))return XR_ERROR_LAYER_INVALID;
                auto color=(const XrCompositionLayerColorScaleBiasKHR*)ext;
                common.scale=color->colorScale;common.bias=color->colorBias;fast=false;
            }
            if(layer->type==XR_TYPE_COMPOSITION_LAYER_PROJECTION){
                auto p=(const XrCompositionLayerProjection*)layer;
                if(!p->views||p->viewCount!=2)return XR_ERROR_LAYER_INVALID;
                for(int i=0;i<2;++i){
                    const auto& v=p->views[i];
                    if(v.type!=XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW||!validFov(v.fov))return XR_ERROR_LAYER_INVALID;
                    if(!goodPose(v.pose))return XR_ERROR_POSE_INVALID;
                    for(auto ext=(const XrBaseInStructure*)v.next;ext;ext=ext->next){
                        if(ext->type!=XR_TYPE_COMPOSITION_LAYER_DEPTH_INFO_KHR)continue;
                        auto d=(const XrCompositionLayerDepthInfoKHR*)ext;
                        const auto &sub=d->subImage;auto chain=sub.swapchain;auto area=sub.imageRect;
                        if(!enabled(XR_KHR_COMPOSITION_LAYER_DEPTH_EXTENSION_NAME)||!chains.count(chain)||
                           !chain->depth||chain->released<0||!(d->minDepth>=0&&d->maxDepth<=1&&d->minDepth<=d->maxDepth)||
                           !(d->nearZ>0&&d->farZ>0&&d->farZ!=d->nearZ))return XR_ERROR_LAYER_INVALID;
                        if(sub.imageArrayIndex>=chain->layers||area.offset.x<0||area.offset.y<0||
                            area.extent.width<1||area.extent.height<1||
                            int64_t(area.offset.x)+area.extent.width>chain->width||
                            int64_t(area.offset.y)+area.extent.height>chain->height)return XR_ERROR_SWAPCHAIN_RECT_INVALID;
                        if(graphics==API::metal&&firstProjection&&d->minDepth<d->maxDepth){
                            auto texture=chain->tex[chain->released];
                            if(texture.textureType==MTLTextureType2DArray)
                                texture=[texture newTextureViewWithPixelFormat:texture.pixelFormat textureType:MTLTextureType2D
                                    levels:NSMakeRange(0,1) slices:NSMakeRange(sub.imageArrayIndex,1)];
                            if(!texture)return XR_ERROR_LAYER_INVALID;
                            scene.depth[i]=texture;scene.depthRect[i]=area;
                            scene.range[i]={d->minDepth,1.f/(d->maxDepth-d->minDepth),1.f/d->nearZ,1.f/d->farZ};
                        }
                    }
                    auto s=common;
                    auto rc=resolveImage(v.subImage,2*index+i,s);if(XR_FAILED(rc))return rc;
                    s.world=mul(origin.pose,v.pose);s.fov=v.fov;
                    if(firstProjection)cap.views[i]={s.world,s.fov};
                    scene.eyes[i].push_back(s);
                }
                firstProjection=false;
                continue;
            }
            fast=false;
            XrEyeVisibility visibility;
            XrSwapchainSubImage sub;
            Pose pose;
            if(layer->type==XR_TYPE_COMPOSITION_LAYER_QUAD){
                auto q=(const XrCompositionLayerQuad*)layer;
                visibility=q->eyeVisibility;pose=q->pose;sub=q->subImage;
                common.shape=Surface::Quad;common.width=q->size.width;common.height=q->size.height;
                if(!(common.width>0&&common.height>0&&isfinite(common.width)&&isfinite(common.height)))return XR_ERROR_LAYER_INVALID;
            }else if(layer->type==XR_TYPE_COMPOSITION_LAYER_CYLINDER_KHR&&enabled(XR_KHR_COMPOSITION_LAYER_CYLINDER_EXTENSION_NAME)){
                auto c=(const XrCompositionLayerCylinderKHR*)layer;
                visibility=c->eyeVisibility;pose=c->pose;sub=c->subImage;
                if(!(c->radius>=0&&c->centralAngle>=0&&c->centralAngle<2*M_PI&&c->aspectRatio>0&&isfinite(c->aspectRatio)))return XR_ERROR_LAYER_INVALID;
                common.shape=Surface::Cylinder;common.arc=c->centralAngle;
                common.infinite=c->radius==0||isinf(c->radius);
                common.radius=common.infinite?1:c->radius;
                common.height=common.radius*common.arc/c->aspectRatio;
                if(!isfinite(common.height))return XR_ERROR_LAYER_INVALID;
            }else return XR_ERROR_LAYER_INVALID;
            if(visibility!=XR_EYE_VISIBILITY_BOTH&&visibility!=XR_EYE_VISIBILITY_LEFT&&visibility!=XR_EYE_VISIBILITY_RIGHT)
                return XR_ERROR_LAYER_INVALID;
            if(!goodPose(pose))return XR_ERROR_POSE_INVALID;
            common.world=mul(origin.pose,pose);
            auto rc=resolveImage(sub,2*index,common);if(XR_FAILED(rc))return rc;
            if(!origin.valid)continue;
            if(visibility!=XR_EYE_VISIBILITY_RIGHT)scene.eyes[0].push_back(common);
            if(visibility!=XR_EYE_VISIBILITY_LEFT)scene.eyes[1].push_back(common);
        }
        if(gl){
            glFinish();
            for(unsigned j=2*end->layerCount;j<2*maxLayers;++j)if(gl->eyes[j].rect)gl->eyes[j].clear();
        }
        if(fast){
            id<MTLTexture> tex[2]={scene.eyes[0][0].texture,scene.eyes[1][0].texture};
            XrRect2Di rects[2]={scene.eyes[0][0].crop,scene.eyes[1][0].crop};
            return encoder->encode(cap,tex,rects)?XR_SUCCESS:XR_ERROR_RUNTIME_FAILURE;
        }
        return encoder->encode(cap,nullptr,nullptr,&scene)?XR_SUCCESS:XR_ERROR_RUNTIME_FAILURE;
    }
}
