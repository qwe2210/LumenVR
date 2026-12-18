// SPDX-License-Identifier: Apache-2.0
#pragma once
XrResult xrCreateHandTrackerEXT(XrSession s,const XrHandTrackerCreateInfoEXT* i,XrHandTrackerEXT* out){
    if(s!=&session||!encoder)return XR_ERROR_HANDLE_INVALID;
    if(!i||!out||i->type!=XR_TYPE_HAND_TRACKER_CREATE_INFO_EXT||
       (i->hand!=XR_HAND_LEFT_EXT&&i->hand!=XR_HAND_RIGHT_EXT)||
       i->handJointSet!=XR_HAND_JOINT_SET_DEFAULT_EXT)return XR_ERROR_VALIDATION_FAILURE;
    auto h=new XrHandTrackerEXT_T{i->hand==XR_HAND_RIGHT_EXT};
    trackers.insert(h);*out=h;return XR_SUCCESS;
}
XrResult xrDestroyHandTrackerEXT(XrHandTrackerEXT h){
    if(!trackers.erase(h))return XR_ERROR_HANDLE_INVALID;
    delete h;return XR_SUCCESS;
}
XrResult xrLocateHandJointsEXT(XrHandTrackerEXT h,const XrHandJointsLocateInfoEXT* i,XrHandJointLocationsEXT* out){
    if(!trackers.count(h))return XR_ERROR_HANDLE_INVALID;
    if(!i||!out||i->type!=XR_TYPE_HAND_JOINTS_LOCATE_INFO_EXT||out->type!=XR_TYPE_HAND_JOINT_LOCATIONS_EXT||
       out->jointCount!=26||!out->jointLocations)return XR_ERROR_VALIDATION_FAILURE;
    if(!spaces.count(i->baseSpace))return XR_ERROR_HANDLE_INVALID;
    if(i->time<=0)return XR_ERROR_TIME_INVALID;
    auto ref=sample(i->baseSpace);
    out->isActive=ref.valid&&opticalHand(h->side);
    for(auto* n=(XrBaseOutStructure*)out->next;n;n=n->next){
        if(n->type!=XR_TYPE_HAND_JOINT_VELOCITIES_EXT)continue;
        auto v=(XrHandJointVelocitiesEXT*)n;
        if(!v->jointVelocities||v->jointCount!=26)return XR_ERROR_VALIDATION_FAILURE;
        fill_n(v->jointVelocities,26,XrHandJointVelocityEXT{});
    }
    for(int k=0;k<26;k++){
        auto &j=fingers.hands[h->side][k];
        out->jointLocations[k]=out->isActive&&j.flags ?
            XrHandJointLocationEXT{j.flags,mul(inv(ref.pose),j.pose),j.radius}:XrHandJointLocationEXT{};
    }
    return XR_SUCCESS;
}
