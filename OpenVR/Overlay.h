#pragma once
// In-process overlays owned by this scene application. Slots 0 and 1 belong
// to the compositor eyes. Overlay handles are never recycled across destroys.
struct Overlay {
    string key,name;
    unsigned slot=0;
    bool visible=false;
    uint32_t sort=0,flags=0;
    float width=1,aspect=1,curvature=0;
    XrColor4f tint{1,1,1,1};
    EColorSpace color=ColorSpace_Auto;
    VRTextureBounds_t bounds{0,0,1,1};
    ETrackingUniverseOrigin space=TrackingUniverseStanding;
    uint32_t device=k_unTrackedDeviceIndexInvalid;
    Pose offset=zeroPose;
    deque<uint32_t> events;
    void notify(uint32_t type){
        if(events.size()==32)events.pop_front();
        events.push_back(type);
    }
    bool locatePanel(Surface& panel,int eye) const {
        if(!visible||!images[slot])return false;
        Located base;
        if(device==k_unTrackedDeviceIndexInvalid)base=reference(space);
        else if(!device)base=head();
        else base=locate(current,spatial,XR_REFERENCE_SPACE_TYPE_LOCAL,int(device)-1,true,zeroPose);
        if(!base.valid)return false;
        panel.world=mul(base.pose,offset);
        panel.texture=images[slot];
        panel.useAlpha=!(flags&VROverlayFlags_IgnoreTextureAlpha);
        panel.straight=!(flags&VROverlayFlags_IsPremultiplied);
        panel.scale={tint.r*tint.a,tint.g*tint.a,tint.b*tint.a,tint.a};
        int w=int(panel.texture.width),h=int(panel.texture.height);
        float lo=bounds.uMin,hi=bounds.uMax;
        if(flags&(VROverlayFlags_SideBySide_Parallel|VROverlayFlags_SideBySide_Crossed)){
            bool right=bool(eye)^bool(flags&VROverlayFlags_SideBySide_Crossed);
            if(right)lo=(hi+lo)/2;else hi=(hi+lo)/2;
        }
        int x=int(lroundf(w*lo)),y=int(lroundf(h*bounds.vMin));
        int dx=int(lroundf(w*hi))-x,dy=int(lroundf(h*bounds.vMax))-y;
        if(!dx||!dy)return false;
        panel.crop={{x,y},{dx,dy}};
        panel.width=width;panel.height=width*abs(dy)/(abs(dx)*aspect);
        panel.shape=Surface::Quad;
        if(curvature>.0001f){
            panel.shape=Surface::Cylinder;panel.arc=curvature*2*M_PI;
            panel.radius=width/panel.arc;
            panel.world=mul(panel.world,Pose{{0,0,0,1},{0,0,panel.radius}});
        }
        return true;
    }
};
static map<VROverlayHandle_t,Overlay> overlays;
static VROverlayHandle_t nextOverlay=1;
static bool presentStereo(){
    Capture cap{current.eye[0],current.eye[1]};
    struct Visible {Surface surface;uint32_t sort;float distance;};
    Scene scene;
    bool active=false;
    for(const auto& item:overlays)if(item.second.visible&&images[item.second.slot]){active=true;break;}
    if(!active)return encoder->encode(cap,images,rects);
    for(int i=0;i<2;i++){
        auto& dst=scene.eyes[i];Surface base;
        base.texture=images[i];base.crop=rects[i];base.world=cap.views[i].pose;base.fov=cap.views[i].fov;
        dst.push_back(base);
        vector<Visible> sorted;
        for(auto& entry:overlays){
            auto& o=entry.second;Surface layer;
            if(!o.locatePanel(layer,i))continue;
            auto delta=layer.world.position-head().pose.position;
            sorted.push_back({layer,o.sort,dot(delta,delta)});
        }
        stable_sort(sorted.begin(),sorted.end(),[](const Visible& a,const Visible& b){
            return a.sort==b.sort?a.distance>b.distance:a.sort<b.sort;
        });
        for(auto& v:sorted)dst.push_back(v.surface);
    }
    return encoder->encode(cap,nullptr,nullptr,&scene);
}
static EVROverlayError FindOverlay(const char* key,VROverlayHandle_t* out){
    if(!key||!out)return VROverlayError_InvalidParameter;
    *out=0;
    for(auto& item:overlays)if(item.second.key==key){*out=item.first;return VROverlayError_None;}
    return VROverlayError_UnknownOverlay;
}
static EVROverlayError CreateOverlay(const char* key,const char* name,VROverlayHandle_t* out){
    if(!out||!key||!*key||!name)return VROverlayError_InvalidParameter;
    *out=0;
    if(strlen(key)>=k_unVROverlayMaxKeyLength)return VROverlayError_KeyTooLong;
    if(strlen(name)>=k_unVROverlayMaxNameLength)return VROverlayError_NameTooLong;
    VROverlayHandle_t found;
    if(!FindOverlay(key,&found))return VROverlayError_KeyInUse;
    bool used[maxLayers+1]{};
    for(auto& item:overlays)used[item.second.slot]=true;
    for(unsigned i=2;i<=maxLayers;i++)if(!used[i]){
        auto& panel=overlays[*out=nextOverlay++];
        panel.key=key;panel.name=name;panel.slot=i;return VROverlayError_None;
    }
    return VROverlayError_OverlayLimitExceeded;
}
#define PANEL auto item=overlays.find(idn);if(item==overlays.end())return VROverlayError_InvalidHandle;auto& o=item->second
#define REQUIRE_PARAM(c) if(!(c))return VROverlayError_InvalidParameter
static EVROverlayError DestroyOverlay(VROverlayHandle_t idn){
    PANEL;images[o.slot]=nil;
    if(gl&&gl->eyes[o.slot].rect){ScopedCGL scope(gl->ctx);if(scope.ok)gl->eyes[o.slot].clear();}
    overlays.erase(item);return VROverlayError_None;
}
static uint32_t overlayText(VROverlayHandle_t idn,char* b,uint32_t n,EVROverlayError* e,bool key){
    auto it=overlays.find(idn);
    if(it==overlays.end()){if(e)*e=VROverlayError_InvalidHandle;return 0;}
    auto size=copyText((key?it->second.key:it->second.name).c_str(),b,n);
    if(e)*e=size>n?VROverlayError_ArrayTooSmall:VROverlayError_None;
    return size;
}
static uint32_t GetOverlayKey(VROverlayHandle_t h,char*b,uint32_t n,EVROverlayError*e){return overlayText(h,b,n,e,true);}
static uint32_t GetOverlayName(VROverlayHandle_t h,char*b,uint32_t n,EVROverlayError*e){return overlayText(h,b,n,e,false);}
static EVROverlayError SetOverlayName(VROverlayHandle_t idn,const char* name){
    PANEL;REQUIRE_PARAM(name);if(strlen(name)>=k_unVROverlayMaxNameLength)return VROverlayError_NameTooLong;o.name=name;return VROverlayError_None;
}
static bool IsOverlayVisible(VROverlayHandle_t h){
    auto it=overlays.find(h);return it!=overlays.end()&&it->second.visible;
}
static EVROverlayError ShowOverlay(VROverlayHandle_t idn){
    PANEL;if(!o.visible)o.notify(VREvent_OverlayShown);o.visible=true;return VROverlayError_None;
}
static EVROverlayError HideOverlay(VROverlayHandle_t idn){
    PANEL;if(o.visible)o.notify(VREvent_OverlayHidden);o.visible=false;return VROverlayError_None;
}
static bool PollNextOverlayEvent(VROverlayHandle_t h,VREvent_t* e,uint32_t n){
    auto it=overlays.find(h);
    if(it==overlays.end()||!e||n<4||it->second.events.empty())return false;
    VREvent_t v{};v.eventType=it->second.events.front();it->second.events.pop_front();
    v.trackedDeviceIndex=k_unTrackedDeviceIndexInvalid;v.data.overlay.overlayHandle=h;
    memcpy(e,&v,min<size_t>(n,sizeof v));return true;
}
static EVROverlayError SetOverlayFlag(VROverlayHandle_t idn,VROverlayFlags f,bool on){
    PANEL;
    constexpr uint32_t supported=VROverlayFlags_SideBySide_Parallel|VROverlayFlags_SideBySide_Crossed|
        VROverlayFlags_IgnoreTextureAlpha|VROverlayFlags_IsPremultiplied;
    if(on&&(uint32_t(f)&~supported))return VROverlayError_RequestFailed;
    o.flags=on?o.flags|uint32_t(f):o.flags&~uint32_t(f);return VROverlayError_None;
}
static EVROverlayError GetOverlayFlag(VROverlayHandle_t idn,VROverlayFlags f,bool* on){
    PANEL;REQUIRE_PARAM(on);*on=bool(o.flags&uint32_t(f));return VROverlayError_None;
}
static EVROverlayError GetOverlayFlags(VROverlayHandle_t idn,uint32_t* f){
    PANEL;REQUIRE_PARAM(f);*f=o.flags;return VROverlayError_None;
}
static EVROverlayError SetOverlayColor(VROverlayHandle_t idn,float r,float g,float b){
    PANEL;REQUIRE_PARAM(isfinite(r)&&isfinite(g)&&isfinite(b));o.tint={r,g,b,o.tint.a};return VROverlayError_None;
}
static EVROverlayError GetOverlayColor(VROverlayHandle_t idn,float*r,float*g,float*b){
    PANEL;REQUIRE_PARAM(r&&g&&b);*r=o.tint.r;*g=o.tint.g;*b=o.tint.b;return VROverlayError_None;
}
static EVROverlayError SetOverlayWidthInMeters(VROverlayHandle_t idn,float v){
    PANEL;REQUIRE_PARAM(v>0&&isfinite(v));o.width=v;return VROverlayError_None;
}
static EVROverlayError GetOverlayWidthInMeters(VROverlayHandle_t idn,float* v){
    PANEL;REQUIRE_PARAM(v);*v=o.width;return VROverlayError_None;
}
static EVROverlayError SetOverlayTexelAspect(VROverlayHandle_t idn,float v){
    PANEL;REQUIRE_PARAM(v>0&&isfinite(v));o.aspect=v;return VROverlayError_None;
}
static EVROverlayError GetOverlayTexelAspect(VROverlayHandle_t idn,float* v){
    PANEL;REQUIRE_PARAM(v);*v=o.aspect;return VROverlayError_None;
}
static EVROverlayError SetOverlayCurvature(VROverlayHandle_t idn,float v){
    PANEL;REQUIRE_PARAM(v>=0&&v<=1);o.curvature=v;return VROverlayError_None;
}
static EVROverlayError GetOverlayCurvature(VROverlayHandle_t idn,float* v){
    PANEL;REQUIRE_PARAM(v);*v=o.curvature;return VROverlayError_None;
}
static EVROverlayError SetOverlayAlpha(VROverlayHandle_t idn,float v){
    PANEL;REQUIRE_PARAM(v>=0&&v<=1);o.tint.a=v;return VROverlayError_None;
}
static EVROverlayError GetOverlayAlpha(VROverlayHandle_t idn,float* v){
    PANEL;REQUIRE_PARAM(v);*v=o.tint.a;return VROverlayError_None;
}
static EVROverlayError SetOverlaySortOrder(VROverlayHandle_t idn,uint32_t v){
    PANEL;o.sort=v;return VROverlayError_None;
}
static EVROverlayError GetOverlaySortOrder(VROverlayHandle_t idn,uint32_t* v){
    PANEL;REQUIRE_PARAM(v);*v=o.sort;return VROverlayError_None;
}
static EVROverlayError SetOverlayTextureColorSpace(VROverlayHandle_t idn,EColorSpace v){
    PANEL;REQUIRE_PARAM(v>=ColorSpace_Auto&&v<=ColorSpace_Linear);o.color=v;return VROverlayError_None;
}
static EVROverlayError GetOverlayTextureColorSpace(VROverlayHandle_t idn,EColorSpace* v){
    PANEL;REQUIRE_PARAM(v);*v=o.color;return VROverlayError_None;
}
static EVROverlayError SetOverlayTextureBounds(VROverlayHandle_t idn,const VRTextureBounds_t*b){
    PANEL;REQUIRE_PARAM(b);
    for(float x:{b->uMin,b->vMin,b->uMax,b->vMax})REQUIRE_PARAM(x>=0&&x<=1);
    REQUIRE_PARAM(b->uMin!=b->uMax&&b->vMin!=b->vMax);
    o.bounds=*b;return VROverlayError_None;
}
static EVROverlayError GetOverlayTextureBounds(VROverlayHandle_t idn,VRTextureBounds_t*b){
    PANEL;REQUIRE_PARAM(b);*b=o.bounds;return VROverlayError_None;
}
static EVROverlayError SetOverlayTexture(VROverlayHandle_t idn,const Texture_t* t){
    PANEL;REQUIRE_PARAM(t);
    Texture_t copy=*t;if(o.color!=ColorSpace_Auto)copy.eColorSpace=o.color;
    return copyTexture(o.slot,&copy,0,Submit_Default)==VRCompositorError_None?VROverlayError_None:VROverlayError_InvalidTexture;
}
static EVROverlayError SetOverlayRaw(VROverlayHandle_t idn,void* pixels,uint32_t w,uint32_t h,uint32_t bytes){
    PANEL;REQUIRE_PARAM(pixels&&w&&h&&w<=4096&&h<=4096&&bytes==4);
    auto fmt=o.color==ColorSpace_Linear?MTLPixelFormatRGBA8Unorm:MTLPixelFormatRGBA8Unorm_sRGB;
    auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt width:w height:h mipmapped:NO];
    d.usage=MTLTextureUsageShaderRead;
    auto tex=[gpu newTextureWithDescriptor:d];if(!tex)return VROverlayError_InvalidTexture;
    [tex replaceRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0 withBytes:pixels bytesPerRow:w*4];
    images[o.slot]=tex;o.notify(VREvent_ImageLoaded);return VROverlayError_None;
}
static EVROverlayError ClearOverlayTexture(VROverlayHandle_t idn){PANEL;images[o.slot]=nil;return VROverlayError_None;}
static EVROverlayError GetOverlayTextureSize(VROverlayHandle_t idn,uint32_t*w,uint32_t*h){
    PANEL;REQUIRE_PARAM(w&&h);*w=images[o.slot].width;*h=images[o.slot].height;
    return images[o.slot]?VROverlayError_None:VROverlayError_InvalidTexture;
}
static bool overlayPose(const HmdMatrix34_t* m,Pose& out){
    if(!m)return false;
    simd_float3x3 r;
    for(int i=0;i<3;i++)r.columns[i]=simd_make_float3(m->m[0][i],m->m[1][i],m->m[2][i]);
    if(!(fabsf(simd_determinant(r)-1)<.01f))return false;
    auto q=simd_quaternion(r).vector;
    Pose pose={{q.x,q.y,q.z,q.w},{m->m[0][3],m->m[1][3],m->m[2][3]}};
    if(!goodPose(pose))return false;
    out=pose;return true;
}
static EVROverlayError GetOverlayTransformType(VROverlayHandle_t idn,VROverlayTransformType* kind){
    PANEL;REQUIRE_PARAM(kind);
    *kind=o.device==k_unTrackedDeviceIndexInvalid?VROverlayTransform_Absolute:VROverlayTransform_TrackedDeviceRelative;
    return VROverlayError_None;
}
static EVROverlayError SetOverlayTransformAbsolute(VROverlayHandle_t idn,ETrackingUniverseOrigin space,const HmdMatrix34_t* m){
    PANEL;REQUIRE_PARAM(overlayPose(m,o.offset));o.space=space;o.device=k_unTrackedDeviceIndexInvalid;return VROverlayError_None;
}
static EVROverlayError GetOverlayTransformAbsolute(VROverlayHandle_t idn,ETrackingUniverseOrigin* space,HmdMatrix34_t* m){
    PANEL;REQUIRE_PARAM(space&&m);if(o.device!=k_unTrackedDeviceIndexInvalid)return VROverlayError_WrongTransformType;
    *space=o.space;*m=matrix(o.offset);return VROverlayError_None;
}
static EVROverlayError SetOverlayTransformTrackedDeviceRelative(VROverlayHandle_t idn,TrackedDeviceIndex_t device,const HmdMatrix34_t* m){
    PANEL;if(device>2)return VROverlayError_InvalidTrackedDevice;
    REQUIRE_PARAM(overlayPose(m,o.offset));o.device=device;return VROverlayError_None;
}
static EVROverlayError GetOverlayTransformTrackedDeviceRelative(VROverlayHandle_t idn,TrackedDeviceIndex_t* device,HmdMatrix34_t* m){
    PANEL;REQUIRE_PARAM(device&&m);if(o.device==k_unTrackedDeviceIndexInvalid)return VROverlayError_WrongTransformType;
    *device=o.device;*m=matrix(o.offset);return VROverlayError_None;
}
static bool ComputeOverlayIntersection(VROverlayHandle_t h,const VROverlayIntersectionParams_t* ray,VROverlayIntersectionResults_t* hit){
    Surface s;auto it=overlays.find(h);
    if(!ray||!hit||it==overlays.end()||!it->second.locatePanel(s,0))return false;
    auto relative=mul(inv(reference(ray->eOrigin).pose),s.world);
    auto toModel=inv(relative);
    auto& a=ray->vSource.v;auto& b=ray->vDirection.v;
    V p=rot(toModel.orientation,{a[0],a[1],a[2]})+toModel.position;
    V d=rot(toModel.orientation,{b[0],b[1],b[2]});
    float len=sqrtf(dot(d,d));if(!(len>1e-6f))return false;d=d*(1/len);
    float t,u;V n{0,0,1};
    if(s.shape==Surface::Cylinder){
        float A=d.x*d.x+d.z*d.z,B=d.x*p.x+d.z*p.z,C=p.x*p.x+p.z*p.z-s.radius*s.radius;
        if(A<1e-8f||B*B-A*C<0)return false;
        t=(-B+sqrtf(B*B-A*C))/A;
        auto point=p+d*t;u=.5f+atan2f(point.x,-point.z)/s.arc;
        n=V{-point.x,0,-point.z}*(1/s.radius);
    }else{
        if(d.z>=-1e-6f)return false;t=-p.z/d.z;u=.5f+(p.x+t*d.x)/s.width;
    }
    float v=.5f-(p.y+t*d.y)/s.height;
    if(!(t>=0&&u>=0&&u<=1&&v>=0&&v<=1))return false;
    auto world=rot(relative.orientation,p+d*t)+relative.position;n=rot(relative.orientation,n);
    hit->vPoint={{world.x,world.y,world.z}};hit->vNormal={{n.x,n.y,n.z}};
    hit->vUVs={{u,v}};hit->fDistance=t;return true;
}
#undef REQUIRE_PARAM
#undef PANEL
