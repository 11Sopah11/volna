package ru.volna.player;

import android.media.AudioFormat;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Measurable fixtures for PCM timing and the vsync projection, without an Android runtime. */
public final class VisualTimingTest {
    static final long BASE=10_000_000_000L;
    static final long[] HITS={733_000,1_193_000,28_739_000};
    static void check(boolean ok,String message){if(!ok)throw new AssertionError(message);}
    static void near(long value,long wanted,long tolerance,String message){
        check(Math.abs(value-wanted)<=tolerance,message+": got "+value+", expected "+wanted+" ± "+tolerance);
    }
    static float burst(double t,double at){
        double x=(t-at)/.009;
        return (float)(.16*Math.cos(2*Math.PI*640*(t-at))*Math.exp(-x*x/2));
    }
    static float loud(AudioInspect.Frames f,long t){
        float v=0;for(int i=0;i<14;i++)v=Math.max(v,f.bandAt(t,i));return v;
    }
    static long peak(AudioInspect.Frames f,long hit){
        float max=-1;long best=0;
        for(long t=hit-42_000;t<=hit+42_000;t+=500){float v=loud(f,t);if(v>max){max=v;best=t;}}
        check(max>.40,"detect audible hit at "+hit);return best;
    }
    static AudioInspect.Result fixture(int rate){
        AudioInspect.Meter m=new AudioInspect.Meter(rate);
        for(int i=0;i<rate*29;i++){
            double t=i/(double)rate;float l=0;
            for(long hit:HITS)if(Math.abs(t-hit/1e6)<.06)l+=burst(t,hit/1e6);
            m.sample(l,0);
        }
        return m.finish();
    }
    static void clock(){
        SpectrumClock c=new SpectrumClock();check(c.at(BASE,5_000_000)==-1,"before a timestamp, no synthetic position");
        check(c.anchor(2_000_000,BASE,1,BASE),"valid audio timestamp");
        check(!c.needsSample(BASE+20_000_000)&&c.needsSample(BASE+43_000_000),"bounded clock sampling");
        near(c.at(BASE+16_666_666,5_000_000),2_016_667,0,"the display presents after UI draw starts");
        near(c.at(BASE+300_000_000,5_000_000),2_090_000,0,"stale anchors do not free-run");
        c.anchor(2_000_000,BASE,0,BASE);
        near(c.at(BASE+50_000_000,5_000_000),2_000_000,0,"audio clock stalled/paused");
        c.reset();check(c.at(BASE,5_000_000)==-1,"seek clears the old audio clock");
        c.anchor(4_990_000,BASE+100_000_000,1,BASE+100_000_000);
        near(c.at(BASE+116_000_000,5_000_000),4_999_999,0,"no prediction into the next repeat");
        c.anchor(13_000,BASE+125_000_000,1,BASE+125_000_000);
        near(c.at(BASE+142_000_000,5_000_000),30_000,0,"repeat uses the replacement anchor immediately");
        near(SpectrumClock.shifted(60_000,50,1_000_000),110_000,0,"advance only the display");
        near(SpectrumClock.shifted(24_000,-60,1_000_000),0,0,"negative offset and start clamp");
        near(SpectrumClock.shifted(980_000,50,1_000_000),999_999,0,"end clamp");
        check(SpectrumClock.shifted(-1,50,1_000_000)==-1,"offset does not reveal a pending seek");
    }
    static long simulateDisplay(AudioInspect.Result pcm,long intervalNs){
        SpectrumClock c=new SpectrumClock();int j=0;float max=0;long shown=0,error=0;
        for(long frameNs=BASE;j<HITS.length&&frameNs<BASE+29_000_000_000L;frameNs+=intervalNs){
            long actual=(frameNs+intervalNs-BASE)/1000;
            if(c.needsSample(frameNs))c.anchor(((frameNs-BASE)/1_000_000)*1000,frameNs,1,frameNs);
            long predicted=c.at(frameNs+intervalNs,29_000_000);
            near(predicted,actual,1_000,"quantized media samples projected onto display time");
            float v=loud(pcm,predicted);
            if(Math.abs(actual-HITS[j])<40_000&&v>max){max=v;shown=actual;}
            if(actual>HITS[j]+50_000){check(max>.40,"visible frame for hit "+j);error=Math.max(error,Math.abs(shown-HITS[j]));max=0;j++;}
        }
        check(j==HITS.length,"all fixture hits tested");return error;
    }
    static void packets(){
        int rate=48000;AudioInspect.Meter m=new AudioInspect.Meter(rate);
        ByteBuffer zero=ByteBuffer.allocate(rate/25*2).order(ByteOrder.LITTLE_ENDIAN);
        m.read(zero,1,AudioFormat.ENCODING_PCM_16BIT,0);
        AudioInspect.Frames early=m.snapshot();check(early.count>0,"one visible prefix before the full decode completes");
        float frozen=early.bandAt(8_000,13);int prior=early.count;
        ByteBuffer pcm=ByteBuffer.allocate(rate/10*2).order(ByteOrder.LITTLE_ENDIAN);
        for(int i=0;i<rate/10;i++)pcm.putShort((short)Math.round(32767*burst(i/(double)rate,.046)));
        pcm.flip();m.read(pcm,1,AudioFormat.ENCODING_PCM_16BIT,105_000);
        AudioInspect.Result r=m.finish();near(peak(r,151_000),151_000,8500,"decoder PTS gap preserved");
        check(early.count==prior&&early.bandAt(8_000,13)==frozen&&early.bandAt(151_000,13)==0,"the published prefix is immutable to readers");
        check(loud(r,105_000)<.06,"spectral silence remains silence before the hit");
    }
    public static void main(String[] a){
        clock();packets();long peakError=0,displayError=0;
        for(int rate:new int[]{44100,48000,96000}){
            AudioInspect.Result r=fixture(rate);
            for(long hit:HITS){
                peakError=Math.max(peakError,Math.abs(peak(r,hit)-hit));
                check(loud(r,hit+48_000)<.06,"no stored release tail after a short beat");
                check(r.bandAt(hit,20)==0,"stereo channels remain independent");
            }
            for(long interval:new long[]{16_666_667,11_111_111,8_333_333})displayError=Math.max(displayError,simulateDisplay(r,interval));
        }
        check(peakError<=8500,"centered peak error was "+peakError+" us");
        check(displayError<=17000,"display peak error was "+displayError+" us");
        System.out.printf("VISUAL_TIMING_PASS: max PCM center error %.2f ms; simulated 60/90/120 Hz peak error %.2f ms; pause/seek/repeat/PTS/prefix%n",peakError/1000.,displayError/1000.);
    }
}
