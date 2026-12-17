package studio.lumen.bridge;

// Bound the number of decoded pictures retained after a radio burst. The
// decoder must see every P frame. Only its completed outputs may be skipped.
final class DesktopPacer {
    private final int[] slots=new int[3];
    private final long[] pts=new long[3];
    private int head,size,limit;
    private long next,step,age;
    void reset(boolean limited,boolean steady){
        head=size=0;
        next=0;
        limit=!limited?0:steady?3:2;
        step=steady?27778:0;
        age=steady?60000:25000;
    }
    boolean enabled(){return limit!=0;}
    int size(){return size;}
    long stamp(){return pts[head];}
    int pop(){
        int slot=slots[head];
        head=(head+1)%slots.length;
        size--;
        return slot;
    }
    int offer(int slot,long stamp){
        int discard=size==limit?pop():-1;
        int idx=(head+size)%slots.length;
        slots[idx]=slot;pts[idx]=stamp;size++;
        return discard;
    }
    boolean stale(long now){return size>1&&now-stamp()>age;}
    boolean ready(long now){
        if(size==0||now+4500<next)return false;
        // First output after a gap is immediate. Do not accumulate a time debt.
        next=(next==0||now-next>12000?now:next)+step;
        return true;
    }
}
