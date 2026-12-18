// SPDX-License-Identifier: Apache-2.0
package studio.lumen.bridge;

import java.util.Arrays;

/** Interactive video only. Use local monotonic time, never subtract two device clocks. */
final class VideoWindow {
    private final long[] submitted=new long[64];
    private int head,queued;
    long nextRequest;
    int recoveries;
    boolean repair;
    int size(){return queued;}
    void reset(){head=queued=recoveries=0;nextRequest=0;repair=false;}
    void submit(long us){
        if(queued==submitted.length){head=(head+1)%submitted.length;--queued;}
        submitted[(head+queued)%submitted.length]=us;
        ++queued;
    }
    void complete(long us){
        // No B frames. An output can skip earlier input pictures.
        while(queued>0&&submitted[head]<=us){
            head=(head+1)%submitted.length;--queued;
        }
    }
    boolean behind(long now){
        return queued>=5 || (queued>=3 && now-submitted[head]>=50000L);
    }
    void lost(long now){
        if(now>=nextRequest){
            ++recoveries;repair=true;nextRequest=now+180000L;
        }
    }
    // A best-effort measurement for games which return the original eye rotations.
    // Store only the last second of rotations in memory and never log the samples.
    private final byte[][] rotations=new byte[128][16];
    private final long[] times=new long[128];
    private int cursor;
    void record(byte[] wire,long time){
        int i=cursor++&127;
        System.arraycopy(wire,1,rotations[i],0,16);times[i]=time;
    }
    long age(byte[] pose,long now){
        for(int n=1;n<=128;n++){
            int i=(cursor-n)&127;
            if(times[i]==0||now-times[i]>1000000)break;
            int j=0;
            while(j<16&&pose[j]==rotations[i][j])j++;
            if(j==16)return now-times[i];
        }
        return -1;
    }
    void clear(){
        reset();cursor=0;Arrays.fill(times,0);
        for(byte[] r:rotations)Arrays.fill(r,(byte)0);
    }
    static boolean hasHands(byte[] packet){
        // Packet kind, Tracking14, then 26 joints per hand. Wrist is joint #1.
        int left=1+432+36+32,right=left+26*36;
        return packet.length==2305&&(packet[421]&32)==0&&
            ((packet[left]&3)==3||(packet[right]&3)==3);
    }
}
