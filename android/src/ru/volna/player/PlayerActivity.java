package ru.volna.player;

import android.Manifest;
import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.*;
import android.graphics.drawable.*;
import android.media.AudioManager;
import android.net.Uri;
import android.os.*;
import android.text.TextUtils;
import android.util.Rational;
import android.view.*;
import android.view.inputmethod.InputMethodManager;
import android.widget.*;
import java.util.*;

public final class PlayerActivity extends Activity implements Volna.Listener {
    static final int NOW=0,LIB=1,SHOP=2,CONFIG=3,WORDS=4,EDITOR=5,FILES=21,FOLDER=22,LRC_FILE=23,LRC_SAVE=24;
    static final Typeface STRONG=Typeface.create("sans-serif-medium",0),NORMAL=Typeface.create("sans-serif",0),MONO=Typeface.create("sans-serif-monospace",0);
    final Handler ui=new Handler(Looper.getMainLooper());
    final VisualFrames visualFrames=new VisualFrames(this::drawVisuals);
    final ArrayList<Runnable> paletteBindings=new ArrayList<>();
    Bitmap paletteArt,miniPaletteArt;
    boolean coverPalette,miniCoverPalette;
    int spectrumOffsetMs;
    long recordFrameNs=-1;
    Volna app;PlaybackService player;Panels screens;Design d;
    int page=NOW,libraryTab=0;boolean bound,visible,tracking,renderedEmpty,pip;
    String filter="",usedId="",error="";Runnable pending;
    LinearLayout root,body,bottom;ScrollView scroll;
    Design.Record disc;Design.Spectrum bars;SeekBar seeker;
    ImageButton play,repeat,shuffle,heart,miniPlay,miniNext;
    TextView title,subtitle,clock,length,codec,miniTitle,miniSubtitle,nowState,index;
    ImageView miniArt;
    final Runnable controls=new Runnable(){@Override public void run(){if(!visible)return;update();ui.postDelayed(this,116);}};
    final ServiceConnection link=new ServiceConnection(){
        @Override public void onServiceConnected(ComponentName n,IBinder b){player=((PlaybackService.PlayerBinder)b).get();player.listener=PlayerActivity.this::signal;if(pending!=null){Runnable p=pending;pending=null;p.run();}signal();}
        @Override public void onServiceDisconnected(ComponentName n){player=null;signal();}
    };
    @Override public void onCreate(Bundle state){
        super.onCreate(state);app=(Volna)getApplication();screens=new Panels(this);setVolumeControlStream(AudioManager.STREAM_MUSIC);
        if(state!=null){page=state.getInt("page");if(page==EDITOR)page=WORDS;libraryTab=state.getInt("list");filter=state.getString("filter","");screens.fileTrack=state.getString("fileTrack","");screens.exportRaw=state.getString("exportRaw","");}
        if(Build.VERSION.SDK_INT>=30){getWindow().setDecorFitsSystemWindows(false);getWindow().setStatusBarContrastEnforced(false);getWindow().setNavigationBarContrastEnforced(false);}render();
    }
    @Override public void onSaveInstanceState(Bundle b){super.onSaveInstanceState(b);b.putInt("page",page);b.putInt("list",libraryTab);b.putString("filter",filter);b.putString("fileTrack",screens.fileTrack);if(screens.exportRaw.length()<65000)b.putString("exportRaw",screens.exportRaw);}
    @Override public void onStart(){super.onStart();visible=true;app.listen(this);bound=bindService(new Intent(this,PlaybackService.class),link,BIND_AUTO_CREATE);ui.post(controls);}
    @Override public void onStop(){super.onStop();visible=false;ui.removeCallbacks(controls);visualFrames.stop();app.unlisten(this);if(player!=null)player.listener=null;if(bound){unbindService(link);bound=false;}player=null;}
    @Override public void onConfigurationChanged(Configuration c){super.onConfigurationChanged(c);if(page!=EDITOR)render();}
    @Override public void onPictureInPictureModeChanged(boolean p,Configuration c){super.onPictureInPictureModeChanged(p,c);pip=p;render();}
    @Override public void onBackPressed(){if(page==EDITOR){if(!screens.exitEditor())navigate(WORDS);}else if(page!=NOW)navigate(NOW);else super.onBackPressed();}
    Volna.Track track(){return player!=null?player.current:app.find(app.prefs.getString("selected",""));}
    Bitmap art(){Volna.Track t=track();return player!=null?player.cover:app.cached(t);}
    long position(){return player==null?app.prefs.getLong("position",0):player.position();}
    long total(){Volna.Track t=track();return player!=null?player.duration():t==null?0:t.duration;}
    boolean active(){return player!=null&&(player.playing||player.want);}
    void withPlayer(Runnable r){if(player!=null)r.run();else pending=r;}
    void select(Volna.Track t,boolean open){if(t!=null)withPlayer(()->{player.select(t,true);if(open)navigate(NOW);});}
    void toggle(){if(track()==null&&app.tracks.isEmpty())addMenu();else withPlayer(()->player.toggle());}
    void demo(){select(app.demos(),true);}
    void navigate(int p){hideKeyboard();page=p;render();}
    void hideKeyboard(){View v=getCurrentFocus();if(v!=null)((InputMethodManager)getSystemService(INPUT_METHOD_SERVICE)).hideSoftInputFromWindow(v.getWindowToken(),0);}
    void signal(){
        if(!visible||root==null)return;Volna.Track t=track();String key=t==null?"":t.id;
        if(page==NOW&&!pip&&renderedEmpty!=(t==null)){render();return;}
        if(page==WORDS&&!key.equals(screens.lyricId))screens.loadLyrics();
        if(page!=NOW&&page<=SHOP&&t!=null&&miniPlay==null&&!pip){render();return;}
        if(pip)try{setPictureInPictureParams(pipParams());}catch(RuntimeException ignored){}
        update();if(player!=null&&!player.problem.isEmpty()&&!error.equals(player.problem)){error=player.problem;notifyUser(error);}else if(player!=null&&player.problem.isEmpty())error="";
    }
    @Override public void changed(int bits){
        if(!visible||root==null)return;
        if((bits&Volna.CATALOG)!=0&&page==SHOP)screens.catalogRows();
        if((bits&(Volna.LIBRARY|Volna.QUEUE))!=0&&page==LIB)screens.libraryRows();
        if((bits&Volna.LIBRARY)!=0&&page==NOW&&track()==null){render();return;}update();
    }
    void rerenderSettings(){int y=scroll==null?0:scroll.getScrollY();render();if(scroll!=null){ScrollView s=scroll;s.post(()->s.scrollTo(0,y));}}
    void render(){
        if(app==null)return;
        visualFrames.stop();recordFrameNs=-1;paletteBindings.clear();
        coverPalette=page==NOW&&app.on("track_accent",false);paletteArt=coverPalette?art():null;d=new Design(app,paletteArt,coverPalette);
        miniCoverPalette=false;miniPaletteArt=null;
        disc=null;bars=null;seeker=null;play=repeat=shuffle=heart=miniPlay=miniNext=null;title=subtitle=clock=length=codec=nowState=index=null;
        miniTitle=miniSubtitle=null;miniArt=null;scroll=null;tracking=false;
        root=col();root.setFocusableInTouchMode(true);recolor(()->root.setBackground(d.ambient()));
        if(Build.VERSION.SDK_INT<30)getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN|View.SYSTEM_UI_FLAG_LAYOUT_STABLE|View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION|(d.light?View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR|View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR:0));
        root.setOnApplyWindowInsetsListener((v,i)->{
            if(pip){v.setPadding(0,0,0,0);return i;}
            if(Build.VERSION.SDK_INT>=30){
                // PhoneWindow has no decor on the initial render. Use the attached view's controller.
                WindowInsetsController c=v.getWindowInsetsController();
                if(c!=null){int m=WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS|WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;c.setSystemBarsAppearance(d.light?m:0,m);}
                android.graphics.Insets a=i.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout()),b=i.getInsets(WindowInsets.Type.ime());v.setPadding(a.left,a.top,a.right,Math.max(a.bottom,b.bottom));
            }
            else v.setPadding(i.getSystemWindowInsetLeft(),i.getSystemWindowInsetTop(),i.getSystemWindowInsetRight(),i.getSystemWindowInsetBottom());return i;
        });
        setContentView(root);root.requestApplyInsets();
        if(pip){root.setGravity(Gravity.CENTER);root.setBackgroundColor(d.panel);root.addView(miniRow(true),size(-1,-2));update();return;}
        toolbar();body=col();root.addView(body,new LinearLayout.LayoutParams(-1,0,1));bottom=col();root.addView(bottom,size(-1,-2));
        if(page==NOW)now();else if(page==LIB)screens.library();else if(page==SHOP)screens.catalog();else if(page==CONFIG)screens.settings();else if(page==WORDS)screens.lyrics();else if(page==EDITOR)screens.editor();
        if(page<=SHOP){if(page!=NOW&&track()!=null)bottom.addView(miniRow(false),size(-1,61));nav();}update();
    }
    private void toolbar(){
        LinearLayout bar=row();bar.setPadding(dp(18),dp(7),dp(14),dp(7));root.addView(bar,size(-1,63));
        if(page>SHOP){bar.addView(icon(R.drawable.ic_back,"Назад",d.ink,d.card,this::onBackPressed),size(42,42));TextView top=text(page==CONFIG?"Настройки":page==WORDS?"Текст песни":"Редактор LRC",21,d.ink,true);top.setPadding(dp(12),0,0,0);bar.addView(top,new LinearLayout.LayoutParams(0,-2,1));return;}
        ImageView logo=new ImageView(this);bar.addView(logo,size(44,44));recolor(()->{
            logo.setImageResource(d.fromCover?R.drawable.ic_wave:R.drawable.ic_app);
            int pad=d.fromCover?dp(9):0;logo.setPadding(pad,pad,pad,pad);
            if(d.fromCover){logo.setColorFilter(d.vivid);logo.setBackground(background(d.controlFill(),13,d.controlEdge()));}
            else {logo.clearColorFilter();logo.setBackground(null);}
        });LinearLayout mark=col();mark.setPadding(dp(8),0,0,0);
        TextView brand=text("ВОЛНА",22,d.ink,true);brand.setLetterSpacing(.085f);mark.addView(brand);TextView strap=text("МУЗЫКА НА СВОЕЙ ЧАСТОТЕ",8,d.sub,true);strap.setLetterSpacing(.13f);mark.addView(strap);bar.addView(mark,new LinearLayout.LayoutParams(0,-2,1));
        bar.addView(transportIcon(R.drawable.ic_plus,"Добавить музыку",false,this::addMenu),margin(size(42,42),0,0,7,0));bar.addView(transportIcon(R.drawable.ic_settings,"Настройки",false,()->navigate(CONFIG)),size(42,42));
    }
    private void nav(){
        LinearLayout nav=row();nav.setPadding(dp(11),dp(5),dp(11),dp(3));nav.setBackgroundColor(d.panel);bottom.addView(nav,size(-1,63));line(bottom,0);
        String[] names={"Плеер","Медиатека","Скачать"};int[] icons={R.drawable.ic_vinyl,R.drawable.ic_tracks,R.drawable.ic_download};
        for(int i=0;i<3;i++){
            final int id=i;boolean hot=page==i;LinearLayout cell=col();cell.setGravity(Gravity.CENTER);cell.setContentDescription(names[i]);cell.setSelected(hot);
            cell.setOnClickListener(v->navigate(id));cell.setFocusable(true);
            ImageView glyph=new ImageView(this);glyph.setImageResource(icons[i]);cell.addView(glyph,size(20,20));TextView txt=text(names[i],12,hot?d.ink:d.sub,hot);txt.setPadding(0,dp(3),0,0);cell.addView(txt);
            recolor(()->{
                surface(cell,hot?Design.mix(d.card,d.accent,d.fromCover?.28f:.18f):Color.TRANSPARENT,14,hot?Design.alpha(d.accent,d.fromCover?111:75):0);
                glyph.setColorFilter(hot?d.vivid:d.sub);txt.setTextColor(hot?d.controlInk():d.sub);
            });
            nav.addView(cell,margin(new LinearLayout.LayoutParams(0,-1,1),3,1,3,3));
        }
    }
    private void now(){
        Volna.Track t=track();renderedEmpty=t==null;usedId=t==null?"":t.id;
        LinearLayout box=scroller(body,20,0,20,15);LinearLayout rail=row();rail.setPadding(dp(2),dp(4),dp(2),0);box.addView(rail,size(-1,34));
        nowState=chip(t==null?"●  ГОТОВА К ЭФИРУ":"●  НА ПАУЗЕ",true);rail.addView(nowState,size(-2,26));recolor(()->paintChip(nowState,true));rail.addView(new Space(this),new LinearLayout.LayoutParams(0,1,1));
        index=text("33⅓  RPM",10,d.sub,true);index.setTypeface(MONO);rail.addView(index);
        disc=new Design.Record(this);disc.art=art();disc.empty=app.sleeve;disc.sleeve=app.on("sleeve",true);
        recolor(()->{disc.colors=d;disc.invalidate();});
        int w=getResources().getConfiguration().screenWidthDp,h=getResources().getConfiguration().screenHeightDp;
        box.addView(disc,size(-1,Math.max(185,Math.min(350,Math.min(w-36,Math.max(205,h-(t==null?320:371)))))));
        if(t==null){
            TextView empty=text("Музыка в твоём ритме",26,d.ink,true);empty.setGravity(Gravity.CENTER);box.addView(empty);
            TextView hint=text("Открой папку или добавь аудиофайлы.\nПлеер работает и с выключенным экраном.",13,d.sub,false);hint.setGravity(Gravity.CENTER);hint.setLineSpacing(dp(3),1);box.addView(hint,margin(size(-1,-2),0,8,0,15));
            box.addView(button("Добавить музыку",R.drawable.ic_plus,true,this::addMenu),size(-1,49));box.addView(button(app.tracks.isEmpty()?"Послушать демо":"Открыть медиатеку",R.drawable.ic_play,false,app.tracks.isEmpty()?this::demo:()->navigate(LIB)),margin(size(-1,44),0,8,0,0));return;
        }
        LinearLayout names=row(),detail=col();names.setPadding(dp(2),dp(3),0,0);box.addView(names,size(-1,63));
        title=text(t.title,25,d.ink,true);single(title);subtitle=text(t.meta(),13,d.sub,false);single(subtitle);detail.addView(title);detail.addView(subtitle,margin(size(-1,-2),0,4,0,0));names.addView(detail,new LinearLayout.LayoutParams(0,-2,1));
        heart=transportIcon(R.drawable.ic_heart,"В избранное",false,()->app.star(track()));names.addView(heart,margin(size(42,42),7,0,7,0));names.addView(transportIcon(R.drawable.ic_lyrics,"Текст песни",false,()->navigate(WORDS)),size(42,42));
        LinearLayout label=row();TextView spec=text("СТЕРЕО  /  СПЕКТР",9,d.sub,true);spec.setLetterSpacing(.15f);label.addView(spec,new LinearLayout.LayoutParams(0,-2,1));codec=chip(t.format,false);label.addView(codec,size(-2,21));box.addView(label,margin(size(-1,24),2,4,2,1));
        bars=new Design.Spectrum(this);box.addView(bars,margin(size(-1,44),1,0,1,3));recolor(()->{bars.colors=d;bars.invalidate();});
        seeker=new SeekBar(this);seeker.setMax(10000);seeker.setContentDescription("Позиция трека");seeker.setPadding(dp(5),0,dp(5),0);recolor(this::seekColors);box.addView(seeker,size(-1,31));
        seeker.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
            public void onProgressChanged(SeekBar b,int v,boolean user){if(user&&clock!=null)clock.setText(Volna.clock(total()*v/10000));}
            public void onStartTrackingTouch(SeekBar b){tracking=true;}
            public void onStopTrackingTouch(SeekBar b){tracking=false;long to=total()*b.getProgress()/10000;withPlayer(()->player.seek(to));}
        });
        LinearLayout times=row();times.setPadding(dp(3),0,dp(3),0);clock=text("0:00",11,d.sub,true);clock.setTypeface(MONO);times.addView(clock,new LinearLayout.LayoutParams(0,-2,1));length=text("0:00",11,d.sub,true);length.setTypeface(MONO);times.addView(length);box.addView(times,size(-1,16));
        LinearLayout keys=row();keys.setGravity(Gravity.CENTER);box.addView(keys,margin(size(-1,76),0,5,0,0));
        shuffle=icon(R.drawable.ic_shuffle,"Перемешать",d.sub,0,()->withPlayer(()->player.shuffle()));control(keys,shuffle,44);
        control(keys,transportIcon(R.drawable.ic_prev,"Предыдущий трек",false,()->withPlayer(()->player.step(-1,false))),48);
        play=transportIcon(R.drawable.ic_play,"Воспроизвести",true,this::toggle);control(keys,play,63);play.setElevation(dp(3));
        control(keys,transportIcon(R.drawable.ic_next,"Следующий трек",false,()->withPlayer(()->player.step(1,false))),48);
        repeat=icon(R.drawable.ic_repeat,"Повторить трек",d.sub,0,()->withPlayer(()->player.repeat()));control(keys,repeat,44);
    }
    private void control(LinearLayout row,View v,int span){FrameLayout unit=new FrameLayout(this);row.addView(unit,new LinearLayout.LayoutParams(0,-1,1));unit.addView(v,new FrameLayout.LayoutParams(dp(span),dp(span),Gravity.CENTER));}
    private void seekColors(){if(seeker!=null){seeker.setProgressTintList(ColorStateList.valueOf(d.accent));seeker.setProgressBackgroundTintList(ColorStateList.valueOf(d.edge));seeker.setThumbTintList(ColorStateList.valueOf(d.vivid));}}
    private LinearLayout miniRow(boolean floating){
        LinearLayout b=row();b.setPadding(dp(12),dp(6),dp(9),dp(6));b.setBackgroundColor(d.panel);miniArt=cover(art(),11);b.addView(miniArt,size(floating?64:43,floating?64:43));
        LinearLayout letters=col();letters.setPadding(dp(10),0,dp(8),0);miniTitle=text("—",floating?17:14,d.ink,true);single(miniTitle);letters.addView(miniTitle);miniSubtitle=text("",12,d.sub,false);single(miniSubtitle);letters.addView(miniSubtitle);
        letters.setOnClickListener(v->navigate(NOW));b.addView(letters,new LinearLayout.LayoutParams(0,-2,1));
        if(!floating){
            miniPlay=icon(R.drawable.ic_play,"Воспроизвести",d.onAccent(),d.accent,this::toggle);b.addView(miniPlay,size(43,43));
            miniNext=icon(R.drawable.ic_next,"Следующий трек",d.ink,0,()->withPlayer(()->player.step(1,false)));b.addView(miniNext,size(43,43));
        }return b;
    }
    void enterMini(){
        if(track()==null){notifyUser("Сначала включи трек.");return;}
        if(!getPackageManager().hasSystemFeature(PackageManager.FEATURE_PICTURE_IN_PICTURE)){notifyUser("На этом устройстве мини-окно недоступно.");return;}
        if(player!=null)try{if(!enterPictureInPictureMode(pipParams()))notifyUser("Проверь разрешение «Картинка в картинке».");}catch(RuntimeException e){notifyUser("Android не разрешил открывать мини-окно.");}
    }
    PictureInPictureParams pipParams(){
        boolean playing=active();ArrayList<RemoteAction> list=new ArrayList<>();if(player!=null){
            list.add(remote(playing?R.drawable.ic_pause:R.drawable.ic_play,playing?"Пауза":"Играть",PlaybackService.TOGGLE,41));
            list.add(remote(R.drawable.ic_next,"Следующий трек",PlaybackService.NEXT,42));
            list.add(remote(app.on("repeat",false)?R.drawable.ic_repeat_on:R.drawable.ic_repeat,"Повтор трека",PlaybackService.REPEAT,43));}
        return new PictureInPictureParams.Builder().setAspectRatio(new Rational(2,1)).setActions(list).build();
    }
    private RemoteAction remote(int res,String text,String action,int code){return new RemoteAction(Icon.createWithResource(this,res),text,text,player.button(action,code));}
    private void recolor(Runnable paint){paletteBindings.add(paint);paint.run();}
    private void updateCoverPalette(Bitmap b){
        boolean follow=page==NOW&&app.on("track_accent",false);
        Bitmap photo=follow?b:null;
        if(coverPalette!=follow||paletteArt!=photo){
            coverPalette=follow;paletteArt=photo;d=new Design(app,photo,follow);
            for(Runnable paint:paletteBindings)paint.run();
        }
        if(miniPlay!=null){
            boolean miniFollow=app.on("track_accent",false);Bitmap miniPhoto=miniFollow?b:null;
            if(miniCoverPalette!=miniFollow||miniPaletteArt!=miniPhoto){
                miniCoverPalette=miniFollow;miniPaletteArt=miniPhoto;
                Design compact=new Design(app,miniPhoto,miniFollow);
                paintTransport(miniPlay,compact,true);
                surface(miniNext,compact.fromCover?compact.controlFill():Color.TRANSPARENT,13,compact.fromCover?compact.controlEdge():0);
                miniNext.setColorFilter(compact.controlInk());
            }
        }
    }
    private boolean showingVisuals(){return visible&&!pip&&page==NOW&&bars!=null&&player!=null&&player.playing&&player.active!=null;}
    private void record(long ms,float pulse){
        if(disc!=null&&(disc.ms!=ms||disc.pulse!=pulse)){disc.ms=ms;disc.pulse=pulse;disc.invalidate();}
    }
    private void drawVisuals(long frameNs,long presentationNs){
        if(!showingVisuals())return;
        PlaybackService.Deck deck=player.active,outgoing=player.tail;
        long at=deck.spectrumTime(presentationNs),before=outgoing==null?-1:outgoing.spectrumTime(presentationNs);
        long wave=SpectrumClock.shifted(at,spectrumOffsetMs,deck.duration()*1000);
        long tail=outgoing==null?-1:SpectrumClock.shifted(before,spectrumOffsetMs,outgoing.duration()*1000);
        AudioInspect.Frames next=app.analysis.visual(deck.t),old=outgoing==null?null:app.analysis.visual(outgoing.t);
        float incoming=outgoing==null?1f:player.fadeMix;
        bars.setFrame(next,wave,old,tail,incoming);
        if(recordFrameNs<0||frameNs-recordFrameNs>=29_000_000L){
            recordFrameNs=frameNs;float beat=0;
            if(app.on("pulse",true)){
                if(next!=null)beat=next.pulseAt(wave)*incoming;
                if(old!=null)beat=Math.max(beat,old.pulseAt(tail)*(1-incoming));
            }
            record(at>=0?at/1000:disc==null?0:disc.ms,beat);
        }
        visualFrames.start(root);
    }
    void update(){
        if(root==null)return;Volna.Track t=track();String id=t==null?"":t.id;Bitmap b=art();boolean a=active();
        updateCoverPalette(b);
        long pos=position(),dur=total();spectrumOffsetMs=app.option("spectrum_ms",0);
        if(disc!=null&&disc.art!=b){disc.art=b;disc.invalidate();}
        if(showingVisuals())visualFrames.start(root);
        else {
            visualFrames.stop();recordFrameNs=-1;record(pos,0);
            if(bars!=null)bars.setFrame(null,-1,null,-1,1);
        }
        if(t!=null){
            if(title!=null){set(title,t.title);set(subtitle,t.meta());set(codec,t.format);}
            if(heart!=null){boolean fav=app.favorites.contains(id);glyph(heart,fav?R.drawable.ic_heart_fill:R.drawable.ic_heart,fav?"Убрать из избранного":"В избранное");heart.setColorFilter(fav?d.vivid:d.softControl());}
            if(clock!=null&&!tracking)set(clock,Volna.clock(pos));if(length!=null)set(length,Volna.clock(dur));
            if(seeker!=null&&!tracking){int p=dur<1?0:(int)Math.min(10000,10000*pos/dur);if(p!=seeker.getProgress())seeker.setProgress(p);}
            if(nowState!=null)set(nowState,a?"●  СЕЙЧАС ИГРАЕТ":"●  НА ПАУЗЕ");
            if(index!=null)set(index,String.format(Locale.ROOT,"%02d / %02d",Math.max(1,app.tracks.indexOf(t)+1),app.tracks.size()));
        }
        if(play!=null)glyph(play,a?R.drawable.ic_pause:R.drawable.ic_play,a?"Пауза":"Воспроизвести");
        if(miniPlay!=null)glyph(miniPlay,a?R.drawable.ic_pause:R.drawable.ic_play,a?"Пауза":"Воспроизвести");
        if(shuffle!=null){boolean on=app.on("shuffle",false);shuffle.setColorFilter(on?d.vivid:d.softControl());shuffle.setSelected(on);}
        if(repeat!=null){boolean on=app.on("repeat",false);repeat.setColorFilter(on?d.vivid:d.softControl());glyph(repeat,on?R.drawable.ic_repeat_on:R.drawable.ic_repeat,on?"Повтор включён":"Повторить трек");repeat.setSelected(on);}
        if(miniTitle!=null){set(miniTitle,t==null?"Волна":t.title);set(miniSubtitle,t==null?"":t.artist);if(miniArt!=null&&miniArt.getTag()!=b){miniArt.setTag(b);miniArt.setImageBitmap(b==null?app.sleeve:b);}}
        if(page==WORDS)screens.mark(pos);if(page==EDITOR&&screens.editorTime!=null)set(screens.editorTime,"Позиция   "+Volna.clock(pos)+"  ·  "+Lyrics.stamp(pos));
        if(page==LIB&&!id.equals(usedId))screens.libraryRows();usedId=id;
    }
    private void glyph(ImageButton b,int id,String label){if(!Integer.valueOf(id).equals(b.getTag())){b.setImageResource(id);b.setTag(id);b.setContentDescription(label);}}
    void addMenu(){
        String[] actions={"Выбрать аудиофайлы","Открыть папку с музыкой","Послушать демо"};
        new AlertDialog.Builder(this).setTitle("Добавить музыку").setItems(actions,(a,b)->{
            if(b==2){demo();return;}Intent i=new Intent(b==0?Intent.ACTION_OPEN_DOCUMENT:Intent.ACTION_OPEN_DOCUMENT_TREE);
            if(b==0)i.addCategory(Intent.CATEGORY_OPENABLE).setType("audio/*").putExtra(Intent.EXTRA_ALLOW_MULTIPLE,true);
            i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            try{startActivityForResult(i,b==0?FILES:FOLDER);}catch(ActivityNotFoundException e){notifyUser("На устройстве нет системного выбора файлов.");}
        }).setNegativeButton("Отмена",null).show();
    }
    @Override protected void onActivityResult(int code,int result,Intent data){
        super.onActivityResult(code,result,data);if(result!=RESULT_OK||data==null)return;Uri one=data.getData();
        if(code==FILES||code==FOLDER){
            ArrayList<Uri> files=new ArrayList<>();if(data.getClipData()!=null)for(int i=0;i<data.getClipData().getItemCount();i++){Uri u=data.getClipData().getItemAt(i).getUri();if(u!=null)files.add(u);}
            if(one!=null&&!files.contains(one))files.add(one);int perms=data.getFlags()&Intent.FLAG_GRANT_READ_URI_PERMISSION;
            if(perms!=0)for(Uri u:files)try{getContentResolver().takePersistableUriPermission(u,perms);}catch(SecurityException ignored){}
            navigate(LIB);app.importMedia(files,code==FOLDER?one:null,this::notifyUser);
        }else if(code==LRC_FILE&&one!=null)screens.importLrc(one);else if(code==LRC_SAVE&&one!=null)screens.saveLrc(one);
    }
    void notifyUser(String s){if(!isFinishing())Toast.makeText(this,s,Toast.LENGTH_SHORT).show();}
    int dp(float x){return Math.round(getResources().getDisplayMetrics().density*x);}
    LinearLayout col(){LinearLayout q=new LinearLayout(this);q.setOrientation(LinearLayout.VERTICAL);return q;}
    LinearLayout row(){LinearLayout q=new LinearLayout(this);q.setOrientation(LinearLayout.HORIZONTAL);q.setGravity(Gravity.CENTER_VERTICAL);return q;}
    LinearLayout.LayoutParams size(int w,int h){return new LinearLayout.LayoutParams(w<0?w:dp(w),h<0?h:dp(h));}
    LinearLayout.LayoutParams margin(LinearLayout.LayoutParams p,int l,int t,int r,int b){p.setMargins(dp(l),dp(t),dp(r),dp(b));return p;}
    GradientDrawable background(int c,float r,int stroke){return Design.box(c,dp(r),stroke);}
    private void surface(View view,int fill,float radius,int stroke){
        view.setBackground(new RippleDrawable(ColorStateList.valueOf(Design.alpha(d.light?d.ink:Color.WHITE,34)),background(fill,radius,stroke),background(Color.WHITE,radius,0)));
    }
    void click(View view,int fill,float radius,int stroke,Runnable r){surface(view,fill,radius,stroke);if(r!=null){view.setOnClickListener(v->r.run());view.setFocusable(true);}}
    TextView text(CharSequence value,float size,int color,boolean strong){TextView t=new TextView(this);t.setText(value);t.setTextSize(size);t.setTextColor(color);t.setTypeface(strong?STRONG:NORMAL);t.setIncludeFontPadding(false);return t;}
    void single(TextView t){t.setMaxLines(1);t.setEllipsize(TextUtils.TruncateAt.END);}
    static void set(TextView t,CharSequence s){if(t!=null&&!TextUtils.equals(t.getText(),s))t.setText(s);}
    private void paintChip(TextView chip,boolean bright){
        chip.setTextColor(bright?d.vivid:d.sub);
        chip.setBackground(background(bright?Design.mix(d.card,d.accent,d.fromCover?.24f:.16f):d.card,8,bright?Design.alpha(d.accent,65):d.edge));
    }
    TextView chip(String text,boolean bright){TextView t=text(text,10,bright?d.vivid:d.sub,true);t.setLetterSpacing(.10f);t.setGravity(Gravity.CENTER);t.setPadding(dp(9),0,dp(9),0);paintChip(t,bright);return t;}
    private void paintTransport(ImageButton button,Design palette,boolean primary){
        surface(button,primary?palette.accent:palette.controlFill(),primary?100:13,primary?0:palette.controlEdge());
        button.setColorFilter(primary?palette.onAccent():palette.controlInk());
    }
    private ImageButton transportIcon(int res,String name,boolean primary,Runnable action){
        ImageButton b=icon(res,name,primary?d.onAccent():d.controlInk(),primary?d.accent:d.controlFill(),action);
        recolor(()->paintTransport(b,d,primary));return b;
    }
    ImageButton icon(int res,String name,int color,int fill,Runnable r){ImageButton b=new ImageButton(this);b.setImageResource(res);b.setTag(res);b.setContentDescription(name);b.setColorFilter(color);b.setScaleType(ImageView.ScaleType.CENTER_INSIDE);b.setPadding(dp(10),dp(10),dp(10),dp(10));click(b,fill,fill==d.accent?100:13,fill==d.card?d.edge:0,r);return b;}
    LinearLayout button(String caption,int res,boolean primary,Runnable r){
        LinearLayout b=row();b.setGravity(Gravity.CENTER);b.setPadding(dp(9),0,dp(9),0);b.setContentDescription(caption);int c=primary?d.onAccent():d.ink;
        if(res!=0){ImageView icon=new ImageView(this);icon.setImageResource(res);icon.setColorFilter(c);b.addView(icon,margin(size(17,17),0,0,7,0));}
        TextView label=text(caption,13,c,true);label.setGravity(Gravity.CENTER);single(label);b.addView(label,size(-2,-2));click(b,primary?d.accent:d.card,12,primary?0:d.edge,r);return b;
    }
    ImageView cover(Bitmap art,int r){ImageView i=new ImageView(this);i.setScaleType(ImageView.ScaleType.CENTER_CROP);i.setImageBitmap(art==null?app.sleeve:art);i.setBackground(background(d.card,r,0));i.setClipToOutline(true);i.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);return i;}
    void line(LinearLayout p,int at){View v=new View(this);v.setBackgroundColor(d.edge);p.addView(v,at,size(-1,1));}
    LinearLayout scroller(LinearLayout pane,int left,int top,int right,int b){scroll=new ScrollView(this);scroll.setClipToPadding(false);scroll.setVerticalScrollBarEnabled(false);pane.addView(scroll,size(-1,-1));LinearLayout inner=col();inner.setPadding(dp(left),dp(top),dp(right),dp(b));scroll.addView(inner,new ScrollView.LayoutParams(-1,-2));return inner;}
    EditText input(String hint,boolean secret){
        EditText e=new EditText(this);e.setSingleLine(true);e.setTextSize(15);e.setTextColor(d.ink);e.setHintTextColor(d.sub);e.setPadding(dp(13),0,dp(13),0);e.setHint(hint);e.setBackground(background(d.card,13,d.edge));
        e.setInputType(secret?android.text.InputType.TYPE_CLASS_TEXT|android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD:android.text.InputType.TYPE_CLASS_TEXT);e.setSelectAllOnFocus(false);return e;
    }
    void askNotification(){
        if(Build.VERSION.SDK_INT>=33&&checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED)requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},42);
        else {Intent i=new Intent(android.provider.Settings.ACTION_CHANNEL_NOTIFICATION_SETTINGS).putExtra(android.provider.Settings.EXTRA_APP_PACKAGE,getPackageName()).putExtra(android.provider.Settings.EXTRA_CHANNEL_ID,PlaybackService.CHANNEL);try{startActivity(i);}catch(Exception ignored){}}
    }
}
