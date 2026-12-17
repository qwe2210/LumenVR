package studio.lumen.bridge;
import android.media.*;
import android.util.Log;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.TimeUnit;

// Never let an Android mixer stall video decode or tracking. A new game uses a new track.
final class Speakers extends Thread {
    private final ArrayBlockingQueue<byte[]> queue=new ArrayBlockingQueue<>(5);
    volatile boolean stopped;
    Speakers(){super("Lumen stereo");start();}
    void submit(byte[] p){
        if(p.length!=1921||stopped)return;
        if(!queue.offer(p)){queue.poll();queue.offer(p);}
    }
    void end(){stopped=true;queue.clear();interrupt();}
    public void run(){
        AudioTrack track=null;
        try{
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_AUDIO);
            int min=AudioTrack.getMinBufferSize(48000,AudioFormat.CHANNEL_OUT_STEREO,AudioFormat.ENCODING_PCM_16BIT);
            track=new AudioTrack.Builder().setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setAudioFormat(new AudioFormat.Builder().setSampleRate(48000).setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
                .setTransferMode(AudioTrack.MODE_STREAM).setBufferSizeInBytes(Math.max(7680,min))
                .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY).build();
            track.play();
            long report=android.os.SystemClock.elapsedRealtime();
            while(!stopped){
                byte[] p=queue.poll(250,TimeUnit.MILLISECONDS);if(p==null)continue;
                long now=android.os.SystemClock.elapsedRealtime();
                if(now-report>3000){
                    Log.i("Lumen","PCM played="+track.getPlaybackHeadPosition()+" frames underruns="+track.getUnderrunCount());
                    report=now;
                }
                for(int offset=1;offset<p.length&&!stopped;){
                    int n=track.write(p,offset,p.length-offset,AudioTrack.WRITE_BLOCKING);
                    if(n<=0)throw new IllegalStateException("PCM write "+n);offset+=n;
                }
            }
        }catch(InterruptedException ignored){}catch(Exception e){Log.w("Lumen","Audio unavailable",e);}
        finally{stopped=true;if(track!=null){try{track.pause();track.flush();}catch(Exception ignored){}track.release();}}
    }
}
