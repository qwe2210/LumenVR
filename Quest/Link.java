package studio.lumen.bridge;
import java.io.*;
import java.util.*;
import java.security.GeneralSecurityException;
import java.net.*;
import java.nio.*;
import javax.crypto.*;
import javax.crypto.spec.*;

import org.json.*;
import android.util.Log;

// One reader, one writer. Replace stale pose samples instead of accumulating latency.
final class Link extends Thread {
    final Lumen ui;
    final String ip, credential, local;
    final int mode;
    final Socket socket=new Socket();
    final ArrayDeque<byte[]> control=new ArrayDeque<>();
    byte[] newest;
    volatile boolean stopped;
    SecretKeySpec key;
    DataOutputStream out;
    long seq,measure;
    volatile DatagramSocket media;
    final ShardBuffer frames=new ShardBuffer();
    int misses;
    boolean udp,modern;
    void routes(JSONObject info){
        modern=info.optBoolean("v19");
        if(!modern)return;
        if(info.optBoolean("datagrams")&&mode!=Handshake.USB){
            try{
                DatagramSocket d=new DatagramSocket(new InetSocketAddress(socket.getLocalAddress(),0));
                media=d;d.setReceiveBufferSize(2097152);
                new Thread(()->{
                    byte[] data=new byte[1200];DatagramPacket p=new DatagramPacket(data,data.length);
                    try{
                        boolean first=true;
                        while(!stopped){
                            p.setLength(data.length);d.receive(p);
                            if(!socket.getInetAddress().equals(p.getAddress()))continue;
                            if(first){
                                if(p.getLength()!=24)continue;
                                first=false;d.connect(p.getSocketAddress());
                                request("route","proof",Base64.getEncoder().encodeToString(Arrays.copyOf(data,24)));
                            }else frames.receive(data,p.getLength());
                        }
                    }catch(Exception ignored){if(!stopped)request("tcp");}
                },"Lumen UDP").start();
                request("probe","port",d.getLocalPort());
            }catch(Exception ignored){if(media!=null)media.close();}
        }
        if(!info.has("resume"))request("measure");
        new Thread(()->{
            android.os.BatteryManager bm=(android.os.BatteryManager)ui.getSystemService("batterymanager");
            while(!stopped&&bm!=null){
                request("battery","level",bm.getIntProperty(android.os.BatteryManager.BATTERY_PROPERTY_CAPACITY),"left",ui.leftBattery,"right",ui.rightBattery);
                android.os.SystemClock.sleep(30000);
            }
        },"Lumen battery").start();
    }
    byte[] unpack(byte[] descriptor)throws Exception{
        if(descriptor.length!=18)throw new IOException();
        long index=ByteBuffer.wrap(descriptor).getLong(1);
        byte kind=descriptor[9];
        byte[] box=frames.take(index);
        if(box!=null)try{
            byte[] data=crypt(box,3,index);
            if(data[0]==kind){if(index%20==0&&misses>0)misses--;return data;}
        }catch(GeneralSecurityException ignored){}
        synchronized(ui){
            if(ui.link==this&&(kind==3||kind==6)){
                Player decoder=kind==3?ui.player:ui.workspace.player;
                if(decoder!=null){decoder.waitIDR=true;decoder.losses++;}
                if(kind==3)request("repair");
                if(kind==6){
                    byte[] ack=new byte[10];ack[0]=8;ack[9]=1;
                    System.arraycopy(descriptor,10,ack,1,8);post(ack);
                }
            }
        }
        if(++misses==4)request("tcp");
        return null;
    }
    Link(Lumen ui,String ip,String credential,String local,int mode){
        this.local=local;this.ui=ui;this.ip=ip;this.credential=credential;this.mode=mode;
    }
    synchronized void post(byte[] data){
        if(stopped)return;
        if(data[0]==11&&control.size()>3)return;
        if(data[0]==2) newest=data;
        else if(data[0]==8&&control.size()<64)control.addFirst(data);
        else if(control.size()<64)control.add(data);
        else close();
        notifyAll();
    }
    void request(String op,Object... args){
        try {
            JSONObject obj=new JSONObject().put("op",op);
            for(int i=0;i<args.length;i+=2)obj.put((String)args[i],args[i+1]);
            post(("\1"+obj).getBytes("UTF-8"));
        }catch(Exception e){close();}
    }
    synchronized void close(){
        stopped=true;if(media!=null)media.close();
        try{socket.close();}catch(Exception ignored){}
        notifyAll();
    }
    byte[] crypt(byte[] input,int side,long index)throws Exception{
        Cipher cipher=Cipher.getInstance("AES/GCM/NoPadding");
        byte[] iv=ByteBuffer.allocate(12).putInt(side).putLong(index).array();
        cipher.init(side!=2?Cipher.DECRYPT_MODE:Cipher.ENCRYPT_MODE,key,new GCMParameterSpec(128,iv));
        return cipher.doFinal(input);
    }
    void write(byte[] input)throws Exception{
        byte[] sealed=crypt(input,2,seq++);
        out.writeInt(sealed.length);out.write(sealed);out.flush();
    }
    void writer(){
        try{
            while(!stopped){
                byte[] p;
                synchronized(this){
                    if(newest==null && control.isEmpty()) wait(1800);
                    if(stopped)return;
                    if(!control.isEmpty())p=control.poll();
                    else {p=newest;newest=null;}
                }
                if(p!=null)write(p);else request("ping");
            }
        }catch(Exception e){close();}
    }
    public void run(){
        String reason="未能连接，请检查地址和主机";
        try{
            if(!local.isEmpty())socket.bind(new InetSocketAddress(local,0));
            socket.connect(new InetSocketAddress(ip,48732),4000);
            socket.setTcpNoDelay(true);socket.setSoTimeout(20000);
            DataInputStream in=new DataInputStream(new BufferedInputStream(socket.getInputStream(),131072));
            out=new DataOutputStream(new BufferedOutputStream(socket.getOutputStream()));
            reason="请检查两端的连接模式，并将两端更新至同一版本";
            ui.progress(this,"正在验证连接…");
            Handshake exchange=new Handshake(in,out,mode,credential);
            key=exchange.key;
            byte[] hello=null;
            {
                try{hello=exchange.hello(Identity.device());}
                catch(Exception e){
                    Log.w("Lumen","Device signing unavailable");
                    if(mode==Handshake.DIRECT){reason="直连身份不可用，请重启头显后重试";throw e;}
                }
            }
            write(hello==null?exchange.hello(null):hello);
            if(mode==Handshake.DIRECT){
                reason="直连未获允许或已超时，请重试";
                ui.waitForMac(this);
            }else reason=mode==Handshake.USB?"请在 Mac 上点「重试 USB」":"连接失败，请核对 6 位配对码";
            new Thread(this::writer,"Lumen uplink").start();
            for(long n=0;!stopped;n++){
                int length=in.readInt();
                if(length<17||length>5*1024*1024)throw new IOException();
                byte[] blob=new byte[length]; in.readFully(blob);
                byte[] packet=crypt(blob,1,n);
                reason=mode==Handshake.LAN?"连接已断开，请输入新配对码":"连接已断开，请重新连接";
                if(n==0)ui.progress(this,"正在加载应用库…");
                if(packet[0]==9){packet=unpack(packet);if(packet==null)continue;}
                if(packet[0]==10){
                    if(packet.length==1025)measure=System.nanoTime();
                    else if(measure!=0){int rate=(int)Math.min(999,packet.length*8000L/Math.max(1,System.nanoTime()-measure));request("speed","mbps",rate);}
                    continue;
                }
                if(packet[0]==1)ui.message(this,new JSONObject(new String(packet,1,packet.length-1,"UTF-8")));
                if(packet[0]==5)ui.haptic(this,packet);
                if(packet[0]==6)ui.workspace.video(this,packet);
                if(packet[0]==12||packet[0]==13)ui.screens[packet[0]-11].video(this,packet);
                if(packet[0]==7)ui.audio(this,packet);
                if(packet[0]==4)ui.audio(this,packet);
                if(packet[0]==3)ui.video(this,packet);
            }
        }catch(Exception e){if(!stopped)Log.w("Lumen","Link closed",e);}
        finally{close();ui.offline(this,reason);}
    }
}
