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
    // Window drag targets are outside both the content and the tool strip.
    // Test the same dimensions before and after the toolbar disappears.
    int targets=0;
    for(float width:{.62f,.68f,1.54f,1.94f,2.15f,2.65f,3.6f})
    for(float aspect:{.75f,1.f,1.6f,16.f/9,32.f/9})
    for(float arc:{0.f,.32f,1.1f}){
        Screen s{width,width/aspect,arc};
        assert(s.barV()>1&&s.barV()<s.toolbarV());
        for(bool desktop:{false,true}){
            assert(!s.onMoveBar(.5f,-.026f,desktop)&&!s.onMoveBar(.5f,.018f,desktop));
            assert(!s.onMoveBar(.5f,1,desktop)&&!s.onMoveBar(.5f,.99f,desktop));
            assert(s.grabHalfWidth()>s.barHalfWidth()+.05f);
            assert(!s.onMoveBar(.5f+s.grabHalfWidth()+.001f,s.barV(),desktop));
            assert(!s.onMoveBar(.5f,1+3.5f*s.barGap(),desktop));
            assert(s.onMoveBar(.5f,1+3.4f*s.barGap(),desktop)==!desktop);
            if(desktop){
                assert(!s.onMoveBar(.5f,s.toolbarV(),true));
                assert(!s.onMoveBar(.5f,s.toolbarV()+704*aspect/1440,true));
            }
            for(float x:{-.15f,.15f})for(float du:{-.99f,0.f,.99f})
            for(float dv:{.03f,1.f,1.97f,desktop?1.5f:3.4f}){
                float u=.5f+du*s.grabHalfWidth(),v=1+dv*s.barGap();
                V eye{x,0,1.7f};
                float a,b,t;
                assert(s.intersect(eye,s.at(u,v)-eye,a,b,t));
                assert(s.onMoveBar(a,b,desktop)&&b>1&&(!desktop||b<s.toolbarV()));
                targets++;
            }
        }
    }
    printf("Bottom handle rays isolated from window, toolbar and keyboard · %d cases\n",targets);
    printf("Curved ray and toolbar intersections OK · %d cases\n",n);
}
