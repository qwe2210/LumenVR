// SPDX-License-Identifier: Apache-2.0
package studio.lumen.bridge;
final class VideoWindowTest {
    public static void main(String[] args){
        VideoWindow q=new VideoWindow();
        for(int i=1;i<=200;i++){
            long time=i*11000L;
            q.submit(time);
            assert !q.behind(time);
            q.complete(time);
            assert q.size()==0;
        }
        for(int i=0;i<5;i++)q.submit(i*10000L);
        assert q.behind(45000);
        q.complete(10000);assert q.size()==3&&!q.behind(69999)&&q.behind(70000);
        q.lost(70000);assert q.repair&&q.recoveries==1;
        q.repair=false;q.lost(74000);assert !q.repair;
        q.lost(250000);assert q.repair;
        q.complete(40000);assert q.size()==0;
        byte[] wire=new byte[2305],pose=new byte[88];
        for(int i=1;i<200;i++){
            wire[1]=(byte)i;q.record(wire,i*1000);
        }
        pose[0]=(byte)170;assert q.age(pose,200000)==30000;
        pose[0]=32;assert q.age(pose,200000)==-1;
        wire[469]=wire[1405]=3;assert !VideoWindow.hasHands(wire);
        wire[501]=15;assert VideoWindow.hasHands(wire);
        wire[501]=0;wire[1437]=3;assert VideoWindow.hasHands(wire);
        wire[421]=32;assert !VideoWindow.hasHands(wire);
        q.clear();assert q.age(pose,300000)<0&&!q.repair;
        System.out.println("Game decode bound, recovery throttle, pose age and optical wrist flags OK");
    }
}
