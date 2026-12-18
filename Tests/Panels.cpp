// SPDX-License-Identifier: Apache-2.0
#include "../Quest/Panels.h"
#include <cassert>
#include <cstdio>

int main(){
    for(float curve:{0.f,.32f,.65f,1.05f}){
        Screen s{1.5f,.85f,curve};
        assert(!topRight(s,-.01f,.5f)&&!topRight(s,1.01f,.5f));
        assert(!topRight(s,.999f,.001f)&&!topRight(s,.01f,-.01f));
        assert(topRight(s,1.02f,-.02f)&&topRight(s,.998f,-.01f));
        PanelGrip grips[2]{};
        Pose plane=zeroPose;plane.position={.2f,.3f,-1.7f};
        V fixed=plane.position;
        Pose aim=zeroPose;aim.position=plane.position+s.at(1.02f,-.02f);aim.position.z=0;
        for(int i=0;i<2;i++)grips[i].corner.begin(i,aim,plane,s);
        assert(grips[0].mask()==1&&grips[1].mask()==2);
        for(float k:{1.f,1.5f,.65f,8.f,-2.f}){
            Pose ray=aim;float width=0;
            ray.position=aim.position+grips[1].corner.grab*(k-1);ray.position.z=0;
            grips[1].corner.update(ray,width,.68f,3.6f);
            assert(fabsf(width-std::clamp(k*s.w,.68f,3.6f))<.0001f);
            Screen scaled{width,width*s.h/s.w,curve};
            assert(Manipulation::length(plane.position+scaled.at(.5f,.5f)-fixed)<.0001f);
            assert(fabsf(scaled.at(0,1).x+scaled.at(1,0).x)<.0001f);
            assert(fabsf(scaled.at(0,1).y+scaled.at(1,0).y)<.0001f);
            if(k>0&&k<2){
                ray.orientation={0,-sinf(.25f),0,cosf(.25f)};
                ray.position=plane.position+grips[1].corner.grab*k-rot(ray.orientation,{0,0,-1})*1.7f;
                width=0;
                grips[1].corner.update(ray,width,.68f,3.6f);
                assert(fabsf(width-k*s.w)<.0001f);
            }
        }
        grips[1].reset();assert(!grips[1].mask()&&grips[0].mask()==1);
    }
    float info[30]{};
    Screen face{1,.6f,0};
    PanelGeometry panes[3]{};
    for(int i=0;i<3;i++){
        panes[i]={zeroPose,face,120,info};
        panes[i].pose.position={float(i-1)*1.1f,0,-1.5f};
    }
    for(int i=0;i<3;i++){
        Pose ray=zeroPose;ray.position.x=panes[i].pose.position.x;
        PanelHit h;
        for(int k=0;k<3;k++)panes[k].consider(k,ray,nullptr,h);
        assert(h.slot==i&&!h.near);
    }
    panes[2].pose.position={0,0,-1};
    PanelHit best;
    for(int i:{2,1,0})panes[i].consider(i,zeroPose,nullptr,best);
    assert(best.slot==2);
    V finger=panes[0].pose.position;
    panes[0].consider(0,zeroPose,&finger,best);
    assert(best.slot==0&&best.near);
    auto& p=panes[0];
    assert(p.inside(0,0)&&p.inside(1,1));
    info[29]=.6f;
    for(int i=0;i<4;i++){
        info[25+i]=.025f;
        assert(!p.inside(i%2,i/2));
    }
    assert(p.inside(.5f,.5f)&&p.inside(.02f,.02f));
    assert(p.target(.5f,face.barV())&&p.target(.5f,p.start()+.05f));
    puts("Three direct targets, depth, contact, independent grips, corner masks and centered resize OK");
}
