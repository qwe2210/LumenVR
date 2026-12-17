#pragma once
// Public OpenXR client. Pull each trigger to feel its own Touch controller.
struct SpatialProbe {
    XrSpace head{},stage{},floor{},aim[2]{},grip[2]{};
    XrActionSet set{};
    XrAction rumble{},trigger{};
    XrPath hands[2]{};
    bool down[2]{},verify=getenv("LUMEN_SPATIAL_ASSERT")!=nullptr;
    void start(XrInstance xr,XrSession session){
        auto path=[&](const char* s){XrPath p;XR(xrStringToPath(xr,s,&p));return p;};
        auto ref=[&](XrReferenceSpaceType t,XrSpace* space){
            XrReferenceSpaceCreateInfo ci{XR_TYPE_REFERENCE_SPACE_CREATE_INFO,nullptr,t,zeroPose};
            XR(xrCreateReferenceSpace(session,&ci,space));
        };
        uint32_t n=0;XR(xrEnumerateReferenceSpaces(session,0,&n,nullptr));CHECK(n>=4);
        ref(XR_REFERENCE_SPACE_TYPE_VIEW,&head);
        ref(XR_REFERENCE_SPACE_TYPE_STAGE,&stage);
        ref(XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT,&floor);
        hands[0]=path("/user/hand/left");hands[1]=path("/user/hand/right");
        XrActionSetCreateInfo def{XR_TYPE_ACTION_SET_CREATE_INFO};
        strcpy(def.actionSetName,"probe");strcpy(def.localizedActionSetName,"Touch test");
        XR(xrCreateActionSet(xr,&def,&set));
        std::vector<XrActionSuggestedBinding> binds;
        auto create=[&](const char* name,XrActionType type,const char* suffix){
            XrActionCreateInfo a{XR_TYPE_ACTION_CREATE_INFO};
            strcpy(a.actionName,name);strcpy(a.localizedActionName,name);
            a.actionType=type;a.subactionPaths=hands;a.countSubactionPaths=2;
            XrAction action;XR(xrCreateAction(set,&a,&action));
            for(int i=0;i<2;++i){
                char p[100];snprintf(p,sizeof p,"/user/hand/%s/%s",i?"right":"left",suffix);
                binds.push_back({action,path(p)});
            }
            return action;
        };
        trigger=create("trigger",XR_ACTION_TYPE_FLOAT_INPUT,"input/trigger/value");
        rumble=create("pulse",XR_ACTION_TYPE_VIBRATION_OUTPUT,"output/haptic");
        auto a=create("aim",XR_ACTION_TYPE_POSE_INPUT,"input/aim/pose");
        auto g=create("grip",XR_ACTION_TYPE_POSE_INPUT,"input/grip/pose");
        XrInteractionProfileSuggestedBinding binding{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING,nullptr,
            path("/interaction_profiles/oculus/touch_controller"),uint32_t(binds.size()),binds.data()};
        XR(xrSuggestInteractionProfileBindings(xr,&binding));
        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO,nullptr,1,&set};
        XR(xrAttachSessionActionSets(session,&attach));
        for(int i=0;i<2;++i){
            XrActionSpaceCreateInfo space{XR_TYPE_ACTION_SPACE_CREATE_INFO,nullptr,a,hands[i],zeroPose};
            XR(xrCreateActionSpace(session,&space,&aim[i]));
            space.action=g;XR(xrCreateActionSpace(session,&space,&grip[i]));
        }
    }
    void frame(XrSession session,XrSpace local,XrTime time,int index){
        XrActiveActionSet active{set,XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO,nullptr,1,&active};
        XR(xrSyncActions(session,&sync));
        XrSpaceVelocity speed[5]{};
        XrSpaceLocation pos[5]{};
        XrSpace sources[]={head,aim[0],aim[1],grip[0],grip[1]};
        for(int k=0;k<5;k++){
            speed[k]={XR_TYPE_SPACE_VELOCITY};
            pos[k]={XR_TYPE_SPACE_LOCATION,speed+k};XR(xrLocateSpace(sources[k],local,time,&pos[k]));
        }
        XrSpaceLocation atFloor{XR_TYPE_SPACE_LOCATION},atStage{XR_TYPE_SPACE_LOCATION};
        XR(xrLocateSpace(head,floor,time,&atFloor));XR(xrLocateSpace(head,stage,time,&atStage));
        XrExtent2Df rect{};auto result=xrGetReferenceSpaceBoundsRect(session,XR_REFERENCE_SPACE_TYPE_STAGE,&rect);
        if(index%72==0){
            fprintf(stderr,"Spatial frame=%d floor=%d height=%.3f stage=%d bounds=%.2fx%.2f velocity=%u/%u/%u/%u/%u\n",index,
                !!atFloor.locationFlags,atFloor.pose.position.y,!!atStage.locationFlags,rect.width,rect.height,
                (unsigned)speed[0].velocityFlags,(unsigned)speed[1].velocityFlags,(unsigned)speed[2].velocityFlags,(unsigned)speed[3].velocityFlags,(unsigned)speed[4].velocityFlags);
            fflush(stderr);
        }
        if(verify){
            auto close=[](float x,float y){return fabsf(x-y)<1.e-4f;};
            int mode=int(roundf(pos[0].pose.position.x*100.f));
            bool missing=mode==3,seat=mode==2;
            CHECK(mode>=1&&mode<=3);
            CHECK((result==XR_SPACE_BOUNDS_UNAVAILABLE)==missing);
            if(missing){
                CHECK(!atFloor.locationFlags&&!atStage.locationFlags&&rect.width==0);
                CHECK(!speed[2].velocityFlags&&!pos[2].locationFlags);
            }else{
                CHECK(close(rect.width,2.1f)&&close(rect.height,3.2f));
                CHECK(close(atFloor.pose.position.y,seat?1.62f:1.75f));
                CHECK(close(atStage.pose.position.y,atFloor.pose.position.y));
                for(int k=0;k<5;++k){
                    CHECK(speed[k].velocityFlags==3&&close(speed[k].linearVelocity.x,float(k+1)));
                    CHECK(close(speed[k].angularVelocity.y,.5f+k));
                }
                CHECK(close(pos[1].pose.position.y-pos[0].pose.position.y,-.32f));
            }
        }
        for(int i=0;i<2;++i){
            XrActionStateGetInfo in{XR_TYPE_ACTION_STATE_GET_INFO,nullptr,trigger,hands[i]};
            XrActionStateFloat f{XR_TYPE_ACTION_STATE_FLOAT};XR(xrGetActionStateFloat(session,&in,&f));
            bool pressed=f.isActive&&f.currentState>.55f;
            if(pressed!=down[i]){
                XrHapticActionInfo out{XR_TYPE_HAPTIC_ACTION_INFO,nullptr,rumble,hands[i]};
                if(pressed){
                    XrHapticVibration v{XR_TYPE_HAPTIC_VIBRATION,nullptr,100000000,0,.42f};
                    XR(xrApplyHapticFeedback(session,&out,(XrHapticBaseHeader*)&v));
                }else XR(xrStopHapticFeedback(session,&out));
                down[i]=pressed;
            }
        }
    }
    void close(){
        for(auto s:{head,stage,floor,aim[0],aim[1],grip[0],grip[1]})XR(xrDestroySpace(s));
        XR(xrDestroyActionSet(set));
    }
};
