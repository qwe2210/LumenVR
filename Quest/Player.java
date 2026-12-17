package studio.lumen.bridge;
import java.util.*;
import java.nio.*;
import android.graphics.SurfaceTexture;
import android.media.*;
import android.view.Surface;
import android.util.Log;

final class Player {
    final SurfaceTexture texture;
    final Surface surface;
    final Map<Long,byte[]> poses=new LinkedHashMap<>();
    int eye=1024,height=1024;
    boolean hevc,desktop;
    final DesktopPacer pacer=new DesktopPacer();
    long losses,bytes,skipped;
    float decodeMs,latchMs;
    String label(){return hevc?"HEVC":"AVC";}
    MediaCodec codec;
    final MediaCodec.BufferInfo info=new MediaCodec.BufferInfo();
    long seq,outputs,displayed,matched,lastStamp=-1,lastOutput,report;
    boolean waitIDR=true,pending;
    Player(int tex){
        texture=new SurfaceTexture(tex);
        surface=new Surface(texture);
    }
    synchronized void reset(){
        if(codec!=null){try{codec.stop();codec.release();}catch(Exception ignored){}codec=null;}
        pacer.reset(false,false);
        losses=bytes=skipped=0;decodeMs=latchMs=0;poses.clear();pending=false;waitIDR=true;seq=outputs=displayed=matched=lastOutput=0;lastStamp=-1;
    }
    void drain(){
        for(;;){
            int id=codec.dequeueOutputBuffer(info,0);
            if(id==MediaCodec.INFO_TRY_AGAIN_LATER)return;
            if(id==MediaCodec.INFO_OUTPUT_FORMAT_CHANGED){MediaFormat f=codec.getOutputFormat();Log.i("Lumen",label()+" output "+f.getInteger(MediaFormat.KEY_WIDTH)+"x"+f.getInteger(MediaFormat.KEY_HEIGHT));continue;}
            if(id<0)continue;
            boolean usable=(info.flags&MediaCodec.BUFFER_FLAG_CODEC_CONFIG)==0&&info.size>0;
            if(!usable){codec.releaseOutputBuffer(id,false);continue;}
            long stamp=info.presentationTimeUs;
            decodeMs=.85f*decodeMs+.15f*(System.nanoTime()/1000-stamp)/1000f;
            outputs++;
            if(pacer.enabled()){
                int old=pacer.offer(id,stamp);
                if(old>=0){codec.releaseOutputBuffer(old,false);skipped++;}
            }else present(id,stamp);
        }
    }
    private void present(int id,long stamp){
        if(pending)skipped++;
        lastOutput=stamp;
        codec.releaseOutputBuffer(id,stamp*1000L);
        pending=true;
    }
    synchronized void decode(byte[] b)throws Exception{
        if(b.length<=94)return;
        // A launcher may provide an AVC loading screen before an HEVC session.
        // Parameter sets always start a random access unit on this protocol.
        int header=b[93]&255;
        boolean vps=header==0x40, sps=(header&31)==7;
        boolean key=sps||vps;
        if(key&&codec!=null&&vps!=hevc)reset();
        if(waitIDR&&!key)return;
        if(codec==null){
            hevc=vps;
            String mime=hevc?MediaFormat.MIMETYPE_VIDEO_HEVC:MediaFormat.MIMETYPE_VIDEO_AVC;
            int w=!hevc&&eye==2064?1920:eye,h=!hevc&&eye==2064?1920:height;
            w=desktop?w:2*w;texture.setDefaultBufferSize(w,h);
            MediaFormat f=MediaFormat.createVideoFormat(mime,w,h);
            codec=MediaCodec.createDecoderByType(mime);
            Log.i("Lumen","Decoder "+codec.getName()+" "+label()+" "+w+"x"+h);
            f.setInteger("low-latency",1);
            f.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE,4194304);
            codec.configure(f,surface,null,0);
            codec.start();
            report=android.os.SystemClock.elapsedRealtime();
        }
        drain();
        int id=codec.dequeueInputBuffer(3000);
        if(id<0){losses++;waitIDR=true;return;}
        waitIDR=false;
        ByteBuffer data=codec.getInputBuffer(id);
        data.clear();data.put(b,89,b.length-89);
        long pts=System.nanoTime()/1000;
        poses.put(pts,Arrays.copyOfRange(b,1,89));
        if(poses.size()>40)poses.remove(poses.keySet().iterator().next());
        codec.queueInputBuffer(id,0,b.length-89,pts,0);
        seq++;bytes+=b.length;drain();
        long now=android.os.SystemClock.elapsedRealtime();
        if(now-report>=2000){
            Log.i("Lumen",label()+" in="+seq+" decoded="+outputs+" latched="+displayed+" matched="+matched);
            report=now;
        }
    }
    // Called at the XR frame boundary on the thread that owns the GL context.
    // Avoid waiting on Activity main-loop callbacks during headset wake or resume.
    synchronized byte[] update(float[] matrix){
        if(codec==null)return null;
        drain();
        if(pacer.enabled()){
            long now=System.nanoTime()/1000;
            while(pacer.stale(now)){codec.releaseOutputBuffer(pacer.pop(),false);skipped++;}
            if(pacer.ready(now)){
                long stamp=pacer.stamp();
                present(pacer.pop(),stamp);
            }
        }
        if(!pending)return null;
        texture.updateTexImage();
        long stamp=texture.getTimestamp();
        if(stamp<=0||stamp==lastStamp)return null;
        byte[] pose=poses.get(stamp/1000L);
        if(pose!=null)matched++;
        else {
            if(displayed<2)Log.w("Lumen","Missing texture timestamp, deltaUs="+(stamp/1000L-lastOutput));
            pose=poses.get(lastOutput);
            if(pose==null)return null;
        }
        latchMs=.85f*latchMs+.15f*(System.nanoTime()-stamp)/1000000f;
        lastStamp=stamp;pending=stamp/1000L<lastOutput;
        texture.getTransformMatrix(matrix);
        ++displayed;return pose;
    }
    synchronized void release(){reset();surface.release();texture.release();}
}
