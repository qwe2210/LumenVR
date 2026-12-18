package studio.lumen.bridge;
import android.graphics.*;
import android.os.SystemClock;
import org.json.JSONObject;
import java.util.Locale;

final class Monitor {
    boolean enabled;
    float rtt,write,encode,mbps;
    long sent,losses,bytes,paint,drops;
    int target;
    final Bitmap bitmap=Bitmap.createBitmap(960,112,Bitmap.Config.ARGB_8888);
    final Canvas canvas=new Canvas(bitmap);
    final Paint paintBrush=new Paint(Paint.ANTI_ALIAS_FLAG);
    void reset(){rtt=write=encode=mbps=0;sent=losses=bytes=paint=drops=target=0;}
    void sample(Lumen ui,int hz){
        Player p=ui.player;
        long now=SystemClock.elapsedRealtime();
        if(now-sent<500)return;
        // Latching the most recent image is intentional. A superseded texture
        // is not evidence that the network is congested.
        long n=p.losses;
        if(sent!=0)mbps=Math.max(0,p.bytes-bytes)*.008f/(now-sent);
        ui.link.request("feedback","sent",now,"late",Math.max(0,n-losses),"rtt",rtt,"hz",hz);
        sent=now;losses=n;bytes=p.bytes;
    }
    void reply(JSONObject m){
        rtt=Math.max(0,SystemClock.elapsedRealtime()-m.optLong("sent"));
        write=(float)m.optDouble("write");encode=(float)m.optDouble("encode");
        drops=m.optLong("drops");target=m.optInt("target");
    }
    Bitmap draw(Lumen ui,int hz,boolean force){
        if((!enabled&&!ui.voice.sending)||!ui.playing||ui.menu.drawing())return null;
        long now=SystemClock.elapsedRealtime();
        if(!force&&now-paint<500)return null;
        paint=now;
        Player p=ui.player;
        bitmap.eraseColor(ui.deep);
        paintBrush.setTypeface(Typeface.MONOSPACE);paintBrush.setTextSize(29);paintBrush.setColor(ui.mint);
        if(!enabled){
            canvas.drawColor(0,PorterDuff.Mode.CLEAR);
            canvas.drawText(ui.voice.ptt&&!ui.voice.held?"MIC  ·  Y":"●  MIC",410,58,paintBrush);
            return bitmap;
        }
        canvas.drawText(String.format(Locale.ROOT,"%d Hz  %d FPS   %.1f/%d Mbps   RTT %.1f ms",hz,Math.max(0,ui.menu.fps),mbps,target,rtt),22,42,paintBrush);
        if(ui.voice.sending)canvas.drawText("MIC",875,42,paintBrush);
        paintBrush.setColor(ui.ink);paintBrush.setTextSize(24);
        canvas.drawText(String.format(Locale.ROOT,"ms  VT %.1f  TX %.1f  DEC %.1f  LAT %.1f   DROP %d/%d",encode,write,p.decodeMs,p.latchMs,drops,p.losses+p.skipped),22,87,paintBrush);
        return bitmap;
    }
}
