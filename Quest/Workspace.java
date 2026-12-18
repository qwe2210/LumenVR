package studio.lumen.bridge;
import android.graphics.*;
import android.os.SystemClock;
import android.util.Log;
import android.view.MotionEvent;
import org.json.JSONObject;
import java.util.Locale;

// Access is granted on the Mac. All state, including GL-thread actions and
// Activity mouse events, is synchronized on the parent Activity.
final class Workspace {
    final Lumen ui;
    Player player;
    int access,mode;
    long lastPresentation,maxGap,lastArrival,maxArrival;
    int stalls,lateArrivals;
    boolean smooth,reopening;
    boolean ack,limited,requested,control,audio,visible,shift,symbols,secondary,mouseDrag;
    String id="";
    final float[] matrix=new float[16];
    float width=2.15f,distance=1.75f,lift=.04f,curve=.32f,offset,aspect;
    int recenter,held;
    float x=.5f,y=.5f;
    long nextWheel,mouseUntil,start,toolbarUntil;
    float toolbarAlpha=1;
    int sliding=-1;
    Workspace(Lumen ui){this.ui=ui;}
    void open(){
        if(requested)return;
        if(access==0){ui.note="请先在 Mac 上开启桌面共享";return;}
        smooth=ui.getPreferences(0).getBoolean("smoothDirect",false);
        requested=true;start=SystemClock.elapsedRealtime();
        ui.note="正在打开桌面…";ui.link.request("desktop","ack",true,"smooth",smooth,"mhz",ui.p2p?ui.direct.frequency:0);
    }
    void ready(JSONObject m){
        if(!requested||access==0||player==null)return;
        int w=m.optInt("width"),h=m.optInt("height");
        if(w<2||h<2||w>8192||h>8192){close(true);return;}
        id=m.optString("id","");
        control=access==2&&m.optBoolean("control");
        audio=m.optBoolean("audio");ack=m.optBoolean("ack");limited=m.optBoolean("limited");
        if(audio)ui.quiet();
        if(ui.wifi)ui.direct.interactive(true);
        lastPresentation=maxGap=lastArrival=maxArrival=0;stalls=lateArrivals=0;
        player.reset();player.eye=w;player.height=h;player.desktop=true;
        player.pacer.reset(limited,m.optBoolean("smooth"));
        aspect=m.optInt("sourceWidth",w)/(float)Math.max(1,m.optInt("sourceHeight",h));
        if(aspect<.1f||aspect>10)aspect=w/(float)h;
        sliding=-1;toolbarUntil=SystemClock.elapsedRealtime()+3500;toolbarAlpha=1;mode=0;recenter++;ui.dirty=true;
        Log.i("Lumen","Desktop "+w+"x"+h+" control="+control+" audio="+audio+" paced="+ack+" limited="+limited+" smooth="+m.optBoolean("smooth"));
    }
    void close(boolean notify){
        reopening=false;
        if(!requested)return;
        if(notify&&ui.link!=null)ui.link.request("closeDesktop");
        if(ui.wifi)ui.direct.interactive(false);
        requested=control=visible=secondary=mouseDrag=false;id="";held=0;
        if(audio)ui.quiet();
        audio=false;ui.dirty=true;ui.note="";ui.hits.clear();
        if(player!=null)player.reset();
        Log.i("Lumen","Desktop arrival gaps over 80ms="+lateArrivals+" max="+maxArrival);
        Log.i("Lumen","Desktop gaps over 80ms="+stalls+" max="+maxGap);
        Log.i("Lumen","Desktop closed");
    }
    void video(Link src,byte[] buf){
        synchronized(ui){
            if(ui.link!=src||id.isEmpty()||player==null)return;
            try{
                long now=SystemClock.elapsedRealtime();
                if(lastArrival!=0){
                    long gap=now-lastArrival;
                    if(gap>80)lateArrivals++;
                    maxArrival=Math.max(maxArrival,gap);
                }
                lastArrival=now;
                player.decode(buf);
                if(ack&&buf.length>=9){
                    byte[] receipt=new byte[10];receipt[0]=8;
                    System.arraycopy(buf,1,receipt,1,8);
                    receipt[9]=(byte)(player.waitIDR?1:0);
                    src.post(receipt);
                }
            }catch(Exception e){close(true);ui.note="视频解码失败";Log.e("Lumen","Desktop decoder",e);}
        }
    }
    // Values 0..15 are the decoder's texture matrix. All screen dimensions
    // are in metres except curve (half-angle, radians).
    int frame(float[] result){
        if(!requested)return 0;
        if(!visible&&SystemClock.elapsedRealtime()-start>7000){close(true);ui.note="未收到桌面画面，请检查 Mac 权限和画质";return 0;}
        if(id.isEmpty()||player==null)return 0;
        try{
            if(player.update(matrix)!=null){
                long now=SystemClock.elapsedRealtime();
                if(lastPresentation!=0){
                    long gap=now-lastPresentation;
                    if(gap>80)stalls++;
                    maxGap=Math.max(maxGap,gap);
                }
                lastPresentation=now;
                if(!visible){visible=true;ui.dirty=true;ui.hits.clear();Log.i("Lumen","Desktop visible");}
            }
        }catch(Exception e){close(true);return 0;}
        if(!visible)return 0;
        System.arraycopy(matrix,0,result,0,16);
        result[16]=width;result[17]=width/aspect;result[18]=distance;result[19]=lift;
        result[20]=offset;result[21]=curve;result[22]=mode==0?120:mode==1?512:704;
        result[23]=recenter;
        long remaining=toolbarUntil-SystemClock.elapsedRealtime();
        toolbarAlpha=mode!=0?1:Math.max(0,Math.min(1,remaining/250f));
        result[24]=toolbarAlpha;
        return 1;
    }
    void point(float u,float v,int button,int scroll){
        if(!control||!visible||ui.link==null)return;
        x=Math.min(1,Math.max(0,u));y=Math.min(1,Math.max(0,v));held=button;
        ui.link.request("input","id",id,"x",x,"y",y,"button",button,"scroll",scroll);
    }
    void ray(float u,float v,int button,float wheel){
        long now=SystemClock.elapsedRealtime();
        if(!control||mouseDrag||now<mouseUntil)return;
        if(u<0||u>1||v<0||v>1){
            if(held!=0)point(x,y,0,0);
            return;
        }
        int delta=0;
        if(Math.abs(wheel)>.24f&&now>=nextWheel){delta=(int)(wheel*65);nextWheel=now+28;}
        if(button==1&&secondary)button=2;
        if(button==0&&held==2&&secondary){secondary=false;ui.dirty=true;}
        if(button!=held||delta!=0||Math.abs(x-u)*player.eye>1||Math.abs(y-v)*player.height>1)point(u,v,button,delta);
    }
    boolean mouse(MotionEvent e){
        if(!visible||!control||!e.isFromSource(android.view.InputDevice.SOURCE_MOUSE))return false;
        int w=ui.getWindow().getDecorView().getWidth(),h=ui.getWindow().getDecorView().getHeight();
        if(w<=0||h<=0)return false;
        int buttons=e.getActionMasked()==MotionEvent.ACTION_CANCEL?0:e.getButtonState();
        mouseDrag=(buttons&3)!=0;
        mouseUntil=SystemClock.elapsedRealtime()+1800;
        point(e.getX()/w,e.getY()/h,(buttons&2)!=0?2:(buttons&1)!=0?1:0,(int)(e.getAxisValue(MotionEvent.AXIS_VSCROLL)*65));
        return true;
    }
    void key(String k){if(control&&visible)ui.link.request("input","id",id,"key",k);}
    static final float[] lo={.68f,.48f,0,-1.3f,-.95f},hi={3.6f,3.8f,1.10f,1.3f,1.2f};
    float clamp(int i,float v){return Math.max(lo[i],Math.min(hi[i],v));}
    void place(float w,float d,float a,float b){
        if(!visible||!Float.isFinite(w+d+a+b))return;
        width=clamp(0,w);distance=clamp(1,d);offset=clamp(3,a);lift=clamp(4,b);
        if(mode==1)ui.dirty=true;
        toolbarUntil=SystemClock.elapsedRealtime()+2200;
    }
    void range(int i,int px){
        int left=i%2==0?65:766;
        float value=clamp(i,lo[i]+(hi[i]-lo[i])*(px-left)/553f);
        float old=i==0?width:i==1?distance:i==2?curve:i==3?offset:lift;
        if(Math.abs(old-value)<.00001f)return;
        if(i==0)width=value;
        if(i==1)distance=value;
        if(i==2)curve=value;
        if(i==3)offset=value;
        if(i==4)lift=value;
        ui.dirty=true;
    }
    void row(String name,int i,float value){
        int left=i%2==0?65:766,y=168+i/2*114;
        int n=(int)(553*(value-lo[i])/(hi[i]-lo[i]));
        ui.label(name,left,y+14,30,ui.ink,true);
        ui.label(i==2?Math.round(curve*360/Math.PI)+"°":String.format(Locale.ROOT,"%.2f m",value),left+424,y+14,27,ui.mint,true);
        ui.box(left,y+47,553,12,6,0xff586c83);
        ui.box(left,y+47,n,12,6,ui.mint);
        ui.paint.setColor(ui.mint);ui.c.drawCircle(left+n,y+53,19,ui.paint);
        RectF r=new RectF(left-23,y+17,left+576,y+96);
        ui.studio.bind(r,()->sliding=i);
        ui.studio.hover(r,19);
    }
    Bitmap panel(int x,int y,boolean click,boolean down){
        if(y>=0)toolbarUntil=SystemClock.elapsedRealtime()+2900;
        if(!down)sliding=-1;
        if(!ui.dirty&&sliding<0)ui.studio.before(x,y,click&&toolbarAlpha>.25f);
        if(sliding>=0&&down&&x>=0)range(sliding,x);
        if(!visible||!ui.dirty)return null;
        ui.dirty=false;ui.hits.clear();ui.bitmap.eraseColor(Color.TRANSPARENT);
        ui.studio.surface(8,4,1424,mode==0?110:mode==1?500:695,mode==0?53:34);
        ui.label(player.eye+" × "+player.height,46,52,27,ui.ink,true);
        ui.label(Language.t(control?"允许控制":"仅查看")+(limited&&ui.direct.frequency>0?" · 2.4G":""),46,87,22,ui.mint,false);
        int middle=ui.studio.ghost;
        ui.btn("屏幕",274,18,173,82,mode==1?ui.mint:middle,()->mode=mode==1?0:1);
        if(control){
            ui.btn("键盘",457,18,177,82,mode==2?ui.mint:middle,()->mode=mode==2?0:2);
            ui.btn("右键",644,18,164,82,secondary?ui.mint:middle,()->secondary=!secondary);
        }
        ui.btn(ui.mute?"取消静音":"静音",818,18,189,82,middle,ui::toggleSound);
        ui.btn("居中",1017,18,169,82,middle,()->{recenter++;offset=0;lift=0;});
        ui.btn("关闭",1196,18,205,82,middle,()->close(true));
        if(mode==1){
            row("宽度",0,width);row("距离",1,distance);row("曲率",2,curve);
            row("水平位置",3,offset);row("垂直位置",4,lift);
            if(limited)ui.btn(smooth?"平稳 36 FPS":"优先 60 FPS",737,395,355,82,smooth?ui.mint:middle,()->{
                ui.getPreferences(0).edit().putBoolean("smoothDirect",!smooth).apply();
                close(true);reopening=true;
            });
            ui.btn("重置",limited?1105:737,395,limited?256:624,82,middle,()->{width=2.15f;distance=1.75f;curve=.32f;lift=.04f;offset=0;recenter++;});
        }else if(mode==2){
            String[] rows=symbols?new String[]{"!@#$%^&*()","-_+=[]{}:;","'\"\\/|?~\u0060<>",",."}:new String[]{"1234567890","qwertyuiop","asdfghjkl","zxcvbnm,."};
            for(int j=0;j<4;j++){
                String r=shift?rows[j].toUpperCase(Locale.ROOT):rows[j];
                for(int i=0;i<r.length();i++){
                    String k=r.substring(i,i+1);
                    ui.btn(k,28+i*139,125+j*92,128,82,ui.slate,()->key(k));
                }
            }
            ui.btn("Aa",28,495,150,86,shift?ui.purple:ui.slate,()->shift=!shift);
            ui.btn("#+",188,495,150,86,symbols?ui.purple:ui.slate,()->symbols=!symbols);
            ui.btn("空格",348,495,520,86,ui.slate,()->key(" "));
            ui.btn("删除",878,495,250,86,ui.slate,()->key("Delete"));
            ui.btn("回车",1138,495,270,86,ui.mint,()->key("Return"));
            String[] keys={"Esc","Tab","Left","Up","Down","Right"};
            String[] labels={"Esc","Tab","←","↑","↓","→"};
            for(int i=0;i<6;i++){String k=keys[i];ui.btn(labels[i],28+i*231,593,221,84,ui.slate,()->key(k));}
        }
        return ui.bitmap;
    }
}
