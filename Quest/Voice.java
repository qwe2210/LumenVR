// SPDX-License-Identifier: Apache-2.0
package studio.lumen.bridge;
import android.media.*;
import android.media.audiofx.NoiseSuppressor;
import static studio.lumen.bridge.Language.t;

final class Voice {
    final Lumen ui;
    private volatile long generation;
    volatile boolean sending,ptt,held,noise=true;
    volatile float gain=1;
    boolean waiting;
    Voice(Lumen ui){this.ui=ui;}
    void toggle(){
        if(waiting||sending){off();return;}
        if(!ui.playing||ui.link==null||!ui.link.modern)return;
        if(ui.checkSelfPermission("android.permission.RECORD_AUDIO")!=0){
            ui.runOnUiThread(()->ui.requestPermissions(new String[]{"android.permission.RECORD_AUDIO"},91));
            ui.note=t("授权后请再次开启麦克风");return;
        }
        waiting=true;ui.link.request("voice","on",true);
    }
    void off(){
        generation++;
        if((waiting||sending)&&ui.link!=null&&!ui.link.stopped)ui.link.request("voice","on",false);
        waiting=sending=held=false;
    }
    void granted(boolean ok){
        if(!waiting)return;
        waiting=false;
        if(!ok||ui.background||!ui.playing){ui.note=t("请在 Mac 启用虚拟麦克风");return;}
        Link link=ui.link;
        long id=++generation;
        sending=true;held=false;
        new Thread(()->{
            AudioRecord recorder=null;
            NoiseSuppressor ns=null;
            try{
                int min=AudioRecord.getMinBufferSize(48000,AudioFormat.CHANNEL_IN_MONO,AudioFormat.ENCODING_PCM_16BIT);
                recorder=new AudioRecord(MediaRecorder.AudioSource.VOICE_COMMUNICATION,48000,
                    AudioFormat.CHANNEL_IN_MONO,AudioFormat.ENCODING_PCM_16BIT,Math.max(min,3840));
                if(NoiseSuppressor.isAvailable())ns=NoiseSuppressor.create(recorder.getAudioSessionId());
                if(ns!=null)ns.setEnabled(noise);
                if(id!=generation)return;
                recorder.startRecording();
                short[] samples=new short[480];
                while(id==generation&&!link.stopped){
                    int n=recorder.read(samples,0,480,AudioRecord.READ_BLOCKING);
                    if(n<=0)break;
                    if(n!=480||id!=generation||(ptt&&!held))continue;
                    byte[] pcm=new byte[961];pcm[0]=11;
                    for(int i=0;i<480;i++){
                        int x=Math.max(-32768,Math.min(32767,Math.round(samples[i]*gain)));
                        pcm[1+2*i]=(byte)x;pcm[2+2*i]=(byte)(x>>8);
                    }
                    synchronized(ui){if(id==generation)link.post(pcm);}
                }
            }catch(RuntimeException ignored){}
            finally{
                if(ns!=null)ns.release();
                if(recorder!=null)recorder.release();
                synchronized(ui){if(generation==id){off();ui.note=t("麦克风已停止");ui.dirty=true;}}
            }
        },"Lumen microphone").start();
    }
}
