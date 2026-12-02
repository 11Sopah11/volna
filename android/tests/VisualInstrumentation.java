package ru.volna.player;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.View;
import android.view.ViewGroup;
import java.util.concurrent.Callable;
import java.util.concurrent.atomic.AtomicReference;

/** Optional device regression on a test emulator, not packaged in the release. */
public final class VisualInstrumentation extends Instrumentation {
    @Override public void onCreate(Bundle arguments){super.onCreate(arguments);start();}
    @Override public void onStart(){
        Bundle report=new Bundle();int result=Activity.RESULT_CANCELED;
        try{verify();result=Activity.RESULT_OK;report.putString("stream","\nVOLNA_VISUAL_DEVICE_PASS\n");}
        catch(Throwable e){report.putString("stream","\nVOLNA_VISUAL_DEVICE_FAIL: "+android.util.Log.getStackTraceString(e));}
        finish(result,report);
    }
    private <T> T main(Callable<T> task){
        AtomicReference<T> answer=new AtomicReference<>();AtomicReference<Throwable> fail=new AtomicReference<>();
        runOnMainSync(()->{try{answer.set(task.call());}catch(Throwable e){fail.set(e);}});
        if(fail.get()!=null)throw new AssertionError(fail.get());return answer.get();
    }
    private void waitFor(String what,Callable<Boolean> check){
        long end=SystemClock.uptimeMillis()+24000;
        while(SystemClock.uptimeMillis()<end){if(main(check))return;SystemClock.sleep(75);}
        throw new AssertionError("Timed out: "+what);
    }
    private static void ok(boolean b,String msg){if(!b)throw new AssertionError(msg);}
    private static View find(View v,String name){
        if(name.contentEquals(v.getContentDescription()==null?"":v.getContentDescription()))return v;
        if(v instanceof ViewGroup){ViewGroup p=(ViewGroup)v;for(int i=0;i<p.getChildCount();i++){View found=find(p.getChildAt(i),name);if(found!=null)return found;}}
        return null;
    }
    private static int fill(View v){return ((GradientDrawable)((RippleDrawable)v.getBackground()).getDrawable(0)).getColor().getDefaultColor();}
    private static int glow(PlayerActivity a){return ((GradientDrawable)a.root.getBackground()).getColors()[0];}
    private static int checkPalette(PlayerActivity a){
        ok(a.d.fromCover,"active cover-derived palette");
        ok(fill(a.play)==a.d.accent,"play fill uses cover accent");
        ok(fill(find(a.root,"Предыдущий трек"))==a.d.controlFill(),"previous uses cover palette");
        ok(fill(find(a.root,"Следующий трек"))==a.d.controlFill(),"next uses cover palette");
        ok(fill(find(a.root,"Настройки"))==a.d.controlFill(),"toolbar uses cover palette");
        ok(a.seeker.getProgressTintList().getDefaultColor()==a.d.accent,"seek uses cover accent");
        ok(a.nowState.getCurrentTextColor()==a.d.vivid,"status chip uses the same palette");
        ok(a.bars.colors==a.d&&a.disc.colors==a.d,"record glow and spectrum use the same palette");
        ok(glow(a)==Design.mix(a.d.bg,a.d.accent,.25f),"top glow was replaced with the new gradient");
        return a.d.accent;
    }
    private void status(String s){Bundle b=new Bundle();b.putString("stream","\n"+s+"\n");sendStatus(1,b);}
    private void verify(){
        PlayerActivity a=(PlayerActivity)startActivitySync(new Intent(getTargetContext(),PlayerActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        waitFor("player connected",()->a.player!=null&&a.visible);
        main(()->{a.app.setting("track_accent",false);a.demo();return null;});
        waitFor("first demo and real cover",()->a.bars!=null&&a.player!=null&&a.player.playing&&a.player.cover!=null);
        main(()->{
            View root=a.root;View play=a.play;Bitmap original=a.player.cover;
            int before=fill(a.play),baseGlow=glow(a);
            Bitmap red=Bitmap.createBitmap(40,40,Bitmap.Config.ARGB_8888);red.eraseColor(0xffff2400);
            Bitmap blue=Bitmap.createBitmap(40,40,Bitmap.Config.ARGB_8888);blue.eraseColor(0xff007df0);
            a.player.cover=red;a.app.setting("track_accent",true);a.update();int warm=checkPalette(a),warmGlow=glow(a);
            a.player.cover=blue;a.update();int cool=checkPalette(a);
            ok(warm!=cool&&glow(a)!=warmGlow,"new album repaints controls and glow");
            ok(a.root==root&&a.play==play,"late artwork does not rebuild/scroll the player");
            a.navigate(PlayerActivity.LIB);ok(fill(a.miniPlay)==cool,"mini-player follows the current cover");a.navigate(PlayerActivity.NOW);
            a.app.setting("track_accent",false);a.player.cover=original;a.update();
            ok(fill(a.play)==before&&glow(a)==baseGlow&&!a.d.fromCover,"disabling album color restores the theme");
            return null;
        });
        status("PALETTE_DEVICE_PASS: late covers, controls, mini-player, gradient and fallback");
        waitFor("display frames for decoded audio",()->a.bars.main!=null&&a.bars.timeUs>200000);
        main(()->{
            ok(Math.abs(a.bars.timeUs-a.position()*1000)<220000,"visuals follow current audio, allowing emulator frame jitter");
            a.player.seek(10_000);return null;
        });
        waitFor("new visual position after seek",()->a.player.active.pendingSeek<0&&a.bars.timeUs>9_700_000&&a.bars.timeUs<18_000_000);
        main(()->{a.player.pause();return null;});
        waitFor("spectrum stops on pause",()->a.bars.timeUs<0&&!a.player.playing);
        status("AUDIO_CLOCK_DEVICE_PASS: demo frames, seek and pause on the display clock");
    }
}
