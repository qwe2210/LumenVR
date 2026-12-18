// SPDX-License-Identifier: Apache-2.0
#pragma once
static int skeletalSide(VRActionHandle_t a,bool requireActive){
    auto it=inputs.data.find(a);
    if(it==inputs.data.end()||it->second.type!="skeleton")return -1;
    auto& action=it->second;
    for(const auto& b:action.bindings){
        int i=int(b.device)-1;
        if(!requireActive||(opticalHand(i)&&(inputs.active[action.set]&(1<<i))))return i;
    }
    return -1;
}
static constexpr int parents[]={-1,0,1,2,3,4,1,6,7,8,9,1,11,12,13,14,1,16,17,18,19,1,21,22,23,24,0,0,0,0,0};
static EVRInputError GetSkeletalActionData(VRActionHandle_t a,InputSkeletalActionData_t* d,uint32_t n){
    if(!d||n<sizeof(*d))return VRInputError_InvalidParam;
    *d={};
    if(skeletalSide(a,false)<0)return VRInputError_InvalidHandle;
    int side=skeletalSide(a,true);d->bActive=side>=0;d->activeOrigin=side+1;return VRInputError_None;
}
static EVRInputError GetBoneCount(VRActionHandle_t a,uint32_t* n){
    if(!n)return VRInputError_InvalidParam;
    if(skeletalSide(a,false)<0)return VRInputError_InvalidHandle;
    *n=31;return VRInputError_None;
}
static EVRInputError GetBoneHierarchy(VRActionHandle_t a,BoneIndex_t* dst,uint32_t n){
    if(!dst||n<31)return VRInputError_InvalidParam;
    if(skeletalSide(a,false)<0)return VRInputError_InvalidHandle;
    copy_n(parents,31,dst);return VRInputError_None;
}
static EVRInputError GetSkeletalTrackingLevel(VRActionHandle_t a,EVRSkeletalTrackingLevel* level){
    if(!level||skeletalSide(a,false)<0)return VRInputError_InvalidParam;
    *level=VRSkeletalTracking_Partial;return VRInputError_None;
}
static EVRInputError GetSkeletalBoneData(VRActionHandle_t a,EVRSkeletalTransformSpace space,EVRSkeletalMotionRange,VRBoneTransform_t* dst,uint32_t n){
    if(!dst||n<31||(space!=VRSkeletalTransformSpace_Model&&space!=VRSkeletalTransformSpace_Parent))return VRInputError_InvalidParam;
    int side=skeletalSide(a,true);if(side<0)return VRInputError_NoData;
    auto& joints=fingers.hands[side];
    Pose model[31]={zeroPose};
    Pose root=inv(joints[0].pose);
    if((joints[0].flags&3)!=3)return VRInputError_NoData;
    for(int k=0;k<31;k++){
        if(k>0){
            int index=k<=25?k:5+(k-26)*5;
            if((joints[index].flags&3)!=3)return VRInputError_NoData;
            model[k]=mul(root,joints[index].pose);
        }
        Pose p=(k&&space==VRSkeletalTransformSpace_Parent)?mul(inv(model[parents[k]]),model[k]):model[k];
        dst[k].position={{p.position.x,p.position.y,p.position.z,1}};
        auto q=p.orientation;dst[k].orientation={q.w,q.x,q.y,q.z};
    }
    return VRInputError_None;
}
