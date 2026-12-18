// SPDX-License-Identifier: Apache-2.0
package studio.lumen.bridge;
import android.content.SharedPreferences;
import android.graphics.*;
import android.media.*;
import android.os.SystemClock;
import android.util.Base64;
import org.json.*;
import java.util.*;
import static studio.lumen.bridge.Language.t;

/** Locally rendered spatial surfaces. Hit rectangles live in the same 1440 × 900 canvas. */
final class Studio {
    final Lumen ui;
    final Canvas c;
    final Paint p;
    final SharedPreferences prefs;
    final Bitmap logo,coast;
    final int glass=0xe91a2333,ghost=0x16ffffff,ring=0x40f2fcff;
    final String[] rooms={"暮光山居","现代公寓","极简空间","混合现实"};
    final HashMap<Integer,Bitmap> art=new HashMap<>();
    final ArrayList<Integer> order=new ArrayList<>();
    final ArrayList<String> ids=new ArrayList<>();
    final HashSet<Integer> favorites=new HashSet<>();
    int room,active=-1;
    boolean reality,sounds,recenter,clicked,walking;
    RectF hot,pressed;
    String last="";
    long until,changed,paintAt;
    ToneGenerator tone;
    int speed,turn;
    final int[] levels={0,0,0,0,0};
    int image(){
        int v=0;
        for(int i=0;i<5;i++)v|=((levels[i]+4)&15)<<(4*i);
        return v|(ui.voice.sending?1<<20:0)|(ui.voice.ptt&&!ui.voice.held?1<<21:0);
    }
    void motion(){
        surface(122,40,1196,815,55);
        ui.label("移动与设备",189,150,46,ui.ink,true);
        ui.btn("返回",1010,84,245,88,ghost,()->ui.page="preferences");
        ui.label("移动速度",190,221,30,ui.muted,true);
        for(int i=0;i<3;i++){
            int k=i;
            ui.btn(new String[]{"1.0 m/s","1.7 m/s","2.4 m/s"}[i],190+360*i,249,343,85,speed==i?ui.mint:ghost,()->{
                speed=k;prefs.edit().putInt("speed19",k).apply();
            });
        }
        ui.label("转向角度",190,399,30,ui.muted,true);
        for(int i=0;i<4;i++){
            int k=i;
            ui.btn(new String[]{"15°","30°","45°","连续"}[i],190+270*i,423,252,85,turn==i?ui.mint:ghost,()->{
                turn=k;prefs.edit().putInt("turn19",k).apply();
            });
        }
        ui.label("已记住的 Mac",190,568,30,ui.muted,true);
        List<String> keys=new ArrayList<>();
        for(String key:ui.profile.prefs.getAll().keySet())if(key.startsWith("host."))keys.add(key.substring(5));
        Collections.sort(keys);
        if(!keys.isEmpty()){
            hostIndex=Math.floorMod(hostIndex,keys.size());
            String ip=keys.get(hostIndex);
            ui.fitLabel(ui.profile.prefs.getString("host."+ip,"Mac")+"  ·  "+ip,190,667,590,31,ui.ink);
            ui.btn("切换",810,606,202,87,ghost,()->hostIndex++);
            ui.btn("忘记",1030,606,217,87,ghost,()->ui.profile.forget(ip));
        }else ui.label("暂无已记住的设备",190,661,30,ui.muted,false);
        ui.fitLabel(t("在 Mac 连接设置中授权免码重连。"),190,780,1050,29,ui.muted);
    }
    int hostIndex;
    void tune(){
        Voice v=ui.voice;
        ui.label("画面与语音",84,101,43,ui.ink,true);
        ui.btn("重置",803,40,220,82,ghost,()->{
            Arrays.fill(levels,0);for(int i=0;i<5;i++)prefs.edit().remove("level"+i).apply();
        });
        ui.btn("返回",1050,40,276,82,ghost,()->ui.tuning=false);
        for(int i=0;i<6;i++){
            int k=i,x=79+i%2*655,y=155+i/2*115;
            ui.label(new String[]{"亮度","对比度","饱和度","Gamma","锐化","码率上限"}[i],x,y+55,29,ui.ink,true);
            ui.label(i==5?ui.bitrate+" M":String.valueOf(levels[i]),x+224,y+55,29,ui.mint,true);
            for(int j=0;j<2;j++){
                int delta=j*2-1;
                ui.btn(j==0?"−":"+",x+352+j*123,y,112,83,ghost,()->{
                    if(k<5){
                        levels[k]=Math.max(k==4?0:-4,Math.min(4,levels[k]+delta));
                        prefs.edit().putInt("level"+k,levels[k]).apply();
                    }else if(ui.link.modern){
                        ui.bitrate=Math.max(12,Math.min(ui.maxRate,ui.bitrate+4*delta));
                        ui.link.request("liveRate","value",ui.bitrate);
                    }
                });
            }
        }
        ui.label("麦克风增益",79,558,30,ui.ink,true);
        ui.label(Math.round(v.gain*100)+"%",303,558,30,ui.mint,true);
        ui.btn("−",431,505,112,82,ghost,()->v.gain=Math.max(.25f,v.gain-.25f));
        ui.btn("+",554,505,112,82,ghost,()->v.gain=Math.min(2,v.gain+.25f));
        ui.btn(v.sending?"关闭麦克风":"麦克风",734,505,581,82,v.sending?0xff963645:ghost,v::toggle);
        option(613,"按住左手 Y 说话",v.ptt,()->{v.ptt=!v.ptt;v.held=false;});
        option(722,"系统降噪（下次开启生效）",v.noise,()->v.noise=!v.noise);
        if(!ui.note.isEmpty())ui.fitLabel(t(ui.note),123,865,1190,25,ui.mint);
    }
    Studio(Lumen ui){
        this.ui=ui;c=ui.c;p=ui.paint;prefs=ui.getPreferences(0);
        room=Math.max(0,Math.min(3,prefs.getInt("room",0)));
        speed=prefs.getInt("speed19",1);turn=prefs.getInt("turn19",1);
        for(int i=0;i<5;i++)levels[i]=prefs.getInt("level"+i,0);
        sounds=prefs.getBoolean("uiSound",true);
        walking=prefs.getBoolean("walking",true);
        logo=asset("brand.png");coast=asset("coast.png");
    }
    Bitmap asset(String path){
        try(java.io.InputStream stream=ui.getAssets().open(path)){
            BitmapFactory.Options opts=new BitmapFactory.Options();opts.inPreferredConfig=Bitmap.Config.ARGB_8888;
            return BitmapFactory.decodeStream(stream,null,opts);
        }catch(Exception e){return null;}
    }
    void library(JSONArray cards){
        order.clear();art.clear();ids.clear();favorites.clear();active=-1;
        for(int i=0;i<ui.games.length();i++){
            JSONObject card=cards==null?null:cards.optJSONObject(i);
            String key=card==null?"":card.optString("id","");
            if(!key.matches("[a-f0-9]{24}"))key=Integer.toHexString((ui.mac+"/"+ui.games.optString(i)+"/"+i).hashCode());
            ids.add(key);order.add(i);
            if(prefs.getBoolean("star."+key,card!=null&&card.optBoolean("favorite")))favorites.add(i);
            if(card==null||i>=64)continue;
            String img=card.optString("jpeg","");
            if(img.isEmpty()||img.length()>86000)continue;
            try{
                byte[] raw=Base64.decode(img,Base64.NO_WRAP);
                BitmapFactory.Options opt=new BitmapFactory.Options();opt.inJustDecodeBounds=true;
                BitmapFactory.decodeByteArray(raw,0,raw.length,opt);
                if(opt.outWidth!=192||opt.outHeight!=192||!"image/jpeg".equals(opt.outMimeType))continue;
                opt.inJustDecodeBounds=false;
                Bitmap icon=BitmapFactory.decodeByteArray(raw,0,raw.length,opt);
                if(icon!=null)art.put(i,icon);
            }catch(IllegalArgumentException ignored){}
        }
        sort();
    }
    void sort(){
        order.sort((a,b)->{
            int cmp=Boolean.compare(favorites.contains(b),favorites.contains(a));
            if(cmp==0)cmp=Long.compare(prefs.getLong("played."+ids.get(b),0),prefs.getLong("played."+ids.get(a),0));
            return cmp==0?Integer.compare(a,b):cmp;
        });
    }
    void played(){
        if(active>=0&&active<ids.size()){
            prefs.edit().putLong("played."+ids.get(active),System.currentTimeMillis()).apply();sort();
        }
    }
    String subtitle(int i){
        if(favorites.contains(i))return "已收藏";
        long stamp=prefs.getLong("played."+ids.get(i),0);
        if(stamp<=0)return "启动串流";
        return t("上次运行")+"   "+new java.text.SimpleDateFormat("MM/dd  HH:mm",Locale.ROOT).format(new Date(stamp));
    }
    void stroke(RectF r,float radius,int color,float width){
        p.setColor(color);p.setStrokeWidth(width);p.setStyle(Paint.Style.STROKE);
        c.drawRoundRect(r,radius,radius,p);p.setStyle(Paint.Style.FILL);
    }
    void surface(int x,int y,int w,int h,int radius){
        RectF r=new RectF(x,y,x+w,y+h);
        p.setColor(Color.WHITE);
        p.setShader(new LinearGradient(x,y,x+w,y+h,new int[]{0xf230394c,glass,0xf0101a28},null,Shader.TileMode.CLAMP));
        c.drawRoundRect(r,radius,radius,p);p.setShader(null);stroke(r,radius,ring,2);
    }
    void picture(Bitmap img,int x,int y,int w,int h,int r){
        if(img==null)return;
        RectF bounds=new RectF(x,y,x+w,y+h);
        Path path=new Path();path.addRoundRect(bounds,r,r,Path.Direction.CW);
        c.save();c.clipPath(path);p.setColor(Color.WHITE);c.drawBitmap(img,null,bounds,p);c.restore();
    }
    void logo(int x,int y){
        picture(logo,x-8,y-6,76,76,14);ui.label("Lumen",x+80,y+46,46,ui.ink,true);
    }
    void icon(int i,int x,int y,int size){
        Bitmap img=art.get(i);
        if(img!=null){picture(img,x,y,size,size,size/4);return;}
        int color=new int[]{0xff397978,0xff865875,0xff5366a6}[Math.max(0,i)%3];
        ui.box(x,y,size,size,size/4,color);
        String name=ui.games.optString(i,"");
        String initial=name.isEmpty()?"L":name.substring(0,name.offsetByCodePoints(0,1)).toUpperCase(Locale.ROOT);
        ui.label(initial,x+size/3,y+size*2/3,size/2,ui.ink,true);
    }
    void bind(RectF r,Runnable action){
        ui.hits.add(new Lumen.Hit(r,action));
    }
    void hover(RectF r,float radius){
        if(pressed!=null&&pressed.equals(r)){
            p.setColor(0x35a0ffe0);c.drawRoundRect(r,radius,radius,p);
        }
        if(hot!=null&&hot.equals(r)){
            RectF line=new RectF(r);line.inset(-3,-3);line.offset(0,-2);
            stroke(line,radius+2,ui.mint,4);
        }
    }
    void before(int x,int y,boolean click){
        long now=SystemClock.elapsedRealtime();
        if(pressed!=null&&now>=until){pressed=null;ui.dirty=true;}
        Lumen.Hit hit=null;
        for(Lumen.Hit h:ui.hits)if(h.r.contains(x,y)){hit=h;break;}
        RectF next=hit==null?null:hit.r;
        if(!Objects.equals(hot,next)){hot=next;ui.dirty=true;}
        if(!click||hit==null)return;
        pressed=hit.r;until=now+105;clicked=true;
        if(sounds&&!ui.mute){
            try{
                if(tone==null)tone=new ToneGenerator(AudioManager.STREAM_MUSIC,18);
                tone.startTone(ToneGenerator.TONE_PROP_BEEP,35);
            }catch(RuntimeException ignored){}
        }
        ui.note="";hit.action.run();ui.dirty=true;
    }
    int flags(){
        int v=(clicked&&ui.menu.vibration?1:0)|(recenter?2:0);
        clicked=false;recenter=false;
        long age=Math.max(0,SystemClock.elapsedRealtime()-changed);
        return v|((int)Math.min(255,age*255/175)<<8);
    }
    void scene(String name){
        if(!last.equals(name)){
            changed=SystemClock.elapsedRealtime();last=name;hot=pressed=null;
        }
    }
    void dock(int x,int symbol,String text,Runnable action){
        RectF r=new RectF(x,770,x+248,854);
        c.save();c.translate(x,pressed!=null&&pressed.equals(r)?815:hot!=null&&hot.equals(r)?808:812);
        ui.box(0,-42,248,84,38,ghost);
        p.setColor(ui.mint);p.setStrokeCap(Paint.Cap.ROUND);p.setStrokeJoin(Paint.Join.ROUND);
        p.setStyle(Paint.Style.STROKE);p.setStrokeWidth(3.6f);
        c.save();c.translate(53,0);
        if(symbol==0){
            Path speaker=new Path();speaker.moveTo(-18,-6);speaker.lineTo(-10,-6);speaker.lineTo(1,-15);
            speaker.lineTo(1,15);speaker.lineTo(-10,6);speaker.lineTo(-18,6);speaker.close();c.drawPath(speaker,p);
            if(ui.mute){c.drawLine(9,-5,19,5,p);c.drawLine(9,5,19,-5,p);}
            else{c.drawArc(-6,-9,12,9,-45,90,false,p);c.drawArc(-11,-16,19,16,-45,90,false,p);}
        }else if(symbol==1){
            c.drawCircle(0,0,13,p);c.drawCircle(0,0,3,p);
            for(int i=0;i<4;i++){c.drawLine(0,12,0,19,p);c.rotate(90);}
        }else{
            c.drawCircle(0,0,13,p);c.drawCircle(0,0,5,p);
            p.setStrokeWidth(6);for(int i=0;i<8;i++){c.drawLine(0,13,0,16,p);c.rotate(45);}
        }
        c.restore();p.setStyle(Paint.Style.FILL);p.setStrokeCap(Paint.Cap.BUTT);
        p.setTextSize(32);p.setTypeface(Typeface.DEFAULT_BOLD);
        ui.label(text,153-(int)(p.measureText(t(text))*.5f),11,32,ui.ink,true);
        c.restore();bind(r,action);hover(r,38);
    }
    void home(){
        surface(30,40,1380,689,56);logo(87,92);
        String mode=ui.p2p?"Wi-Fi Direct":ui.wifi?"Wi-Fi":"USB";
        ui.btn(ui.fit(ui.mac,18)+"   ·   "+mode+"    ›",761,76,590,88,ghost,()->ui.page="connection");
        p.setColor(ui.mint);c.drawCircle(728,120,11,p);
        RectF hero=new RectF(87,204,753,668);
        picture(coast,87,204,666,464,38);
        p.setShader(new LinearGradient(0,330,0,668,0,0xf007192e,Shader.TileMode.CLAMP));p.setColor(Color.WHITE);
        c.drawRoundRect(hero,38,38,p);p.setShader(null);stroke(hero,38,ring,2);
        ui.box(115,236,255,61,30,0x990c1a2e);
        ui.label(ui.workspace.access==0?"共享已关闭":ui.workspace.access==1?"仅查看":"允许控制",140,277,27,ui.ink,true);
        ui.label("Mac 桌面",127,557,56,ui.ink,true);
        ui.label(ui.workspace.access==0?"在 Mac 上开启共享":"在虚拟屏幕中打开",128,611,29,ui.ink,false);
        ui.box(622,536,86,86,43,ui.mint);ui.label("→",640,594,48,ui.deep,true);
        bind(hero,ui.workspace::open);hover(hero,38);
        ui.label("常用应用",811,258,37,ui.ink,true);
        ui.btn(t("全部应用")+"   ›",1090,192,261,87,0x103fffd6,()->{ui.libraryOffset=0;ui.page="library";});
        if(order.isEmpty()){
            ui.label("尚未添加应用",810,426,35,ui.ink,true);
            ui.fitLabel(t("在 Mac 上添加 VR 应用后重新连接"),810,487,530,26,ui.muted);
        }
        for(int j=0;j<Math.min(3,order.size());j++){
            int i=order.get(j),y=301+j*126;
            RectF r=new RectF(799,y,1351,y+113);
            ui.box(799,y,552,113,26,ghost);icon(i,816,y+14,85);
            ui.fitLabel(ui.games.optString(i),925,y+51,342,32,ui.ink);
            ui.label(subtitle(i),925,y+88,24,ui.muted,false);
            ui.label("▷",1284,y+72,37,ui.mint,true);
            bind(r,()->ui.play(""+i));hover(r,26);
        }
        surface(304,753,832,119,57);
        dock(327,0,ui.mute?"取消静音":"静音",ui::toggleSound);
        dock(593,1,"居中",()->recenter=true);
        dock(859,2,"设置",()->ui.page="preferences");
    }
    void apps(){
        surface(30,40,1380,820,56);
        ui.label("应用库",87,150,51,ui.ink,true);
        ui.btn("返回房间",1080,85,269,87,ghost,ui::home);
        if(order.isEmpty())ui.label("在 Mac 上添加 VR 应用后重新连接",88,385,34,ui.muted,false);
        for(int j=0;j<6&&ui.libraryOffset+j<order.size();j++){
            int i=order.get(ui.libraryOffset+j),x=87+j%3*426,y=210+j/3*248;
            ui.box(x,y,404,226,32,ghost);
            icon(i,x+23,y+20,95);
            ui.btn(favorites.contains(i)?"★":"☆",x+287,y+16,93,85,favorites.contains(i)?ui.mint:ghost,()->{
                if(!favorites.add(i))favorites.remove(i);
                prefs.edit().putBoolean("star."+ids.get(i),favorites.contains(i)).apply();sort();
            });
            ui.fitLabel(ui.games.optString(i),x+23,y+158,354,33,ui.ink);
            ui.label("启动串流",x+24,y+198,24,ui.mint,false);
            RectF tile=new RectF(x,y,x+404,y+226);
            bind(tile,()->ui.play(""+i));hover(tile,32);
        }
        if(ui.libraryOffset>0)ui.btn("上一页",87,732,270,86,ghost,()->ui.libraryOffset-=6);
        if(ui.libraryOffset+6<order.size())ui.btn("下一页",1076,732,270,86,ghost,()->ui.libraryOffset+=6);
    }
    void prefs(){
        surface(122,40,1196,815,55);
        ui.label("设置",189,150,50,ui.ink,true);
        ui.btn("移动与设备",619,84,366,88,ghost,()->ui.page="motion");
        ui.btn("返回",1010,84,245,88,ghost,this::back);
        ui.label("空间环境",189,229,32,ui.muted,true);
        for(int i=0;i<4;i++){
            int n=i;
            ui.btn(rooms[i],189+i*269,258,254,96,room==n?ui.mint:ghost,()->{
                if(n==3&&!reality){ui.note="系统透视暂不可用";return;}
                room=n;prefs.edit().putInt("room",n).apply();
            });
        }
        option(366,"左摇杆移动 · 右摇杆转向",walking,()->{walking=!walking;prefs.edit().putBoolean("walking",walking).apply();});
        option(469,"界面提示音",sounds,()->{sounds=!sounds;prefs.edit().putBoolean("uiSound",sounds).apply();});
        option(572,"手柄震动",ui.menu.vibration,ui::vibration);
        ui.box(188,675,1066,95,24,ghost);
        ui.fitLabel(t("语言"),219,737,725,34,ui.ink);
        ui.btn(Language.english?"简体中文":"English",984,685,238,75,0x24ffffff,()->{
            Language.english=!Language.english;prefs.edit().putBoolean("english",Language.english).apply();
        });

        // A quiet footer link with a padded target for controller and hand rays.
        String legal=t("开源许可与版权");
        p.setTextSize(25);p.setTypeface(Typeface.DEFAULT);
        int x=1252-(int)Math.ceil(p.measureText(legal));
        RectF link=new RectF(x-24,777,1276,849);
        ui.label(legal,x,821,25,link.equals(hot)?ui.mint:ui.muted,false);
        bind(link,()->ui.legal.open(ui));hover(link,18);
        if(ui.note.isEmpty())ui.label("Lumen VR    1.9",190,821,24,ui.muted,false);
        else ui.fitLabel(t(ui.note),190,821,x-256,25,0xffffce86);
    }
    void back(){ui.page=ui.online?"home":"pair";ui.note="";}
    void option(int y,String title,boolean selected,Runnable action){
        RectF r=new RectF(188,y,1254,y+95);
        ui.box(188,y,1066,95,24,ghost);ui.label(title,219,y+62,34,ui.ink,true);
        ui.box(1123,y+22,98,51,26,selected?ui.mint:0xff54647b);
        p.setColor(selected?ui.deep:ui.ink);c.drawCircle(selected?1195:1149,y+47,19,p);
        bind(r,action);hover(r,24);
    }
    void connection(){
        surface(170,117,1100,649,52);
        ui.fitLabel(ui.mac,235,229,680,51,ui.ink);
        ui.btn("返回",957,165,240,88,ghost,this::back);
        ui.label(ui.p2p?"无线直连":ui.wifi?"无线局域网":"USB",237,336,38,ui.mint,true);
        String band=ui.p2p&&ui.direct.frequency>0?ui.direct.frequency+" MHz    ·    ":"";
        ui.label((ui.link.udp?"UDP + FEC   ·   ":"TCP   ·   ")+band+ui.actualHz+" Hz    ·    "+ui.eye+" × "+ui.eyeHeight+"    ·    "+ui.bitrate+" Mbps",237,410,31,ui.ink,false);
        ui.label(ui.hasAudio?"PCM   /   48 kHz   ·   立体声":"音频未启用",237,475,29,ui.muted,false);
        ui.label("断开后可以重新选择连接方式",237,547,28,ui.muted,false);
        ui.btn("断开连接",234,601,455,96,0xff783749,()->{ui.disconnect();ui.mode(0);});
    }
    void launch(){
        surface(159,157,1122,565,52);
        icon(active,220,224,114);
        ui.fitLabel(ui.game,378,298,805,49,ui.ink);
        ui.label("正在等待 Mac 的双眼画面…",223,425,38,ui.ink,true);
        ui.label(ui.pendingGame==null?"等待视频":"正在协商刷新率",224,497,32,ui.mint,false);
        ui.btn("取消启动",222,566,410,95,ghost,ui::home);
    }
    void game(long now){
        surface(177,64,1086,770,58);
        icon(active,240,130,113);
        ui.fitLabel(ui.game,389,178,630,46,ui.ink);
        long seconds=ui.menu.visibleSince<0?0:Math.max(0,now-ui.menu.visibleSince)/1000;
        String elapsed=String.format(Locale.ROOT,"%02d:%02d:%02d",seconds/3600,seconds/60%60,seconds%60);
        ui.label((ui.p2p?"Wi-Fi Direct":ui.wifi?"Wi-Fi":"USB")+"    ·    "+(ui.menu.fps<0?"—":ui.menu.fps)+" FPS    ·    "+elapsed,391,231,28,ui.muted,false);
        if(ui.menu.confirm){
            ui.label("结束游戏并返回串流房间？",240,395,45,ui.ink,true);
            ui.fitLabel(t("未保存的进度可能会丢失。Mac 和头显将保持连接。"),240,475,956,29,ui.muted);
            ui.btn("取消",240,611,455,114,ghost,()->ui.menu.confirm=false);
            ui.btn("确认结束",739,611,455,114,0xffa93c4e,ui::endGame);
        }else{
            ui.gear();
            ui.fitLabel(t(ui.note.isEmpty()?"打开菜单不会自动暂停游戏。":ui.note),240,334,956,31,ui.note.isEmpty()?ui.muted:0xffffcd86);
            ui.btn("继续游戏",240,391,957,110,ui.mint,ui::resumeGame);
            ui.btn("Mac 桌面",240,522,436,107,ghost,ui.workspace::open);
            ui.btn(ui.voice.sending?"关闭麦克风":"麦克风",691,522,289,107,ui.voice.sending?0xffa93c4e:ghost,ui.voice::toggle);
            ui.btn("截图",995,522,202,107,ghost,()->{if(ui.link.modern)ui.link.request("shot");});
            ui.btn(ui.mute?"取消静音":"静音",240,672,428,97,ghost,ui::toggleSound);
            ui.btn("结束游戏",766,672,431,97,0xff673a46,ui::endGame);
        }
    }
    void status(){
        if(ui.note.isEmpty()||ui.page.equals("preferences"))return;
        if(!ui.online||ui.page.equals("settings")){
            ui.fitLabel(t(ui.note),76,870,1288,28,0xffffce86);return;
        }
        int y=ui.page.equals("home")?675:824;
        ui.box(208,y,1024,65,25,0xff263546);
        ui.fitLabel(t(ui.note),232,y+44,967,30,0xffffce86);
    }
    void paint(){
        switch(ui.page){
            case "home":home();break;
            case "connection":connection();break;
            case "preferences":prefs();break;
            case "motion":motion();break;
            case "library":apps();break;
            case "launch":launch();break;
            default:
                surface(5,5,1430,890,52);
                if(ui.page.equals("licenses")){ui.legal.draw(ui);return;}
                logo(73,24);
                if(ui.page.equals("settings"))ui.settings();
                else{
                    ui.btn(Language.english?"简体中文":"English",782,22,295,75,ghost,()->{
                        Language.english=!Language.english;prefs.edit().putBoolean("english",Language.english).apply();
                    });
                    ui.btn("设置",1100,22,259,75,ghost,()->{ui.reveal=false;ui.page="preferences";});
                    ui.pairing();
                }
        }
        status();
    }
}
