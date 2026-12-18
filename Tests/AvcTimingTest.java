// SPDX-License-Identifier: Apache-2.0
package studio.lumen.bridge;
import java.io.*;
import java.util.*;

final class AvcTimingTest {
    private static byte[] header(String hex){
        byte[] packet=new byte[89+hex.length()/2];
        for(int i=89;i<packet.length;i++){
            int p=(i-89)*2;
            packet[i]=(byte)Integer.parseInt(hex.substring(p,p+2),16);
        }
        return packet;
    }
    public static void main(String[] args)throws Exception{
        byte[] high=header("000000012764003cac56803c00f1900000000128ee3cb0");
        byte[] low=header("0000000127640034ac1314700f003c69a81010103c20109e0000000128ee3cb0");
        byte[] fixed=AvcTiming.noReorder(high);
        assert fixed.length>high.length;
        assert AvcTiming.noReorder(fixed)==fixed;
        assert AvcTiming.noReorder(low)==low;
        for(int n=0;n<109;n++){
            byte[] cut=Arrays.copyOf(high,n);
            assert AvcTiming.noReorder(cut)==cut;
        }
        Random random=new Random(19);
        for(int i=0;i<5000;i++){
            byte[] invalid=Arrays.copyOf(high,180);
            for(int j=94;j<104;j++)invalid[j]=(byte)random.nextInt();
            AvcTiming.noReorder(invalid);
        }
        if(args.length==2){
            try(DataInputStream s=new DataInputStream(new FileInputStream(args[0]));
                FileOutputStream out=new FileOutputStream(args[1])){
                while(s.available()>0){
                    int n=s.readInt();if(n<95||n>5000000)throw new IOException();
                    byte[] data=new byte[n];s.readFully(data);
                    byte[] result=AvcTiming.noReorder(data);
                    out.write(result,89,result.length-89);
                }
            }
        }
        System.out.println("AVC high-rate VUI, existing VUI, truncation and malformed inputs OK");
    }
}
