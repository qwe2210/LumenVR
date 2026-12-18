// SPDX-License-Identifier: Apache-2.0
#include "../Quest/RoomMotion.h"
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
    // A headset may expose a small, opposite yaw for each optical axis.
    Eye eyes[2]={{zeroPose,{}},{zeroPose,{}}};
    for(float yaw:{-.86f,0.f,.53f}){
        for(int i=0;i<2;++i){
            float angle=(yaw+(i?.046f:-.046f))*.5f;
            eyes[i].pose={{0,sinf(angle),0,cosf(angle)},{i?.032f:-.032f,1.63f,.2f}};
        }
        Pose anchor=roomAnchor(eyes);
        V ahead=rot(anchor.orientation,{0,0,-1});
        assert(fabsf(ahead.x+sinf(yaw))<.00001f&&ahead.y==0);
        assert(anchor.position.x==0);
        Pose drawer=settingsAnchor(anchor);
        for(float u:{.04f,.20f,.75f,.91f}){
            Screen strip{1.38f,1.38f*512/1440,0};
            V world=drawer.position+rot(drawer.orientation,strip.at(u,.44f));
            V eye=anchor.position;
            auto origin=mul(inv(drawer),Pose{zeroPose.orientation,eye}).position;
            auto direction=rot(inv(drawer).orientation,world-eye);
            float x,y,t;
            assert(strip.intersect(origin,direction,x,y,t));
            assert(fabsf(x-u)<.00001f&&fabsf(y-.44f)<.00001f);
        }
    }
    // A wrist turn must move the held point even when the grip is stationary.
    Orbit orbit;
    orbit.distance=1.6f;orbit.arm=.34f;
    assert(orbit.update(.34f,.13f,.01f,.44f,4.5f)==1.6f);
    assert(orbit.update(.34f,1,.01f,.44f,4.5f)>1.6f);
    assert(fabsf(orbit.update(.34f,-1,.01f,.44f,4.5f)-1.6f)<.00001f);
    for(int k=0;k<200;++k)orbit.update(.34f,-1,.014f,.44f,4.5f);
    assert(orbit.distance==.44f);
    for(int k=0;k<200;++k)orbit.update(.34f,1,.014f,.44f,4.5f);
    assert(orbit.distance==4.5f);
    for(int i=-180;i<=180;++i){
        float a=i*.017453293f;
        V d={sinf(a),0,-cosf(a)},o={.22f,-.2f,-.27f};
        for(V grab:{V{},V{-.55f,.13f,0},V{.31f,-.07f,.05f}}){
            V c=Orbit::center(o,d,grab,1.68f,.44f);
            assert(fabsf(Manipulation::length(c)-1.68f)<.00001f);
            Q q=towardUser(c,{0,0,0},zeroPose.orientation);
            V world=c+rot(q,grab);
            assert(Manipulation::length(cross(world-o,d))<.0002f);
        }
    }
    puts("Full 360 degree grab orbit, off-axis contact, thumbstick distance and clamps passed");
    // Off-centre two-hand scaling keeps the picked midpoint pinned.
    drag.reset();pos={0,0,0};w=1;
    points[0]={-.1f,0,0};points[1]={.3f,0,0};assert(move(3));
    points[0]={-.3f,0,0};points[1]={.5f,0,0};assert(move(3));
    assert(fabsf(w-2)<.00001f&&fabsf(pos.x+.1f)<.00001f);
    RoomMotion motion;
    XrTime tm=1000000000;
    auto step=[&](float x,float y,bool on=true,bool visible=true){
        return motion.step(zeroPose,x,y,tm+=14000000,visible,on);
    };
    assert(step(0,1).z==0); // Twisting a held stick after a transition cannot start motion.
    step(0,0);
    for(int i=0;i<80;i++)step(0,1);
    assert(motion.offset.z< -1.6f&&motion.offset.x==0);
    assert(step(0,0).z==0&&step(.05f,.1f).x==0);
    for(int i=0;i<500;i++)step(0,1);
    assert(fabsf(motion.offset.z+3.87f)<.0001f);
    assert(step(1,0,false).x==0&&step(1,0).x==0);
    step(0,0,false,false);assert(dot(motion.offset,motion.offset)==0);
    assert(RoomMotion::limit({-1.6f,0,-.1f},{-1.7f,0,-.1f}).x> -1.64f);
    for(float x:{-.7f,0.f,.85f}){
        V center={x,0,-1.7f},user={.14f,0,.2f};
        V forward=rot(towardUser(center,user,zeroPose.orientation),{0,0,1});
        assert(Manipulation::length(cross(forward,user-center))<.0001f);
    }
    assert(rot(correctedYaw(zeroPose.orientation,-1),{-1,0,0}).y>0);
    assert(rot(correctedYaw(zeroPose.orientation,1),{1,0,0}).y>0);
    puts("Room travel, neutral rearm, walls, furniture, viewer-facing yaw and tilt passed");
    puts("Stereo heading, detached settings ray, wrist rotation and off-centre grip passed");
    puts("Contact rearming, one/two-hand capture, rim resizing, width limits and desktop hit isolation passed");
}
