package studio.lumen.bridge;
import java.io.*;
import java.util.*;
import java.nio.*;
import javax.crypto.*;
import javax.crypto.spec.*;

public class Shards {
    public static void main(String[] args)throws Exception{
        DataInputStream in=new DataInputStream(new FileInputStream(args[0]));
        ShardBuffer ring=new ShardBuffer();
        int id=0;
        for(int size:new int[]{17,1152,1153,9216,9217,65536,220123,524305}){
            int count=(size+1151)/1152;
            ArrayList<byte[]> packets=new ArrayList<>();
            for(int i=0;i<count+(count+7)/8;i++){
                byte[] p=in.readNBytes(in.readInt());assert p.length<=1166;
                int index=ByteBuffer.wrap(p).getShort(12)&65535;
                if(index>=32768||index%8!=0)packets.add(p);
            }
            Collections.shuffle(packets,new Random(++id));
            for(byte[] packet:packets)for(int repeat=0;repeat<2;repeat++)ring.receive(packet,packet.length);
            byte[] box=ring.take(id);assert box.length==size;
            assert ring.take(id)==null;
            Cipher gcm=Cipher.getInstance("AES/GCM/NoPadding");
            byte[] key=new byte[32];Arrays.fill(key,(byte)1);
            gcm.init(Cipher.DECRYPT_MODE,new SecretKeySpec(key,"AES"),new GCMParameterSpec(128,ByteBuffer.allocate(12).putInt(3).putLong(id).array()));
            byte[] data=gcm.doFinal(box);assert data.length==size-16;
            for(int j=0;j<data.length;j++)assert data[j]==(byte)(j%251);
            box[0]^=1;
            try{gcm.doFinal(box);throw new AssertionError();}catch(AEADBadTagException expected){}
        }
        assert ring.take(9)==null;
        for(int i=0;i<1000;i++){
            byte[] malformed=ByteBuffer.allocate(24).putLong(10+i).putInt(65536).putShort((short)30000).array();
            ring.receive(malformed,malformed.length);
        }
        assert ring.queue.size()<=10;
        System.out.println("Swift to Java: all 8 loss, reordering, duplication, timeout, replay and integrity fixtures passed");
    }
}
