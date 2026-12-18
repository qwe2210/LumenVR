// SPDX-License-Identifier: Apache-2.0
package studio.lumen.bridge;
import java.nio.*;
import java.util.*;

final class ShardBuffer {
    static final int SIZE=1152, GROUP=8;
    static final class Frame {
        final byte[] data;
        final boolean[] got;
        final byte[][] parity;
        int left;
        Frame(int length){
            data=new byte[length];left=(length+SIZE-1)/SIZE;
            got=new boolean[left];parity=new byte[(left+GROUP-1)/GROUP][];
        }
        void put(int index,byte[] buf,int n){
            if(index>=32768){
                int first=index&32767;
                if(first%GROUP!=0||first>=got.length||n!=SIZE)return;
                parity[first/GROUP]=Arrays.copyOfRange(buf,14,n+14);index=first;
            }else{
                if(index>=got.length||got[index]||n!=Math.min(SIZE,data.length-index*SIZE))return;
                System.arraycopy(buf,14,data,index*SIZE,n);got[index]=true;left--;
            }
            int base=index/GROUP*GROUP, end=Math.min(got.length,base+GROUP);
            byte[] p=parity[base/GROUP];
            if(p==null||left==0)return;
            int missing=-1;
            for(int i=base;i<end;i++)if(!got[i]){if(missing>=0)return;missing=i;}
            if(missing<0)return;
            for(int i=base;i<end;i++)if(i!=missing)
                for(int j=0;j<SIZE&&i*SIZE+j<data.length;j++)p[j]^=data[i*SIZE+j];
            System.arraycopy(p,0,data,missing*SIZE,Math.min(SIZE,data.length-missing*SIZE));
            got[missing]=true;left--;
        }
    }
    final LinkedHashMap<Long,Frame> queue=new LinkedHashMap<>();
    long floor;
    int waitMs=5;
    synchronized void receive(byte[] b,int length){
        if(length<=14||length>SIZE+14)return;
        ByteBuffer v=ByteBuffer.wrap(b);
        long seq=v.getLong();int size=v.getInt(),ix=v.getShort()&65535;
        if(seq<=floor||seq-floor>512||size<17||size>524305)return;
        Frame f=queue.get(seq);
        if(f==null){
            if(queue.size()>=10)queue.remove(queue.keySet().iterator().next());
            queue.put(seq,f=new Frame(size));
        }
        if(f.data.length!=size||f.left==0)return;
        f.put(ix,b,length-14);
        if(f.left==0)notifyAll();
    }
    synchronized byte[] take(long seq)throws InterruptedException{
        if(seq<=floor)return null;
        long deadline=System.nanoTime()+waitMs*1000000L;
        Frame f;
        while((f=queue.get(seq))==null||f.left!=0){
            long left=deadline-System.nanoTime();if(left<=0)break;
            wait(left/1000000L,(int)(left%1000000L));
        }
        floor=seq;queue.keySet().removeIf(k->k<=seq);
        boolean ok=f!=null&&f.left==0;
        if(!ok)waitMs=Math.min(12,waitMs+2);
        else if((seq&31)==0)waitMs=Math.max(2,waitMs-1);
        return ok?f.data:null;
    }
}
