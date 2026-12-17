package studio.lumen.bridge;
import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.net.wifi.p2p.*;
import android.net.wifi.WifiManager;
import android.os.*;
import android.util.Log;
import java.net.*;
import java.util.*;
import java.security.SecureRandom;
import java.nio.charset.StandardCharsets;

final class Direct {
    final Lumen ui;
    final Handler handler=new Handler(Looper.getMainLooper());
    final WifiP2pManager manager;
    WifiP2pManager.Channel channel;
    int generation;
    boolean owned;
    volatile boolean ended;
    volatile boolean listen;
    String ssid,password;
    volatile int frequency;
    private WifiManager.WifiLock videoLock;
    void interactive(boolean active){
        handler.post(()->{
            try{
                if(active&&videoLock==null){
                    WifiManager wifi=(WifiManager)ui.getApplicationContext().getSystemService(Context.WIFI_SERVICE);
                    WifiManager.WifiLock lock=wifi.createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY,"Lumen:desktop");
                    lock.acquire();videoLock=lock;
                }else if(!active&&videoLock!=null){
                    WifiManager.WifiLock lock=videoLock;videoLock=null;
                    if(lock.isHeld())lock.release();
                }
            }catch(RuntimeException e){Log.i("Lumen","Low latency Wi-Fi unavailable");}
        });
    }
    Direct(Lumen ui){
        this.ui=ui;
        manager=(WifiP2pManager)ui.getSystemService(Context.WIFI_P2P_SERVICE);
        new Thread(this::watch,"Lumen discovery").start();
    }
    void start(){
        handler.post(()->{
            if(manager==null||Build.VERSION.SDK_INT<33){fail("当前系统不支持此直连方式");return;}
            if(ui.checkSelfPermission(Manifest.permission.NEARBY_WIFI_DEVICES)!=PackageManager.PERMISSION_GRANTED){
                ui.requestPermissions(new String[]{Manifest.permission.NEARBY_WIFI_DEVICES},87);return;
            }
            if(channel!=null)return;
            int id=++generation;
            try{
                channel=manager.initialize(ui,Looper.getMainLooper(),()->{
                    if(id==generation){channel=null;owned=false;fail("直连服务已中断");}
                });
                if(channel==null){fail("系统未提供 Wi-Fi Direct");return;}
                synchronized(ui.profile){
                    ssid=Profile.prefix+ui.profile.name;
                    password=ui.profile.pass;
                }
                manager.requestGroupInfo(channel,g->{
                    if(generation!=id)return;
                    if(g!=null){fail("已有直连组在使用，请先结束原连接");return;}
                    create(id,0);
                });
            }catch(RuntimeException e){fail("系统拒绝建立直连网络");}
        });
    }
    // A band request can fail even on a headset associated to 5 GHz.
    // Ask for individual channels next. Never override platform radio policy.
    static WifiP2pConfig config(String name,String secret,int attempt){
        WifiP2pConfig.Builder b=new WifiP2pConfig.Builder().setNetworkName(name)
            .setPassphrase(secret).enablePersistentMode(false);
        switch(attempt){
            case 0:b.setGroupOperatingBand(WifiP2pConfig.GROUP_OWNER_BAND_5GHZ);break;
            case 1:b.setGroupOperatingFrequency(5220);break; // channel 44
            case 2:b.setGroupOperatingFrequency(2437);break; // channel 6
            default:b.setGroupOperatingBand(WifiP2pConfig.GROUP_OWNER_BAND_AUTO);
        }
        return b.build();
    }
    void create(int id,int attempt){
        if(id!=generation||ended||channel==null)return;
        try{
            manager.createGroup(channel,config(ssid,password,attempt),new WifiP2pManager.ActionListener(){
                public void onSuccess(){if(id==generation){owned=true;inspect(id,28);}}
                public void onFailure(int n){
                    if(id!=generation)return;
                    if(attempt<3){handler.postDelayed(()->create(id,attempt+1),120);return;}
                    fail(Language.t("无法建立直连组，请打开 Wi-Fi 后重试  ·  ")+n);
                }
            });
        }catch(IllegalArgumentException e){
            if(attempt<3)create(id,attempt+1);
            else fail("系统不允许创建网络，请检查附近设备权限");
        }catch(RuntimeException e){Log.w("Lumen","P2P "+e.getClass().getSimpleName());fail("系统不允许创建网络，请检查附近设备权限");}
    }
    void inspect(int id,int remaining){
        if(id!=generation)return;
        try{
            manager.requestGroupInfo(channel,g->{
                if(id!=generation)return;
                String ip=null;
                if(g!=null&&g.isGroupOwner()&&ssid.equals(g.getNetworkName())){
                    try{
                        for(InetAddress addr:Collections.list(NetworkInterface.getByName(g.getInterface()).getInetAddresses()))
                            if(addr instanceof Inet4Address)ip=addr.getHostAddress();
                    }catch(Exception ignored){}
                }
                if(ip!=null){
                    Log.i("Lumen","Wi-Fi Direct ready, MHz="+g.getFrequency());
                    frequency=g.getFrequency();ui.ready(ssid,password,ip);
                }else if(remaining>0)handler.postDelayed(()->inspect(id,remaining-1),350);
                else fail("未能确认直连网络，请重试");
            });
        }catch(SecurityException e){fail("需要附近设备权限");}
    }
    void fail(String error){stopNow();ui.failed(error);}
    void restart(){
        handler.post(()->{stopNow(); int id=generation;
            handler.postDelayed(()->{if(generation==id&&!ended)start();},950);
        });
    }
    void stop(){handler.post(this::stopNow);}
    // A group can still be starting when its first remove request is rejected.
    // Only retry while this channel still owns the original named group.
    static void release(WifiP2pManager manager,WifiP2pManager.Channel old,String name,Handler handler,int retries){
        try{
            manager.requestGroupInfo(old,g->{
                if(g==null||!g.isGroupOwner()||!name.equals(g.getNetworkName())){old.close();return;}
                try{
                    manager.removeGroup(old,new WifiP2pManager.ActionListener(){
                        public void onSuccess(){old.close();}
                        public void onFailure(int n){
                            if(retries>0)handler.postDelayed(()->release(manager,old,name,handler,retries-1),300);
                            else old.close();
                        }
                    });
                }catch(RuntimeException e){old.close();}
            });
        }catch(RuntimeException e){old.close();}
    }
    void stopNow(){
        generation++;
        WifiP2pManager.Channel old=channel;
        channel=null;
        if(old!=null){
            if(owned)release(manager,old,ssid,handler,2);
            else old.close();
        }
        owned=false;frequency=0;
    }
    void shutdown(){interactive(false);ended=true;stopNow();}
    void watch(){
        WifiManager wm=(WifiManager)ui.getApplicationContext().getSystemService(Context.WIFI_SERVICE);
        WifiManager.MulticastLock lock=wm.createMulticastLock("Lumen discovery");
        lock.setReferenceCounted(false);
        while(!ended){
            if(!listen){SystemClock.sleep(300);continue;}
            try(DatagramSocket socket=new DatagramSocket(48733)){
                socket.setSoTimeout(1000);
                try{lock.acquire();}catch(SecurityException ignored){}
                byte[] bytes=new byte[80];
                while(!ended&&listen){
                    DatagramPacket packet=new DatagramPacket(bytes,bytes.length);
                    try{socket.receive(packet);}catch(SocketTimeoutException e){continue;}
                    String message=new String(bytes,0,packet.getLength(),StandardCharsets.US_ASCII);
                    if(message.matches("LUMEN-2 (LAN|P2P) [0-9A-F]{4}")&&packet.getAddress() instanceof Inet4Address)
                        ui.found(message.substring(12),packet.getAddress().getHostAddress(),message.contains("P2P"));
                }
            }catch(Exception e){Log.w("Lumen","Discovery "+e.getClass().getSimpleName());SystemClock.sleep(1300);}
            finally{if(lock.isHeld())lock.release();}
        }
    }
}
