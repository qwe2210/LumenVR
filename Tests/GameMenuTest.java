package studio.lumen.bridge;
import java.nio.*;
import java.util.*;

public final class GameMenuTest {
    static final int LEFT=145, RIGHT=221;
    static final byte[] packet=new byte[241];
    static final ByteBuffer b=ByteBuffer.wrap(packet).order(ByteOrder.LITTLE_ENDIAN);
    static void hand(int p,int buttons,float trigger,float grip,float x,float y){
        b.putFloat(p,trigger); b.putFloat(p+4,grip);
        b.putFloat(p+8,x); b.putFloat(p+12,y);
        b.putInt(p+16,24|buttons);
    }
    static void neutral(int p){
        assert b.getFloat(p)==0&&b.getFloat(p+4)==0;
        assert b.getFloat(p+8)==0&&b.getFloat(p+12)==0;
        assert b.getInt(p+16)==24;
    }
    public static void main(String[] args){
        GameMenu m=new GameMenu();m.reset();
        byte[] tracked=new byte[433];tracked[421]=23;
        m.navigate(true,false);m.filter(tracked,true);assert tracked[421]==55;
        m.reset();m.filter(tracked,false);assert tracked[421]==23;
        assert !m.seated();m.select(true);int savedPosture=m.posture;assert m.seated();
        m.select(true);assert m.posture!=savedPosture;
        m.reset();assert m.seated();
        m.select(false);assert !m.seated();
        byte[] pulse=ByteBuffer.allocate(17).order(ByteOrder.LITTLE_ENDIAN).put((byte)5).putInt(3)
            .putFloat(.4f).putFloat(50).putInt(50000).array();
        m.queue(pulse,100);assert m.take(0,110).getInt(13)==50000;assert m.take(1,111).getFloat(9)==50;
        assert m.take(1,112)==null;
        m.queue(pulse,200);assert m.take(0,500)==null;
        m.navigate(true,false);m.queue(pulse,500);assert m.take(1,501)==null;m.reset();
        m.queue(new byte[1],520);assert m.take(0,520)==null;
        assert !m.showSettings(true);
        assert m.navigate(true,false)&&m.showSettings(true)&&m.settings;
        assert !m.askToEnd()&&!m.confirm;
        assert m.navigate(false,true)&&m.open&&!m.settings;
        assert m.showSettings(true)&&m.navigate(true,false)&&!m.settings&&!m.open;
        m.vibration=false;m.reset();m.queue(pulse,700);assert m.take(0,701)==null;
        m.vibration=true;
        assert m.navigate(true,false)&&!m.askToEnd()&&m.confirm&&!m.showSettings(true);
        m.reset();
        Arrays.fill(packet,(byte)47);
        hand(LEFT,1,1,1,1,-1);hand(RIGHT,2,.81f,.5f,-1,.3f);
        byte[] before=packet.clone();
        assert !m.navigate(false,true);
        m.filter(packet,false);
        assert Arrays.equals(before,packet)&&!m.open&&!m.askToEnd();
        // One left Menu press opens. Neither hand sends gameplay actions.
        assert m.navigate(true,false)&&m.open;
        m.filter(packet,true);neutral(LEFT);neutral(RIGHT);
        for(int i=0;i<packet.length;i++)if(i<LEFT||i>=LEFT+20&&i<RIGHT)assert packet[i]==before[i];
        assert !m.navigate(false,false)&&m.open;
        assert !m.askToEnd()&&m.confirm;
        assert m.navigate(false,true)&&m.open&&!m.confirm;
        assert m.navigate(false,true)&&!m.open;
        // The B that dismissed the menu never reaches the game. A grip
        // held on the other hand does not stall unrelated actions.
        hand(LEFT,0,0,1,0,0);hand(RIGHT,2,.9f,0,0,0);
        m.filter(packet,true);neutral(LEFT);neutral(RIGHT);
        hand(LEFT,1,1,1,0,0);hand(RIGHT,2,.9f,0,0,0);
        m.filter(packet,false);neutral(RIGHT);
        assert b.getFloat(LEFT)==1&&b.getFloat(LEFT+4)==0&&b.getInt(LEFT+16)==25;
        hand(RIGHT,0,0,0,0,0);m.filter(packet,false);
        hand(RIGHT,2,.9f,0,0,0);m.filter(packet,false);
        assert b.getInt(RIGHT+16)==26&&b.getFloat(RIGHT)==.9f;
        assert m.navigate(true,false)&&m.open;
        hand(RIGHT,1,1,0,0,0);m.filter(packet,false);
        m.resume();hand(RIGHT,1,1,0,0,0);m.filter(packet,false);neutral(RIGHT);
        assert m.navigate(true,false)&&!m.askToEnd()&&m.askToEnd();
        m.reset();assert !m.open&&!m.confirm&&m.visibleSince<0;
        m.visible(1000,1);m.visible(2000,73);
        assert m.fps==72&&m.visibleSince==1000;
        m.visible(3000,73);assert m.fps==0;
        m.visible(3001,1);assert m.fps==-1&&m.visibleSince==1000;
        assert m.navigate(true,false)&&m.navigate(true,false)&&!m.open;
        for(int step:new int[]{7,11,14,17,28}){
            m.reset();long time=0;m.advance(time);
            assert m.navigate(true,false);
            m.advance(time+=step);assert m.opacity()>0&&m.opacity()<.1f&&!m.acceptsClick();
            while(time<95)m.advance(time+=step);
            float partial=m.opacity();assert partial>0&&partial<1;
            assert m.navigate(true,false)&&m.opacity()==partial;
            m.advance(time+=step);assert m.opacity()<partial&&m.drawing()&&!m.acceptsClick();
            hand(RIGHT,2,.9f,.2f,.4f,.3f);m.filter(packet,false);neutral(RIGHT);
            assert m.navigate(true,false);float prev=m.opacity();
            while(m.opacity()<1){
                m.advance(time+=step);
                assert m.opacity()>=prev&&m.opacity()<=1;
                prev=m.opacity();assert time<500;
            }
            assert m.acceptsClick();
            m.resume();long start=time;
            while(m.drawing()){
                m.advance(time+=step);assert m.opacity()<=prev&&!m.acceptsClick();
                prev=m.opacity();assert time-start<250;
            }
            assert time-start>=180&&time-start<=180+step;
            assert m.navigate(true,false);start=time;
            while(m.opacity()<1){m.advance(time+=step);assert time-start<300;}
            assert time-start>=230&&time-start<=230+step;
            assert !m.askToEnd()&&m.askToEnd()&&m.ending&&!m.acceptsClick();
            assert !m.navigate(true,false)&&!m.navigate(false,true);
            while(m.drawing()){m.advance(time+=step);assert time-start<520;}
            assert m.ending&&m.opacity()==0;
        }
        System.out.println("Menu fade-in, reversal, exit and input guards passed at five frame intervals");
        System.out.println("Game menu navigation, confirmation, input isolation, rearming, time and FPS passed");
    }
}
