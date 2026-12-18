// SPDX-License-Identifier: Apache-2.0
package studio.lumen.bridge;
import java.io.ByteArrayOutputStream;

/**
 * VideoToolbox is configured for decoding order == display order. Some AVC
 * encoders omit the VUI entirely at high frame rates. Qualcomm then waits
 * for up to 16 subsequent pictures. Declare the actual reorder depth in
 * those SPS units only. Never change coded pictures or an existing VUI.
 */
final class AvcTiming {
    private final byte[] bits=new byte[320];
    private int pos,end;
    private int read(int n){
        if(pos+n>end)throw new IllegalArgumentException();
        int value=0;
        while(n-->0){
            value=value*2+((bits[pos>>3]>>(7-(pos&7)))&1);
            ++pos;
        }
        return value;
    }
    private int ue(){
        int zeros=0;
        while(read(1)==0)if(++zeros>16)throw new IllegalArgumentException();
        return (1<<zeros)-1+read(zeros);
    }
    private void put(int value,int n){
        while(n-->0){
            int mask=128>>(pos&7);
            if(((value>>n)&1)!=0)bits[pos>>3]|=mask;
            else bits[pos>>3]&=~mask;
            ++pos;
        }
    }
    private void code(int value){
        int n=32-Integer.numberOfLeadingZeros(value+1);
        put(value+1,2*n-1);
    }
    static byte[] noReorder(byte[] packet){
        if(packet.length<99||packet[89]!=0||packet[90]!=0||packet[91]!=0||
           packet[92]!=1||(packet[93]&0x9f)!=7)return packet;
        try{return new AvcTiming().patch(packet);}
        catch(IllegalArgumentException incomplete){return packet;}
    }
    private byte[] patch(byte[] packet){
        int start=94,limit=start;
        while(limit+4<packet.length&&limit-start<256){
            if(packet[limit]==0&&packet[limit+1]==0&&packet[limit+2]==0&&packet[limit+3]==1)break;
            limit++;
        }
        if(limit-start>=256||limit+4>=packet.length||(packet[limit+4]&31)!=8)return packet;
        int runs=0;
        for(int i=start;i<limit;i++){
            int b=packet[i]&255;
            if(runs>=2&&b==3){runs=0;continue;}
            bits[end++]=(byte)b;
            runs=b==0?runs+1:0;
        }
        end*=8;
        int profile=read(8);read(16);ue();
        if(profile==100){
            if(ue()!=1||ue()!=0||ue()!=0||read(2)!=0)return packet;
        }else if(profile!=66&&profile!=77)return packet;
        ue();
        int order=ue();
        if(order==0)ue();else if(order!=2)return packet;
        int refs=ue();if(refs<1||refs>16)return packet;
        read(1);ue();ue();
        if(read(1)!=1)return packet;
        read(1);
        if(read(1)!=0){ue();ue();ue();ue();}
        int vui=pos;
        if(read(1)!=0||read(1)!=1||end-pos>7||read(end-pos)!=0)return packet;
        pos=vui;
        put(1,1);put(0,8); // VUI present, no timing/HRD/colour overrides.
        put(3,2);          // bitstream restriction, unrestricted motion vectors
        code(2);code(1);code(16);code(16);
        code(0);code(refs); // num_reorder_frames, max_dec_frame_buffering
        put(1,1);put(0,(-pos)&7);
        ByteArrayOutputStream out=new ByteArrayOutputStream(packet.length+16);
        out.write(packet,0,start);
        runs=0;
        for(int i=0;i<pos/8;i++){
            int b=bits[i]&255;
            if(runs>=2&&b<=3){out.write(3);runs=0;}
            out.write(b);runs=b==0?runs+1:0;
        }
        out.write(packet,limit,packet.length-limit);
        return out.toByteArray();
    }
}
