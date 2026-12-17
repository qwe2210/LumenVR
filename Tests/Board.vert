// The same physical board, in metres, is projected into the current eye.
// f = left, right, down, up in tangent space. Coordinates on the chart start at the top.
#ifdef API_VK
layout(push_constant) uniform View {vec4 center;vec4 right;vec4 up;vec4 f;} u;
layout(location=0) out vec3 chart;
#define INDEX gl_VertexIndex
#else
struct View {vec4 center;vec4 right;vec4 up;vec4 f;};uniform View u;
out vec3 chart;
#define INDEX gl_VertexID
#endif
void main(){
    vec2 v=vec2((INDEX==1 || INDEX==2 || INDEX==4)?1.0:-1.0,(INDEX==0 || INDEX==1 || INDEX==3)?1.0:-1.0);
    vec3 eye=u.center.xyz+u.right.xyz*v.x+u.up.xyz*v.y;
    float depth=-eye.z;
    vec2 clip=(2.0*eye.xy-depth*(u.f.yw+u.f.xz))/(u.f.yw-u.f.xz);
#ifdef API_VK
    clip.y=-clip.y;
#endif
    gl_Position=vec4(clip,depth*.5,depth);
    chart=vec3(v.x,-v.y,u.center.w);
}
