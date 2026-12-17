#ifdef API_VK
layout(location=0) in vec3 chart;
layout(location=0) out vec4 color;
#else
in vec3 chart;
out vec4 color;
#endif
float aa(float d){float w=max(fwidth(d),.0001);return 1.-smoothstep(-w,w,d);}
float rect(vec2 p,vec2 size){vec2 q=abs(p)-size;return aa(max(q.x,q.y));}
void main(){
    vec2 p=chart.xy*vec2(1.05,.68);
    vec3 cyan=vec3(.09,.84,.71),ivory=vec3(.91,.97,1.);
    float d=length(p);
    vec3 c=mix(vec3(.012,.026,.057),vec3(.023,.067,.107),1.-smoothstep(0.,1.15,d));
    vec2 b=abs(p)-vec2(.975,.605);
    float edge=length(max(b,vec2(0)))+min(max(b.x,b.y),0.)-.056;
    if(edge>.004)discard;
    c=mix(c,vec3(.085,.22,.33),aa(abs(edge)-.0025));
    // Both eyes see identical surface features. No screen-space eye offsets.
    c=mix(c,vec3(.065,.19,.3),aa(abs(d-.283)-.0025));
    c=mix(c,cyan,aa(abs(d-.131)-.004));
    c=mix(c,ivory,max(rect(p,vec2(.064,.009)),rect(p,vec2(.009,.064))));
    vec2 a=p-vec2(0.,-.443);
    float arrow=max(rect(a-vec2(0,.026),vec2(.016,.052)),
                    aa(max(abs(a.x)-.94*(a.y+.081),a.y-.005)));
    c=mix(c,cyan,arrow);
    c=mix(c,vec3(1.,.26,.048),rect(p-vec2(-.805,-.445),vec2(.066,.047)));
    c=mix(c,vec3(.041,.47,.97),rect(p-vec2(.805,-.445),vec2(.066,.047)));
    vec2 rails=vec2(abs(p.x)-.802,p.y);
    c=mix(c,vec3(.094,.256,.362),rect(rails,vec2(.002,.258)));
    c=mix(c,ivory,rect(rails,vec2(.039,.004)));
    float k=floor((p.x+.4)*10.);
    float patchMask=rect(p-vec2((k-3.5)*.1,.431),vec2(.043,.027));
    c=mix(c,vec3(clamp((k+1.)*.125,0.,1.)),patchMask*rect(p-vec2(0,.431),vec2(.4,.04)));
    c=mix(c,vec3(.094,.256,.362),rect(p-vec2(0,.532),vec2(.394,.0025)));
    c=mix(c,cyan,rect(p-vec2(.372*sin(chart.z),.532),vec2(.022,.012)));
    color=vec4(c,1.);
}
