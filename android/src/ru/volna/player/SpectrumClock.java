package ru.volna.player;

/** Projects short, periodically refreshed media timestamps onto a monotonic display clock. */
final class SpectrumClock {
    static final long POLL_NS=42_000_000L, MAX_STEP_NS=90_000_000L;
    static final int MAX_OFFSET_MS=250;
    private long mediaUs=-1,anchorNs,nextPollNs;
    private float rate;

    void reset(){mediaUs=-1;nextPollNs=0;}
    boolean needsSample(long nowNs){return mediaUs<0||nowNs>=nextPollNs;}
    boolean anchor(long us,long ns,float speed,long sampledNs){
        if(us<0||ns<0||!Float.isFinite(speed)||speed<0||speed>4)return false;
        mediaUs=us;anchorNs=ns;rate=speed;nextPollNs=sampledNs+POLL_NS;return true;
    }
    long at(long presentationNs,long durationUs){
        if(mediaUs<0)return -1;
        long dt=Math.min(MAX_STEP_NS,Math.max(-MAX_STEP_NS,presentationNs-anchorNs));
        return bound(mediaUs+Math.round(dt*(double)rate/1000),durationUs);
    }
    static long shifted(long atUs,int offsetMs,long durationUs){
        if(atUs<0)return -1;
        int offset=Math.min(MAX_OFFSET_MS,Math.max(-MAX_OFFSET_MS,offsetMs));
        return bound(atUs+1000L*offset,durationUs);
    }
    private static long bound(long us,long durationUs){
        return Math.min(Math.max(0,durationUs-1),Math.max(0,us));
    }
}
