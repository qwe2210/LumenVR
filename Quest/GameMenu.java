package studio.lumen.bridge;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Render-thread overlay and latest feedback per controller. */
final class GameMenu {
    boolean open, confirm, ending, settings;
    boolean vibration=true;
    boolean showSettings(boolean show){
        if(!open||confirm||ending)return false;
        settings=show;nextPaint=0;return true;
    }
    private final byte[][] feedback=new byte[2][];
    private final long[] received=new long[2];
    int posture;
    boolean seated(){return (posture&1)!=0;}
    void select(boolean seated){posture=((posture&~1)+2)|(seated?1:0);}
    void queue(byte[] data,long now){
        if(!vibration||data.length!=17||drawing()||ending)return;
        ByteBuffer b=ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN);
        int mask=b.getInt(1),us=b.getInt(13);
        float amp=b.getFloat(5),hz=b.getFloat(9);
        if(mask<1||mask>3||us<0||us>2000000||!(amp>=0&&amp<=1&&hz>=0&&hz<=10000))return;
        for(int i=0;i<2;++i)if((mask&(1<<i))!=0){feedback[i]=data;received[i]=now;}
    }
    ByteBuffer take(int i,long now){
        byte[] data=feedback[i];feedback[i]=null;
        if(!vibration||data==null||drawing()||ending||now-received[i]>180)return null;
        return ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN);
    }
    private float phase;
    private long previousTick=-1;
    // One shared timeline for both eyes. Reverse from the current phase,
    // including when a second press arrives before the first fade finishes.
    void advance(long now){
        long dt=previousTick<0?14:Math.min(34,Math.max(0,now-previousTick));
        previousTick=now;
        if(open)phase=Math.min(1f,phase+dt/230f);
        else phase=Math.max(0f,phase-dt/180f);
    }
    float opacity(){return phase*phase*(3f-2f*phase);}
    boolean drawing(){return open||phase>0;}
    boolean acceptsClick(){return open&&opacity()>=.45f;}
    long visibleSince=-1, nextPaint, sampleAt, frames;
    int fps=-1;
    private final int[] blocked=new int[2];
    private static final int ALL=7|8|16|32;
    void reset(){
        feedback[0]=feedback[1]=null;
        open=confirm=ending=settings=false;phase=0;previousTick=-1;
        visibleSince=-1;sampleAt=frames=nextPaint=0;fps=-1;
        blocked[0]=blocked[1]=0;
    }
    void visible(long now,long displayed){
        if(visibleSince<0)visibleSince=now;
        if(sampleAt==0 || displayed<frames){
            sampleAt=now;frames=displayed;fps=-1;
        }else if(now-sampleAt>=1000){
            fps=Math.round((displayed-frames)*1000f/(now-sampleAt));
            sampleAt=now;frames=displayed;
        }
    }
    void resume(){
        open=confirm=settings=false;
    }
    // Both arguments are rising edges. In normal gameplay B belongs to the game.
    boolean navigate(boolean toggle,boolean back){
        if(ending)return false;
        if(toggle){
            if(open)resume();else open=true;
        }else if(open&&back){
            if(settings)settings=false;else if(confirm)confirm=false;else resume();
        }else return false;
        nextPaint=0;
        return true;
    }
    boolean askToEnd(){
        if(!open||settings)return false;
        if(confirm){open=false;ending=true;return true;}
        confirm=true;
        return false;
    }
    // Byte 0 is packet type. Two 44-byte views, then two 76-byte hands.
    // Keep head/hand poses live. Release buttons independently, so a held
    // grip can't prevent interaction with the other inputs after resuming.
    void filter(byte[] packet,boolean consumed){
        consumed|=drawing()||ending;
        // Spatial flags are a little-endian uint32 at packet offset 421.
        // Old hosts ignore the extra bit and still receive neutralized input.
        if(packet.length>=433)packet[421]=(byte)((packet[421]&~32)|(consumed?32:0));
        if(!consumed&&(blocked[0]|blocked[1])==0)return;
        ByteBuffer b=ByteBuffer.wrap(packet).order(ByteOrder.LITTLE_ENDIAN);
        for(int i=0;i<2;++i){
            int p=1+2*44+i*76+2*28;
            int bits=b.getInt(p+16),held=bits&7;
            if(b.getFloat(p)>.15f)held|=8;
            if(b.getFloat(p+4)>.15f)held|=16;
            if(Math.abs(b.getFloat(p+8))>.16f||Math.abs(b.getFloat(p+12))>.16f)held|=32;
            int mask=consumed?ALL:blocked[i];
            blocked[i]=mask&held;
            if((mask&8)!=0)b.putFloat(p,0);
            if((mask&16)!=0)b.putFloat(p+4,0);
            if((mask&32)!=0){b.putFloat(p+8,0);b.putFloat(p+12,0);}
            b.putInt(p+16,bits&~(mask&7));
        }
    }
}
