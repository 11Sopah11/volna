package ru.volna.player;

import android.os.Build;
import android.view.Choreographer;
import android.view.Display;
import android.view.View;

/** Schedule only the animation on vsync, not the controls or the audio service. */
final class VisualFrames {
    interface Draw {void frame(long frameNs,long presentationNs);}
    private final Draw draw;
    private final Choreographer choreographer=Choreographer.getInstance();
    private final Choreographer.FrameCallback legacy=this::legacyFrame;
    private final Api33 modern;
    private boolean posted;
    private long intervalNs=16_666_667L;

    VisualFrames(Draw draw){this.draw=draw;modern=Build.VERSION.SDK_INT>=33?new Api33(this):null;}
    void start(View root){
        if(posted)return;
        if(modern==null){
            Display display=root.getDisplay();float hz=display==null?60:display.getRefreshRate();
            intervalNs=Float.isFinite(hz)&&hz>=24&&hz<=240?Math.round(1e9/hz):16_666_667L;
            choreographer.postFrameCallback(legacy);
        }else modern.post();
        posted=true;
    }
    void stop(){
        if(!posted)return;posted=false;
        if(modern==null)choreographer.removeFrameCallback(legacy);else modern.remove();
    }
    private void legacyFrame(long frameNs){
        // Older releases do not expose a FrameTimeline. Estimate the next display refresh.
        onFrame(frameNs,Math.max(frameNs+intervalNs,System.nanoTime()+intervalNs/2));
    }
    private void onFrame(long frameNs,long presentationNs){
        if(!posted)return;posted=false;draw.frame(frameNs,presentationNs);
    }
    private static final class Api33 {
        final VisualFrames owner;
        final Choreographer.VsyncCallback callback;
        Api33(VisualFrames owner){
            this.owner=owner;
            callback=data->owner.onFrame(data.getFrameTimeNanos(),data.getPreferredFrameTimeline().getExpectedPresentationTimeNanos());
        }
        void post(){owner.choreographer.postVsyncCallback(callback);}
        void remove(){owner.choreographer.removeVsyncCallback(callback);}
    }
}
