package ru.volna.player;

import android.app.*;
import android.content.*;
import android.content.pm.ServiceInfo;
import android.content.res.AssetFileDescriptor;
import android.graphics.Bitmap;
import android.media.*;
import android.media.audiofx.LoudnessEnhancer;
import android.media.session.*;
import android.net.Uri;
import android.os.*;
import java.util.*;

/** The foreground service owns decks and the MediaSession; Activity lifetime is irrelevant to playback. */
public final class PlaybackService extends Service implements Volna.Listener {
    static final String PLAY="ru.volna.player.PLAY", PAUSE="ru.volna.player.PAUSE", TOGGLE="ru.volna.player.TOGGLE",
        NEXT="ru.volna.player.NEXT", PREV="ru.volna.player.PREV", REPEAT="ru.volna.player.REPEAT", STOP="ru.volna.player.STOP";
    static final String CHANNEL="volna_playback";
    static final int NOTICE=210;
    final Handler h=new Handler(Looper.getMainLooper());
    final PlayerBinder binder=new PlayerBinder();
    final Random random=new Random();
    final AudioAttributes attrs=new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build();
    Volna app;
    AudioManager audio;
    NotificationManager notices;
    MediaSession session;
    AudioFocusRequest focus;
    PendingIntent open;
    Bitmap cover, miniCover;
    Deck active, next, tail;
    Volna.Track current;
    String problem="";
    boolean started, foreground, want, playing, focused, resumeFocus, duck, linked, announced, dead, opened;
    long restore, lastSave, fadeLength, fadeStart;
    float fadeMix=1f;
    Runnable listener;
    BroadcastReceiver noisy=new BroadcastReceiver(){@Override public void onReceive(Context c,Intent i){if(AudioManager.ACTION_AUDIO_BECOMING_NOISY.equals(i.getAction()))pause();}};
    final Runnable tick=new Runnable(){@Override public void run(){if(dead)return;pump();h.postDelayed(this,playing?38:400);}};

    public final class PlayerBinder extends Binder {PlaybackService get(){return PlaybackService.this;}}
    @Override public IBinder onBind(Intent intent){return binder;}
    @Override public void onCreate(){
        super.onCreate();app=(Volna)getApplication();audio=getSystemService(AudioManager.class);notices=getSystemService(NotificationManager.class);
        NotificationChannel c=new NotificationChannel(CHANNEL,"Воспроизведение",NotificationManager.IMPORTANCE_LOW);c.setDescription("Обложка и управление музыкой в фоне");c.setShowBadge(false);notices.createNotificationChannel(c);
        focus=new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN).setAudioAttributes(attrs).setWillPauseWhenDucked(false).setOnAudioFocusChangeListener(this::focusChanged,h).build();
        open=PendingIntent.getActivity(this,10,new Intent(this,PlayerActivity.class).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP|Intent.FLAG_ACTIVITY_SINGLE_TOP),PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT);
        session=new MediaSession(this,"Волна");session.setFlags(MediaSession.FLAG_HANDLES_MEDIA_BUTTONS|MediaSession.FLAG_HANDLES_TRANSPORT_CONTROLS);
        session.setSessionActivity(open);
        session.setCallback(new MediaSession.Callback(){
            @Override public void onPlay(){play();}
            @Override public void onPause(){pause();}
            @Override public void onSkipToNext(){step(1,false);}
            @Override public void onSkipToPrevious(){step(-1,false);}
            @Override public void onSeekTo(long to){seek(to);}
            @Override public void onStop(){stopPlayback();}
            @Override public void onCustomAction(String a,Bundle b){if(REPEAT.equals(a))repeat();}
        },h);
        IntentFilter f=new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY);
        if(Build.VERSION.SDK_INT>=33)registerReceiver(noisy,f,Context.RECEIVER_NOT_EXPORTED);else registerReceiver(noisy,f);
        app.listen(this);
        Volna.Track saved=app.find(app.prefs.getString("selected",""));
        if(saved!=null)select(saved,app.prefs.getLong("position",0),false);
        h.post(tick);
    }
    @Override public int onStartCommand(Intent i,int flags,int id){
        started=true;
        if(i!=null){String a=i.getAction();
            if(PLAY.equals(a))play();else if(PAUSE.equals(a))pause();else if(TOGGLE.equals(a))toggle();
            else if(NEXT.equals(a))step(1,false);else if(PREV.equals(a))step(-1,false);
            else if(REPEAT.equals(a))repeat();else if(STOP.equals(a))stopPlayback();
        }
        return START_NOT_STICKY;
    }
    private void keep(){if(started)return;try{startService(new Intent(this,PlaybackService.class));started=true;}catch(RuntimeException ignored){}}
    void signal(){if(listener!=null)listener.run();}
    long position(){return active!=null&&active.ready?active.position():restore;}
    long duration(){return active!=null&&active.ready?active.duration():current==null?0:current.duration;}
    boolean repeating(){return app.on("repeat",false);}
    boolean shuffled(){return app.on("shuffle",false);}
    void repeat(){app.setting("repeat",!repeating());}
    void shuffle(){app.setting("shuffle",!shuffled());}
    void select(Volna.Track t,boolean play){if(t!=null)select(t,0,play);}
    private void select(Volna.Track t,long from,boolean play){
        if(dead||t==null)return;
        if(play)keep();
        dropAll();want=play;playing=false;resumeFocus=false;problem="";current=t;
        restore=Math.max(0,Math.min(from,Math.max(0,t.duration-300)));
        if(play){opened=true;app.dequeue(t.id);}
        refreshArt();app.now(t,restore);
        active=new Deck(t);
        if(!active.prepare()){fail("Этот файл недоступен или его формат не поддерживается.");return;}
        if(play)publish(true);else publish(false);
    }
    void toggle(){if(playing||want)pause();else play();}
    void play(){
        if(dead)return;
        if(current==null){if(!app.tracks.isEmpty())select(app.tracks.get(0),true);return;}
        keep();opened=true;resumeFocus=false;
        if(active==null){select(current,restore,true);return;}
        want=true;publish(true);
        if(active.ready)begin();
    }
    private void begin(){
        if(!want||active==null||!active.ready||dead)return;
        if(!foreground&&!front()){fail("Android не разрешил фоновое воспроизведение. Откройте «Волну» и нажмите Play.");return;}
        if(!focused){
            focused=audio.requestAudioFocus(focus)==AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
            if(!focused){fail("Не удалось получить доступ к аудиовыходу.");return;}
        }
        try{
            active.configureGain();
            if(tail!=null&&tail.ready){tail.start();fade();}else active.volume(duck?.24f:1);
            active.start();playing=true;opened=true;app.heard(current);prepareNext();publish(true);
        }catch(RuntimeException e){fail("Не удалось начать воспроизведение.");}
    }
    void pause(){resumeFocus=false;halt(true);}
    private void halt(boolean releaseFocus){
        want=false;playing=false;
        if(active!=null)active.pause();if(tail!=null)tail.pause();
        if(releaseFocus)abandon();save();publish(opened);
    }
    private void focusChanged(int state){
        switch(state){
            case AudioManager.AUDIOFOCUS_GAIN:focused=true;duck=false;if(resumeFocus){resumeFocus=false;want=true;begin();}else fade();break;
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK:duck=true;fade();break;
            case AudioManager.AUDIOFOCUS_LOSS_TRANSIENT:resumeFocus=want||playing;halt(false);break;
            case AudioManager.AUDIOFOCUS_LOSS:resumeFocus=false;halt(true);break;
        }
    }
    private void abandon(){if(focused){audio.abandonAudioFocusRequest(focus);focused=false;}duck=false;}
    void seek(long to){
        if(current==null)return;dropTail();
        restore=Math.max(0,Math.min(to,Math.max(0,duration()-30)));
        if(active!=null&&active.ready){active.seek(restore);active.volume(duck?.24f:1);}
        app.now(current,restore);publish(opened);
    }
    private void save(){if(current!=null)app.now(current,position());}
    private Volna.Track choice(int direction,boolean wrap){
        if(direction>0)for(String id:app.queue){Volna.Track t=app.find(id);if(t!=null&&(current==null||!current.id.equals(t.id)))return t;}
        if(app.tracks.isEmpty())return null;
        if(current==null)return app.tracks.get(0);
        if(shuffled()&&direction>0&&app.tracks.size()>1){
            if(next!=null&&app.find(next.t.id)!=null)return next.t;
            int p=random.nextInt(app.tracks.size());for(int i=0;i<app.tracks.size();i++){Volna.Track t=app.tracks.get((p+i)%app.tracks.size());if(!t.id.equals(current.id))return t;}
        }
        if(direction<0&&shuffled())for(String id:app.history)if(!id.equals(current.id)){Volna.Track t=app.find(id);if(t!=null)return t;}
        if(direction>0&&current.order>0&&!current.album.isEmpty()){
            Volna.Track pick=null;for(Volna.Track t:app.tracks)if(sameAlbum(current,t)&&t.order>current.order&&(pick==null||t.order<pick.order))pick=t;
            if(pick!=null)return pick;
        }
        int here=app.tracks.indexOf(app.find(current.id));int j=here+direction;
        if(wrap&&app.tracks.size()>0)j=(j%app.tracks.size()+app.tracks.size())%app.tracks.size();
        return j>=0&&j<app.tracks.size()?app.tracks.get(j):null;
    }
    private static boolean sameAlbum(Volna.Track a,Volna.Track b){return a!=null&&b!=null&&!a.album.isEmpty()&&a.album.equalsIgnoreCase(b.album)&&a.artist.equalsIgnoreCase(b.artist);}
    void step(int dir,boolean automatic){
        if(current==null){play();return;}
        if(dir<0&&position()>3000){seek(0);return;}
        Volna.Track t=choice(dir,!automatic);
        if(t!=null){if(t.id.equals(current.id)){seek(0);play();}else select(t,0,true);}
        else if(automatic)pause();
    }
    private boolean gapless(){int mode=app.option("transition",0);return mode==1||(mode==0&&next!=null&&sameAlbum(current,next.t));}
    private void prepareNext(){
        if(dead||active==null||!active.ready||current==null||tail!=null)return;
        try{active.p.setLooping(repeating());}catch(RuntimeException ignored){}
        if(repeating()){dropNext();return;}
        Volna.Track t=choice(1,false);
        if(t==null||t.id.equals(current.id)){dropNext();return;}
        if(next==null||!t.id.equals(next.t.id)){
            dropNext();next=new Deck(t);
            if(!next.prepare()){next.close();next=null;}
        }
        linkNext();
    }
    private void linkNext(){
        if(active==null||!active.ready)return;
        boolean connect=next!=null&&next.ready&&gapless()&&!repeating();
        if(connect==linked)return;
        try{if(connect)next.volume(duck?.24f:1);active.p.setNextMediaPlayer(connect?next.p:null);linked=connect;}
        catch(RuntimeException ignored){linked=false;}
    }
    private void dropNext(){
        if(linked&&active!=null&&active.ready)try{active.p.setNextMediaPlayer(null);}catch(RuntimeException ignored){}
        linked=false;if(next!=null){next.close();next=null;}
    }
    private void dropTail(){if(tail!=null){tail.close();tail=null;fadeLength=0;}}
    private void dropAll(){dropNext();dropTail();if(active!=null){active.close();active=null;}}
    private void prepared(Deck d){
        if(d.closed||dead)return;
        d.ready=true;d.readDuration();d.configureGain();
        if(d==active){
            if(restore>0)d.seek(Math.min(restore,Math.max(0,d.duration()-30)));
            try{d.p.setLooping(repeating());}catch(RuntimeException ignored){}
            inspect(d);if(want)begin();else {prepareNext();publish(false);}
        }else if(d==next)linkNext();
    }
    private void inspect(Deck d){app.analysis.request(d.t,()->{if(!dead&&d==active&&!d.closed){d.configureGain();fade();signal();}});}
    private void finish(Deck d){
        if(dead||d.closed)return;
        if(d==tail){dropTail();fade();prepareNext();return;}
        if(d!=active)return;
        if(repeating()&&want){d.seek(0);begin();return;}
        if(!want&&!playing)return;
        if(next!=null&&next.ready){swap(false,0);return;}
        if(choice(1,false)!=null){step(1,true);return;}
        playing=false;want=false;d.seek(0);restore=0;abandon();app.now(current,0);publish(opened);
    }
    private void swap(boolean cross,long ms){
        Deck old=active,d=next;
        if(d==null||!d.ready)return;
        final boolean wasLinked=linked;
        linked=false;next=null;active=d;current=d.t;restore=0;
        if(cross){tail=old;fadeLength=ms;fadeStart=d.position();fadeMix=0;d.volume(0);}
        else if(old!=null){if(!wasLinked)try{old.p.setNextMediaPlayer(null);}catch(RuntimeException ignored){}old.close();}
        d.configureGain();
        try{if(!d.isPlaying())d.start();}catch(RuntimeException e){fail("Следующий трек не удалось запустить.");return;}
        app.now(current,0);app.dequeue(current.id);app.heard(current);refreshArt();inspect(d);
        fade();if(!cross)prepareNext();publish(true);
    }
    private void fade(){
        float u=duck?.24f:1;
        if(active==null||!active.ready)return;
        if(tail==null||fadeLength<=0){fadeMix=1;active.volume(u);return;}
        float f=AudioInspect.clamp((active.position()-fadeStart)/(float)fadeLength,0,1);fadeMix=f;
        tail.volume((1-f)*u);active.volume(f*u);
        if(f>=1){dropTail();prepareNext();}
    }
    private void pump(){
        if(playing&&active!=null&&active.ready){
            long now=SystemClock.elapsedRealtime();
            if(tail!=null)fade();
            else if(!repeating()&&next!=null&&next.ready&&!gapless()&&!linked){
                long len=Math.min(3000,Math.min(active.duration()/3,next.duration()/3));
                long rem=active.duration()-position();if(len>=180&&rem<=len&&rem>=180)swap(true,rem);
            }
            if(now-lastSave>=2500){lastSave=now;save();}
        }
    }
    private void fail(String msg){
        problem=msg;want=false;playing=false;resumeFocus=false;
        dropAll();abandon();app.now(current,restore);publish(opened);
    }
    private void refreshArt(){
        Volna.Track t=current;cover=app.cached(t);miniCover=null;metadata();
        app.artwork(t,b->{if(t==current&&!dead){cover=b;miniCover=null;metadata();publish(opened);}});
    }
    private Bitmap shrink(){
        if(miniCover!=null)return miniCover;
        Bitmap b=cover==null?app.sleeve:cover;if(b==null)return null;
        float f=Math.min(1f,320f/Math.max(b.getWidth(),b.getHeight()));
        miniCover=f<1?Bitmap.createScaledBitmap(b,Math.max(1,Math.round(b.getWidth()*f)),Math.max(1,Math.round(b.getHeight()*f)),true):b;
        return miniCover;
    }
    private void metadata(){
        if(session==null)return;
        MediaMetadata.Builder b=new MediaMetadata.Builder();
        if(current!=null){
            b.putString(MediaMetadata.METADATA_KEY_MEDIA_ID,current.id).putString(MediaMetadata.METADATA_KEY_TITLE,current.title)
                .putString(MediaMetadata.METADATA_KEY_ARTIST,current.artist).putString(MediaMetadata.METADATA_KEY_ALBUM,current.album)
                .putLong(MediaMetadata.METADATA_KEY_DURATION,duration());
            Bitmap artwork=shrink();if(artwork!=null)b.putBitmap(MediaMetadata.METADATA_KEY_ART,artwork);
        }
        session.setMetadata(b.build());
    }
    private void publish(boolean notify){
        if(session==null||dead)return;
        long actions=PlaybackState.ACTION_PLAY|PlaybackState.ACTION_PAUSE|PlaybackState.ACTION_PLAY_PAUSE|PlaybackState.ACTION_SKIP_TO_NEXT|
            PlaybackState.ACTION_SKIP_TO_PREVIOUS|PlaybackState.ACTION_SEEK_TO|PlaybackState.ACTION_STOP;
        int state=current==null?PlaybackState.STATE_NONE:playing?PlaybackState.STATE_PLAYING:want?PlaybackState.STATE_BUFFERING:PlaybackState.STATE_PAUSED;
        String repeatName=repeating()?"Повтор включён":"Повторить трек";
        PlaybackState.Builder s=new PlaybackState.Builder().setActions(actions).setState(state,position(),playing?1f:0f,SystemClock.elapsedRealtime());
        if(current!=null)s.addCustomAction(new PlaybackState.CustomAction.Builder(REPEAT,repeatName,repeating()?R.drawable.ic_repeat_on:R.drawable.ic_repeat).build());
        session.setPlaybackState(s.build());session.setActive(current!=null&&(opened||playing||want));
        if(current!=null&&notify){
            if(want||playing||resumeFocus){front();}
            else {
                if(foreground){stopForeground(STOP_FOREGROUND_DETACH);foreground=false;}
                try{notices.notify(NOTICE,notice());announced=true;}catch(RuntimeException ignored){}
            }
        }
        signal();
    }
    private boolean front(){
        if(current==null)return false;
        try{
            if(foreground){notices.notify(NOTICE,notice());return true;}
            if(Build.VERSION.SDK_INT>=29)startForeground(NOTICE,notice(),ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
            else startForeground(NOTICE,notice());
            foreground=true;announced=true;return true;
        }catch(RuntimeException e){return false;}
    }
    PendingIntent button(String action,int code){return PendingIntent.getService(this,code,new Intent(this,PlaybackService.class).setAction(action),PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE);}
    private Notification.Action action(String label,int ic,String command,int request){return new Notification.Action.Builder(android.graphics.drawable.Icon.createWithResource(this,ic),label,button(command,request)).build();}
    private Notification notice(){
        String sub=current.artist.isEmpty()?current.album:current.artist;
        Notification.MediaStyle style=new Notification.MediaStyle().setMediaSession(session.getSessionToken()).setShowActionsInCompactView(0,1,2);
        Notification.Builder b=new Notification.Builder(this,CHANNEL).setSmallIcon(R.drawable.ic_wave).setContentTitle(current.title)
            .setContentText(sub).setSubText("Волна").setContentIntent(open).setCategory(Notification.CATEGORY_TRANSPORT)
            .setVisibility(Notification.VISIBILITY_PUBLIC).setShowWhen(false).setOngoing(want||playing).setOnlyAlertOnce(true)
            .setColor(0xff747dff).setColorized(true).setStyle(style)
            .addAction(action("Предыдущий",R.drawable.ic_prev,PREV,11))
            .addAction(action((playing||want)?"Пауза":"Воспроизвести",(playing||want)?R.drawable.ic_pause:R.drawable.ic_play,TOGGLE,12))
            .addAction(action("Следующий",R.drawable.ic_next,NEXT,13))
            .addAction(action(repeating()?"Повтор включён":"Повторить трек",repeating()?R.drawable.ic_repeat_on:R.drawable.ic_repeat,REPEAT,14))
            .setDeleteIntent(button(STOP,15));
        Bitmap art=shrink();if(art!=null)b.setLargeIcon(art);
        return b.build();
    }
    void stopPlayback(){
        save();want=false;playing=false;resumeFocus=false;opened=false;
        dropAll();abandon();if(foreground){stopForeground(STOP_FOREGROUND_REMOVE);foreground=false;}
        if(announced){notices.cancel(NOTICE);announced=false;}
        session.setActive(false);started=false;stopSelf();signal();
    }
    @Override public void changed(int what){
        if(dead)return;
        if((what&Volna.SETTINGS)!=0){if(active!=null&&active.ready)active.configureGain();if(tail!=null)tail.configureGain();fade();}
        if((what&(Volna.SETTINGS|Volna.QUEUE|Volna.LIBRARY))!=0&&active!=null&&active.ready)prepareNext();
        if((what&Volna.SETTINGS)!=0)publish(opened);
    }
    @Override public void onDestroy(){
        save();dead=true;h.removeCallbacksAndMessages(null);app.unlisten(this);try{unregisterReceiver(noisy);}catch(Exception ignored){}
        dropAll();abandon();if(foreground)stopForeground(STOP_FOREGROUND_REMOVE);if(announced)notices.cancel(NOTICE);
        if(session!=null){session.setActive(false);session.release();session=null;}super.onDestroy();
    }
    final class Deck {
        final Volna.Track t;final SpectrumClock spectrumClock=new SpectrumClock();
        MediaPlayer p;boolean ready,closed;float level=1f;long pendingSeek=-1,lengthMs;LoudnessEnhancer enhance;int applied=Integer.MIN_VALUE;
        Deck(Volna.Track t){this.t=t;lengthMs=Math.max(1,t.duration);}
        boolean prepare(){
            try{
                p=new MediaPlayer();p.setAudioAttributes(attrs);p.setWakeMode(PlaybackService.this,PowerManager.PARTIAL_WAKE_LOCK);
                if(t.asset())try(AssetFileDescriptor a=app.asset(t)){p.setDataSource(a.getFileDescriptor(),a.getStartOffset(),a.getLength());}
                else {Uri u=Uri.parse(t.id);if("file".equals(u.getScheme()))p.setDataSource(u.getPath());else p.setDataSource(PlaybackService.this,u);}
                p.setOnPreparedListener(x->prepared(this));p.setOnCompletionListener(x->finish(this));
                p.setOnSeekCompleteListener(x->{pendingSeek=-1;spectrumClock.reset();if(this==active&&!closed&&!dead){save();publish(opened);}});
                p.setOnErrorListener((mp,what,extra)->{
                    if(this==active)fail("Не удалось открыть аудио. Проверьте файл или разрешение на чтение.");
                    else if(this==next)dropNext();else if(this==tail)dropTail();
                    return true;
                });
                p.prepareAsync();return true;
            }catch(Exception e){close();return false;}
        }
        void configureGain(){
            if(!ready||closed)return;
            AudioInspect.Result a=app.analysis.get(t);float gain=app.on("normalize",true)&&a!=null?a.gain:1;
            level=Math.min(1,gain);
            int mb=gain>1?Math.round(2000*(float)Math.log10(gain)):0;
            if(mb==applied)return;applied=mb;
            try{
                if(mb>0){if(enhance==null)enhance=new LoudnessEnhancer(p.getAudioSessionId());enhance.setTargetGain(mb);enhance.setEnabled(true);}
                else if(enhance!=null)enhance.setEnabled(false);
            }catch(RuntimeException ignored){}
        }
        void volume(float x){if(ready&&!closed)try{float v=level*x*AudioInspect.clamp(app.option("volume",100),0,100)/100f;p.setVolume(v,v);}catch(RuntimeException ignored){}}
        void close(){if(closed)return;closed=true;
            if(enhance!=null)try{enhance.release();}catch(Exception ignored){}
            if(p!=null)try{p.release();}catch(Exception ignored){}
        }
        void start(){if(ready&&!closed){spectrumClock.reset();p.start();}}
        void pause(){spectrumClock.reset();if(ready&&!closed)try{if(p.isPlaying())p.pause();}catch(RuntimeException ignored){}}
        boolean isPlaying(){try{return ready&&!closed&&p.isPlaying();}catch(RuntimeException e){return false;}}
        void seek(long to){spectrumClock.reset();if(ready&&!closed)try{pendingSeek=to;p.seekTo(to,MediaPlayer.SEEK_CLOSEST);}catch(RuntimeException ignored){pendingSeek=-1;}}
        long position(){if(pendingSeek>=0)return pendingSeek;try{return Math.max(0,p.getCurrentPosition());}catch(RuntimeException e){return 0;}}
        void readDuration(){try{int d=p.getDuration();if(d>0)lengthMs=d;}catch(RuntimeException ignored){}}
        long duration(){return lengthMs;}
        long spectrumTime(long presentationNs){
            if(!ready||closed||pendingSeek>=0)return -1;
            long now=System.nanoTime();
            if(spectrumClock.needsSample(now)){
                boolean anchored=false;
                try{
                    MediaTimestamp ts=p.getTimestamp();
                    // The original spelling works on API 26–28 as well as recent Android.
                    if(ts!=null)anchored=spectrumClock.anchor(ts.getAnchorMediaTimeUs(),ts.getAnchorSytemNanoTime(),ts.getMediaClockRate(),System.nanoTime());
                }catch(RuntimeException ignored){}
                if(!anchored)try{
                    long us=p.getCurrentPosition()*1000L,read=System.nanoTime();spectrumClock.anchor(us,read,1f,read);
                }catch(RuntimeException ignored){spectrumClock.reset();}
            }
            return spectrumClock.at(presentationNs,lengthMs*1000);
        }
    }
}
