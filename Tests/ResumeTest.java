import java.io.*;
import java.net.*;
import java.nio.*;
import java.security.*;
import java.security.spec.*;
import studio.lumen.bridge.Handshake;

// A valid transport credential alone cannot reattach to another headset's game.
public class ResumeTest extends StreamTest {
    String connect(String token,KeyPair pair)throws Exception{
        tx=rx=0;socket=new Socket("127.0.0.1",48738);
        socket.setSoTimeout(7000);socket.setTcpNoDelay(true);
        input=new DataInputStream(new BufferedInputStream(socket.getInputStream()));
        output=new DataOutputStream(socket.getOutputStream());
        Handshake exchange=new Handshake(input,output,Handshake.USB,token);
        key=exchange.key;send(exchange.hello(pair));return readMsg();
    }
    void submit()throws Exception{
        byte[] prefix=tracking(0);
        ByteBuffer b=ByteBuffer.allocate(433).order(ByteOrder.LITTLE_ENDIAN);
        b.put(prefix);b.putInt(421,0x7fffff10);
        send(b.array());
    }
    void frames(int hz)throws Exception{
        int got=0;boolean quality=false,lowered=false;
        long before=0;
        for(int i=0;i<600&&got<90;i++){
            byte[] data=recv();
            if(data[0]==1){
                String m=new String(data,"UTF-8");
                if(m.contains("quality")&&m.contains("\"encode\"")){
                    quality=true;
                    if(!m.contains("\"target\":64"))lowered=true;
                }
                if(m.contains("ended"))throw new AssertionError(m);
            }
            if(data[0]!=3)continue;
            if(++got==10)before=System.nanoTime();
            submit();
            if(got%15==0)msg("{\"op\":\"feedback\",\"late\":5,\"sent\":1,\"hz\":"+hz+"}");
        }
        if(got!=90||!quality||!lowered)throw new AssertionError(got+" frames, feedback "+quality);
        System.out.printf("Requested %d Hz, observed %.1f frames/s in local sample%n",hz,8e10/(System.nanoTime()-before));
    }
    public static void main(String[] args)throws Exception{
        ResumeTest t=new ResumeTest();
        KeyPairGenerator gen=KeyPairGenerator.getInstance("EC");gen.initialize(new ECGenParameterSpec("secp256r1"));
        KeyPair id=gen.generateKeyPair();
        Process host=new ProcessBuilder(args[0]).redirectError(ProcessBuilder.Redirect.INHERIT).start();
        try{
            String pin=new BufferedReader(new InputStreamReader(host.getInputStream())).readLine();
            if(!t.connect(pin,id).contains("profiles"))throw new AssertionError();
            t.msg("{\"op\":\"play\",\"game\":\"0\",\"v\":17,\"hz\":90}");
            t.submit();t.frames(90);t.socket.close();Thread.sleep(400);
            try{
                t.connect(pin,gen.generateKeyPair());throw new AssertionError("different key admitted");
            }catch(EOFException|SocketException expected) {t.socket.close();}
            Thread.sleep(400);
            if(!t.connect(pin,id).contains("\"resume\":0"))throw new AssertionError("resume failed");
            t.submit();t.frames(80);
            t.msg("{\"op\":\"stop\"}");t.socket.close();
            System.out.println("Authenticated reconnect and live feedback OK");
        }finally{host.destroy();}
    }
}
