#include "../Runtime/Spatial.h"
#include <cassert>
#include <cstdio>
#include <cstddef>
int main(){
    static_assert(offsetof(Tracking14,space)==240);
    static_assert(offsetof(Tracking14,space)+offsetof(Spatial,flags)==420);
    static_assert(offsetof(Tracking14,space)+offsetof(Spatial,bounds)==408);
    static_assert(offsetof(Tracking14,space)+offsetof(Spatial,floorY)==416);
    static_assert(offsetof(Tracking,hand)+offsetof(Hand,buttons)==160);
    Tracking input{};Spatial data{};
    input.hand[0].buttons=24;input.hand[0].aim=zeroPose;
    input.eye[0].pose=input.eye[1].pose=zeroPose;
    input.hand[0].aim.position={.2f,0,0};
    data.aim[0]={{0,0,-.4f},{0,2,0},3};
    data.head={{},{0,2,0},3};
    input.eye[0].pose.orientation={0,sinf(.07f),0,cosf(.07f)};
    input.eye[1].pose.orientation={0,sinf(.07f),0,-cosf(.07f)};
    auto ref=locate(input,data,XR_REFERENCE_SPACE_TYPE_VIEW,-1,false,zeroPose);
    assert(ref.valid&&fabsf(ref.pose.orientation.y)<1e-6f&&fabsf(ref.pose.orientation.w-1.f)<1e-6f);
    Pose lever=zeroPose;lever.position={.1f,0,0};
    auto tip=locate(input,data,XR_REFERENCE_SPACE_TYPE_LOCAL,0,false,lever);
    assert(tip.valid&&fabsf(tip.speed.linear.z+.6f)<1e-5f);
    auto relative=relativeMotion(tip,ref);
    assert(relative.valid==3&&fabsf(relative.linear.z)<1e-5f&&relative.angular.y==0);
    data.aim[0].valid=1;
    assert(locate(input,data,XR_REFERENCE_SPACE_TYPE_LOCAL,0,false,lever).speed.valid==0);
    data.flags=HasStage|HasBounds|HasFloor;data.floorY=-1.24f;data.lift=.38f;
    data.stage=zeroPose;data.stage.orientation={0,.70710678f,0,.70710678f};
    data.stage.position.y=data.floorY;data.bounds={2.2f,3.8f};
    sanitize(data);assert(data.flags==7);
    auto room=locate(input,data,XR_REFERENCE_SPACE_TYPE_STAGE,-1,false,zeroPose);
    auto relativeToRoom=relativeMotion(tip,room);
    assert(fabsf(relativeToRoom.linear.x-.60f)<1e-5f);
    assert(fabsf(mul(inv(room.pose),ref.pose).position.y-1.62f)<1e-5f);
    data.stage.orientation.w=0;data.floorY=NAN;data.lift=NAN;sanitize(data);
    assert(!data.flags&&!data.lift);
    assert(!locate(input,data,XR_REFERENCE_SPACE_TYPE_STAGE,-1,false,zeroPose).valid);
    assert(!locate(input,data,XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT,-1,false,zeroPose).valid);
    puts("Space math: rotated room, moving reference, lever arm, invalid data and wire offsets passed.");
}
