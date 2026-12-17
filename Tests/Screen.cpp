#include "../Quest/Screen.h"
#include <cassert>
#include <cstdio>
int main(){
    int n=0;
    for(float a:{0.f,.16f,.32f,.96f,1.1f})for(float w:{.85f,2.15f,3.6f})
    for(float x:{-.45f,.45f})for(float z:{1.05f,1.75f,3.8f}){
        Screen s{w,w*.64f,a};
        for(float u:{.001f,.01f,.25f,.5f,.75f,.99f,.999f})for(float v:{0.f,.1f,.98f,1.f,1.22f}){
            V from={x,-.15f,z};
            float r,b,t;
            assert(s.intersect(from,s.at(u,v)-from,r,b,t));
            assert(fabsf(u-r)<.0001f && fabsf(v-b)<.0001f && fabsf(t-1)<.0001f);n++;
        }
    }
    printf("Curved ray and toolbar intersections OK · %d cases\n",n);
}
