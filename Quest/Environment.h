#pragma once
#include <android/asset_manager_jni.h>
#include <android/asset_manager.h>

// The compositor owns all passthrough pixels. No camera data enters the app.
struct Reality {
    XrPassthroughFB handle{};
    XrCompositionLayerPassthroughFB layer{XR_TYPE_COMPOSITION_LAYER_PASSTHROUGH_FB};
    PFN_xrCreatePassthroughFB create{};
    PFN_xrCreatePassthroughLayerFB createLayer{};
    PFN_xrDestroyPassthroughLayerFB destroyLayer{};
    PFN_xrDestroyPassthroughFB destroy{};
    bool available=false;
    void extensions(std::vector<const char*>& names){
        uint32_t n=0;
        if(XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr,0,&n,nullptr)))return;
        std::vector<XrExtensionProperties> list(n,{XR_TYPE_EXTENSION_PROPERTIES});
        if(XR_FAILED(xrEnumerateInstanceExtensionProperties(nullptr,n,&n,list.data())))return;
        for(auto& ext:list)if(!strcmp(ext.extensionName,XR_FB_PASSTHROUGH_EXTENSION_NAME)){
            available=true;names.push_back(XR_FB_PASSTHROUGH_EXTENSION_NAME);return;
        }
    }
    void init(XrInstance i,XrSystemId id){
        if(!available)return;
        XrSystemPassthroughPropertiesFB cap{XR_TYPE_SYSTEM_PASSTHROUGH_PROPERTIES_FB};
        XrSystemProperties props{XR_TYPE_SYSTEM_PROPERTIES,&cap};
        available=XR_SUCCEEDED(xrGetSystemProperties(i,id,&props))&&cap.supportsPassthrough;
        xrGetInstanceProcAddr(i,"xrCreatePassthroughFB",(PFN_xrVoidFunction*)&create);
        xrGetInstanceProcAddr(i,"xrCreatePassthroughLayerFB",(PFN_xrVoidFunction*)&createLayer);
        xrGetInstanceProcAddr(i,"xrDestroyPassthroughLayerFB",(PFN_xrVoidFunction*)&destroyLayer);
        xrGetInstanceProcAddr(i,"xrDestroyPassthroughFB",(PFN_xrVoidFunction*)&destroy);
        available=available&&create&&createLayer&&destroy&&destroyLayer;
        LOG("System passthrough available=%d",available);
    }
    void close(){
        if(layer.layerHandle)destroyLayer(layer.layerHandle);
        if(handle)destroy(handle);
        layer.layerHandle={};handle={};
    }
    bool enable(XrSession session,bool on){
        if(!on||!available){close();return false;}
        if(handle)return true;
        XrPassthroughCreateInfoFB info{XR_TYPE_PASSTHROUGH_CREATE_INFO_FB};
        info.flags=XR_PASSTHROUGH_IS_RUNNING_AT_CREATION_BIT_FB;
        XrPassthroughLayerCreateInfoFB desc{XR_TYPE_PASSTHROUGH_LAYER_CREATE_INFO_FB};
        desc.flags=info.flags;desc.purpose=XR_PASSTHROUGH_LAYER_PURPOSE_RECONSTRUCTION_FB;
        if(XR_SUCCEEDED(create(session,&info,&handle))){
            desc.passthrough=handle;
            if(XR_SUCCEEDED(createLayer(session,&desc,&layer.layerHandle)))return true;
        }
        close();available=false;LOG("Passthrough unavailable, using quiet room");return false;
    }
};

struct Environment {
    GLuint shaderId{},mesh[2]{},sky[2]{},globe{};
    int counts[2]{},nGlobe=0,mode=0;
    float lift=0;
    Pose roomFromTracking=zeroPose;
    void init(JNIEnv* env,jobject activity,jclass cls){
        shaderId=program(R"(#version 300 es
layout(location=0) in vec3 p;
layout(location=1) in vec4 paint;
uniform vec3 origin;
uniform vec4 q,f;
uniform highp int outside;
uniform float height;
out vec4 colour;
out vec3 local;
void main(){
    vec3 a=outside==1?p:p-origin+vec3(0.,height,0.);
    vec3 v=a+2.*cross(q.xyz,cross(q.xyz,a)+q.w*a);
    float z=-v.z;
    gl_Position=vec4((2.*v.xy-z*(f.yw+f.xz))/(f.yw-f.xz),z*1.0006-.060018,z);
    local=p;colour=outside==1?paint:vec4(paint.rgb/255.,paint.a);
})",R"(#version 300 es
precision highp float;
uniform sampler2D horizon;
uniform highp int outside,quiet;
uniform float light;
in vec4 colour;
in vec3 local;
out vec4 col;
void main(){
    vec3 c=colour.rgb;
    if(outside==1){
        c=quiet==1?mix(vec3(.032,.050,.093),vec3(.132,.216,.269),max(0.,1.-abs(local.y*.038))):texture(horizon,colour.xy).rgb;
    }else{
        float k=colour.a;
        float g=local.x+local.y;
        float grain=sin(258.*g+sin(49.*g+local.z*1.4)*3.2+sin(4.3*local.z+g*6.));
        if(k==1.)c*=1.+grain*.07+.035*sin(48.*g+sin(local.z*3.));
        if(k==2.)c*=1.+.04*sin(316.*g)*sin(320.*local.z);
        if(k==4.)c+=.016*sin(19.*g+12.*sin(local.z*1.1));
        if(local.y< -1.569){
            vec2 d=vec2(abs(local.x)-3.10,local.z+3.67);
            c*=.39+.61*smoothstep(.03,.46,dot(d,d));
        }
    }
    col=vec4(c*light,1.);
})");
        Mesh skyMesh;
        auto at=[](int x,int y){
            float u=x/96.f,v=y/48.f,a=(u-.5f)*6.283185f,b=(.5f-v)*3.1415926f;
            return Vertex{{36*sinf(a)*cosf(b),36*sinf(b),-36*cosf(a)*cosf(b)},{u,v,0}};
        };
        for(int x=0;x<96;++x)for(int y=0;y<48;++y){
            auto a=at(x,y),b=at(x+1,y),c=at(x+1,y+1),d=at(x,y+1);
            skyMesh.data.insert(skyMesh.data.end(),{a,b,c,a,c,d});
        }
        nGlobe=skyMesh.data.size();
        glGenBuffers(1,&globe);glBindBuffer(GL_ARRAY_BUFFER,globe);
        glBufferData(GL_ARRAY_BUFFER,nGlobe*sizeof(Vertex),skyMesh.data.data(),GL_STATIC_DRAW);
        auto assets=env->CallObjectMethod(activity,env->GetMethodID(cls,"getAssets","()Landroid/content/res/AssetManager;"));
        auto manager=AAssetManager_fromJava(env,assets);
        auto decode=env->GetMethodID(cls,"sky","(I)Landroid/graphics/Bitmap;");
        glGenBuffers(2,mesh);glGenTextures(2,sky);
        for(int i=0;i<2;++i){
            auto asset=AAssetManager_open(manager,i?"rooms/loft.room":"rooms/lodge.room",AASSET_MODE_BUFFER);
            if(!asset)continue;
            auto size=AAsset_getLength(asset);const void* data=AAsset_getBuffer(asset);
            if(!data||size%48!=0||size>8000000){AAsset_close(asset);continue;}
            glBindBuffer(GL_ARRAY_BUFFER,mesh[i]);glBufferData(GL_ARRAY_BUFFER,size,data,GL_STATIC_DRAW);
            AAsset_close(asset);
            auto bitmap=env->CallObjectMethod(activity,decode,i);
            if(!bitmap)continue;
            AndroidBitmapInfo info{};void* pixels=nullptr;
            AndroidBitmap_getInfo(env,bitmap,&info);
            if(info.format==ANDROID_BITMAP_FORMAT_RGBA_8888&&AndroidBitmap_lockPixels(env,bitmap,&pixels)==0){
                glBindTexture(GL_TEXTURE_2D,sky[i]);
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,info.width,info.height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
                AndroidBitmap_unlockPixels(env,bitmap);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
                counts[i]=size/16;
            }
            env->CallVoidMethod(activity,env->GetMethodID(cls,"freeSky","(Landroid/graphics/Bitmap;)V"),bitmap);
            env->DeleteLocalRef(bitmap);
        }
        env->DeleteLocalRef(assets);
        LOG("Interior vertices %d %d",counts[0],counts[1]);
    }
    void draw(Eye eye,float light){
        if(mode==3)return;
        int idx=mode==1?1:0;
        glUseProgram(shaderId);
        auto loc=[&](const char* n){return glGetUniformLocation(shaderId,n);};
        auto p=mul(roomFromTracking,eye.pose);auto q=inv(p).orientation;
        glUniform3f(loc("origin"),p.position.x,p.position.y,p.position.z);
        glUniform4f(loc("q"),q.x,q.y,q.z,q.w);
        glUniform4f(loc("f"),tanf(eye.fov.angleLeft),tanf(eye.fov.angleRight),tanf(eye.fov.angleDown),tanf(eye.fov.angleUp));
        glUniform1f(loc("height"),lift);glUniform1f(loc("light"),light);
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,sky[idx]);
        glUniform1i(loc("outside"),1);glUniform1i(loc("quiet"),mode==2||!counts[idx]);
        glBindBuffer(GL_ARRAY_BUFFER,globe);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
        glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)sizeof(V));
        glDrawArrays(GL_TRIANGLES,0,nGlobe);
        if(mode==2||!counts[idx])return;
        glUniform1i(loc("outside"),0);glBindBuffer(GL_ARRAY_BUFFER,mesh[idx]);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,16,nullptr);
        glVertexAttribPointer(1,4,GL_UNSIGNED_BYTE,GL_FALSE,16,(void*)12);
        // Vertex paint uses byte RGB, the fourth byte selects the material.
        glDrawArrays(GL_TRIANGLES,0,counts[idx]);
    }
};
