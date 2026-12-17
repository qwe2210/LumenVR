package studio.lumen.bridge;
import android.app.Activity;
import static studio.lumen.bridge.Language.t;
import android.content.Intent;
import android.os.*;
import android.graphics.*;
import android.util.*;
import android.text.*;
import android.view.WindowManager;
import org.json.*;
import java.util.*;

public final class Lumen extends Activity {
    private native void pulse(int side,float amplitude,float hz,int micros);
    boolean spatial;
    String area="等待追踪",eyeLevel="等待追踪";
    synchronized int posture(){return spatial?menu.posture:0;}
    synchronized void haptic(Link src,byte[] buf){
        if(link==src&&spatial&&playing&&page.equals("launch"))menu.queue(buf,SystemClock.elapsedRealtime());
    }
    void selectPosture(boolean seated){
        menu.select(seated);
        getPreferences(0).edit().putBoolean("seated",seated).apply();
        dirty=true;
        Log.i("Lumen","Posture "+(seated?"seated":"standing"));
    }
    static {System.loadLibrary("openxr_loader");System.loadLibrary("lumen");}
    private native void loop();
    private native void lifecycle(int state);
    Thread render;
    Link link;
    Speakers speakers;
    JSONArray games=new JSONArray();
    int libraryOffset, bitrate, eye=1024, eyeHeight=1024;
    private native void dimensions(int width,int height);
    boolean bareHands;
    String pendingGame;
    final GameMenu menu=new GameMenu();
    final LegalPage legal=new LegalPage();
    boolean mute, hasAudio;
    void quiet(){if(speakers!=null){speakers.end();speakers=null;}}
    synchronized void audio(Link source,byte[] buf){
        if(link!=source||mute)return;
        if(buf[0]==7){if(!workspace.audio||workspace.id.isEmpty())return;}
        else if(!page.equals("launch")||workspace.audio)return;
        if(speakers==null)speakers=new Speakers();
        speakers.submit(buf);
    }
    Direct direct;
    Profile profile;
    boolean editPass,uppercase,symbols,reveal;
    String draftName="",draftSecret="";
    boolean p2p,manual;
    String network="",password="",owner="",identifier="";

    final LinkedHashMap<String,String> hosts=new LinkedHashMap<>();
    final HashMap<String,Long> seen=new HashMap<>();
    Player player;
    boolean online, playing, dirty=true, wifi, enteringIP;
    long start;
    String addr="",pin="",usbTicket="",mac="",game="",note="",page="pair";
    JSONArray profiles;
    final Workspace workspace=new Workspace(this);
    final Monitor monitor=new Monitor();
    int actualHz=72,wanted=72;
    long prepare,retryUntil;
    boolean modern,background;
    final Bitmap bitmap=Bitmap.createBitmap(1440,900,Bitmap.Config.ARGB_8888);
    final Canvas c=new Canvas(bitmap);
    final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG|Paint.FILTER_BITMAP_FLAG);
    final List<Hit> hits=new ArrayList<>();
    final int ink=0xfff1f5ff,muted=0xffa4b8ce,mint=0xff86f1cb,purple=0xffb3a5ff,slate=0xff223548,deep=0xff0f1b2b;
    static class Hit{
        RectF r;Runnable action;
        Hit(RectF r,Runnable a){this.r=r;action=a;}
    }
    protected void onCreate(Bundle b){
        super.onCreate(b);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        Language.english=getPreferences(0).getBoolean("english",Language.english);
        monitor.enabled=getPreferences(0).getBoolean("monitor",false);
        addr=getPreferences(0).getString("addr","");
        menu.select(getPreferences(0).getBoolean("seated",false));
        menu.vibration=getPreferences(0).getBoolean("vibration",true);
        profile=new Profile(this);direct=new Direct(this);handlePairing(getIntent());
        lifecycle(0);render=new Thread(this::loop,"Lumen OpenXR");render.start();
    }
    protected void onNewIntent(Intent intent){super.onNewIntent(intent);handlePairing(intent);}
    synchronized void handlePairing(Intent intent){
        String code=intent.getStringExtra("lumenUSB");
        intent.removeExtra("lumenUSB");
        String lan=intent.getStringExtra("lumenLAN");
        intent.removeExtra("lumenLAN");
        if(online||code==null||!code.matches(lan==null?"[0-9a-f]{64}":"[0-9]{6}"))return;
        if(lan!=null){
            if(!Patterns.IP_ADDRESS.matcher(lan).matches())return;
            try{if(!java.net.InetAddress.getByName(lan).isSiteLocalAddress())return;}
            catch(Exception e){return;}
            addr=lan;
        }
        disconnect();mode(lan==null?0:1);page="pair";
        if(lan==null)usbTicket=code;
        else {manual=true;addr=lan;pin=code;}
        connect();
    }
    protected void onResume(){super.onResume();synchronized(this){background=false;}lifecycle(1);}
    protected void onPause(){synchronized(this){background=true;workspace.close(true);}lifecycle(0);super.onPause();}
    protected void onDestroy(){
        lifecycle(-1);disconnect();direct.shutdown();
        try{render.join(1500);}catch(InterruptedException ignored){}
        super.onDestroy();
    }
    synchronized void init(int id,int desktop){player=new Player(id);workspace.player=new Player(desktop);}
    synchronized void clean(){if(workspace.player!=null){workspace.player.release();workspace.player=null;}if(player!=null){player.release();player=null;}}
    synchronized void disconnect(){
        if(link!=null)link.close();
        menu.reset();quiet();link=null; online=playing=false;if(direct!=null)direct.listen=wifi;pin="";page="pair";note="";dirty=true;
        workspace.reopening=false;workspace.close(false);workspace.access=0;monitor.reset();retryUntil=0;pendingGame=null;
        if(player!=null)player.reset();
    }
    synchronized void waitForMac(Link who){
        if(link==who&&!online){note="正在直连，首次连接请在 Mac 上点「允许连接」";dirty=true;}
    }
    synchronized void offline(Link who,String why){
        if(link!=who)return;
        long now=SystemClock.elapsedRealtime();
        if(modern&&online&&page.equals("launch"))retryUntil=now+14500;
        long deadline=retryUntil;
        disconnect();
        if(now>=deadline){note=why;return;}
        retryUntil=deadline;direct.listen=false;note="连接中断，正在恢复游戏…";
        Link next=new Link(this,who.ip,who.credential,who.local,who.mode);
        link=next;
        new Handler(Looper.getMainLooper()).postDelayed(()->{
            synchronized(Lumen.this){if(link==next&&!next.stopped)next.start();}
        },800);
    }
    public void onRequestPermissionsResult(int code,String[] permissions,int[] result){
        super.onRequestPermissionsResult(code,permissions,result);
        if(code==87 && p2p){
            if(result.length>0&&result[0]==0)direct.start();
            else failed("未授权附近设备，仍可使用普通无线连接");
        }
    }
    synchronized void ready(String name,String secret,String ip){
        if(!p2p)return;
        network=name;password=secret;owner=ip;note="请在 Mac 上加入此网络，再启动直连主机";dirty=true;
    }
    synchronized void failed(String reason){
        if(p2p){note=reason;dirty=true;Log.w("Lumen",reason);}
    }
    void mode(int mode){
        if(link!=null)disconnect();
        if(p2p)direct.stop();
        reveal=false;
        wifi=mode!=0;p2p=mode==2;manual=false;enteringIP=false;
        network=password=owner=addr=identifier=pin="";hosts.clear();seen.clear();
        direct.listen=wifi;dirty=true;note="";
        if(p2p){note="正在建立临时网络…";direct.start();}
    }
    synchronized void found(String name,String ip,boolean group){
        if(!wifi||p2p!=group||online||manual||link!=null)return;
        if(group&&(owner.isEmpty()||!ip.substring(0,ip.lastIndexOf('.')).equals(owner.substring(0,owner.lastIndexOf('.')))))return;
        if(!hosts.containsKey(name)&&hosts.size()>=12)return;
        hosts.put(name,ip);seen.put(name,SystemClock.elapsedRealtime());
        if(identifier.isEmpty()||identifier.equals(name)&&!addr.equals(ip)){
            identifier=name;addr=ip;enteringIP=false;dirty=true;note=p2p?"已发现直连主机，点「进入串流房间」连接":"已发现主机，请输入 Mac 上的 6 位数字";
            Log.i("Lumen","Discovered "+(p2p?"P2P":"LAN")+" host");
        }
    }
    void next(){
        if(manual){manual=false;identifier=addr="";enteringIP=false;hosts.clear();return;}
        ArrayList<String> ids=new ArrayList<>(hosts.keySet());
        int n=ids.indexOf(identifier)+1;
        if(n<ids.size()){identifier=ids.get(n);addr=hosts.get(identifier);}
        else {manual=true;enteringIP=true;identifier=addr="";}
    }
    void connect(){
        if(link!=null){disconnect();return;}
        if(p2p&&owner.isEmpty()){note="请先建立直连网络";return;}
        if(wifi && !Patterns.IP_ADDRESS.matcher(addr).matches()){note="请填写 Mac 的 IPv4 地址";return;}
        if(!wifi&&usbTicket.isEmpty()){note="请在 Mac 上点「连接 Quest 3」或「重试 USB」";return;}
        if(wifi&&!p2p&&pin.length()!=6){note="请输入 6 位配对码";return;}
        if(p2p&&(!addr.startsWith(owner.substring(0,owner.lastIndexOf('.')+1))||addr.equals(owner))){
            note="请选择直连网络中的 Mac";return;
        }
        if(wifi)getPreferences(0).edit().putString("addr",addr).apply();
        int transport=p2p?Handshake.DIRECT:wifi?Handshake.LAN:Handshake.USB;
        note="正在连接…";link=new Link(this,wifi?addr:"127.0.0.1",p2p?"":wifi?pin:usbTicket,p2p?owner:"",transport);link.start();
    }
    void applyProfile(int id){
        JSONObject cfg=profiles==null?null:profiles.optJSONObject(id);
        if(cfg==null)return;
        int w=cfg.optInt("eye"),h=cfg.optInt("eyeHeight");
        if((w==1832&&h==1920)||(w==2064&&h==2208)||((w==1024||w==1280||w==1536||w==1920)&&w==h)){
            eye=w;eyeHeight=h;dimensions(w,h);
        }
        bitrate=cfg.optInt("mbps",64);wanted=cfg.optInt("hz",72);
        if(player!=null){player.eye=eye;player.height=eyeHeight;}
    }
    synchronized int desktopFrame(float[] values,boolean focus){
        if((!focus||background)&&workspace.requested)workspace.close(true);
        return workspace.frame(values);
    }
    synchronized Bitmap desktopPanel(float x,float y,int button,float wheel,int u,int v,boolean tap){
        workspace.ray(x,y,button,wheel);
        return workspace.panel(u,v,tap);
    }
    synchronized Bitmap performance(boolean force){return monitor.draw(this,actualHz,force);}
    synchronized boolean showMonitor(){return monitor.enabled&&playing&&!workspace.visible&&!menu.drawing();}
    synchronized int refresh(int actual){actualHz=actual;return page.equals("launch")?wanted:72;}
    public synchronized boolean dispatchGenericMotionEvent(android.view.MotionEvent e){return workspace.mouse(e)||super.dispatchGenericMotionEvent(e);}
    public synchronized boolean dispatchTouchEvent(android.view.MotionEvent e){return workspace.mouse(e)||super.dispatchTouchEvent(e);}
    void play(String id){
        workspace.close(true);monitor.reset();menu.reset();menu.select(menu.seated());game="OpenXR";
        try{applyProfile(Integer.parseInt(id));}catch(NumberFormatException ignored){}
        prepare=SystemClock.elapsedRealtime();
        try{game=games.optString(Integer.parseInt(id),"OpenXR");}catch(NumberFormatException ignored){}
        page="launch";pendingGame=id;start=0;dirty=true;}
    void home(){workspace.close(true);menu.reset();pendingGame=null;quiet();if(page.equals("launch")||playing)link.request("stop");playing=false;page="home";note="";player.reset();dirty=true;}
    synchronized void message(Link who,JSONObject m)throws Exception{
        if(link!=who)return;
        String op=m.getString("op");
        if(op.equals("pong"))return;
        if(op.equals("quality")){monitor.reply(m);return;}
        Log.i("Lumen","Host: "+op);
        dirty=true;note="";
        switch(op){
            case "home":
                spatial=m.optInt("tracking",1)>=2;
                eye=m.optInt("eye",1024);
                eyeHeight=m.optInt("eyeHeight",eye);
                if(!((eye==1832&&eyeHeight==1920)||(eye==2064&&eyeHeight==2208)||
                     ((eye==1024||eye==1280||eye==1536||eye==1920)&&eye==eyeHeight))){
                    eye=eyeHeight=1024;
                }
                dimensions(eye,eyeHeight);
                Log.i("Lumen","Stream target per eye "+eye+"x"+eyeHeight);
                mac=m.getString("name");modern=m.optBoolean("desktop");profiles=m.optJSONArray("profiles");retryUntil=0;games=m.optJSONArray("games");if(games==null)games=new JSONArray();libraryOffset=0;bitrate=m.optInt("mbps",38);hasAudio=m.optBoolean("sound");
                online=true;direct.listen=false;page="home";pin="";
                link.request("profile","name",profile.name);
                if(m.has("resume")){
                    play(String.valueOf(m.getInt("resume")));pendingGame=null;start=SystemClock.elapsedRealtime();
                    Log.i("Lumen","Resumed game");
                }
                break;
            case "configure":
                String error=profile.save(m.getString("name"),m.getString("secret"));
                note=error.isEmpty()?"直连设置已保存，下次启动直连时使用":error;
                link.request("saved","name",profile.name,"error",error);break;
            case "launch":
                if(online&&!playing&&!page.equals("launch"))play(m.getString("game"));break;
            case "leave": if(online&&page.equals("launch"))home();break;
            case "grant":
                workspace.access=m.optInt("access");
                if(workspace.access==0)workspace.close(false);
                break;
            case "desktopReady":if(background)workspace.close(true);else workspace.ready(m);break;
            case "desktopClosed":
                if(workspace.reopening){workspace.reopening=false;if(!background)workspace.open();break;}
                workspace.close(false);
                if(m.optBoolean("denied"))note="请先在 Mac 上开启桌面共享";
                if(m.optBoolean("error"))note="未收到桌面画面，请检查 Mac 权限和画质";
                break;
            case "ended":workspace.close(true);quiet();menu.reset();
                if(playing||page.equals("launch")){note=playing?"已返回房间":"未收到双眼画面，请检查游戏兼容性";playing=false;page="home";player.reset();}
                break;
            case "error": workspace.close(true);if(page.equals("launch")){menu.reset();quiet();playing=false;page="home";player.reset();}note=m.getString("text");break;
        }
    }
    synchronized void video(Link who,byte[] buf){
        if(link!=who||player==null||!page.equals("launch"))return;
        try{player.decode(buf);}catch(Exception e){Log.e("Lumen","Decoder",e);home();note="视频解码失败";}
    }
    // Called on the GL thread. The texture and the pose metadata are latched together.
    synchronized byte[] tick(byte[] input,boolean toggle,boolean back,float[] matrix){
        if(workspace.requested&&(toggle||back)){workspace.close(true);toggle=back=false;}
        if(!online||!page.equals("launch")||player==null)return null;
        boolean consumed=menu.navigate(toggle,back);
        if(consumed){
            dirty=true;
            Log.i("Lumen","Game menu "+(menu.open?"open":"closed"));
        }
        menu.advance(SystemClock.elapsedRealtime());
        if(menu.ending&&!menu.drawing()){home();return null;}
        // Wait for a real XR frame before starting the game and its first-frame timer.
        if(pendingGame!=null){
            if(wanted!=actualHz && SystemClock.elapsedRealtime()-prepare<900)return null;
            player.eye=eye;player.height=eyeHeight;
            link.request("play","game",pendingGame,"v",17,"hz",actualHz);
            pendingGame=null;start=SystemClock.elapsedRealtime();
        }
        if(!playing && SystemClock.elapsedRealtime()-start>18000){home();return null;}
        if(modern&&playing)monitor.sample(this,actualHz);
        input[0]=2;
        if(!playing) Arrays.fill(input,89,241,(byte)0);
        else menu.filter(input,consumed||workspace.requested);
        if(spatial){
            long now=SystemClock.elapsedRealtime();
            for(int i=0;i<2;i++){
                java.nio.ByteBuffer p=menu.take(i,now);
                if(p!=null)pulse(i,p.getFloat(5),p.getFloat(9),p.getInt(13));
            }
            if(menu.open&&now>=menu.nextPaint){
                java.nio.ByteBuffer s=java.nio.ByteBuffer.wrap(input).order(java.nio.ByteOrder.LITTLE_ENDIAN);
                int flags=s.getInt(421);
                area=(flags&4)!=0?String.format(Locale.ROOT,t("活动区域 %.2f × %.2f 米"),s.getFloat(409),s.getFloat(413)):"活动区域尺寸不可用";
                float h=(s.getFloat(21)+s.getFloat(65))*.5f-s.getFloat(417);
                eyeLevel=(flags&1)!=0?String.format(Locale.ROOT,t("实际眼高 %.2f 米"),h):"地面高度不可用";
            }
        }
        link.post(spatial?input.clone():Arrays.copyOf(input,241));
        try{
            byte[] updated=player.update(matrix);
            if(updated!=null&&!playing){Log.i("Lumen","Stereo visible");playing=true;dirty=true;}
            if(playing)menu.visible(SystemClock.elapsedRealtime(),player.displayed);
            if(updated!=null)return updated;
        }catch(Exception e){Log.e("Lumen","Surface",e);home();}
        return playing?new byte[0]:null;
    }
    void box(int x,int y,int w,int h,int radius,int color){
        paint.setColor(color);paint.setStyle(Paint.Style.FILL);c.drawRoundRect(x,y,x+w,y+h,radius,radius,paint);
    }
    void label(String s,int x,int y,int size,int color,boolean bold){
        s=t(s);paint.setColor(color);paint.setTextSize(size);paint.setTypeface(bold?Typeface.DEFAULT_BOLD:Typeface.DEFAULT);
        paint.setTextAlign(Paint.Align.LEFT);c.drawText(s,x,y,paint);
    }
    String fit(String s,int max){return s.length()>max?s.substring(0,max-1)+"…":s;}
    void btn(String s,int x,int y,int w,int h,int color,Runnable a){
        s=t(s);box(x,y,w,h,22,color);
        paint.setTypeface(Typeface.DEFAULT_BOLD);paint.setTextSize(34);
        int size=(int)Math.min(34,(w-26)*34/Math.max(1,paint.measureText(s)));
        paint.setTextSize(size);
        label(s,(int)(x+(w-paint.measureText(s))/2),y+h/2+size/3,size,color==mint||color==purple?deep:ink,true);
        hits.add(new Hit(new RectF(x,y,x+w,y+h),a));
    }
    void heading(String s){label(s,76,178,56,ink,true);}
    String digits(String s){StringBuilder a=new StringBuilder();for(int i=0;i<s.length();i++){if(i>0&&i%3==0)a.append(' ');a.append(s.charAt(i));}return a.toString();}
    void edit(){
        if(link!=null)return;
        page="settings";draftName=profile.name;draftSecret=profile.pass;
        editPass=false;uppercase=false;symbols=false;reveal=false;dirty=true;
    }
    void cancelEdit(){
        draftName=draftSecret="";page="pair";note="";reveal=false;dirty=true;
    }
    void saveProfile(){
        if(!p2p)return;
        String error=profile.save(draftName,draftSecret);
        if(!error.isEmpty()){note=error;return;}
        cancelEdit();network=password=owner=addr=identifier=pin="";
        manual=false;enteringIP=false;hosts.clear();seen.clear();
        note="设置已保存，正在重启直连网络…";direct.restart();
    }
    void key(String k){
        String s=editPass?draftSecret:draftName;
        if(k.equals("删除")){if(!s.isEmpty())s=s.substring(0,s.offsetByCodePoints(s.length(),-1));}
        else if(k.equals("清空"))s="";
        else {
            s+=k;
            if(editPass?s.length()>63:s.getBytes(java.nio.charset.StandardCharsets.UTF_8).length>22){
                note=editPass?"密码最长 63 个字符":"名称最长 22 个 UTF-8 字节";return;
            }
        }
        if(editPass)draftSecret=s;else draftName=s;
    }
    void field(String value,int y,boolean active){
        box(75,y,1068,88,18,active?0xff304862:slate);
        box(77,y+14,6,60,3,active?mint:slate);
        paint.setTextSize(30);paint.setTypeface(Typeface.DEFAULT_BOLD);
        int size=(int)Math.min(30,1020*30/Math.max(1,paint.measureText(value)));
        label(value,102,y+55,size,ink,true);
        hits.add(new Hit(new RectF(75,y,1143,y+88),()->editPass=y>210));
    }
    void settings(){
        label("直连网络设置",75,145,42,ink,true);
        label("保存在这台 Quest 上",512,143,28,muted,false);
        field(Profile.prefix+draftName,172,!editPass);
        field(reveal?draftSecret:"•".repeat(draftSecret.length()),274,editPass);
        btn("取消",1160,172,204,88,slate,this::cancelEdit);
        btn(reveal?"隐藏密码":"显示密码",1160,274,204,88,slate,()->reveal=!reveal);
        String[] rows=symbols?new String[]{"!@#$%^&*()","-_+=[]{}:;",".,?/~|<>"}:new String[]{"qwertyuiop","asdfghjkl","zxcvbnm-_."};
        for(int j=0;j<4;j++){
            String row=j==0?"1234567890":rows[j-1];if(uppercase)row=row.toUpperCase(Locale.ROOT);
            for(int i=0;i<row.length();i++){
                String k=row.substring(i,i+1);
                btn(k,76+(10-row.length())*65+i*130,380+j*87,117,77,slate,()->key(k));
            }
        }
        btn("Aa",76,733,121,87,uppercase?purple:slate,()->uppercase=!uppercase);
        btn(symbols?"字母":"符号",209,733,136,87,slate,()->symbols=!symbols);
        btn("空格",357,733,146,87,slate,()->key(" "));
        btn("删除",515,733,146,87,slate,()->key("删除"));
        btn("清空",673,733,146,87,slate,()->key("清空"));
        btn("保存并重启直连",835,733,528,87,mint,this::saveProfile);
        if(note.isEmpty())note="名称前缀由系统要求保留    ·    密码支持 8–63 个英文字符、数字或符号";
    }
    void pairing(){
        label("连接你的 Mac",76,158,51,ink,true);
        btn("USB",76,193,160,79,!wifi?mint:slate,()->mode(0));
        btn("无线局域网",248,193,231,79,wifi&&!p2p?mint:slate,()->mode(1));
        btn("无线直连",491,193,211,79,p2p?mint:slate,()->mode(2));
        if(!wifi){
            box(76,324,1288,470,34,0xff1a2c41);
            label("USB    /    LINK",128,405,30,mint,true);
            label(link!=null?"正在连接 Mac…":"用数据线连接 Mac",128,485,50,ink,true);
            label("在 Mac 上点「连接 Quest 3」，头显会自动进入串流房间。",128,560,33,ink,false);
            label("首次连接时，请在头显中允许这台 Mac 进行 USB 调试。",128,618,30,muted,false);
            if(link!=null||!usbTicket.isEmpty())btn(link==null?"重新连接":"取消连接",128,662,378,92,mint,this::connect);
            return;
        }
        if(p2p){
            String full=network.isEmpty()?Profile.prefix+profile.name:network;
            paint.setTextSize(30);paint.setTypeface(Typeface.DEFAULT_BOLD);
            int size=(int)Math.min(30,430*30/Math.max(1,paint.measureText(full)));
            label(full,76,320,size,ink,true);
            label(t("密码    ")+(password.isEmpty()?"等待建立网络":fit(password,19)),76,366,28,mint,true);
            btn("设置",534,289,168,89,slate,this::edit);
        }else label("选择同一局域网中的 Mac",76,351,30,muted,false);
        String hint=manual?(addr.isEmpty()?"输入 Mac 的 IPv4":addr):(identifier.isEmpty()?"搜索主机…":"Lumen   "+identifier);
        btn(hint,76,395,428,97,enteringIP?purple:slate,()->{if(manual)enteringIP=true;});
        btn(manual?"自动":hosts.size()>1?"切换":"手动",518,395,184,97,slate,this::next);
        if(p2p){
            label(t("无线直连")+(direct.frequency>0?"   ·   "+direct.frequency+" MHz":""),76,560,33,ink,true);
            label("Mac 加入上方网络后，启动直连主机。",76,624,30,muted,false);
        }else{
            label("局域网配对码",76,551,30,muted,false);
            btn(pin.isEmpty()?"输入 6 位数字":digits(pin),76,570,626,98,!enteringIP?purple:slate,()->enteringIP=false);
        }
        btn(link==null?"进入串流房间   →":"取消连接",76,698,626,100,mint,this::connect);
        if(p2p&&!manual){
            box(765,193,600,605,32,0xff1a2c41);
            label("WI-FI    /    DIRECT",816,276,29,mint,true);
            label("直接进入房间",816,369,46,ink,true);
            label("01    在 Mac 上加入左侧网络",816,466,30,ink,false);
            label("02    点击「启动直连主机」",816,532,30,ink,false);
            label("03    在这里选择 Mac 并连接",816,598,30,ink,false);
            label("首次直连请在 Mac 上允许连接。",816,713,29,muted,false);
            return;
        }
        String[] keys={"1","2","3","4","5","6","7","8","9",enteringIP?".":"清空","0","删除"};
        for(int i=0;i<12;i++){
            String k=keys[i];
            btn(k,792+i%3*193,206+i/3*155,176,137,slate,()->{
                if(link!=null)return;
                String v=enteringIP?addr:pin;
                if(k.equals("删除"))v=v.substring(0,Math.max(0,v.length()-1));
                else if(k.equals("清空"))v="";
                else if(v.length()<(enteringIP?15:6))v+=k;
                if(enteringIP)addr=v;else pin=v;
            });
        }
    }
    void card(int x,String caption,String title,String desc,int color,String action,Runnable onClick){
        box(x,258,622,390,36,0xff1a2c41);
        box(x+44,305,54,10,5,color);
        label(caption,x+44,375,28,color,true);label(title,x+44,448,48,ink,true);
        label(desc,x+44,507,30,muted,false);
        btn(action,x+40,540,542,80,color,onClick);
    }
    void dashboard(){
        heading("串流中心");label(fit(mac,24)+"   /   "+(p2p?"Wi-Fi Direct":wifi?"Wi-Fi":"USB"),371,174,31,muted,false);
        card(76,"OPENXR     /     "+games.length()+"   APPS","游戏库",t("单眼 ") +eye+" × "+eyeHeight+"    ·    "+bitrate+" Mbps",mint,"浏览游戏",()->page="library");
        card(742,"MAC    /    DESKTOP","Mac 桌面",workspace.access==0?"在 Mac 上开启共享":workspace.access==1?"仅查看":"允许控制",purple,"打开桌面",workspace::open);
        btn(mute?"取消静音":"静音",76,698,270,98,slate,this::toggleSound);
        label(hasAudio?"PCM   /   48 kHz   ·   立体声":"音频未启用",390,758,31,muted,false);
        btn("断开连接",1060,698,304,98,slate,()->{disconnect();mode(0);});
    }
    void library(){
        heading("游戏库");btn("返回房间",1100,110,264,88,slate,this::home);
        if(games.length()==0)label("在 Mac 上添加 VR 应用后重新连接",76,340,36,muted,false);
        for(int i=libraryOffset;i<Math.min(libraryOffset+4,games.length());i++){
            int y=232+(i-libraryOffset)*115;final String id=String.valueOf(i);
            box(76,y,1288,101,21,slate);
            label(fit(games.optString(i),23),111,y+64,38,ink,true);
            btn("开始串流",1066,y+9,284,83,mint,()->play(id));
        }
        if(libraryOffset>0)btn("上一页",76,724,284,80,slate,()->libraryOffset-=4);
        if(libraryOffset+4<games.length())btn("下一页",1080,724,284,80,slate,()->libraryOffset+=4);
    }
    // Negative opacity also fades the video to black on confirmed exit.
    synchronized float menuOpacity(){
        if(!page.equals("launch"))return 0;
        return menu.ending?-menu.opacity():menu.opacity();
    }
    void resumeGame(){menu.resume();dirty=true;Log.i("Lumen","Game menu resumed");}
    void endGame(){
        if(menu.askToEnd()){
            Log.i("Lumen","Game menu confirmed end");
        }else Log.i("Lumen","Game menu confirm");
        dirty=true;
    }
    void toggleSound(){mute=!mute;quiet();dirty=true;}
    void fitLabel(String title,int x,int y,int width,int size,int color){
        paint.setTextSize(size);paint.setTypeface(Typeface.DEFAULT_BOLD);
        int n=paint.breakText(title,true,width,null);
        if(n<title.length()){
            n=paint.breakText(title,true,width-paint.measureText("…"),null);
            if(n>0&&Character.isHighSurrogate(title.charAt(n-1)))n--;
            title=title.substring(0,n)+"…";
        }
        label(title,x,y,size,color,true);
    }
    void metric(int x,String name,String value,int color){
        box(x,267,416,147,24,0xff1a2c41);
        label(name,x+30,318,27,muted,false);
        fitLabel(value,x+30,379,365,40,color);
    }
    void settingsPage(boolean show){
        if(menu.showSettings(show)){
            dirty=true;
            Log.i("Lumen",show?"Game menu settings":"Game menu main");
        }
    }
    void gear(){
        // Draw the icon as geometry for consistent rendering on Quest fonts.
        int x=1316,y=81;
        box(x-48,y-48,96,96,26,slate);
        paint.setColor(ink);
        c.save();c.translate(x,y);
        for(int i=0;i<8;i++){
            c.drawRoundRect(-5,-28,5,-18,2,2,paint);
            c.rotate(45);
        }
        c.drawCircle(0,0,22,paint);
        paint.setColor(slate);c.drawCircle(0,0,11,paint);
        c.restore();
        hits.add(new Hit(new RectF(x-62,y-62,x+62,y+62),()->settingsPage(true)));
    }
    void vibration(){
        menu.vibration=!menu.vibration;
        getPreferences(0).edit().putBoolean("vibration",menu.vibration).apply();
        dirty=true;
        Log.i("Lumen","Feedback "+(menu.vibration?"enabled":"disabled"));
    }
    void switchRow(int y,String title,String detail,boolean on,Runnable action){
        // Keep the visual switch small. The entire row accepts a ray or pinch.
        label(title,116,y-3,36,ink,true);
        label(detail,116,y+44,27,muted,false);
        int x=1222;
        box(x,y-27,100,54,27,on?mint:0xff506379);
        paint.setColor(on?deep:ink);
        c.drawCircle(x+(on?73:27),y,21,paint);
        hits.add(new Hit(new RectF(76,y-76,1364,y+76),action));
    }
    void gameSettings(){
        label("L U M E N    /    游戏设置",158,89,32,mint,true);
        btn("返回菜单",1100,35,264,94,slate,()->settingsPage(false));
        boolean seated=menu.seated();
        box(76,166,1288,320,30,0xff192b3f);
        switchRow(246,"坐姿模式",seated?"已开启，游戏视角按坐高补偿":"当前为站姿，坐好后再打开此项",seated,()->selectPosture(!menu.seated()));
        box(116,325,1206,2,1,0xff30475c);
        switchRow(406,"手柄震动","在支持的游戏中接收左右手柄的震动反馈",menu.vibration,this::vibration);

        btn(monitor.enabled?"关闭性能面板":"显示性能面板",76,502,480,76,monitor.enabled?mint:slate,()->{
            monitor.enabled=!monitor.enabled;
            getPreferences(0).edit().putBoolean("monitor",monitor.enabled).apply();
        });
        box(76,586,1288,191,30,0xff192b3f);
        label(eyeLevel,116,661,34,ink,true);
        label(area,116,725,30,muted,false);
        if(seated)btn("重新校准坐高",986,635,336,94,slate,()->selectPosture(true));
        label(bareHands?"食指捏合选择    ·    中指长捏关闭菜单":"B 返回游戏菜单    ·    左手菜单键继续游戏",76,855,27,muted,false);
    }
    Bitmap gamePanel(int x,int y,boolean click,boolean changed){
        long now=SystemClock.elapsedRealtime();
        if(click&&!dirty){
            for(Hit hit:hits)if(hit.r.contains(x,y)){
                hit.action.run();dirty=true;break;
            }
        }
        if(!menu.open)return null;
        if(!dirty&&!changed&&now<menu.nextPaint)return null;
        dirty=false;menu.nextPaint=now+1000;hits.clear();bitmap.eraseColor(Color.TRANSPARENT);
        box(0,0,1440,900,56,0xff527083);box(3,3,1434,894,54,deep);
        box(75,64,15,34,7,mint);box(98,52,15,46,7,mint);box(121,71,15,27,7,mint);
        if(menu.settings){gameSettings();return bitmap;}
        label("L U M E N    /    游戏菜单",158,89,32,mint,true);
        String mode=p2p?"Wi-Fi Direct":wifi?"Wi-Fi":"USB";
        String status=mode+(playing?t("   ·   串流中"):t("   ·   正在启动"));
        paint.setTypeface(Typeface.DEFAULT_BOLD);paint.setTextSize(30);
        boolean withSettings=spatial&&!menu.confirm;
        label(status,(withSettings?1220:1364)-(int)paint.measureText(status),89,30,mint,true);
        if(withSettings)gear();
        fitLabel(game,76,205,1288,66,ink);
        long seconds=menu.visibleSince<0?0:Math.max(0,now-menu.visibleSince)/1000;
        String elapsed=String.format(Locale.ROOT,"%02d:%02d:%02d",seconds/3600,seconds/60%60,seconds%60);
        metric(76,"本次游玩",elapsed,ink);
        metric(512,"每眼串流分辨率",eye+" × "+eyeHeight,ink);
        metric(948,"接收画面帧率",menu.fps<0?"—":menu.fps+" FPS",mint);
        if(menu.confirm){
            label("结束游戏并返回串流房间？",76,517,46,ink,true);
            label("未保存的进度可能会丢失。Mac 和头显将保持连接。",76,586,32,muted,false);
            btn("取消",76,667,624,126,slate,()->{menu.confirm=false;Log.i("Lumen","Game menu cancelled");});
            btn("确认结束",740,667,624,126,0xff9f394b,this::endGame);
            label("取消会返回游戏菜单",76,858,27,muted,false);
        }else{
            fitLabel(mac+"    /    "+(playing?player.label():"OpenXR")+t("    ·    目标码率 ")+bitrate+" Mbps",76,491,1288,30,muted);
            fitLabel(t(note.isEmpty()?"打开菜单不会自动暂停游戏。":note),76,582,850,30,ink);
            btn("Mac 桌面",947,522,416,92,purple,workspace::open);
            btn("继续游戏",76,653,486,130,mint,this::resumeGame);
            btn(mute?"取消静音":"静音",586,653,340,130,slate,this::toggleSound);
            btn("结束游戏",950,653,414,130,0xff763345,this::endGame);
            label(bareHands?"食指捏合选择    ·    中指长捏关闭菜单":"扳机选择    ·    左手菜单键或 B 关闭菜单",76,854,27,muted,false);
        }
        return bitmap;
    }
    synchronized Bitmap panel(int x,int y,boolean click,boolean back,boolean hands){
        boolean changed=hands!=bareHands;bareHands=hands;
        if(page.equals("launch")&&menu.drawing()){
            if(!menu.open)return null;
            return gamePanel(x,y,click&&menu.acceptsClick(),changed);
        }
        if(!online&&link==null&&wifi&&!manual){
            long now=SystemClock.elapsedRealtime();
            hosts.keySet().removeIf(k->now-seen.get(k)>6500);
            seen.keySet().retainAll(hosts.keySet());
            if(!identifier.isEmpty()&&!hosts.containsKey(identifier)){identifier=addr="";note="";dirty=true;}
        }
        if(back&&page.equals("licenses")){legal.back(this);back=false;dirty=true;}
        if(back&&page.equals("settings")){cancelEdit();dirty=true;}
        if(back&&online&&!page.equals("home")&&!page.equals("launch")){
            home();dirty=true;
        }
        if(click&&!dirty){
            for(Hit hit:hits)if(hit.r.contains(x,y)){note="";hit.action.run();dirty=true;break;}
        }
        if(!dirty&&!changed)return null;
        dirty=false;hits.clear();bitmap.eraseColor(Color.TRANSPARENT);
        box(0,0,1440,900,56,0xff54647b);box(3,3,1434,894,54,deep);
        label("L U M E N    /    V R",76,81,31,mint,true);
        label(online?"●   已连接":"○   尚未配对",1140,80,30,online?mint:muted,true);
        if(page.equals("pair")||page.equals("home"))btn(Language.english?"简体中文":"English",516,25,278,73,slate,()->{
            Language.english=!Language.english;
            getPreferences(0).edit().putBoolean("english",Language.english).apply();note="";
        });
        if(page.equals("pair")||page.equals("home"))btn("开源许可",813,25,253,73,slate,()->legal.open(this));
        switch(page){
          case "licenses":legal.draw(this);break;
          case "pair":pairing();break;
          case "settings":settings();break;
          case "home":dashboard();break;
          case "library":library();break;
          case "launch":heading("正在等待 Mac 的双眼画面…");label("按左手柄菜单键打开游戏菜单，或用拇指和中指长捏",76,360,30,muted,false);btn("取消启动",76,465,410,110,mint,this::home);break;
        }
        String hint=bareHands?"食指捏合选择    ·    中指捏合松开返回    ·    中指长捏重置面板":"扳机选择    ·    长按 B 键重置面板    ·    放下手柄可用手势";
        if(page.equals("launch"))hint="游戏开始后，按左手柄菜单键可选择结束游戏";
        label(note.isEmpty()?hint:note,78,868,27,note.isEmpty()?muted:0xffffce86,false);
        return bitmap;
    }
}
