#include "../Quest/Gestures.h"
#include <cassert>
#include <cstdio>

int main(){
    gestures::Gesture hand;
    XrTime time=1000000000;
    auto step=[&](float index=0,float middle=0,int ms=14,bool stream=false){
        return hand.advance(zeroPose,index,middle,time+=ms*1000000LL,stream);
    };
    // A hand already pinching on reacquisition cannot generate a click.
    assert(!step(1).select && !hand.select);
    step();
    assert(step(.82f).select && hand.select);
    for(int i=0;i<30;i++)assert(!step(.6f).select && hand.select);
    step(.4f);assert(!hand.select);
    assert(step(.95f).select);
    assert(!step(1,0,180).select && !hand.select);
    step();
    assert(!step(1,1).select && !step(1,0).select);
    step();
    // Reject a brief flicker. A short middle pinch navigates only on release.
    step(0,1);assert(!step(0,0,40).back);
    step();step(0,1);assert(step(0,0,100).back);
    step();step(0,1);
    for(int j=0;j<8;++j){auto e=step(0,1,100);assert(!e.center && !e.back);}
    auto center=step(0,1,100);
    assert(center.center && !center.back && !step(0,1).center && !step().back);
    // Holding across a transition from the room must not close a stream.
    assert(!step(0,1,14,true).back);
    step(0,0,14,true);
    step(0,1,14,true);assert(!step(0,0,120,true).back);
    step(0,0,14,true);step(0,1,14,true);
    for(int j=0;j<8;++j)assert(!step(0,1,100,true).back);
    auto exit=step(0,1,100,true);
    assert(exit.back && !exit.center && !step(0,1,100,true).back);
    assert(!step(0,1).back && !step().back);
    for(V target:{V{0,0,-1},V{0,0,1},V{.22f,-.5f,-.4f}}){
        auto r=gestures::forward(target);
        assert(gestures::norm(rot(r,{0,0,-1})-gestures::normalized(target))<.0001f);
    }
    puts("Hand selection, rearming, navigation, stream transitions and ray tests passed");
}
