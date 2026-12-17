package studio.lumen.bridge;

public final class DesktopPacerTest {
    // At 72 Hz, deliver three frames together every six refreshes. The
    // receive queue must absorb this burst without buffering an entire cycle.
    public static void main(String[] args) {
        DesktopPacer p=new DesktopPacer();
        assert !p.enabled();
        p.reset(true,true);
        int presented=0;
        for(int tick=0;tick<720;tick++){
            long now=1000000+Math.round(tick*1e6/72.0);
            if(tick%6==0)for(int j=0;j<3;j++)assert p.offer(tick/2+j,now)==-1;
            assert !p.stale(now);
            if(p.ready(now)){
                assert tick%2==0;
                assert p.pop()==presented++;
                assert !p.ready(now);
            }
        }
        assert presented==360 && p.size()==0;
        assert p.offer(100,30000000)==-1;
        assert p.ready(30000000)&&p.pop()==100;
        p.reset(true,false);
        assert p.offer(0,0)==-1 && p.offer(1,1)==-1 && p.offer(2,2)==0;
        assert p.size()==2 && p.stale(26000) && p.pop()==1;
        assert !p.stale(26000) && p.ready(26000) && p.pop()==2;
        assert p.offer(99,27000)==-1;
        p.reset(false,false);
        assert !p.enabled() && p.size()==0 && !p.ready(27001);
        System.out.println("Desktop output pacing, burst limit, stale frame expiry and reset OK");
    }
}
