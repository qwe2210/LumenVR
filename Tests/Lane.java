package studio.lumen.bridge;
import java.io.*;
import java.util.*;
import java.nio.*;
import java.net.*;
import javax.crypto.*;
import javax.crypto.spec.*;

public class Lane {
    static SecretKeySpec key;static long tx,rx;
    static DataInputStream in;static DataOutputStream out;
    static byte[] crypt(int side,long seq,byte[] buf)throws Exception{
        Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
        c.init(side==2?Cipher.ENCRYPT_MODE:Cipher.DECRYPT_MODE,key,
            new GCMParameterSpec(128,ByteBuffer.allocate(12).putInt(side).putLong(seq).array()));
        return c.doFinal(buf);
    }
    static void send(byte[] data)throws Exception{
        byte[] box=crypt(2,tx++,data);out.writeInt(box.length);out.write(box);out.flush();
    }
    static byte[] receive()throws Exception{return crypt(1,rx++,in.readNBytes(in.readInt()));}
    public static void main(String[] args)throws Exception{
        Process p=new ProcessBuilder(args[0]).redirectError(ProcessBuilder.Redirect.INHERIT).start();
        try{
            int port=Integer.parseInt(new BufferedReader(new InputStreamReader(p.getInputStream())).readLine());
            InetAddress local=InetAddress.getByName("127.0.0.1");
            try(Socket tcp=new Socket(local,port); DatagramSocket udp=new DatagramSocket(0,local)){
                tcp.setSoTimeout(3500);udp.setSoTimeout(3500);udp.setReceiveBufferSize(1<<20);
                in=new DataInputStream(tcp.getInputStream());out=new DataOutputStream(tcp.getOutputStream());
                Handshake hs=new Handshake(in,out,Handshake.LAN,"123456");key=hs.key;send(hs.hello(null));
                send(("\1"+udp.getLocalPort()).getBytes());
                byte[] buf=new byte[1200];DatagramPacket packet=new DatagramPacket(buf,buf.length);
                udp.receive(packet);assert packet.getLength()==24;
                byte[] proof=new byte[25];System.arraycopy(buf,0,proof,1,24);send(proof);
                ShardBuffer queue=new ShardBuffer();
                for(int type:new int[]{3,4,6,7}){
                    byte[] desc=receive();assert desc[0]==9&&desc[9]==type;
                    long id=ByteBuffer.wrap(desc).getLong(1);
                    int size=type%3==0?23133:1920,n=(size+16+1151)/1152;
                    for(int j=0;j<n+(n+7)/8;j++){
                        packet.setLength(buf.length);udp.receive(packet);
                        if(ByteBuffer.wrap(buf).getShort(12)!=0)queue.receive(buf,packet.getLength());
                    }
                    byte[] data=crypt(3,id,queue.take(id));
                    assert data.length==size+1&&data[0]==type&&data[size]==type;
                    send(new byte[]{1});
                }
                assert receive()[0]==3;
                assert receive()[0]==4;
            }
            assert p.waitFor()==0;
            System.out.println("Authenticated UDP loopback, game + desktop media, parity repair, reliable IDR and TCP fallback passed");
        }finally{p.destroy();}
    }
}
