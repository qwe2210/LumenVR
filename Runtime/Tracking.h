#pragma once
// One tracking stream per game process, shared by both API front ends.
static int ipc=-1;
static Tracking current{},previous{};
static Tracking19 incoming{};
static Tracking14 &partial=incoming.prefix;
static Spatial spatial{};
static Fingers fingers{};
static bool opticalHand(int i){return (fingers.hands[i][1].flags&3)==3 && !(spatial.flags&MenuFocus);}
static atomic<bool> feedbackReady{false};
static XrTime sampleAt=0;
static uint32_t roomEvents=0;
static bool haveSample=false;
static size_t received=0;
static bool drainTracking(){
    for(;;){
        // Read prefix and extension separately: short reads and back-to-back
        // samples cannot desynchronize the old 240-byte socket format.
        size_t target=received<sizeof(Tracking)?sizeof(Tracking):received<sizeof(Tracking14)?sizeof(Tracking14):sizeof(Tracking19);
        ssize_t got=recv(ipc,(char*)&incoming+received,target-received,MSG_DONTWAIT);
        if(got<0&&errno==EINTR)continue;
        if(got<0&&(errno==EAGAIN||errno==EWOULDBLOCK))break;
        if(got<=0)return false;
        received+=got;
        bool extended=(partial.input.hand[0].buttons&spatialBit)!=0;
        bool joints=extended&&(partial.input.hand[0].buttons&jointBit);
        if(received!=(joints?sizeof(Tracking19):extended?sizeof(Tracking14):sizeof(Tracking)))continue;
        fingers=joints?incoming.fingers:Fingers{};
        for(auto& side:fingers.hands)for(auto& j:side){
            if(!goodPose(j.pose)||!std::isfinite(j.radius)||j.radius<0||j.radius>.15f)j={};
            j.flags&=15;
        }
        current=partial.input;current.hand[0].buttons&=~(spatialBit|jointBit);
        Spatial next=extended?partial.space:Spatial{};
        // Bytes 421 and 422 are populated by the host on the local socket only.
        int rate=(next.flags>>8)&255,hz=(next.flags>>16)&255;
        if(rate>=12&&rate<=100)liveMbps=rate;
        if(hz==72||hz==80||hz==90||hz==120)liveHz=hz;
        if(next.flags&0x01000000u)screenshotRequested=true;
        if(next.flags&0x02000000u)forceRecovery=true;
        next.flags&=63;
        sanitize(next);
        if(haveSample&&extended){
            if(next.revision!=spatial.revision)roomEvents|=7;
            if(((next.flags^spatial.flags)&(HasStage|HasBounds))||
               next.bounds.width!=spatial.bounds.width||next.bounds.height!=spatial.bounds.height)roomEvents|=2;
            if((next.flags^spatial.flags)&HasFloor)roomEvents|=4;
        }
        spatial=next;feedbackReady=(next.flags&HasHaptics)!=0;
        haveSample=true;sampleAt=now();received=0;
    }
    if(sampleAt&&now()-sampleAt>250000000){
        spatial.head={};feedbackReady=false;fingers={};
        for(int i=0;i<2;++i){spatial.aim[i]=spatial.grip[i]={};current.hand[i]={};}
    }
    return true;
}
