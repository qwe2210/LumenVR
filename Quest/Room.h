#pragma once
#include "Screen.h"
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
    void moveBar(Pose plane,Screen s,bool hover,bool moving){
        // Follow the same arc as the pointer. The dark edge preserves contrast
        // over passthrough, light walls and bright game scenes.
        float radius=std::clamp(.0043f*s.w,.0055f,.011f)*(moving?1.5f:hover?1.35f:1.f);
        float half=s.barHalfWidth();
        auto pill=[&](float r,float z,V color){
            auto point=[&](float u,float dy){
                V p=s.at(u,s.barV()+dy/s.h);
                return plane.position+rot(plane.orientation,p+V{0,0,z});
            };
            for(int i=0;i<12;i++){
                float a=.5f-half+half*i/6,b=.5f-half+half*(i+1)/6;
                quad(point(a,-r),point(b,-r),point(b,r),point(a,r),color);
            }
            for(int side:{-1,1}){
                float u=.5f+side*half;
                V center=point(u,0);
                auto end=[&](int i){
                    float a=(i-5)*.314159265f;
                    return point(u+side*r*cosf(a)/s.w,r*sinf(a));
                };
                for(int i=0;i<10;i++)tri(center,end(i),end(i+1),color);
            }
        };
        pill(radius*1.48f,0,{.065f,.10f,.15f});
        pill(radius,.002f,moving?V{.38f,1,.83f}:hover?V{.80f,1,.96f}:V{.72f,.78f,.84f});
    }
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
};
static GLuint shader(GLenum kind,const char *src){
    auto s=glCreateShader(kind);glShaderSource(s,1,&src,nullptr);glCompileShader(s);
    GLint ok=0;glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok){char log[2048];glGetShaderInfoLog(s,sizeof log,nullptr,log);LOG("Shader %s",log);throw 1;}return s;
}
static GLuint program(const char *vs,const char *fs){
    GLuint p=glCreateProgram();glAttachShader(p,shader(GL_VERTEX_SHADER,vs));glAttachShader(p,shader(GL_FRAGMENT_SHADER,fs));glLinkProgram(p);
    GLint ok;glGetProgramiv(p,GL_LINK_STATUS,&ok);if(!ok){char log[2048];glGetProgramInfoLog(p,sizeof log,nullptr,log);LOG("Shader link %s",log);throw 2;}return p;
}
#include "Environment.h"
struct Painter{
    Environment environment;
    float panelAlpha=1,toolbarAlpha=1;
    GLuint prog,screen,backdrop,vbo,canvas,movie,desktop,depth,fbo;
    float deskMatrix[16]{};
    int w,h;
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
    // During adjustment the independent drawer and its pointer have
    // priority even when a very close or highly curved desktop crosses it.
    if(c.z< -2.5)gl_Position.z=gl_Position.w*.999;
    tint=c;
})",R"(#version 300 es
#extension GL_OES_EGL_image_external_essl3 : require
precision highp float;in vec3 tint;out vec4 col;
uniform samplerExternalOES workspace;
uniform mat4 deskMatrix;
uniform sampler2D panel;
uniform float opacity, light,toolbar;
void main(){
    if(tint.z < -1.5)col=texture(workspace,(deskMatrix*vec4(tint.x,1.-tint.y,0.,1.)).xy);
    else if(tint.z<0.){col=texture(panel,tint.xy);if(col.a<.01)discard;}
    else col=vec4(tint,1.);
    col.rgb*=light;col*=opacity;if(tint.z<0.&&tint.z> -1.5)col*=toolbar;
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
        glViewport(0,0,viewWidth,viewHeight);glClearColor(0,0,0,playing||environment.mode!=3?1:0);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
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
            glEnable(GL_DEPTH_TEST);if(!playing)environment.draw(eye,roomLight);glUseProgram(prog);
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
            glUniform1f(glGetUniformLocation(prog,"toolbar"),toolbarAlpha);

            glClear(GL_DEPTH_BUFFER_BIT);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
            glUniform1f(glGetUniformLocation(prog,"opacity"),fade!=0.f?fabsf(fade):panelAlpha);
            glBindBuffer(GL_ARRAY_BUFFER,vbo);glBufferData(GL_ARRAY_BUFFER,hud.data.size()*sizeof(Vertex),hud.data.data(),GL_STREAM_DRAW);
            draw(vbo,hud.data.size());
            glDisable(GL_BLEND);
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);glFlush();
    }
};
