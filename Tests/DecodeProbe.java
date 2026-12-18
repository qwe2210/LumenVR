// SPDX-License-Identifier: Apache-2.0
package studio.lumen.bridge;
import android.media.*;
import android.graphics.SurfaceTexture;
import android.view.Surface;
import java.io.*;
import java.util.*;

// Headless Android validation for synthetic packets recorded by Tests/smoke.py.
// Decode to a Surface but discard each output. No camera, microphone or network.
public final class DecodeProbe {
    public static void main(String[] args)throws Exception{
        for(String path:args){
            byte[][] frames=new byte[80][];
            try(DataInputStream s=new DataInputStream(new FileInputStream(path))){
                for(int i=0;i<frames.length;i++){
                    int n=s.readInt();if(n<95||n>5000000)throw new IOException();
                    s.readFully(frames[i]=new byte[n]);
                }
            }
            if(path.contains("fixed"))for(int i=0;i<frames.length;++i)frames[i]=AvcTiming.noReorder(frames[i]);
            boolean hevc=frames[0][93]==0x40;
            String mime=hevc?"video/hevc":"video/avc";
            int hz=path.contains("72-")?72:90;
            MediaCodec codec=MediaCodec.createDecoderByType(mime);
            MediaFormat f=MediaFormat.createVideoFormat(mime,3840,1920);
            f.setInteger("low-latency",1);
            f.setInteger(MediaFormat.KEY_PRIORITY,0);
            f.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE,4194304);
            if(android.os.Build.VERSION.SDK_INT>=31){
                for(String param:codec.getSupportedVendorParameters()){
                    if(param.equals("vendor.qti-ext-dec-low-latency.enable"))f.setInteger(param,1);
                }
            }
            SurfaceTexture texture=new SurfaceTexture(false);
            texture.setDefaultBufferSize(3840,1920);
            Surface surface=new Surface(texture);
            try{
                codec.configure(f,surface,null,0);codec.start();
                MediaCodec.BufferInfo b=new MediaCodec.BufferInfo();
                long first=System.nanoTime(),next=first;
                long[] ages=new long[frames.length];
                int submitted=0,display=0,initial=0,max=0;
                while(submitted<frames.length&&System.nanoTime()-first<4000000000L){
                    if(System.nanoTime()>=next){
                        int slot=codec.dequeueInputBuffer(1000);
                        if(slot>=0){
                            byte[] data=frames[submitted++];
                            codec.getInputBuffer(slot).put(data,89,data.length-89);
                            codec.queueInputBuffer(slot,0,data.length-89,System.nanoTime()/1000,0);
                            max=Math.max(max,submitted-display);
                            next+=1000000000L/hz;
                        }
                    }
                    int i=codec.dequeueOutputBuffer(b,500);
                    if(i>=0){
                        if(b.size>0){
                            if(initial==0)initial=submitted;
                            ages[display++]=(System.nanoTime()/1000-b.presentationTimeUs)/1000;
                        }
                        codec.releaseOutputBuffer(i,false);
                    }
                }
                Arrays.sort(ages,0,display);
                System.out.println(new File(path).getName()+" "+codec.getName()+
                    " sent="+submitted+" decoded="+display+" firstAfter="+initial+
                    " maxPending="+max+" medianMs="+ages[display/2]+" p95Ms="+ages[display*95/100]);
            }finally{codec.release();surface.release();texture.release();}
        }
    }
}
