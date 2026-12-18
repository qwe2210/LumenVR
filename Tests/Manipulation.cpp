// SPDX-License-Identifier: Apache-2.0
#include "../Quest/Manipulation.h"
#include "../Quest/Screen.h"
#include <cassert>
#include <cstdio>

int main(){
    Contact tip;
    // Acquiring tracking at or behind a button never generates a touch.
    assert(!tip.step(-.002f)&&!tip.pressed);
    assert(!tip.step(.08f)&&tip.armed);
    assert(tip.step(.006f)&&tip.pressed);
    assert(!tip.step(.021f)&&tip.pressed);
    assert(!tip.step(-.002f)&&tip.pressed);
    assert(!tip.step(.05f)&&!tip.pressed);
    assert(tip.step(0));
    assert(!tip.step(-.09f)&&!tip.pressed);
    tip.clear();assert(!tip.step(0));

    Manipulation drag;
    V pos={0,0,-1.67f},points[]={{-.25f,0,0},{.25f,0,0}};
    float w=2;
    auto move=[&](int mask,int edge=0){return drag.move(mask,points,edge,pos,w,.68f,3.6f);};
    assert(!move(0));assert(move(1));
    points[0].y=.1f;assert(move(1)&&pos.y==.1f&&w==2);
    points[1].y=.1f;assert(move(3)&&pos.y==.1f&&w==2);
    points[0].x=-.375f;points[1].x=.375f;assert(move(3)&&w==3);
    points[0].x=-.65f;points[1].x=.65f;assert(move(3)&&w==3.6f);
    assert(move(2)&&pos.x==0&&w==3.6f);
    points[1].x+=.25f;assert(move(2)&&pos.x==.25f);
    assert(!move(0));assert(move(2,-1));
    // A ray may point at the left rim from the right side.
    points[1].x+=2;assert(move(2)&&w==.68f);
    assert(!move(0));assert(move(1,1));
    points[0].x+=2;assert(move(1)&&w==3.6f);
    for(float curve:{0.f,.44f,1.10f}){
        Screen screen{2.1f,1.2f,curve};
        float u,v,t;
        V eye{0,0,1.5f};
        for(float start:{-.02f,1.02f}){
            V d=screen.at(start,.5f)-eye;
            assert(!screen.intersect(eye,d,u,v,t));
            assert(screen.intersect(eye,d,u,v,t,.045f));
            assert(fabsf(u-start)<1.e-4f);
        }
    }
    puts("Contact rearming, one/two-hand capture, rim resizing, width limits and desktop hit isolation passed");
}
