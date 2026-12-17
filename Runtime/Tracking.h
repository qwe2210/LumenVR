#pragma once
// One tracking stream per game process, shared by both API front ends.
static int ipc=-1;
static Tracking current{},previous{};
static Tracking14 partial{};
static Spatial spatial{};
static atomic<bool> feedbackReady{false};
static XrTime sampleAt=0;
static uint32_t roomEvents=0;
static bool haveSample=false;
static size_t received=0;
static bool drainTracking(){
    for(;;){
        // Read prefix and extension separately: short reads and back-to-back
        // samples cannot desynchronize the old 240-byte socket format.
        size_t target=received<sizeof(Tracking)?sizeof(Tracking):sizeof(Tracking14);
        ssize_t got=recv(ipc,(char*)&partial+received,target-received,MSG_DONTWAIT);
        if(got<0&&errno==EINTR)continue;
        if(got<0&&(errno==EAGAIN||errno==EWOULDBLOCK))break;
        if(got<=0)return false;
        received+=got;
        bool extended=(partial.input.hand[0].buttons&spatialBit)!=0;
        if(received!=(extended?sizeof(Tracking14):sizeof(Tracking)))continue;
        current=partial.input;current.hand[0].buttons&=~spatialBit;
        Spatial next=extended?partial.space:Spatial{};
        // Bytes 421 and 422 are populated by the host on the local socket only.
        int rate=(next.flags>>8)&255,hz=(next.flags>>16)&255;
        if(rate>=12&&rate<=100)liveMbps=rate;
        if(hz==72||hz==80||hz==90||hz==120)liveHz=hz;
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
        spatial.head={};feedbackReady=false;
        for(int i=0;i<2;++i){spatial.aim[i]=spatial.grip[i]={};current.hand[i]={};}
    }
    return true;
}
