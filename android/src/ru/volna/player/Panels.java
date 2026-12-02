package ru.volna.player;

import android.app.AlertDialog;
import android.content.*;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.text.*;
import android.view.*;
import android.view.inputmethod.EditorInfo;
import android.widget.*;
import java.util.*;
import java.util.regex.Pattern;

/** Secondary player surfaces, backed by the same app library, queue and catalogue. */
final class Panels {
    final PlayerActivity a;final Volna app;final Lyrics lyrics;
    TextView libCount,editorTime,lyricInfo;
    EditText query,editor;
    ListView libraryList;
    ScrollView catalogScroll,lyricScroll;
    LinearLayout downloads,lyricRows;
    TextView catalogCount;
    final ArrayList<Volna.Track> filtered=new ArrayList<>();
    final ArrayList<TextView> verses=new ArrayList<>();
    BaseAdapter libraryAdapter;
    Lyrics.Text loaded=new Lyrics.Text("","");
    boolean lyricWorking=false,catalogPosted=false;
    int marked=-1;
    String lyricId="",fileTrack="",exportRaw="",startText="";
    Volna.Track editTrack;
    Panels(PlayerActivity a){this.a=a;app=a.app;lyrics=new Lyrics(app);}
    Design d(){return a.d;}
    int dp(float n){return a.dp(n);}
    TextView text(String s,float z,int ink,boolean strong){return a.text(s,z,ink,strong);}
    private LinearLayout pad(LinearLayout v,int l,int t,int r,int b){v.setPadding(dp(l),dp(t),dp(r),dp(b));return v;}
    private void gap(LinearLayout v,int h){v.addView(new Space(a),a.size(1,h));}
    private void paragraph(LinearLayout v,String s,int z,int ink){TextView t=text(s,z,ink,false);t.setLineSpacing(dp(3),1f);v.addView(t,a.size(-1,-2));}
    private TextView eyebrow(String label){TextView t=text(label,10,d().vivid,true);t.setLetterSpacing(.16f);return t;}
    private void heading(LinearLayout box,String small,String title,String detail){
        box.addView(eyebrow(small),a.margin(a.size(-1,-2),0,3,0,5));box.addView(text(title,28,d().ink,true),a.size(-1,-2));
        if(!detail.isEmpty()){gap(box,6);paragraph(box,detail,13,d().sub);}
    }
    private LinearLayout block(LinearLayout out){
        LinearLayout g=pad(a.col(),13,12,13,12);g.setBackground(a.background(d().card,14,d().edge));out.addView(g,a.margin(a.size(-1,-2),0,0,0,9));return g;
    }
    private void empty(LinearLayout p,String title,String details,String action,Runnable r){
        LinearLayout v=pad(a.col(),17,16,17,16);v.setBackground(a.background(d().panel,16,d().edge));p.addView(v,a.margin(a.size(-1,-2),0,10,0,8));
        v.addView(text(title,16,d().ink,true),a.size(-1,-2));gap(v,7);paragraph(v,details,13,d().sub);
        if(r!=null){gap(v,12);v.addView(a.button(action,R.drawable.ic_plus,true,r),a.size(-1,42));}
    }
    private void section(LinearLayout box,String name){box.addView(eyebrow(name.toUpperCase(Locale.ROOT)),a.margin(a.size(-1,-2),0,11,0,9));}
    private void pair(LinearLayout box,String l,int li,boolean primary,Runnable lr,String r,int ri,Runnable rr){
        LinearLayout row=a.row();box.addView(row,a.margin(a.size(-1,44),0,8,0,0));
        row.addView(a.button(l,li,primary,lr),a.margin(new LinearLayout.LayoutParams(0,-1,1),0,0,4,0));row.addView(a.button(r,ri,false,rr),a.margin(new LinearLayout.LayoutParams(0,-1,1),4,0,0,0));
    }
    void library(){
        LinearLayout top=pad(a.col(),19,4,19,7);a.body.addView(top,a.size(-1,-2));heading(top,"СВОИ ЗАПИСИ","Медиатека","");
        libCount=text("",12,d().sub,false);top.addView(libCount,a.margin(a.size(-1,-2),0,5,0,9));
        EditText f=a.input("Поиск по медиатеке",false);f.setText(a.filter);top.addView(f,a.size(-1,43));f.setImeOptions(EditorInfo.IME_ACTION_SEARCH);
        f.addTextChangedListener(new TextWatcher(){public void beforeTextChanged(CharSequence s,int st,int n,int p){}public void onTextChanged(CharSequence s,int st,int b,int c){a.filter=s.toString();libraryRows();}public void afterTextChanged(Editable x){}});
        f.setOnEditorActionListener((v,n,e)->{if(n==EditorInfo.IME_ACTION_SEARCH){a.hideKeyboard();return true;}return false;});
        HorizontalScrollView h=new HorizontalScrollView(a);h.setHorizontalScrollBarEnabled(false);h.setClipToPadding(false);top.addView(h,a.margin(a.size(-1,43),0,8,0,0));
        LinearLayout choices=a.row();h.addView(choices,new HorizontalScrollView.LayoutParams(-2,-1));
        String[] labels={"Все","Избранное","Очередь","Недавние"};
        for(int i=0;i<labels.length;i++){int n=i;choices.addView(a.button(labels[i],0,a.libraryTab==i,()->{a.libraryTab=n;a.navigate(PlayerActivity.LIB);}),a.margin(a.size(-2,36),0,0,7,0));}
        if(a.libraryTab==2&&!app.queue.isEmpty()){
            LinearLayout row=a.row();row.addView(text("Нажми ⋮, чтобы изменить порядок",12,d().sub,false),new LinearLayout.LayoutParams(0,-2,1));row.addView(a.button("Очистить",0,false,()->new AlertDialog.Builder(a).setTitle("Очистить очередь?").setPositiveButton("Очистить",(x,y)->app.clearQueue()).setNegativeButton("Отмена",null).show()),a.size(82,34));top.addView(row,a.size(-1,40));
        }
        android.widget.FrameLayout area=new android.widget.FrameLayout(a);a.body.addView(area,new LinearLayout.LayoutParams(-1,0,1));
        LinearLayout blank=pad(a.col(),19,0,19,6);area.addView(blank,new android.widget.FrameLayout.LayoutParams(-1,-1));
        String[] info={"Выбери файлы или папку с музыкой, чтобы добавить треки.","Нажми на сердечко рядом с треком.","В меню трека выбери «Добавить в очередь».","Прослушанные треки появятся здесь."};
        empty(blank,a.filter.isEmpty()?"Здесь пока пусто":"Ничего не найдено",a.filter.isEmpty()?info[a.libraryTab]:"Попробуй другой запрос.","Добавить музыку",a.libraryTab==0&&a.filter.isEmpty()?a::addMenu:null);
        libraryList=new ListView(a);libraryList.setDivider(null);libraryList.setPadding(dp(18),dp(3),dp(18),dp(8));libraryList.setClipToPadding(false);libraryList.setVerticalScrollBarEnabled(false);
        area.addView(libraryList,new android.widget.FrameLayout.LayoutParams(-1,-1));libraryList.setEmptyView(blank);
        libraryAdapter=new BaseAdapter(){public int getCount(){return filtered.size();}public Object getItem(int n){return filtered.get(n);}public long getItemId(int n){return filtered.get(n).id.hashCode();}
            public View getView(int n,View v,ViewGroup p){return trackRow(filtered.get(n),n);}};
        libraryList.setAdapter(libraryAdapter);libraryRows();
    }
    void libraryRows(){
        if(libraryList==null||a.page!=PlayerActivity.LIB||libraryAdapter==null)return;filtered.clear();
        String f=Catalog.lower(a.filter.trim());
        Collection<Volna.Track> items;
        if(a.libraryTab==2||a.libraryTab==3){ArrayList<Volna.Track> q=new ArrayList<>();for(String id:a.libraryTab==2?app.queue:app.history){Volna.Track t=app.find(id);if(t!=null)q.add(t);}items=q;}else items=app.tracks;
        for(Volna.Track t:items)if((a.libraryTab!=1||app.favorites.contains(t.id))&&(f.isEmpty()||Catalog.lower(t.title+" "+t.meta()).contains(f)))filtered.add(t);
        PlayerActivity.set(libCount,app.importing?"Добавляю аудиофайлы…":"Треков в списке: "+filtered.size());libraryAdapter.notifyDataSetChanged();
    }
    private View trackRow(Volna.Track t,int index){
        LinearLayout outer=pad(a.col(),0,0,0,7);LinearLayout row=pad(a.row(),8,7,5,7);outer.addView(row,a.size(-1,67));
        boolean playing=a.track()!=null&&t.id.equals(a.track().id);
        a.click(row,playing?Design.mix(d().card,d().accent,.15f):d().card,14,playing?Design.alpha(d().accent,124):d().edge,()->a.select(t,true));row.setOnLongClickListener(v->{trackActions(t);return true;});
        ImageView photo=a.cover(app.cached(t),8);row.addView(photo,a.size(51,51));app.artwork(t,b->{if(b!=null)photo.setImageBitmap(b);});
        LinearLayout details=pad(a.col(),10,0,3,0);TextView name=text(t.title,15,playing?d().vivid:d().ink,true);a.single(name);details.addView(name);
        String meta=(a.libraryTab==2?(index+1)+" · ":"")+t.meta()+" · "+Volna.clock(t.duration);TextView by=text(meta,11,d().sub,false);a.single(by);details.addView(by,a.margin(a.size(-1,-2),0,4,0,0));
        row.addView(details,new LinearLayout.LayoutParams(0,-2,1));
        if(app.favorites.contains(t.id)){ImageView heart=new ImageView(a);heart.setImageResource(R.drawable.ic_heart_fill);heart.setColorFilter(d().vivid);row.addView(heart,a.size(15,15));}
        row.addView(a.icon(R.drawable.ic_more,"Действия: "+t.title,d().sub,0,()->trackActions(t)),a.size(42,44));return outer;
    }
    private void trackActions(Volna.Track t){
        boolean q=app.queue.contains(t.id);ArrayList<String> labels=new ArrayList<>();ArrayList<Runnable> acts=new ArrayList<>();
        labels.add("Воспроизвести");acts.add(()->a.select(t,true));labels.add(app.favorites.contains(t.id)?"Убрать из избранного":"В избранное");acts.add(()->app.star(t));
        labels.add(q?"Убрать из очереди":"Добавить в очередь");acts.add(()->{if(q)app.dequeue(t.id);else{app.enqueue(t);a.notifyUser("Добавлено в очередь");}});
        if(q){labels.add("Переместить выше");acts.add(()->app.moveQueue(t,-1));labels.add("Переместить ниже");acts.add(()->app.moveQueue(t,1));}
        labels.add("Убрать из медиатеки");acts.add(()->new AlertDialog.Builder(a).setTitle("Убрать трек?").setMessage("Файл на телефоне не будет удалён.").setPositiveButton("Убрать",(x,y)->app.remove(t)).setNegativeButton("Отмена",null).show());
        new AlertDialog.Builder(a).setTitle(t.title).setItems(labels.toArray(new String[0]),(x,y)->acts.get(y).run()).setNegativeButton("Отмена",null).show();
    }
    void catalog(){
        LinearLayout top=pad(a.col(),19,5,19,5);a.body.addView(top,a.size(-1,-2));heading(top,"КАТАЛОГ  /  MP3","Яндекс Музыка","320 кбит/с в приоритете · только полные треки");
        gap(top,11);boolean has=!app.catalog.token().isEmpty();
        LinearLayout url=a.row();url.addView(a.chip(has?"●  ТОКЕН ДОБАВЛЕН":"○  НУЖЕН OAUTH-ТОКЕН",has),new LinearLayout.LayoutParams(0,dp(31),1));
        String caption=has?"Изменить токен":"Добавить токен";url.addView(a.button(caption,0,false,this::tokenDialog),a.margin(a.size(-2,37),7,0,0,0));top.addView(url,a.size(-1,38));
        LinearLayout search=a.row();query=a.input("Исполнитель или трек",false);query.setText(app.catalog.query);query.setImeOptions(EditorInfo.IME_ACTION_SEARCH);
        query.setFilters(new InputFilter[]{new InputFilter.LengthFilter(340)});query.setOnEditorActionListener((v,n,e)->{if(n==EditorInfo.IME_ACTION_SEARCH){search();return true;}return false;});
        search.addView(query,new LinearLayout.LayoutParams(0,-1,1));search.addView(a.button("Найти",0,true,this::search),a.margin(a.size(77,-1),7,0,0,0));top.addView(search,a.margin(a.size(-1,46),0,9,0,6));
        catalogScroll=new ScrollView(a);catalogScroll.setVerticalScrollBarEnabled(false);downloads=pad(a.col(),19,0,19,13);catalogScroll.addView(downloads,new ScrollView.LayoutParams(-1,-2));a.body.addView(catalogScroll,new LinearLayout.LayoutParams(-1,0,1));catalogRowsNow();
    }
    private void search(){a.hideKeyboard();app.catalog.search(query.getText().toString());if(app.catalog.token().isEmpty())tokenDialog();else catalogScroll.scrollTo(0,0);}
    private void tokenDialog(){
        boolean has=!app.catalog.token().isEmpty();LinearLayout p=pad(a.col(),20,14,20,7);paragraph(p,"Вставь свой OAuth-токен для доступа к каталогу. Он хранится в зашифрованном виде на этом устройстве.",13,d().sub);gap(p,12);
        EditText token=a.input("OAuth-токен",true);token.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);token.setFilters(new InputFilter[]{new InputFilter.LengthFilter(1024)});p.addView(token,a.size(-1,48));
        AlertDialog.Builder maker=new AlertDialog.Builder(a).setTitle("Токен Яндекс Музыки").setView(p).setPositiveButton("Сохранить",null).setNegativeButton("Отмена",null);
        if(has)maker.setNeutralButton("Удалить",(x,y)->{app.catalog.token("");a.render();});
        AlertDialog q=maker.create();q.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);q.show();q.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            String t=token.getText().toString().trim();if(!Catalog.valid(t)||!app.catalog.token(t)){token.setError("Нужен корректный токен без пробелов");return;}
            if(query!=null)app.catalog.query=query.getText().toString().trim();q.dismiss();a.hideKeyboard();a.render();
        });
    }
    void catalogRows(){
        if(a.page!=PlayerActivity.SHOP||downloads==null||catalogPosted)return;
        catalogPosted=true;a.ui.post(()->{catalogPosted=false;if(a.page==PlayerActivity.SHOP&&downloads!=null)catalogRowsNow();});
    }
    private void catalogRowsNow(){
        int old=catalogScroll.getScrollY();downloads.removeAllViews();Catalog c=app.catalog;
        if(c.searching){empty(downloads,"Ищу в каталоге…","Подбираю записи и их версии.","",null);return;}
        if(!c.issue.isEmpty()){empty(downloads,"Поиск не завершён",c.issue,"",null);return;}
        if(c.groups.isEmpty()){empty(downloads,c.performed?"Ничего не найдено":"Что слушаем?",c.performed?"Попробуй уточнить название или имя исполнителя.":"Найди трек, выбери версию и сохрани её для прослушивания офлайн.","",null);return;}
        LinearLayout header=a.row();boolean families=false,singles=false;
        for(Catalog.Family f:c.groups){families|=f.variants();singles|=!f.variants()&&c.available(f.main());}
        catalogCount=eyebrow("РЕЗУЛЬТАТЫ · "+c.groups.size()+(c.pending>0?"   /   "+c.pending:""));header.addView(catalogCount,new LinearLayout.LayoutParams(0,-2,1));
        if(singles)header.addView(a.button(families?"Все одиночные":"Скачать все",0,false,c::batch),a.size(-2,33));downloads.addView(header,a.margin(a.size(-1,40),1,0,0,5));
        for(Catalog.Family f:c.groups){
            if(!f.variants()){song(downloads,f.main(),false);continue;}
            boolean expanded=c.expanded.equals(f.id());Catalog.Song t=f.main();LinearLayout card=block(downloads),r=a.row();card.addView(r,a.size(-1,66));
            card.setBackground(a.background(expanded?Design.mix(d().card,d().accent,.13f):d().card,14,expanded?Design.alpha(d().accent,112):d().edge));
            final Runnable open=()->{c.expanded=expanded?"":f.id();catalogRowsNow();};card.setOnClickListener(v->open.run());
            thumbnail(r,t,57);LinearLayout text=pad(a.col(),10,0,4,0);TextView norm=text(t.name.base,16,d().ink,true);a.single(norm);text.addView(norm);
            TextView by=text(t.artist,11,d().sub,false);a.single(by);text.addView(by,a.margin(a.size(-1,-2),0,5,0,0));r.addView(text,new LinearLayout.LayoutParams(0,-2,1));
            r.addView(a.icon(R.drawable.ic_down,expanded?"Свернуть версии":"Показать версии: "+f.songs.size(),d().vivid,0,open),a.size(39,44));
            TextView count=a.chip("ВЕРСИИ · "+f.songs.size(),true);count.setOnClickListener(v->open.run());card.addView(count,a.margin(a.size(-2,23),0,6,0,0));
            if(expanded){LinearLayout choices=pad(a.col(),13,0,0,0);downloads.addView(choices,a.size(-1,-2));for(Catalog.Song s:f.songs)song(choices,s,true);}
        }
        ScrollView view=catalogScroll;view.post(()->view.scrollTo(0,old));
    }
    private void thumbnail(LinearLayout r,Catalog.Song t,int size){ImageView photo=a.cover(app.catalog.thumbs.get(t.id),8);r.addView(photo,a.size(size,size));app.catalog.artwork(t,b->{if(b!=null)photo.setImageBitmap(b);});}
    private void song(LinearLayout target,Catalog.Song t,boolean version){
        LinearLayout card=block(target),r=a.row();card.addView(r,a.size(-1,version?53:62));thumbnail(r,t,version?41:52);
        LinearLayout words=pad(a.col(),10,0,5,0);TextView title=text(version?t.label():t.name.full,version?15:16,d().ink,true);a.single(title);words.addView(title);
        String meta=version?(t.album.isEmpty()?t.artist:t.album):t.artist;TextView by=text((t.duration>0?Volna.clock(t.duration)+" · ":"")+meta,11,d().sub,false);a.single(by);words.addView(by,a.margin(a.size(-1,-2),0,4,0,0));r.addView(words,new LinearLayout.LayoutParams(0,-2,1));
        Catalog.Status s=app.catalog.state(t);
        if(s.state==Catalog.IDLE||s.state==Catalog.ERROR)r.addView(a.icon(s.state==Catalog.ERROR?R.drawable.ic_repeat:R.drawable.ic_download,(s.state==Catalog.ERROR?"Повторить: ":"Скачать: ")+(version?t.label():t.name.full),d().onAccent(),d().accent,()->app.catalog.download(t)),a.size(43,43));
        else if(s.state==Catalog.DONE)r.addView(a.icon(R.drawable.ic_play,"Воспроизвести: "+t.name.full,d().vivid,d().card,()->a.select(app.find(s.uri),true)),a.size(42,42));
        if(!s.text.isEmpty()){TextView state=text(s.text,12,s.state==Catalog.ERROR?0xffffa595:d().vivid,false);state.setMaxLines(3);card.addView(state,a.margin(a.size(-1,-2),0,6,0,0));}
    }
    void settings(){
        LinearLayout box=a.scroller(a.body,19,5,19,20);heading(box,"ПОД СЕБЯ","Твоя частота","Оформи плеер и выбери, как звучат переходы.");
        section(box,"Оформление");
        int theme=AudioInspect.clamp(app.option("theme",0),0,6);
        option(box,"Тема",Design.THEMES[theme],()->new AlertDialog.Builder(a).setTitle("Тема").setSingleChoiceItems(Design.THEMES,theme,(d,i)->{
            if(i==6&&theme<6)app.setting("theme_base",theme);app.setting("theme",i);d.dismiss();a.rerenderSettings();}).setNegativeButton("Отмена",null).show());
        LinearLayout colors=block(box);colors.addView(text("Акцент",15,d().ink,true));gap(colors,9);LinearLayout sw=a.row();colors.addView(sw,a.size(-1,39));
        for(int j=0;j<Design.SWATCH.length;j++){int k=j;int tint=Design.rgb((theme==1||theme==5?Design.LIGHT:Design.SWATCH)[j]);TextView pick=text("",16,d().ink,true);pick.setContentDescription("Цвет "+(j+1));
            a.click(pick,tint,50,app.option("accent_"+theme,0)==j?d().ink:0,()->{if(theme==6)app.setting("custom_5",tint&0xffffff);else app.setting("accent_"+theme,k);a.rerenderSettings();});
            sw.addView(pick,a.margin(new LinearLayout.LayoutParams(0,dp(31),1),2,0,2,0));}
        if(theme==6)option(box,"Палитра в HEX","Свой цвет для каждой части интерфейса",this::customPalette);
        toggle(box,"Обложка и винил","Отключи, чтобы оставить одну пластинку", "sleeve",true);
        toggle(box,"Пульсация от баса","Использует сигнал трека, не микрофон", "pulse",true);
        toggle(box,"Цвет из обложки","Акцент плеера следует за треком", "track_accent",false);
        section(box,"Звук");
        int m=AudioInspect.clamp(app.option("transition",0),0,2);String[] names={"Авто","Без пауз","Кроссфейд"};
        option(box,"Переходы · "+names[m],m==0?"Альбом — подряд, другие треки — плавно":m==1?"Следующий трек готовится заранее":"Перекрытие до 3 секунд",()->new AlertDialog.Builder(a).setTitle("Переходы между треками").setSingleChoiceItems(names,m,(d,i)->{app.setting("transition",i);d.dismiss();a.rerenderSettings();}).setNegativeButton("Отмена",null).show());
        toggle(box,"Выравнивать громкость","Нормализация по анализу трека, без изменения файла", "normalize",true);
        option(box,"Синхронизация спектра",offsetText(app.option("spectrum_ms",0)),this::spectrumOffset);
        LinearLayout vol=block(box);TextView volume=text("Громкость «Волны»  ·  "+app.option("volume",100)+"%",15,d().ink,true);vol.addView(volume);
        SeekBar v=new SeekBar(a);v.setMax(100);v.setProgress(AudioInspect.clamp(app.option("volume",100),0,100));v.setProgressTintList(ColorStateList.valueOf(d().accent));v.setThumbTintList(ColorStateList.valueOf(d().vivid));v.setContentDescription("Громкость Волны");vol.addView(v,a.size(-1,47));
        v.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){public void onProgressChanged(SeekBar b,int n,boolean user){if(user)volume.setText("Громкость «Волны»  ·  "+n+"%");}public void onStartTrackingTouch(SeekBar b){}public void onStopTrackingTouch(SeekBar b){app.setting("volume",b.getProgress());}});
        section(box,"Управление");
        option(box,"Мини-плеер поверх приложений","Картинка в картинке, если её поддерживает телефон",a::enterMini);
        option(box,"Уведомления","Медиа-карточка с обложкой и управлением",a::askNotification);
        option(box,"Закончить воспроизведение","Закрыть медиа-карточку и освободить аудио",()->a.withPlayer(()->{a.player.stopPlayback();a.notifyUser("Воспроизведение остановлено");}));
        section(box,"Волна 2.2.2 для Android");
        paragraph(box,"Файлы воспроизводятся локально. Интернет используется для каталога Яндекс Музыки и поиска текста в LRCLIB по твоему запросу.",12,d().sub);
    }
    private String offsetText(int ms){return ms==0?"Авто · без ручной поправки":
        "Спектр "+(ms>0?"раньше":"позже")+" на "+Math.abs(ms)+" мс";}
    private void spectrumOffset(){
        int limit=SpectrumClock.MAX_OFFSET_MS,current=AudioInspect.clamp(app.option("spectrum_ms",0),-limit,limit);
        LinearLayout box=pad(a.col(),20,10,20,4);
        paragraph(box,"Если волны отстают, сдвинь их чуть раньше. Эта настройка меняет только картинку.",13,d().sub);
        TextView label=text(offsetText(current),16,d().ink,true);box.addView(label,a.margin(a.size(-1,-2),0,14,0,0));
        SeekBar bar=new SeekBar(a);bar.setMax(limit/5);bar.setProgress((current+limit)/10);bar.setContentDescription("Сдвиг спектра");
        bar.setProgressTintList(ColorStateList.valueOf(d().accent));bar.setThumbTintList(ColorStateList.valueOf(d().vivid));box.addView(bar,a.size(-1,48));
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
            public void onProgressChanged(SeekBar b,int n,boolean user){label.setText(offsetText(n*10-limit));}
            public void onStartTrackingTouch(SeekBar b){}public void onStopTrackingTouch(SeekBar b){}
        });
        new AlertDialog.Builder(a).setTitle("Синхронизация спектра").setView(box).setNegativeButton("Отмена",null)
            .setNeutralButton("Авто",(dialog,which)->{app.setting("spectrum_ms",0);a.rerenderSettings();})
            .setPositiveButton("Применить",(dialog,which)->{app.setting("spectrum_ms",bar.getProgress()*10-limit);a.rerenderSettings();}).show();
    }
    private void option(LinearLayout box,String title,String details,Runnable action){
        LinearLayout c=block(box),r=a.row();c.addView(r,a.size(-1,-2));LinearLayout words=a.col();r.addView(words,new LinearLayout.LayoutParams(0,-2,1));
        words.addView(text(title,15,d().ink,true));gap(words,5);paragraph(words,details,12,d().sub);
        ImageView arr=new ImageView(a);arr.setImageResource(R.drawable.ic_down);arr.setRotation(-90);arr.setColorFilter(d().sub);r.addView(arr,a.margin(a.size(17,17),9,0,0,0));a.click(c,d().card,14,d().edge,action);
    }
    private void toggle(LinearLayout box,String title,String desc,String key,boolean def){
        LinearLayout c=block(box),r=a.row(),names=a.col();c.addView(r,a.size(-1,-2));names.addView(text(title,15,d().ink,true));gap(names,5);paragraph(names,desc,12,d().sub);
        r.addView(names,new LinearLayout.LayoutParams(0,-2,1));Switch sw=new Switch(a);sw.setContentDescription(title);sw.setChecked(app.on(key,def));sw.setShowText(false);
        sw.setThumbTintList(new ColorStateList(new int[][]{new int[]{android.R.attr.state_checked},new int[]{}},new int[]{d().vivid,d().sub}));
        r.addView(sw,a.margin(a.size(-2,40),12,0,0,0));sw.setOnCheckedChangeListener((b,v)->app.setting(key,v));c.setOnClickListener(v->sw.setChecked(!sw.isChecked()));
    }
    private void customPalette(){new AlertDialog.Builder(a).setTitle("Роль цвета").setItems(Design.ROLES,(dlg,i)->{
        LinearLayout p=pad(a.col(),20,10,20,8);EditText hex=a.input("#RRGGBB",false);
        int[] fallback={d().bg,d().panel,d().card,d().ink,d().sub,d().accent,d().vinyl};int value=app.option("custom_"+i,fallback[i]);hex.setText(String.format(Locale.ROOT,"#%06X",value&0xffffff));hex.setFilters(new InputFilter[]{new InputFilter.LengthFilter(7)});p.addView(hex,a.size(-1,47));
        AlertDialog dialog=new AlertDialog.Builder(a).setTitle(Design.ROLES[i]).setView(p).setNegativeButton("Отмена",null).setPositiveButton("Применить",null).create();dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{String c=hex.getText().toString().trim();if(!c.matches("#?[0-9a-fA-F]{6}")){hex.setError("Нужен цвет #RRGGBB");return;}
            app.setting("custom_"+i,Integer.parseInt(c.replace("#",""),16));dialog.dismiss();a.rerenderSettings();});
    }).setNegativeButton("Отмена",null).show();}
    void lyrics(){
        Volna.Track t=a.track();LinearLayout head=pad(a.col(),19,5,19,8);a.body.addView(head,a.size(-1,-2));
        heading(head,"СИНХРОНИЗАЦИЯ  /  LRC",t==null?"Нет активного трека":t.title,t==null?"Выбери трек в медиатеке.":t.artist);
        if(t==null)return;
        pair(head,"Найти в LRCLIB",R.drawable.ic_search,true,()->online(),"Редактор",0,()->{editTrack=a.track();a.navigate(PlayerActivity.EDITOR);});
        pair(head,"Импорт LRC",R.drawable.ic_folder,false,this::pickLrc,"Экспорт LRC",R.drawable.ic_download,this::exportLrc);
        lyricInfo=text("Читаю текст…",11,d().sub,false);head.addView(lyricInfo,a.margin(a.size(-1,-2),1,9,0,0));
        lyricScroll=new ScrollView(a);lyricScroll.setVerticalScrollBarEnabled(false);lyricRows=pad(a.col(),19,3,19,18);lyricScroll.addView(lyricRows,new ScrollView.LayoutParams(-1,-2));a.body.addView(lyricScroll,new LinearLayout.LayoutParams(-1,0,1));
        loadLyrics();
    }
    void loadLyrics(){
        Volna.Track tr=a.track();if(tr==null||lyricRows==null||a.page!=PlayerActivity.WORDS)return;
        lyricId=tr.id;loaded=new Lyrics.Text("","");marked=-1;lyricRows.removeAllViews();verses.clear();PlayerActivity.set(lyricInfo,"Читаю локальный текст…");
        lyrics.load(tr,v->{if(a.page==PlayerActivity.WORDS&&lyricId.equals(tr.id)){loaded=v;paintLyrics();}});
    }
    private void paintLyrics(){
        verses.clear();marked=-1;lyricRows.removeAllViews();
        if(loaded.rows.isEmpty()){PlayerActivity.set(lyricInfo,"Локального текста нет");empty(lyricRows,"Текст пока не добавлен","Можно найти его в LRCLIB, импортировать .lrc или расставить метки в редакторе.","",null);return;}
        PlayerActivity.set(lyricInfo,(loaded.timed()?"СИНХРОННЫЙ ТЕКСТ":"ОБЫЧНЫЙ ТЕКСТ")+(loaded.source.isEmpty()?"":" · "+loaded.source));
        for(Lyrics.Line l:loaded.rows){
            TextView line=text(l.text,17,d().sub,false);line.setPadding(dp(11),dp(9),dp(11),dp(9));line.setLineSpacing(dp(4),1);
            if(l.at>=0)a.click(line,Color.TRANSPARENT,10,0,()->a.withPlayer(()->a.player.seek(l.at)));
            lyricRows.addView(line,a.margin(a.size(-1,-2),0,1,0,1));verses.add(line);
        }mark(a.position());
    }
    void mark(long now){
        if(a.page!=PlayerActivity.WORDS||lyricRows==null||verses.isEmpty()||!loaded.timed())return;
        int i=loaded.index(now);if(i==marked||i>=verses.size())return;
        if(marked>=0&&marked<verses.size()){TextView old=verses.get(marked);old.setTextColor(d().sub);a.click(old,Color.TRANSPARENT,10,0,seekLine(marked));}
        marked=i;if(i<0)return;
        TextView cur=verses.get(i);cur.setTextColor(d().ink);a.click(cur,Design.mix(d().card,d().accent,.22f),10,d().edge,seekLine(i));
        if(lyricScroll.getHeight()>0)lyricScroll.smoothScrollTo(0,Math.max(0,cur.getTop()-lyricScroll.getHeight()/3));
    }
    private Runnable seekLine(int index){long at=loaded.rows.get(index).at;return at<0?null:()->a.withPlayer(()->a.player.seek(at));}
    private void online(){
        Volna.Track t=a.track();if(t==null||lyricWorking)return;lyricWorking=true;PlayerActivity.set(lyricInfo,"Ищу текст в LRCLIB…");
        lyrics.online(t,found->{lyricWorking=false;if(a.page!=PlayerActivity.WORDS||!lyricId.equals(t.id))return;
            if(found==null)PlayerActivity.set(lyricInfo,"Для этой записи текст не найден.");else {loaded=found;paintLyrics();}});
    }
    private void pickLrc(){
        Volna.Track tr=a.track();if(tr==null)return;fileTrack=tr.id;
        Intent i=new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");try{a.startActivityForResult(i,PlayerActivity.LRC_FILE);}catch(ActivityNotFoundException e){a.notifyUser("Не удалось открыть выбор файла.");}
    }
    void importLrc(Uri u){Volna.Track tr=app.find(fileTrack);if(tr==null)return;lyrics.importFile(tr,u,raw->{if(raw==null)a.notifyUser("Не удалось прочитать текст.");else{a.notifyUser("Текст добавлен");if(a.page==PlayerActivity.WORDS)loadLyrics();}});}
    private void exportLrc(){if(loaded.raw.trim().isEmpty()||a.track()==null){a.notifyUser("Сначала добавь текст.");return;}exportLrc(a.track(),loaded.raw);}
    private void exportLrc(Volna.Track t,String raw){
        exportRaw=raw;Intent i=new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("application/x-lrc").putExtra(Intent.EXTRA_TITLE,Catalog.safe(t.title)+".lrc");
        try{a.startActivityForResult(i,PlayerActivity.LRC_SAVE);}catch(ActivityNotFoundException e){a.notifyUser("Не удалось открыть сохранение файла.");}
    }
    void saveLrc(Uri u){String raw=exportRaw;if(raw.isEmpty())return;lyrics.export(u,raw,ok->a.notifyUser(ok?"Файл LRC сохранён":"Запись файла не удалась"));}
    void editor(){
        if(editTrack==null)editTrack=a.track();if(editTrack==null)return;
        LinearLayout head=pad(a.col(),19,4,19,10);a.body.addView(head,a.size(-1,-2));heading(head,"РАЗМЕТКА  /  LRC",editTrack.title,"Поставь курсор на строку и нажми «Отметить».");
        editorTime=text("",12,d().vivid,true);head.addView(editorTime,a.margin(a.size(-1,-2),0,10,0,0));
        EditText draft=new EditText(a);editor=draft;draft.setTextSize(14);draft.setTextColor(d().ink);draft.setHintTextColor(d().sub);draft.setTypeface(PlayerActivity.MONO);draft.setHint("Вставь строки текста…");draft.setGravity(Gravity.TOP|Gravity.START);draft.setInputType(android.text.InputType.TYPE_CLASS_TEXT|android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE|android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        draft.setFilters(new InputFilter[]{new InputFilter.LengthFilter(120000)});draft.setPadding(dp(12),dp(12),dp(12),dp(12));draft.setBackground(a.background(d().card,13,d().edge));
        String initial=editTrack.id.equals(lyricId)?loaded.raw:"";startText=initial;draft.setText(initial);
        a.body.addView(draft,a.margin(new LinearLayout.LayoutParams(-1,0,1),19,0,19,0));
        if(initial.isEmpty())lyrics.load(editTrack,t->{if(a.page==PlayerActivity.EDITOR&&editor==draft&&draft.length()==0){draft.setText(t.raw);startText=t.raw;}});
        LinearLayout controls=pad(a.col(),19,1,19,12);a.body.addView(controls,a.size(-1,-2));
        pair(controls,"Отметить",0,true,()->stamp(false),"Снять метку",0,()->stamp(true));
        pair(controls,"Сохранить",R.drawable.ic_check,true,()->{
            Volna.Track t=editTrack;String raw=editor.getText().toString();lyrics.save(t,raw,ok->{if(ok){startText=raw;a.notifyUser("Текст сохранён");if(a.page==PlayerActivity.EDITOR)a.navigate(PlayerActivity.WORDS);}else a.notifyUser("Не удалось сохранить текст");});
        },"Экспорт LRC",R.drawable.ic_download,()->exportLrc(editTrack,editor.getText().toString()));
    }
    private void stamp(boolean erase){
        if(editor==null||editTrack==null)return;Volna.Track t=a.track();if(!erase&&(t==null||!t.id.equals(editTrack.id))){a.notifyUser("Включи редактируемый трек, чтобы поставить метку.");return;}
        Editable edit=editor.getText();String s=edit.toString();int cursor=Math.max(0,editor.getSelectionStart());int first=cursor==0?0:s.lastIndexOf('\n',cursor-1)+1,end=s.indexOf('\n',first);if(end<0)end=s.length();
        String text=s.substring(first,end).replaceFirst("^(?:\\[\\d{1,4}:\\d{2}(?:[.:]\\d{1,3})?\\])+","");String replacement=(erase?"":Lyrics.stamp(a.position()))+text;
        edit.replace(first,end,replacement);int next=erase?first:Math.min(edit.length(),first+replacement.length()+1);editor.setSelection(next);
    }
    boolean exitEditor(){if(editor==null||startText.equals(editor.getText().toString()))return false;
        new AlertDialog.Builder(a).setTitle("Выйти без сохранения?").setMessage("Несохранённые метки останутся только в редакторе, пока он открыт.").setNegativeButton("Продолжить",null).setPositiveButton("Выйти",(x,y)->a.navigate(PlayerActivity.WORDS)).show();return true;}
}
