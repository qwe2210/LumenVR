#pragma once
// Bind action names from the game's manifest. No assumptions about the game,
// language, action-set names, or whether the dominant hand is left or right.
struct Binding { uint32_t device; string path,slot; };
struct Action { uint64_t set; string type; vector<Binding> bindings; };
struct Manifest {
    map<string,uint64_t> sets,actions;
    map<uint64_t,Action> data;
    map<uint64_t,uint32_t> active;
};
static Manifest inputs;
static string lower(NSString* s){
    if(![s isKindOfClass:NSString.class])return {};
    const char* text=s.lowercaseString.UTF8String;return text?text:"";
}
static NSDictionary* readDictionary(NSString* p){
    if(!p)return nil;
    NSData* blob=[NSData dataWithContentsOfFile:p options:NSDataReadingMappedIfSafe error:nil];
    if(!blob||blob.length>16*1024*1024)return nil;
    id doc=[NSJSONSerialization JSONObjectWithData:blob options:0 error:nil];
    return [doc isKindOfClass:NSDictionary.class]?doc:nil;
}
static uint32_t deviceFor(const string& path){
    if(path=="/user/hand/left"||path.find("/user/hand/left/")==0)return 1;
    if(path=="/user/hand/right"||path.find("/user/hand/right/")==0)return 2;
    return 0;
}
static EVRInputError SetActionManifestPath(const char* file){
    @autoreleasepool {
        if(!file)return VRInputError_InvalidParam;
        NSString* path=[NSString stringWithUTF8String:file];
        NSDictionary* doc=readDictionary(path);
        if(!doc)return VRInputError_NameNotFound;
        Manifest m;
        @try {
            for(NSDictionary* item in doc[@"action_sets"]){
                string key=lower(item[@"name"]);
                if(!key.empty())m.sets.emplace(key,m.sets.size()+16);
            }
            for(NSDictionary* item in doc[@"actions"]){
                string key=lower(item[@"name"]);
                if(key.find("/actions/")!=0)continue;
                string group=key.substr(0,key.find('/',9));
                auto set=m.sets.emplace(group,m.sets.size()+16).first->second;
                uint64_t idn=65536+m.actions.size();
                if(m.actions.emplace(key,idn).second)m.data[idn]={set,lower(item[@"type"]),{}};
            }
            NSDictionary* bindings=nil;
            for(NSDictionary* b in doc[@"default_bindings"]){
                auto kind=lower(b[@"controller_type"]);
                if(kind!="oculus_touch"&&kind!="rift"&&kind!="quest_touch"&&kind!="oculus_touch_v3"&&kind!="quest_3")continue;
                NSString* rel=b[@"binding_url"];
                if(![rel isKindOfClass:NSString.class])continue;
                bindings=readDictionary([path.stringByDeletingLastPathComponent stringByAppendingPathComponent:rel])[@"bindings"];
                if(bindings)break;
            }
            if(![bindings isKindOfClass:NSDictionary.class])return VRInputError_MismatchedActionManifest;
            auto add=[&](NSString* output,NSString* path,NSString* slot){
                auto key=m.actions.find(lower(output));auto p=lower(path);uint32_t dev=deviceFor(p);
                if(key!=m.actions.end()&&dev)m.data[key->second].bindings.push_back({dev,p,lower(slot)});
            };
            for(NSString* group in bindings){
                NSDictionary* section=bindings[group];
                for(NSDictionary* source in section[@"sources"]){
                    NSDictionary* channels=source[@"inputs"];
                    for(NSString* slot in channels)add(channels[slot][@"output"],source[@"path"],slot);
                }
                for(NSString* kind in @[@"poses",@"haptics",@"skeleton"])
                    for(NSDictionary* b in section[kind])add(b[@"output"],b[@"path"],kind);
            }
        }@catch(NSException* ex){return VRInputError_MismatchedActionManifest;}
        if(m.data.empty())return VRInputError_MismatchedActionManifest;
        inputs=std::move(m);return VRInputError_None;
    }
}
static EVRInputError lookup(const map<string,uint64_t>& table,const char* path,uint64_t *out){
    if(!path||!out)return VRInputError_InvalidParam;
    auto it=table.find(lower([NSString stringWithUTF8String:path]));
    *out=it==table.end()?0:it->second;
    return *out?VRInputError_None:VRInputError_NameNotFound;
}
static EVRInputError GetActionHandle(const char* s,VRActionHandle_t *out){return lookup(inputs.actions,s,out);}
static EVRInputError GetActionSetHandle(const char* s,VRActionSetHandle_t *out){return lookup(inputs.sets,s,out);}
static EVRInputError GetInputSourceHandle(const char* s,VRInputValueHandle_t*out){
    if(!out||!s)return VRInputError_InvalidParam;
    *out=deviceFor(lower([NSString stringWithUTF8String:s]));
    return *out?VRInputError_None:VRInputError_NameNotFound;
}
static EVRInputError UpdateActionState(VRActiveActionSet_t* sets,uint32_t size,uint32_t count){
    if(size!=sizeof(*sets)||(count&&!sets))return VRInputError_InvalidParam;
    inputs.active.clear();
    if(ShouldApplicationPause())return VRInputError_None;
    for(uint32_t i=0;i<count;i++){
        auto &s=sets[i];auto dev=s.ulRestrictedToDevice;
        if(dev>2)return VRInputError_InvalidDevice;
        uint32_t mask=dev?1u<<(dev-1):3;
        inputs.active[s.ulActionSet]|=mask;
        if(dev&&s.ulSecondaryActionSet)inputs.active[s.ulSecondaryActionSet]|=mask^3;
    }
    return VRInputError_None;
}
static V value(const Binding& b,const Tracking& t){
    auto &h=t.hand[b.device-1];if(!(h.buttons&24))return {};
    auto k=b.path.substr(b.path.rfind('/')+1);
    if(k=="trigger")return {h.trigger,0,0};
    if(k=="grip"||k=="squeeze")return {h.squeeze,0,0};
    if(k=="thumbstick"||k=="joystick"){
        if(b.slot=="click")return {float(bool(h.buttons&4)),0,0};
        if(b.slot=="north")return {h.y,0,0};
        if(b.slot=="south")return {-h.y,0,0};
        if(b.slot=="east")return {h.x,0,0};
        if(b.slot=="west")return {-h.x,0,0};
        return {h.x,h.y,0};
    }
    if(k=="a"||k=="x")return {float(bool(h.buttons&1)),0,0};
    if(k=="b"||k=="y")return {float(bool(h.buttons&2)),0,0};
    return {};
}
template<class T,class F> static EVRInputError readAction(uint64_t idn,T*out,uint32_t size,uint64_t filter,const char* type,F fn){
    if(!out||size<sizeof(*out))return VRInputError_InvalidParam;
    *out={};
    auto it=inputs.data.find(idn);if(it==inputs.data.end())return VRInputError_InvalidHandle;
    const auto& a=it->second;
    if(type?a.type!=type:a.type.find("vector")!=0)return VRInputError_WrongType;
    for(const auto& b:a.bindings){
        if((filter&&b.device!=filter)||!(inputs.active[a.set]&(1u<<(b.device-1)))||!IsTrackedDeviceConnected(b.device))continue;
        if(!out->bActive)out->activeOrigin=b.device;
        out->bActive=true;
        fn(b);
    }
    return VRInputError_None;
}
static EVRInputError GetDigitalActionData(VRActionHandle_t idn,InputDigitalActionData_t*out,uint32_t n,VRInputValueHandle_t dev){
    bool was=false;
    auto err=readAction(idn,out,n,dev,"boolean",[&](const Binding& b){
        if(value(b,current).x>.55f){out->bState=true;out->activeOrigin=b.device;}
        was|=value(b,previous).x>.55f;
    });
    if(!err)out->bChanged=was!=out->bState;
    return err;
}
static EVRInputError GetAnalogActionData(VRActionHandle_t idn,InputAnalogActionData_t*out,uint32_t n,VRInputValueHandle_t dev){
    float best=-1;
    return readAction(idn,out,n,dev,nullptr,[&](const Binding& b){
        auto v=value(b,current),d=v-value(b,previous);float mag=dot(v,v);
        if(mag<=best)return;
        best=mag;out->activeOrigin=b.device;out->x=v.x;out->y=v.y;out->deltaX=d.x;out->deltaY=d.y;
    });
}
static EVRInputError GetPoseActionDataForNextFrame(VRActionHandle_t idn,ETrackingUniverseOrigin o,InputPoseActionData_t*out,uint32_t n,VRInputValueHandle_t dev){
    return readAction(idn,out,n,dev,"pose",[&](const Binding& b){
        if(out->activeOrigin==b.device)out->pose=pose(b.device,o,b.path.find("aim")==string::npos&&b.path.find("tip")==string::npos);
    });
}
static EVRInputError GetPoseActionDataRelativeToNow(VRActionHandle_t idn,ETrackingUniverseOrigin o,float,InputPoseActionData_t*out,uint32_t n,VRInputValueHandle_t dev){
    return GetPoseActionDataForNextFrame(idn,o,out,n,dev);
}
static EVRInputError GetPoseActionData(VRActionHandle_t idn,ETrackingUniverseOrigin o,float t,InputPoseActionData_t*out,uint32_t n,VRInputValueHandle_t dev){
    return GetPoseActionDataRelativeToNow(idn,o,t,out,n,dev);
}
static EVRInputError GetOriginTrackedDeviceInfo(VRInputValueHandle_t dev,InputOriginInfo_t*out,uint32_t n){
    if(!out||n<sizeof(*out)||!dev||dev>2)return VRInputError_InvalidParam;
    *out={};out->devicePath=dev;out->trackedDeviceIndex=uint32_t(dev);return VRInputError_None;
}
static EVRInputError GetActionOrigins(VRActionSetHandle_t set,VRActionHandle_t act,VRInputValueHandle_t*out,uint32_t n){
    if(!out)return VRInputError_InvalidParam;
    auto i=inputs.data.find(act);if(i==inputs.data.end()||i->second.set!=set)return VRInputError_InvalidHandle;
    fill_n(out,n,0);uint32_t pos=0;
    for(auto& b:i->second.bindings)if(find(out,out+pos,b.device)==out+pos){
        if(pos>=n)return VRInputError_BufferTooSmall;
        out[pos++]=b.device;
    }
    return VRInputError_None;
}
static void TriggerHapticPulse(uint32_t i,uint32_t,unsigned short micros){
    if(IsInputAvailable()&&encoder&&feedbackReady&&i>=1&&i<=2)encoder->vibrate({1u<<(i-1),micros?1.f:0.f,0,micros});
}
static EVRInputError TriggerHapticVibrationAction(VRActionHandle_t idn,float delay,float duration,float hz,float amp,VRInputValueHandle_t filter){
    auto it=inputs.data.find(idn);
    if(it==inputs.data.end())return VRInputError_InvalidHandle;
    if(it->second.type!="vibration")return VRInputError_WrongType;
    if(!isfinite(duration)||!isfinite(amp)||!isfinite(hz)||delay!=0||duration<0)return VRInputError_InvalidParam;
    uint32_t mask=0;
    for(auto& b:it->second.bindings)if(!filter||b.device==filter)mask|=1u<<(b.device-1);
    if(!IsInputAvailable()||!mask||!encoder||!feedbackReady)return VRInputError_InvalidDevice;
    return encoder->vibrate({mask,clamp(amp,0.f,1.f),clamp(hz,0.f,320.f),uint32_t(min(2.f,duration)*1e6f)})?VRInputError_None:VRInputError_IPCError;
}
#include "Skeleton.h"
