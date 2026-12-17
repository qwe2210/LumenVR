import studio.lumen.bridge.Handshake;
import java.io.*;
import java.net.*;
import java.security.*;
import java.security.spec.*;
import java.util.*;

public class PairTest extends StreamTest implements AutoCloseable {
    final Process host;
    final BufferedReader result;
    PairTest(String exe,String mode)throws Exception{
        host=new ProcessBuilder(exe,mode).redirectError(ProcessBuilder.Redirect.INHERIT).start();
        result=new BufferedReader(new InputStreamReader(host.getInputStream()));
    }
    String query(String q)throws Exception{
        host.getOutputStream().write((q+"\n").getBytes());host.getOutputStream().flush();
        return Objects.requireNonNull(result.readLine());
    }
    void attempt(int mode,String credential,KeyPair kp,boolean expect)throws Exception{
        tx=rx=0;
        try(Socket s=new Socket("127.0.0.1",48738)){
            s.setSoTimeout(3500);
            input=new DataInputStream(s.getInputStream());
            output=new DataOutputStream(s.getOutputStream());
            Handshake hs=new Handshake(input,output,mode,credential);key=hs.key;
            send(hs.hello(kp));
            try{
                String hello=readMsg();
                if(!expect||!hello.contains("\"home\"")||!hello.contains("\"eyeHeight\":1920"))throw new AssertionError();
                msg("{\"op\":\"desktop\"}");
                if(!readMsg().contains("\"denied\":true"))throw new AssertionError("Desktop must be off on every connection");
                msg("{\"op\":\"input\",\"key\":\"x\"}");
                msg("{\"op\":\"ping\"}");if(!readMsg().contains("pong"))throw new AssertionError();
            }catch(EOFException|SocketException e){if(expect)throw e;}
        }
        Thread.sleep(375);
    }
    public void close()throws Exception{
        host.getOutputStream().close();if(!host.waitFor(2,java.util.concurrent.TimeUnit.SECONDS))host.destroy();
    }
    public static void main(String[] args)throws Exception{
        KeyPairGenerator gen=KeyPairGenerator.getInstance("EC");gen.initialize(new ECGenParameterSpec("secp256r1"));
        KeyPair id=gen.generateKeyPair();
        try(PairTest usb=new PairTest(args[0],"usb")){
            String token=usb.query("secret");
            if(!token.matches("[0-9a-f]{64}"))throw new AssertionError();
            usb.attempt(Handshake.USB,token,id,true);
            if(!"remembered".equals(usb.query("trust")))throw new AssertionError();
            System.out.println("USB automatic handshake and remembered identity OK");
        }
        try(PairTest lan=new PairTest(args[0],"lan")){
            String code=lan.query("secret");
            if(!code.matches("[0-9]{6}"))throw new AssertionError();
            String wrong=code.equals("000000")?"000001":"000000";
            lan.attempt(Handshake.LAN,wrong,null,false);
            lan.attempt(Handshake.LAN,code,null,true);
            if(lan.query("secret").equals(code))throw new AssertionError();
            String current=lan.query("secret");
            String typo=current.equals("000000")?"000001":"000000";
            for(int i=0;i<5;i++)lan.attempt(Handshake.LAN,typo,null,false);
            String replacement=lan.query("secret");
            if(replacement.equals(current))throw new AssertionError();
            Thread.sleep(5100);
            lan.attempt(Handshake.LAN,replacement,null,true);
            System.out.println("LAN six digits, typo rejection, rotation and recovery OK");
        }
        try(PairTest direct=new PairTest(args[0],"direct")){
            if(!direct.query("secret").isEmpty())throw new AssertionError();
            direct.attempt(Handshake.DIRECT,"",null,false);
            direct.attempt(Handshake.DIRECT,"",id,true);
            direct.attempt(Handshake.DIRECT,"",id,true);
            direct.attempt(Handshake.DIRECT,"",gen.generateKeyPair(),false);
            System.out.println("Direct no PIN, unknown rejection, first approval and trusted reconnect OK");
        }
    }
}
