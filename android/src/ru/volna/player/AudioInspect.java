package ru.volna.player;

import android.content.res.AssetFileDescriptor;
import android.media.*;
import android.net.Uri;
import android.os.SystemClock;
import android.util.LruCache;
import java.nio.*;
import java.util.Arrays;
import java.util.concurrent.*;

/** Offline PCM analysis drives the spectrum at the actual playhead; never records the microphone. */
final class AudioInspect {
    static final int BARS=28,HOP=16,MAX=56000;
    static final long HOP_US=HOP*1000L;
    final Volna app;
    final ExecutorService thread=Executors.newSingleThreadExecutor();
    final LruCache<String,Result> cache=new LruCache<>(6);
    volatile long epoch;
    private volatile Preview preview;
    String inFlight="";
    Runnable done;
    AudioInspect(Volna a){app=a;}
    /** A published prefix of analysis. The worker only appends beyond count/hits. */
    static class Frames {
        final byte[] bars;final int count;final int[] pulses;final int hits;
        Frames(byte[] bars,int count,int[] pulses,int hits){this.bars=bars;this.count=count;this.pulses=pulses;this.hits=hits;}
        float bandAt(long us,int band){
            if(us<0||us>=count*HOP_US)return 0;
            int at=(int)(us/HOP_US),a=bars[at*BARS+band]&255;
            if(at+1==count)return a/255f;
            int b=bars[(at+1)*BARS+band]&255;
            return (a+(b-a)*(us%HOP_US)/(float)HOP_US)/255f;
        }
        float band(long ms,int j){return bandAt(ms*1000,j);}
        float pulseAt(long us){
            if(us<0||us>=count*HOP_US)return 0;
            int ms=(int)(us/1000),p=Arrays.binarySearch(pulses,0,hits,ms);if(p<0)p=-p-2;
            if(p<0)return 0;float x=(us-pulses[p]*1000L)/160000f;return x>=1?0:(1-x)*(1-x)*(1+.6f*x);
        }
    }
    static final class Result extends Frames {
        final float lufs,peak,gain;
        Result(byte[] bars,int[] pulses,float lufs,float peak,float gain){
            super(bars,bars.length/BARS,pulses,pulses.length);this.lufs=lufs;this.peak=peak;this.gain=gain;
        }
    }
    static final class Preview {
        final long job;final Frames frames;
        Preview(long job,Frames frames){this.job=job;this.frames=frames;}
    }
    Result get(Volna.Track t){return t==null?null:cache.get(t.id);}
    Frames visual(Volna.Track t){
        if(t==null)return null;
        Result complete=get(t);if(complete!=null)return complete;
        Preview p=preview;return p!=null&&p.job==epoch&&t.id.equals(inFlight)?p.frames:null;
    }
    void request(Volna.Track t,Runnable cb){
        if(t==null)return;
        if(cache.get(t.id)!=null){cb.run();return;}
        if(t.id.equals(inFlight)){done=cb;return;}
        long job=++epoch;inFlight=t.id;done=cb;preview=null;
        thread.execute(()->{
            if(epoch!=job)return;
            Result res=decode(t,job);
            app.main.post(()->{if(epoch!=job)return;inFlight="";preview=null;if(res!=null)cache.put(t.id,res);Runnable r=done;done=null;if(r!=null)r.run();});
        });
    }
    private static int value(MediaFormat f,String k,int or){return f.containsKey(k)?f.getInteger(k):or;}
    private Result decode(Volna.Track t,long job){
        MediaExtractor ex=new MediaExtractor();MediaCodec decoder=null;
        long end=SystemClock.elapsedRealtime()+60000;
        try{
            if(t.asset())try(AssetFileDescriptor fd=app.asset(t)){ex.setDataSource(fd.getFileDescriptor(),fd.getStartOffset(),fd.getLength());}
            else {Uri u=Uri.parse(t.id);if("file".equals(u.getScheme()))ex.setDataSource(u.getPath());else ex.setDataSource(app,u,null);}
            MediaFormat fmt=null;String mime="";
            for(int i=0;i<ex.getTrackCount();i++){
                MediaFormat f=ex.getTrackFormat(i);String type=f.getString(MediaFormat.KEY_MIME);
                if(type!=null&&type.startsWith("audio/")){fmt=f;mime=type;ex.selectTrack(i);break;}
            }
            if(fmt==null)return null;
            boolean raw="audio/raw".equals(mime);
            int rate=value(fmt,MediaFormat.KEY_SAMPLE_RATE,44100),ch=value(fmt,MediaFormat.KEY_CHANNEL_COUNT,2),enc=value(fmt,MediaFormat.KEY_PCM_ENCODING,2);
            Meter m=new Meter(rate);boolean sourceEnd=false,drained=false;int published=0;
            if(!raw){decoder=MediaCodec.createDecoderByType(mime);decoder.configure(fmt,null,null,0);decoder.start();}
            MediaCodec.BufferInfo info=new MediaCodec.BufferInfo();ByteBuffer temp=raw?ByteBuffer.allocate(262144):null;
            while(!drained&&epoch==job&&SystemClock.elapsedRealtime()<end&&m.count<MAX){
                if(raw){
                    temp.clear();int size=ex.readSampleData(temp,0);if(size<0)break;
                    temp.position(0);temp.limit(size);m.read(temp,ch,enc,ex.getSampleTime());ex.advance();
                    published=preview(m,job,published);continue;
                }
                if(!sourceEnd){
                    int slot=decoder.dequeueInputBuffer(3000);
                    if(slot>=0){ByteBuffer buf=decoder.getInputBuffer(slot);if(buf==null)break;
                        buf.clear();int n=ex.readSampleData(buf,0);
                        if(n<0){decoder.queueInputBuffer(slot,0,0,0,MediaCodec.BUFFER_FLAG_END_OF_STREAM);sourceEnd=true;}
                        else{decoder.queueInputBuffer(slot,0,n,Math.max(0,ex.getSampleTime()),0);ex.advance();}
                    }
                }
                int slot=decoder.dequeueOutputBuffer(info,3000);
                if(slot==MediaCodec.INFO_OUTPUT_FORMAT_CHANGED){
                    MediaFormat out=decoder.getOutputFormat();int r=value(out,MediaFormat.KEY_SAMPLE_RATE,rate);
                    ch=value(out,MediaFormat.KEY_CHANNEL_COUNT,ch);enc=value(out,MediaFormat.KEY_PCM_ENCODING,2);
                    if(m.rate!=r){m=new Meter(r);published=0;}
                }else if(slot>=0){
                    ByteBuffer buf=decoder.getOutputBuffer(slot);
                    if(buf!=null&&info.size>0){buf.position(info.offset);buf.limit(info.offset+info.size);m.read(buf,ch,enc,info.presentationTimeUs);published=preview(m,job,published);}
                    drained=(info.flags&MediaCodec.BUFFER_FLAG_END_OF_STREAM)!=0;decoder.releaseOutputBuffer(slot,false);
                }
            }
            return epoch==job&&m.frames>0?m.finish():null;
        }catch(Exception e){return null;}finally{if(decoder!=null)try{decoder.release();}catch(Exception ignored){}ex.release();}
    }
    private int preview(Meter m,long job,int published){
        if(epoch!=job||m.count==0||(published!=0&&m.count-published<8))return published;
        preview=new Preview(job,m.snapshot());return m.count;
    }
    static int clamp(int x,int lo,int hi){return Math.max(lo,Math.min(x,hi));}
    static float clamp(float x,float lo,float hi){return Math.max(lo,Math.min(x,hi));}
    static final class Biquad {
        final double b0,b1,b2,a1,a2;double z1,z2;
        Biquad(double b0,double b1,double b2,double a1,double a2){this.b0=b0;this.b1=b1;this.b2=b2;this.a1=a1;this.a2=a2;}
        double process(double x){double y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return y;}
        static Biquad shelf(int rate){double k=Math.tan(Math.PI*1681.974450955533/rate),q=.7071752369554196;
            double v=Math.pow(10,3.999843853973347/20),b=Math.pow(v,.499666774155),den=1+k/q+k*k;
            return new Biquad((v+b*k/q+k*k)/den,2*(k*k-v)/den,(v-b*k/q+k*k)/den,2*(k*k-1)/den,(1-k/q+k*k)/den);}
        static Biquad highpass(int rate){double k=Math.tan(Math.PI*38.13547087602444/rate),q=.5003270373238773,d=1+k/q+k*k;
            return new Biquad(1,-2,1,2*(k*k-1)/d,(1-k/q+k*k)/d);}
    }
    static final class Meter {
        final int rate,stride,halfWindow,window=512;
        static final float[] COS=new float[256],SIN=new float[256];
        static {for(int i=0;i<256;i++){double a=-2*Math.PI*i/512;COS[i]=(float)Math.cos(a);SIN[i]=(float)Math.sin(a);}}
        final Biquad sl,sr,hl,hr;
        final float[] l=new float[512],r=new float[512],re=new float[512],im=new float[512],win=new float[512];
        final int[] lo=new int[14],hi=new int[14];final float hz;
        byte[] bars=new byte[1024*BARS];int count=0;
        int[] pulses=new int[256];int hits=0;
        double[] blocks=new double[10000],prev=new double[4];int blockCount=0,interval=0,cursor=0,sub=0;
        int frames=0,spectrumFrames=0,at=0,last=-1000;boolean latched;
        long lastPacketUs=Long.MIN_VALUE;
        double part=0,total=0,bassFloor=0,lobe=0;float peak=0,avgL=0,avgR=0;
        Meter(int r0){
            rate=clamp(r0,8000,384000);stride=Math.max(1,rate/12500);hz=rate/(float)(stride*window);halfWindow=stride*window/2;
            sl=Biquad.shelf(rate);sr=Biquad.shelf(rate);hl=Biquad.highpass(rate);hr=Biquad.highpass(rate);
            for(int i=0;i<512;i++)win[i]=.5f-.5f*(float)Math.cos(2*Math.PI*i/(window-1));
            for(int j=0;j<14;j++){double f=40*Math.pow(140.,j/14.);lo[j]=clamp((int)(f/hz),1,254);hi[j]=clamp((int)Math.round(40*Math.pow(140.,(j+1)/14.)/hz),lo[j]+1,255);}
        }
        void read(ByteBuffer b,int channels,int encoding,long ptsUs){
            if(channels<1||channels>16)return;
            b.order(ByteOrder.LITTLE_ENDIAN);
            int sz=encoding==AudioFormat.ENCODING_PCM_FLOAT||encoding==AudioFormat.ENCODING_PCM_32BIT?4:
                encoding==AudioFormat.ENCODING_PCM_24BIT_PACKED?3:encoding==AudioFormat.ENCODING_PCM_8BIT?1:2;
            int bytesPerFrame=sz*channels,samples=b.remaining()/bytesPerFrame;
            if(samples==0)return;
            // Follow decoder timestamps at the start and at audible gaps, without adjusting
            // an otherwise continuous stream for packet rounding or repeated timestamps.
            if(ptsUs>lastPacketUs&&ptsUs>=0&&ptsUs<=MAX*HOP_US){
                long target=Math.round(ptsUs*(double)rate/1_000_000),gap=target-frames;
                if(gap>(frames==0?0:rate/200)){
                    while(frames<target&&count<MAX)sample(0,0);
                }else if(gap<-rate/200&&-gap<samples){
                    b.position(b.position()+(int)(-gap)*bytesPerFrame);
                }
                lastPacketUs=ptsUs;
            }
            while(b.remaining()>=bytesPerFrame&&count<MAX){float left=get(b,sz,encoding),right=channels>=2?get(b,sz,encoding):left;
                for(int j=2;j<channels;j++)get(b,sz,encoding);sample(left,right);}
        }
        float get(ByteBuffer b,int sz,int encoding){
            if(sz==1)return ((b.get()&255)-128)/128f;
            if(sz==2)return b.getShort()/32768f;
            if(sz==3){int n=(b.get()&255)|((b.get()&255)<<8)|(b.get()<<16);return n/8388608f;}
            return encoding==AudioFormat.ENCODING_PCM_FLOAT?clamp(b.getFloat(),-1,1):b.getInt()/2147483648f;
        }
        void sample(float a,float b){
            if(!Float.isFinite(a))a=0;if(!Float.isFinite(b))b=0;
            peak=Math.max(peak,Math.max(Math.abs(a),Math.abs(b)));double x=hl.process(sl.process(a)),y=hr.process(sr.process(b));double pow=x*x+y*y;
            total+=pow;part+=pow;
            if(++sub>=rate/10){prev[interval++%4]=part;sub=0;part=0;
                if(interval>=4&&blockCount<blocks.length)blocks[blockCount++]=(prev[0]+prev[1]+prev[2]+prev[3])/(4*(rate/10));}
            frames++;spectrumSample(a,b);
        }
        private void spectrumSample(float a,float b){
            spectrumFrames++;avgL+=a;avgR+=b;
            if(++cursor==stride){
                cursor=0;l[at]=avgL/stride;r[at]=avgR/stride;avgL=avgR=0;at=(at+1)&511;
                // A row describes the CENTER of the Hann window, not its trailing edge.
                // Use the absolute sample index to avoid accumulating hop rounding at 44.1 kHz.
                if(count<MAX&&spectrumFrames>=halfWindow+(count*(long)rate*HOP+500)/1000)feature();
            }
        }
        Frames snapshot(){return new Frames(bars,count,pulses,hits);}
        void fft(float[] data){
            for(int i=0;i<512;i++){int j=Integer.reverse(i)>>>23;re[j]=data[(at+i)&511]*win[i];im[j]=0;}
            for(int len=2;len<=512;len*=2){int step=512/len;
                for(int i=0;i<512;i+=len)for(int j=0,k=0;j<len/2;j++,k+=step){
                    int a=i+j,b=a+len/2;float u=COS[k],v=SIN[k],xr=re[b]*u-im[b]*v,xi=re[b]*v+im[b]*u;
                    re[b]=re[a]-xr;im[b]=im[a]-xi;re[a]+=xr;im[a]+=xi;
                }
            }
        }
        double reduce(float[] signal,int side){
            fft(signal);int start=count*BARS;
            for(int j=0;j<14;j++){
                float high=0;for(int k=lo[j];k<hi[j];k++)high=Math.max(high,re[k]*re[k]+im[k]*im[k]);
                double db=10*Math.log10(1e-9+high/16384.0);
                float level=clamp((float)(db+56)/51,0,1);
                bars[start+(side==0?13-j:14+j)]=(byte)Math.round(255*level);
            }
            double bass=0;
            for(int k=Math.max(1,Math.round(55/hz));k<=Math.max(1,Math.round(115/hz));k++)bass+=(re[k]*re[k]+im[k]*im[k])/16384.;
            return bass;
        }
        void feature(){
            if((count+1)*BARS>bars.length)bars=Arrays.copyOf(bars,Math.min(MAX*BARS,bars.length*2));
            double bass=Math.max(reduce(l,0),reduce(r,1));
            if(latched){lobe=Math.max(lobe,bass);if(bass<lobe*.65)latched=false;}
            else if(bass>Math.max(.00012,bassFloor*1.65)){
                latched=true;lobe=bass;int ms=count*HOP;
                if(ms-last>=240){if(hits==pulses.length)pulses=Arrays.copyOf(pulses,hits*2);pulses[hits++]=ms;last=ms;}
            }
            bassFloor+=.015*(bass-bassFloor);count++;
        }
        Result finish(){
            long hopNumerator=rate*(long)HOP;
            int needed=frames==0?0:(int)Math.min(MAX,1+(frames*1000L+hopNumerator-1)/hopNumerator);
            while(count<needed)spectrumSample(0,0); // complete the last centered windows, not the LUFS meter
            double abs=Math.pow(10,(-70+.691)/10),p=mean(abs),q=mean(Math.max(abs,p*.1));
            if(blockCount==0&&frames>0)q=total/frames;
            float lufs=(float)(-.691+10*Math.log10(Math.max(q,1e-20)));
            float gain=q<abs||peak<=0?1:Math.min(clamp((float)Math.pow(10,(-17-lufs)/20),.063f,3.4f),.86f/peak);
            return new Result(Arrays.copyOf(bars,count*BARS),Arrays.copyOf(pulses,hits),lufs,peak,gain);
        }
        double mean(double gate){int n=0;double a=0;for(int i=0;i<blockCount;i++)if(blocks[i]>=gate){a+=blocks[i];n++;}return n==0?0:a/n;}
    }
}
