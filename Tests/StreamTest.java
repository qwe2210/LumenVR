import java.io.*;
import java.util.*;
import java.nio.*;
import java.net.*;
import javax.crypto.*;
import javax.crypto.spec.*;
import studio.lumen.bridge.Handshake;
import static java.lang.Math.*;

// Local-only receiver for the real encrypted host. Simulated poses, no headset required.
public class StreamTest {
    long tx,rx;
    Socket socket;
    SecretKeySpec key;
    DataInputStream input;
    DataOutputStream output;
    byte[] crypt(int side,long seq,byte[] buf)throws Exception{
        Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
        c.init(side==1?Cipher.DECRYPT_MODE:Cipher.ENCRYPT_MODE,key,new GCMParameterSpec(128,ByteBuffer.allocate(12).putInt(side).putLong(seq).array()));
        return c.doFinal(buf);
    }
    void send(byte[] b)throws Exception{
        byte[] v=crypt(2,tx++,b);
        output.writeInt(v.length);output.write(v);output.flush();
    }
    void msg(String s)throws Exception{send(("\1"+s).getBytes("UTF-8"));}
    byte[] recv()throws Exception{
        int len=input.readInt();if(len<=16||len>5*1024*1024)throw new IOException();
        return crypt(1,rx++,input.readNBytes(len));
    }
    String readMsg()throws Exception{byte[] p=recv();return new String(p,1,p.length-1,"UTF-8");}
    void pose(ByteBuffer buf,double yaw,double pitch,double x,double y,double z){
        double u=sin(pitch*.5),v=cos(pitch*.5),w=sin(yaw*.5),h=cos(yaw*.5);
        for(double f:new double[]{u*h,v*w,-u*w,v*h,x,y,z})buf.putFloat((float)f);
    }
    double ease(double t){t=min(1,max(t,0));return t*t*(3-2*t);}
    byte[] tracking(double t){
        ByteBuffer b=ByteBuffer.allocate(241).order(ByteOrder.LITTLE_ENDIAN);b.put((byte)2);
        t-=2.55;
        double menuPan=.31*(ease((t+2.35)/.78)-ease((t+1.52)/.96));
        double look=.035*sin(t*1.7)+.148*(ease((t-.05)/1.9)-ease((t-5.3)/1.9));
        double turn=.065*sin(t*1.42);
        if(t<1.1){look*=ease(t/1.1);turn*=ease(t/1.1);}
        turn+=menuPan+.41*(ease((t-7)/1.45)-ease((t-8.6)/1.7));
        for(int i:new int[]{-1,1}){
            pose(b,turn,look,i*.031+.074*sin(t*1.5)*ease(t),.016*sin(t*1.9)*ease(t),0);
            b.putFloat(-.78f).putFloat(.78f).putFloat(.78f).putFloat(-.78f);
        }
        double x=.20+.035*sin(t*1.6),y=-.233+.014*cos(2*t),z=-.50+.035*sin(t);
        double aim=.09*sin(t*1.1)+.14;
        double pitch=-.07+.065*sin(t*1.4);
        double join=ease((t-5.65)/.55)-ease((t-9.15)/.45);
        double shortJoin=ease((t-12.65)/.62)-ease((t-15.15)/.55);
        double assist=shortJoin+join,blend=ease((t-.18)/.77);
        double pick=.222-.24*(1-ease((t+1.9)/1.4));
        for(int i:new int[]{-1,1}){
            boolean left=i<0;
            double lx=-.252+.03*sin(t),ly=-.253+.017*cos(1.7*t),lz=-.51;
            for(int j=0;j<2;j++)pose(b,left?-.17:pick*(1-blend)+aim*blend,
                left?.018:(-.115+.17*(1-ease((t+1.9)/1.4)))*(1-blend)+pitch*blend,
                left?lx*(1-assist)+join*(x-.06)+shortJoin*(x-.08):.25*(1-blend)+x*blend,
                left?ly*(1-assist)+assist*(y-.04):-.248*(1-blend)+y*blend,
                left?lz*(1-assist)+join*(z-.35)+shortJoin*(z-.112):-.55*(1-blend)+z*blend);
            boolean trigger=left?(t>9.76&&t<12.15||t>15.8&&t<20.5):
                ((t>0&&t<.14)||(t>10.51&&t<10.95)||(t>17.15&&t<17.46)||(t>21.3&&t<21.53));
            b.putFloat(trigger?1:0).putFloat(left&&assist>.86?1:0).putFloat(0).putFloat(left&&t>6.25&&t<11.63?.88f:0);
            b.putInt(24+(i>0&&((t>12.38&&t<12.55)||(t>20.6&&t<20.8))?1:0));
        }
        return b.array();
    }
    void run(String host,String base)throws Exception{
        Process p=new ProcessBuilder(host).redirectError(ProcessBuilder.Redirect.INHERIT).start();
        try{
            var logs=new BufferedReader(new InputStreamReader(p.getInputStream()));
            String pin=logs.readLine();if(pin==null||pin.length()!=64)throw new IOException("Host failed");
            socket=new Socket("127.0.0.1",48738);socket.setSoTimeout(18000);socket.setTcpNoDelay(true);
            input=new DataInputStream(new BufferedInputStream(socket.getInputStream()));
            output=new DataOutputStream(new BufferedOutputStream(socket.getOutputStream()));
            Handshake exchange=new Handshake(input,output,Handshake.USB,pin);
            key=exchange.key;
            send(exchange.hello(null));String welcome=readMsg();
            if(!welcome.contains("games")||!welcome.contains("Fixture"))throw new IOException("Missing library");
            msg("{\"op\":\"play\",\"game\":\"9999\"}");if(!readMsg().contains("error"))throw new IOException();
            msg("{\"op\":\"play\",\"game\":\"0\"}");send(tracking(0));
            boolean hevc=welcome.matches("(?s).*\"codec\"\\s*:\\s*\"hevc\".*");
            int frames=0,audio=0;long start=0,total=0;
            try(var pts=new PrintWriter(base+".pts");var v=new BufferedOutputStream(new FileOutputStream(base+(hevc?".hevc":".h264")));var a=new BufferedOutputStream(new FileOutputStream(base+".pcm"))){
                while(true){
                    byte[] data=recv();
                    if(data[0]==4){
                        if(data.length!=1921)throw new IOException();
                        a.write(data,1,1920);audio++;
                    }else if(data[0]==3){
                        if(data[89]!=0||data[92]!=1)throw new IOException();
                        if(frames==0&&(data[93]==0x40)!=hevc)throw new IOException("Unexpected stream codec");
                        v.write(data,89,data.length-89);
                        total+=data.length-89;
                        if(frames++==0)start=System.nanoTime();
                        double t=(System.nanoTime()-start)*1e-9;
                        pts.println(t);
                        if(t>4.5){
                            System.out.printf("frames %d · %.2f fps · %.2f Mbps · PCM packets %d%n",frames,frames/t,total*8e-6/t,audio);
                            if(audio<240)throw new IOException("PCM missing");
                            break;
                        }
                        send(tracking(t));
                    }else if(data[0]==1&&!new String(data).contains("starting"))throw new IOException(new String(data));
                }
            }
            msg("{\"op\":\"stop\"}");
            while(true){byte[] b=recv();if(b[0]==1&&new String(b).contains("ended"))break;}
            msg("{\"op\":\"ping\"}");if(!readMsg().contains("pong"))throw new IOException();
            System.out.println("Returned to room, ping OK");
            socket.close();
        }finally{p.destroy();}
    }
    public static void main(String[] args)throws Exception{new StreamTest().run(args[0],args[1]);}
}
