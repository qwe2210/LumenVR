#pragma once
#include "../Shared/Math.h"
#include <vector>
#include <random>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <android/bitmap.h>
struct Vertex{ V p,c; };
struct Mesh{
    std::vector<Vertex> data;
    void tri(V a,V b,V c,V tint){data.insert(data.end(),{{a,tint},{b,tint},{c,tint}});}
    void quad(V a,V b,V c,V d,V tint){tri(a,b,c,tint);tri(c,d,a,tint);}
    void box(V p,V size,V color){
        V a=p-size*.5f,x={size.x,0,0},y={0,size.y,0},z={0,0,size.z},b=a+x+y+z;
        quad(a,a+x,a+x+y,a+y,color*.7f);quad(b,b-x,b-x-y,b-y,color*.85f);
        quad(a,a+z,a+z+y,a+y,color*.65f);quad(b,b-z,b-z-y,b-y,color*.55f);
        quad(a,a+z,a+z+x,a+x,color*.38f);quad(b,b-z,b-z-x,b-x,color);
    }
    void disc(V center,float r,V color,bool vertical=false,float hole=0){
        auto v=[vertical](float t){return V{cosf(t),vertical?sinf(t):0,vertical?0:sinf(t)};};
        for(int i=0;i<80;i++){
            V a=v(i*.07853982f),b=v((i+1)*.07853982f);
            quad(center+a*hole,center+a*r,center+b*r,center+b*hole,color);
        }
    }
    void room(){
        V wood{.46,.30,.27},night{.105,.145,.22},gold{1,.72,.42},mint{.42,.97,.85};
        std::mt19937 rng(86);auto randf=[&](){return float(rng()%10000)/10000;};
        auto around=[](float a,float r,float y){return V{sinf(a)*r,y,-cosf(a)*r};};
        for(int i=0;i<64;i++){
            float a=i*.09817477f,b=(i+1)*.09817477f;
            V p=around(a,60,-4),q=around(b,60,-4),u=around(a,60,30),v=around(b,60,30);
            V low{.96f,.53f,.47f},hi{.095f,.125f,.29f};
            low=low*(.67f+.33f*cosf(a));V right=V{.96f,.53f,.47f}*(.67f+.33f*cosf(b));
            data.insert(data.end(),{{p,low},{q,right},{u,hi},{u,hi},{q,right},{v,hi}});
            tri(u,v,{0,70,0},hi);
        }
        disc({-14,10,-32},3.4,{1,.85,.66},true);
        disc({-14,10,-32.1},4.2,{1,.72,.6},true,4.14);
        for(int i=0;i<820;i++){
            V p=around(randf()*6.283,35,randf()*28+4);float r=randf()*.054f+.016f;
            V t={-p.z/35,0,p.x/35};
            V up={0,r,0};quad(p+t*r,p+up,p-t*r,p-up,{1,.92,.82});
        }
        for(int j=0;j<3;j++){
            float r=29-j*7;
            V col[]={{.43,.34,.54},{.255,.27,.46},{.14,.20,.34}};
            for(int i=0;i<64;i++){
                float a=i*.09817477f;
                V l=around(a-.108,r,-4),u=around(a,r,randf()*(6-j*1.6f)+1-j*1.2f),k=around(a+.115,r,-4),m=around(a,r-2,-4);
                tri(l,u,m,col[j]);tri(m,u,k,col[j]*.79f);
            }
        }
        box({0,-1.69,0},{9,.18,9},night);
        for(int i=0;i<32;i++)box({i*.28f-4.34f,-1.60,0},{.274f,.025,9},wood*(.62f+randf()*.1f));
        disc({0,-1.575,0},2.68,{.135,.24,.31});disc({0,-1.57,0},2.52,{.38,.54,.56},false,2.50);
        disc({0,-1.569,0},2.43,{.38,.54,.56},false,2.42);
        for(int i=0;i<4;i++){
            float s=i<2?1:-1;bool x=i%2;
            auto p=[=](float a,float y){return x?V{a,y,s*4.25f}:V{s*4.25f,y,a};};
            auto size=[=](float l,float h,float w){return x?V{l,h,w}:V{w,h,l};};
            box(p(0,-1.21),size(8.7,.78,.28),night);
            box(p(0,-.8),size(8.7,.07,.45),wood);
            box(p(0,-.87),size(8.7,.02,.4),gold);
            for(float b:{-4.19f,-2.62f,2.62f,4.19f})box(p(b,.24),size(.115,3.8,.115),night*.7f);
            box(p(0,1.95),size(8.7,.32,.5),night);
            box(p(0,1.80),size(8.7,.026,.55),gold);
        }
        box({0,2.15,0},{8.9,.26,8.9},night);
        for(int i=0;i<16;i++)box({i*.56f-4.2f,2,0},{.08,.12,8.8},wood);
        disc({0,1.81,0},2.16,gold,false,2.1);disc({0,1.81,0},2.4,gold,false,2.38);
        // Low sofa, cushions, shelves, lamp and planters.
        for(int i=0;i<3;i++){
            float z=i-1;
            box({-3.24,-1.31,z},{1,.44,.99},{.18,.34,.46});
            box({-3.62,-.91,z},{.25,.78,.99},{.21,.38,.48});
            box({-3.21,-1.04,z},{.83,.19,.98},{.32,.54,.59});
            if(i!=1)box({-3.34,-.76,z},{.29,.43,.48},{.94,.52,.36});
        }
        box({3.62,-1.14,0},{.76,.86,3.85},wood);
        for(int i=0;i<19;i++){float h=.3f+randf()*.3f;box({3.56f,-.71f+h/2,i*.095f-.5f},{.4,h,.088},{.38f+randf()*.44f,.42f,.5f});}
        for(float s:{-1.f,1.f}){
            box({s*2.7f,-1.26,-3.3},{.54,.66,.54},{.82,.61,.49});
            for(int i=0;i<55;i++){
                V a={s*2.7f,-.94f,-3.3f},b=a+around(randf()*6.28,randf()*.56f,randf()*.89f+.17f);
                V t=(a+b)*.5f;
                tri(a,t+V{.135f,.16f,0},b,V{.15,.62,.48}*(randf()*.54f+.44f));
            }
            box({s*3.35f,.86,-2.12},{.024,2.22,.024},night);
            box({s*3.35f,-.18,-2.12},{.45,.42,.45},gold);
        }
        box({0,-1.17,3.78},{4,.84,.72},wood);
        for(int i=0;i<3;i++)box({i*1.3f-1.3f,-1.17,3.4},{1.26,.74,.05},night);
        box({0,-.72,3.78},{4,.028,.75},mint);
    }
};
static GLuint shader(GLenum kind,const char *src){
    auto s=glCreateShader(kind);glShaderSource(s,1,&src,nullptr);glCompileShader(s);
    GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok){char log[2048];glGetShaderInfoLog(s,sizeof log,nullptr,log);LOG("Shader %s",log);throw 1;}return s;
}
static GLuint program(const char *vs,const char *fs){
    GLuint p=glCreateProgram();glAttachShader(p,shader(GL_VERTEX_SHADER,vs));glAttachShader(p,shader(GL_FRAGMENT_SHADER,fs));glLinkProgram(p);
    GLint ok;glGetProgramiv(p,GL_LINK_STATUS,&ok);if(!ok)throw 2;return p;
}
struct Painter{
    GLuint prog,screen,backdrop,scene,vbo,canvas,movie,desktop,depth,fbo;
    float deskMatrix[16]{};
    int count,w,h;
    void init(int width,int height){
        w=width;h=height;
        prog=program(R"(#version 300 es
layout(location=0) in vec3 p;
layout(location=1) in vec3 c;
out vec3 tint;
uniform vec3 origin;
uniform vec4 q,f;
void main(){
    vec3 a=p-origin;
    vec3 v=a+2.*cross(q.xyz,cross(q.xyz,a)+q.w*a);
    float z=-v.z;
    gl_Position=vec4((2.*v.xy-z*(f.yw+f.xz))/(f.yw-f.xz),z*1.0006-.060018,z);
    tint=c;
})",R"(#version 300 es
#extension GL_OES_EGL_image_external_essl3 : require
precision highp float;in vec3 tint;out vec4 col;
uniform samplerExternalOES workspace;
uniform mat4 deskMatrix;
uniform sampler2D panel;
uniform float opacity, light;
void main(){
    if(tint.z < -1.5)col=texture(workspace,(deskMatrix*vec4(tint.x,1.-tint.y,0.,1.)).xy);
    else if(tint.z<0.){col=texture(panel,tint.xy);if(col.a<.5)discard;}
    else col=vec4(tint,1.);
    col.rgb*=light;col.a*=opacity;
})");
        screen=program(R"(#version 300 es
out vec2 uv;
uniform mat4 transform;
uniform float side;
void main(){
    vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    uv=(transform*vec4((side+p.x)*.5,p.y,0.,1.)).xy;
    gl_Position=vec4(2.*p-1.,0.,1.);
})",R"(#version 300 es
#extension GL_OES_EGL_image_external_essl3 : require
precision highp float;
uniform samplerExternalOES movie;in vec2 uv;out vec4 col;
void main(){col=texture(movie,uv);}
)");
        // Draw the menu with current headset poses, even if video stalls.
        // Rotate current rays into the last decoded eye's frustum, avoiding
        // samples from the other half of the side-by-side video.
        backdrop=program(R"(#version 300 es
uniform vec4 currentF, videoF, delta;
out vec3 projected;
void main(){
    vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
    vec3 a=vec3(mix(currentF.xz,currentF.yw,p),-1.);
    vec3 v=a+2.*cross(delta.xyz,cross(delta.xyz,a)+delta.w*a);
    projected=vec3((v.xy+v.z*videoF.xz)/(videoF.yw-videoF.xz),-v.z);
    gl_Position=vec4(2.*p-1.,0.,1.);
})",R"(#version 300 es
#extension GL_OES_EGL_image_external_essl3 : require
precision highp float;
uniform samplerExternalOES movie;
uniform mat4 transform;
uniform float side;
uniform float fade;
in vec3 projected;out vec4 col;
void main(){
    vec2 p=projected.xy/max(.0001,projected.z);
    float edge=min(min(p.x,p.y),min(1.-p.x,1.-p.y));
    p=clamp(p,vec2(.001),vec2(.999));
    vec2 uv=(transform*vec4((side+p.x)*.5,p.y,0.,1.)).xy;
    vec3 bg=texture(movie,uv).rgb;
    float blend=smoothstep(.001,.036,edge)*step(.0001,projected.z);
    vec3 dim=vec3(.026,.045,.080)+bg*(.35*blend);
    col=vec4(fade<0.?dim*(-fade):mix(bg*blend,dim,fade),1.);
})");
        glGenTextures(1,&canvas);glGenTextures(1,&movie);
        for(GLenum target:{GL_TEXTURE_2D,GL_TEXTURE_EXTERNAL_OES}){
            glBindTexture(target,target==GL_TEXTURE_2D?canvas:movie);
            glTexParameteri(target,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(target,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(target,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(target,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        }
        glGenTextures(1,&desktop);glBindTexture(GL_TEXTURE_EXTERNAL_OES,desktop);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_EXTERNAL_OES,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        Mesh m;m.room();count=m.data.size();
        glGenBuffers(1,&scene);glBindBuffer(GL_ARRAY_BUFFER,scene);
        glBufferData(GL_ARRAY_BUFFER,m.data.size()*sizeof(Vertex),m.data.data(),GL_STATIC_DRAW);
        glGenBuffers(1,&vbo);glGenFramebuffers(1,&fbo);
        glGenRenderbuffers(1,&depth);glBindRenderbuffer(GL_RENDERBUFFER,depth);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
        glEnableVertexAttribArray(0);glEnableVertexAttribArray(1);
    }
    void upload(JNIEnv* e,jobject bmp){
        void *pixels=nullptr;
        if(!AndroidBitmap_lockPixels(e,bmp,&pixels)){
            glBindTexture(GL_TEXTURE_2D,canvas);
            AndroidBitmapInfo info{};AndroidBitmap_getInfo(e,bmp,&info);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,info.width,info.height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
            AndroidBitmap_unlockPixels(e,bmp);
        }
    }
    void draw(GLuint buffer,int n){
        glBindBuffer(GL_ARRAY_BUFFER,buffer);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
        glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)sizeof(V));
        glDrawArrays(GL_TRIANGLES,0,n);
    }
    void render(GLuint target,Eye eye,Mesh& hud,bool playing,int side,float *matrix,int viewWidth,int viewHeight,const Eye* background,float fade,float roomLight){
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,target,0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
        glViewport(0,0,viewWidth,viewHeight);glClearColor(.08,.11,.22,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        if(playing){
            GLuint pipeline=background?backdrop:screen;
            glDisable(GL_DEPTH_TEST);glUseProgram(pipeline);
            glBindTexture(GL_TEXTURE_EXTERNAL_OES,movie);
            glUniformMatrix4fv(glGetUniformLocation(pipeline,"transform"),1,false,matrix);
            glUniform1f(glGetUniformLocation(pipeline,"side"),side);
            if(background){
                glUniform1f(glGetUniformLocation(pipeline,"fade"),fade);
                auto fov=[&](const char* name,XrFovf f){
                    glUniform4f(glGetUniformLocation(pipeline,name),tanf(f.angleLeft),tanf(f.angleRight),tanf(f.angleDown),tanf(f.angleUp));
                };
                fov("currentF",eye.fov);fov("videoF",background->fov);
                Q q=mul(inv(background->pose),eye.pose).orientation;
                glUniform4f(glGetUniformLocation(pipeline,"delta"),q.x,q.y,q.z,q.w);
            }
            glDrawArrays(GL_TRIANGLES,0,3);
        }
        if(!playing||background||!hud.data.empty()){
            glEnable(GL_DEPTH_TEST);glUseProgram(prog);
            auto p=eye.pose;auto q=inv(p).orientation;auto f=eye.fov;
            glUniform4f(glGetUniformLocation(prog,"f"),tanf(f.angleLeft),tanf(f.angleRight),tanf(f.angleDown),tanf(f.angleUp));
            glUniform4f(glGetUniformLocation(prog,"q"),q.x,q.y,q.z,q.w);
            glUniform3f(glGetUniformLocation(prog,"origin"),p.position.x,p.position.y,p.position.z);
            glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_EXTERNAL_OES,desktop);
            glUniform1i(glGetUniformLocation(prog,"workspace"),1);
            glUniformMatrix4fv(glGetUniformLocation(prog,"deskMatrix"),1,false,deskMatrix);
            glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,canvas);
            glUniform1f(glGetUniformLocation(prog,"opacity"),1.f);
            glUniform1f(glGetUniformLocation(prog,"light"),roomLight);
            if(!playing)draw(scene,count);
            glClear(GL_DEPTH_BUFFER_BIT);
            if(fade!=0.f){
                glEnable(GL_BLEND);
                glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
                glUniform1f(glGetUniformLocation(prog,"opacity"),fabsf(fade));
            }
            glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,hud.data.size()*sizeof(Vertex),hud.data.data(),GL_STREAM_DRAW);
            draw(vbo,hud.data.size());
            if(fade!=0.f)glDisable(GL_BLEND);
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);glFlush();
    }
};
