package studio.lumen.bridge;
import android.graphics.*;
import android.os.SystemClock;
import android.util.Log;
import android.view.MotionEvent;
import org.json.JSONObject;
import java.util.ArrayList;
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
    final ArrayList<Lumen.Hit> targets=new ArrayList<>();
    RectF hot,pressed;
    long pressedUntil;
    boolean repaint=true,window;
    final int slot;
    final float[] output=new float[30];
    boolean minimized,ime;
    Workspace(Lumen ui,int slot){this.ui=ui;this.slot=slot;}
    String name(){return "layout19."+ui.studio.room+"."+slot+".";}
    void save(){
        String n=name();
        ui.getPreferences(0).edit().putFloat(n+"width",width).putFloat(n+"dist",distance)
            .putFloat(n+"lift",lift).putFloat(n+"curve",curve).putFloat(n+"offset",offset).apply();
    }
    void restore(){
        android.content.SharedPreferences p=ui.getPreferences(0);String n=name();
        width=clamp(0,p.getFloat(n+"width",slot==0?2.15f:1.28f));
        distance=clamp(1,p.getFloat(n+"dist",1.75f));
        lift=clamp(4,p.getFloat(n+"lift",.04f));curve=clamp(2,p.getFloat(n+"curve",.32f));
        offset=clamp(3,p.getFloat(n+"offset",0));minimized=false;
    }
    void open(){
        if(requested)return;
        if(access==0){ui.note="请先在 Mac 上开启桌面共享";return;}
        smooth=ui.getPreferences(0).getBoolean("smoothDirect",false);
        requested=true;start=SystemClock.elapsedRealtime();
        ui.note="正在打开桌面…";ui.link.request("desktop","multi",true,"ack",true,"smooth",smooth,"mhz",ui.p2p?ui.direct.frequency:0);
    }
    void ready(JSONObject m){
        if(!requested||access==0||player==null)return;
        int w=m.optInt("width"),h=m.optInt("height");
        if(w<2||h<2||w>8192||h>8192){close(true);return;}
        restore();id=m.optString("id","");window=m.optBoolean("window");
        control=access==2&&m.optBoolean("control");
        audio=m.optBoolean("audio");ack=m.optBoolean("ack");limited=m.optBoolean("limited");
        if(audio)ui.quiet();
        if(ui.wifi)ui.direct.interactive(true);
        lastPresentation=maxGap=lastArrival=maxArrival=0;stalls=lateArrivals=0;
        player.reset();player.eye=w;player.height=h;player.desktop=true;
        player.pacer.reset(limited,m.optBoolean("smooth"));
        aspect=m.optInt("sourceWidth",w)/(float)Math.max(1,m.optInt("sourceHeight",h));
        if(aspect<.1f||aspect>10)aspect=w/(float)h;
        targets.clear();hot=pressed=null;repaint=true;toolbarUntil=SystemClock.elapsedRealtime()+3500;toolbarAlpha=1;mode=0;recenter++;ui.dirty=true;
        Log.i("Lumen","Desktop "+w+"x"+h+" control="+control+" audio="+audio+" paced="+ack+" limited="+limited+" smooth="+m.optBoolean("smooth"));
    }
    void close(boolean notify){
        reopening=false;
        if(!requested)return;
        if(visible)save();
        if(slot==0){
            ui.pinned=false;ui.mouseSlot=ui.pinSlot=0;
            for(int i=1;i<3;i++)ui.screens[i].close(false);
            if(notify&&ui.link!=null)ui.link.request("closeDesktop");
        }else{
            if(notify&&ui.link!=null)ui.link.request("closeScreen","slot",slot);
            if(ui.mouseSlot==slot)ui.mouseSlot=0;
            if(ui.pinSlot==slot)ui.pinned=false;
        }
        if(ui.wifi&&slot==0)ui.direct.interactive(false);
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
            byte[] meta=player.update(matrix);
            if(meta!=null){
                // Radii in normalized width units. The shape stays in sync
                // with the latched image even if the decoder skips frames.
                for(int i=0;i<4;i++)output[25+i]=window?Math.min(.10f,Math.max(3,meta[8+i]&255)/(float)player.eye):0;
                output[29]=window?(float)player.height/player.eye:0;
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
        result[20]=offset;result[21]=curve;result[22]=mode==0?120:mode==2?704:512;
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
        if(!control||mouseDrag||(now<mouseUntil&&button==0&&held==0))return;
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
        if(!visible||minimized||!control||!e.isFromSource(android.view.InputDevice.SOURCE_MOUSE))return false;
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
        toolbarUntil=SystemClock.elapsedRealtime()+2200;
    }
    void resetPosition(){
        offset=0;lift=.04f;distance=1.75f;recenter++;mode=0;
        toolbarUntil=SystemClock.elapsedRealtime()+2900;
    }
    Bitmap panel(int x,int y,boolean click){
        if(y>=0)toolbarUntil=SystemClock.elapsedRealtime()+2900;
        // Reuse the drawing canvas, but keep hit boxes and hover states
        // independent. A click on a second toolbar needs no focus click.
        ui.hits.clear();ui.hits.addAll(targets);
        ui.studio.hot=hot;ui.studio.pressed=pressed;ui.studio.until=pressedUntil;
        ui.studio.before(x,y,click&&toolbarAlpha>.25f);
        hot=ui.studio.hot;pressed=ui.studio.pressed;pressedUntil=ui.studio.until;
        ui.studio.hot=ui.studio.pressed=null;ui.hits.clear();
        if(!visible||minimized||ui.pinned)return null;
        if(!ui.dirty&&!repaint)return null;
        repaint=ui.dirty=false;
        ui.studio.hot=hot;ui.studio.pressed=pressed;
        ui.bitmap.eraseColor(Color.TRANSPARENT);
        ui.studio.surface(8,4,1424,mode==0?110:mode==2?695:500,mode==0?53:34);
        int middle=ui.studio.ghost;
        ui.btn("•••  "+(slot+1),28,18,151,82,mode==3?ui.mint:middle,()->mode=mode==3?0:3);
        ui.btn("重置位置",191,18,control?248:398,82,middle,this::resetPosition);
        if(control){
            ui.btn("键盘",451,18,186,82,mode==2||mode==4?ui.mint:middle,()->mode=mode==2||mode==4?0:2);
            ui.btn("右键",649,18,182,82,secondary?ui.mint:middle,()->secondary=!secondary);
        }
        ui.btn(ui.mute?"取消静音":"静音",control?843:601,18,control?219:461,82,middle,()->{ui.toggleSound();ui.redrawTools();});
        ui.btn("退出桌面",1074,18,338,82,middle,()->ui.workspace.close(true));
        if(mode==3){
            ui.label(player.eye+" × "+player.height+"    ·    "+Language.t(control?"允许控制":"仅查看"),51,166,28,ui.muted,true);
            ui.btn("保存布局",48,193,308,83,middle,()->{for(Workspace w:ui.screens)if(w.visible)w.save();mode=0;});
            ui.btn("全部归位",372,193,309,83,middle,()->{
                for(Workspace w:ui.screens)if(w.visible){w.resetPosition();w.minimized=false;}
                ui.redrawTools();
            });
            if(slot!=0)ui.btn("最小化",697,193,308,83,middle,()->{
                if(held!=0)point(this.x,this.y,0,0);
                minimized=true;mode=0;ui.workspace.toolbarUntil=SystemClock.elapsedRealtime()+3000;ui.redrawTools();
            });
            if(ui.playing)ui.btn("固定到游戏",1021,193,369,83,middle,()->{
                ui.releaseDesktopButtons();mode=0;ui.pinSlot=slot;ui.pinned=true;ui.resumeGame();
            });
            if(limited)ui.btn(smooth?"平稳 36 FPS":"优先 60 FPS",48,298,308,83,middle,()->{
                ui.getPreferences(0).edit().putBoolean("smoothDirect",!ui.workspace.smooth).apply();
                ui.workspace.close(true);ui.workspace.reopening=true;
            });
            ui.btn(Language.t("曲率")+"  "+Math.round(curve*360/Math.PI)+"°",372,298,309,83,middle,
                ()->curve=curve<.1f?.32f:curve<.4f?.65f:curve<.8f?1.05f:0);
            for(Workspace w:ui.screens)if(w.visible&&w.minimized)
                ui.btn(Language.t("恢复")+"  "+(w.slot+1),697+(w.slot-1)*324,298,308,83,middle,()->{
                    w.minimized=false;w.toolbarUntil=SystemClock.elapsedRealtime()+3000;ui.redrawTools();
                });
            ui.fitLabel(Language.t("拖动右上角缩放，抓住下方横条移动。"),51,452,1337,28,ui.muted);
        }else if(mode==4){
            String[] commands=window?new String[]{"C","V","X","A","Z","S","F"}:new String[]{"C","V","X","A","Z","S","Tab","F"};
            for(int i=0;i<commands.length;i++){
                String k=commands[i];
                ui.btn("⌘ "+k,44+(i%4)*342,139+i/4*107,324,91,middle,()->key("Cmd"+k));
            }
            ui.fitLabel(Language.t("拼音模式需先在 Mac 选中拼音输入法。"),55,418,1286,30,ui.muted);
        }else if(mode==2){
            String[] rows=symbols?new String[]{"!@#$%^&*()","-_+=[]{}:;","'\"\\/|?~\u0060<>",",."}:new String[]{"1234567890","qwertyuiop","asdfghjkl","zxcvbnm,."};
            for(int j=0;j<4;j++){
                String r=shift?rows[j].toUpperCase(Locale.ROOT):rows[j];
                for(int i=0;i<r.length();i++){
                    String k=r.substring(i,i+1);
                    ui.btn(k,28+i*139,125+j*92,128,82,ui.slate,()->key(ime&&k.matches("[a-z0-9]")?"IME:"+k:k));
                }
            }
            ui.btn("Aa",28,495,130,86,shift?ui.purple:ui.slate,()->shift=!shift);
            ui.btn("#+",168,495,130,86,symbols?ui.purple:ui.slate,()->symbols=!symbols);
            ui.btn("拼音",308,495,167,86,ime?ui.mint:ui.slate,()->ime=!ime);
            ui.btn("⌘",485,495,136,86,ui.slate,()->mode=4);
            ui.btn("空格",631,495,237,86,ui.slate,()->key(ime?"IME: ":" "));
            ui.btn("删除",878,495,250,86,ui.slate,()->key("Delete"));
            ui.btn("回车",1138,495,270,86,ui.mint,()->key("Return"));
            String[] keys={"Esc","Tab","Left","Up","Down","Right"};
            String[] labels={"Esc","Tab","←","↑","↓","→"};
            for(int i=0;i<6;i++){String k=keys[i];ui.btn(labels[i],28+i*231,593,221,84,ui.slate,()->key(k));}
        }
        targets.clear();targets.addAll(ui.hits);ui.hits.clear();
        ui.studio.hot=ui.studio.pressed=null;
        return ui.bitmap;
    }
}
