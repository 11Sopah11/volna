void App::button(Rect r,Cmd cmd,wstring_view name,Icon icon,bool primary,bool active,int n,bool disabled,bool focus){
    Color bg=primary?c[Accent]:c[Card];
    if(!primary&&active)bg=mix(bg,c[Accent],.137f);
    if(hovering(cmd,n)&&!disabled)bg=mix(bg,primary?on(bg):c[Ink],primary?.092f:.069f);
    if(disabled)bg=mix(c[Card],c[Accent],.083f);
    Color fg=disabled?c[Secondary]:primary?on(bg):active?accentOn(bg):c[Ink];
    ui.round(r,8,bg);
    if(active&&!primary)ui.border(inset(r,.5f),8,c[Accent]);
    if(focus)ui.border(inset(r,1.f),7,primary?on(bg):c[Accent],1.35f);
    int sz=primary&&h(r)>37?14:13;
    if(name.empty()){if(icon!=Icon::None)ui.icon(icon,pt(mx(r),my(r)),16,fg);}
    else if(icon!=Icon::None){
        float pad=primary&&w(r)>200?std::max(12.f,(w(r)-float(name.size())*7.35f-18)*.5f):10.f;
        ui.icon(icon,pt(r.left+pad+7,my(r)),14.5f,fg);
        ui.text(name,box(r.left+pad+19,r.top,w(r)-pad-23,h(r)),sz,fg,Align::Left,primary?610:500);
    }else ui.text(name,inset(r,3.f),sz,fg,Align::Center,primary?610:500);
    if(!disabled)add(r,cmd,n);
}
#include "lyrics_draw.inl"
#include "extras_draw.inl"

void App::draw(){
    buttons.clear();if(mini){drawMini();return;}drawHeader();
    wstring title,meta;
    if(const auto* t=item()){
        title=t->title;meta=t->artist;if(!t->album.empty()){if(!meta.empty())meta+=L"  ·  ";meta+=t->album;}if(meta.empty())meta=t->extension;
    }else if(scan&&tracks.empty()){title=L"Ищу музыку…";meta=L"Сканирую папки медиатеки";}
    else if(tracks.empty()){title=L"Нет треков в папке";meta=L"Выберите папку с музыкой или скачайте трек";}
    else{title=L"Всё готово к прослушиванию";meta=L"Выберите трек из списка или нажмите пробел";}
    ui.text(title,l.head,l.wide?27:22,c[Ink],Align::Center,610);
    ui.text(meta,l.sub,l.wide?14:13,c[Secondary],Align::Center);
    drawRecord();drawLyrics();drawTransport();
    if(item())button(box(10,104,29,29),Cmd::Favorite,{},listening.favorite(selectedPath)?Icon::HeartFill:Icon::Heart,false,listening.favorite(selectedPath),selected);
    auto r=l.tracks;
    auto bg=hovering(Cmd::List)?edge(c[PanelColor],.085f):c[PanelColor];
    ui.round(r,8,bg);ui.border(inset(r,.5f),8,edge(bg));ui.icon(Icon::Back,pt(r.left+12,my(r)),12,accentOn(bg));
    ui.text(L"Треки · "+std::to_wstring(tracks.size()),box(r.left+23,r.top,w(r)-27,h(r)),12,c[Ink],Align::Left,500);add(r,Cmd::List);
    if(sheet==Sheet::Player){drawNotice();return;}
    buttons.erase(std::remove_if(buttons.begin(),buttons.end(),[](const Hit& k){return k.r.top>=50.f;}),buttons.end());
    ui.rect(box(0,50,l.W,l.H-50),0,sheet==Sheet::Tracks?.19f:.28f);
    auto p=l.pane;
    for(int i=5;i>=1;i--)ui.round(box(p.left-i*1.1f,p.top-i*.5f,w(p)+2.2f*i,h(p)+1.6f*i),15+i,0,.048f);
    ui.round(p,15,c[PanelColor]);ui.border(inset(p,.5f),15,edge(c[PanelColor],.19f));
    if(sheet==Sheet::Lrc)drawLrc();else if(sheet==Sheet::Sound)drawSound();else if(sheet==Sheet::Settings)drawSettings();else if(sheet==Sheet::Theme)drawTheme();else if(sheet==Sheet::Download)drawDownload();else drawTracks();
}
void App::drawHeader(){
    ui.rect(box(0,0,l.W,50),c[PanelColor]);ui.line(pt(0,49.5f),pt(l.W,49.5f),edge(c[PanelColor],.14f));
    ui.icon(Icon::Wave,pt(21,25),16.5f,c[Accent]);
    button(l.folder,Cmd::Choose,cfg.folder.empty()?L"Папка":leaf(cfg.folder),Icon::Dir);
    button(l.download,Cmd::Get,L"Скачать",Icon::Download,false,sheet==Sheet::Download);
    if(work||catalogJob)ui.circle(pt(l.download.right-5,l.download.top+5),2.7f,c[Accent]);
    button(l.settings,Cmd::Config,L"Настройки",Icon::Settings,false,sheet==Sheet::Settings||sheet==Sheet::Theme);
    button(box(l.W-248,9,28,32),Cmd::Mini,{},Icon::Mini);
    if(w(l.full)>0)button(l.full,Cmd::Full,{},fullscreen?Icon::Restore:Icon::Zoom,false,fullscreen);
}
void App::vinyl(Pt p,float radius){
    if(radius<8)return;
    auto v=c[Vinyl],white=on(v),a=c[Accent];
    ui.circle(p,radius,v);
    float rot=(angle-39)*Pi/180;
    auto ray=[&](float q,float f){return pt(p.x+radius*f*std::cos(q),p.y+radius*f*std::sin(q));};
    for(float k:{rot,rot+Pi}){
        ui.poly({p,ray(k-.22f,.997f),ray(k,.997f),ray(k+.22f,.997f)},mix(v,white,.024f));
        ui.poly({p,ray(k-.128f,.997f),ray(k,.997f),ray(k+.128f,.997f)},mix(v,white,.047f));
        ui.poly({p,ray(k-.056f,.997f),ray(k,.997f),ray(k+.056f,.997f)},mix(v,white,.083f));
    }
    int count=l.wide?24:10;
    for(int j=0;j<count;j++){float r=radius*(.387f+j*.597f/(count-1));ui.ring(p,r,mix(v,white,j%4==0?.129f:.074f),j%4==0?1.02f:.7f);}
    ui.ring(p,radius-.45f,mix(v,a,.28f),1.05f);
    const float r=radius*.338f;ui.circle(p,r,a);
    if(ui.hasArt()){
        ui.roundArt(p,r,angle);
        ui.ring(p,r-.45f,mix(v,white,.36f),.75f);
    }
    else {
        ui.ring(p,r*.83f,mix(a,on(a),.29f),1);
        for(float k:{rot,rot+Pi})ui.circle(pt(p.x+std::cos(k)*r*.69f,p.y+std::sin(k)*r*.69f),std::min(2.35f,r*.059f),mix(a,on(a),.56f));
        ui.icon(Icon::Note,pt(p.x,p.y-r*.36f),r*.46f,on(a));
    }
    const float hole=std::max(1.55f,r*.098f);
    ui.circle(p,hole+.76f,mix(v,white,.43f));
    ui.circle(p,hole,mix(v,0,.70f));
}
void App::drawRecord(){
    const auto art=l.art;
    const Pt center=pt(mx(art),my(art));
    if(!cfg.sleeve){
        const float radius=w(art)*(l.wide?.483f:.395f);
        if(!l.wide){
            for(int i=4;i>=1;i--)ui.round(box(art.left-i,art.top-i*.6f,w(art)+i*2,h(art)+i*1.7f),19+i*.7f,mix(c[Bg],c[Accent],.048f-i*.0085f));
            ui.round(art,19,mix(c[Bg],c[Card],.86f));ui.border(inset(art,.5f),19,edge(c[Card],.124f));
        }
        if(l.wide){for(int i=9;i>=1;i--)ui.circle(center,radius+i*2.55f,mix(c[Bg],c[Accent],.119f-i*.0115f));}
        else ui.ring(center,radius+12.f,mix(c[Card],c[Accent],.22f),.9f);
        vinyl(center,radius);
    }else{
        const bool hit=!IsIconic(win)&&audio.takeBeat(); // Sample the endpoint as close to paint as possible.
        const auto now=GetTickCount64();
        if(hit)bassBeat.strike(now);
        const float lift=bassBeat.render(now),beat=lift/bass::Lift,peak=beat*beat,scale=1.f+lift;
        // Only the slide controls the positions; the beat controls size around each pivot.
        const float pad=l.wide?std::clamp(l.W*.094f,23.f,119.f):19.f;
        const float d=std::max(0.f,std::min(w(art)*(l.wide?.898f:.884f),(l.W-2.f*pad)/sleeve::MaximumSpan));
        const float rr=d*sleeve::Rim,roundness=l.wide?17.f:12.f;
        const auto place=sleeve::center(l.W*.5f,d,sleeveMotion.value(now));
        const auto jacket=box(place.jacket-d*.5f,center.y-d*.5f,d,d);
        const Pt disc=pt(place.disc,center.y),pivot=pt(mx(jacket),my(jacket));
        const float visible=std::clamp((disc.x+rr*scale-(pivot.x+d*.5f*scale))/std::max(d*.28f,1.f),0.f,1.f);
        if(visible>0.f)ui.atScale(disc,scale,[&]{
            for(int i=6;i>=1;i--){
                const float glow=i*(l.wide?2.4f:1.38f)*visible*(1.f+.27f*peak);
                ui.circle(disc,rr+glow,mix(c[Bg],c[Accent],visible*(.084f-i*.0105f)*(1.f+.40f*peak)));
            }
        });
        ui.atScale(pivot,scale,[&]{
            if((cfg.coverPulse&&audio.loaded())||beat>0.f){
                const float spread=(l.wide?13.f:7.5f)*(1.f+.30f*peak);
                const auto light=mix(c[Accent],c[Ink],.10f*peak);
                for(int i=5;i>=1;i--){
                    const float radius=spread*i*.2f;
                    ui.round(inset(jacket,-radius),roundness+radius,light,(.012f+.023f*peak)*(1.07f-.10f*i));
                }
            }
            for(int i=5;i>=1;i--)ui.round(box(jacket.left-i,jacket.top+1-i*.5f,w(jacket)+i*2,h(jacket)+i*1.5f),roundness+i,0,.055f);
        });
        ui.atScale(disc,scale,[&]{vinyl(disc,rr);});
        // Back to front: the whole record (including the label) is behind one opaque,
        // uncut jacket. The shared scale keeps the exposed width nearly constant
        // because Rim is just under half the jacket width.
        ui.atScale(pivot,scale,[&]{
            const bool art=ui.hasArt();
            ui.drawJacket(jacket,roundness,mix(c[Card],c[Ink],.31f),art?c[Card]:mix(c[Card],c[Accent],.13f));
            if(!art){
                const auto darker=mix(c[Card],c[Vinyl],.56f);
                auto q=pt(place.jacket,center.y-d*.045f);ui.circle(q,d*.29f,darker);
                for(int j=0;j<6;j++)ui.ring(q,d*(.20f+j*.022f),mix(darker,c[Ink],.10f+j*.008f),.8f);
                ui.circle(q,d*.119f,c[Accent]);ui.icon(Icon::Note,q,d*.11f,on(c[Accent]));
                ui.text(item()?item()->title:L"ВОЛНА",box(jacket.left+12,jacket.bottom-d*.18f,w(jacket)-24,d*.13f),l.wide?16:12,c[Ink],Align::Center,600);
            }
        });
    }
    if(tracks.empty()&&!scan){float y=l.wide?art.bottom-24.f:art.bottom-34.f;button(box(center.x-88,y,176,33),Cmd::Choose,L"Выбрать папку…",Icon::Dir,true,false,1);}
}
void App::drawTransport(){
    auto e=l.eq;int n=l.wide?32:24;
    float pitch=w(e)/n,bw=std::clamp(pitch*.56f,3.0f,l.wide?11.f:8.f);
    Color rail=mix(c[Bg],c[Ink],.056f),rest=mix(c[Bg],c[Accent],.32f);
    for(int i=0;i<n;i++){
        float x=e.left+(i+.5f)*pitch-bw*.5f;
        ui.round(box(x,e.top,bw,h(e)),bw*.5f,rail);
        float level=std::max(l.wide?5.9f:4.9f,eq[i]*h(e));
        ui.round(box(x,e.bottom-level,bw,level),std::min(bw*.5f,level*.5f),mix(rest,c[Accent],std::clamp(eq[i]*1.5f,0.f,1.f)));
        if(peaks[i]>.16f){float y=std::max(e.top,e.bottom-h(e)*peaks[i]-1);ui.round(box(x,y,bw,2.2f),1,mix(c[Accent],c[Ink],.22f));}
    }
    if(l.wide){ui.text(L"L",box(e.left-26,e.bottom-19,18,17),11,c[Secondary],Align::Center);ui.text(L"R",box(e.right+8,e.bottom-19,18,17),11,c[Secondary],Align::Center);}
    auto s=l.seek,vg=l.vol;Color bed=mix(c[Bg],c[Ink],.136f);
    double pos=drag==Cmd::Seek?seekDraft*trackDuration:audio.position();
    float fraction=trackDuration>0?std::clamp(float(pos/trackDuration),0.f,1.f):0;
    ui.round(s,2,bed);if(fraction>0)ui.round(box(s.left,s.top,w(s)*fraction,4),2,c[Accent]);
    if(trackDuration>0){if(hovering(Cmd::Seek)||drag==Cmd::Seek)ui.circle(pt(s.left+w(s)*fraction,my(s)),4.9f,c[Accent]);add(box(s.left-3,s.top-5,w(s)+6,16),Cmd::Seek);}
    ui.text(timecode(pos),box(s.left,s.bottom+3,65,16),11,c[Secondary]);ui.text(timecode(trackDuration),box(s.right-65,s.bottom+3,65,16),11,c[Secondary],Align::Right);
    float x=l.W*.5f,y=l.transport;
    auto op=[&](float d,Cmd id,Icon ic,bool active,bool soft){
        auto b=box(x+d-18,y-18,36,36);if(hovering(id)||active)ui.round(b,9,active?mix(c[PanelColor],c[Accent],.15f):c[PanelColor]);
        ui.icon(ic,pt(x+d,y),17.5f,active?accentOn(c[PanelColor]):soft?c[Secondary]:c[Ink]);add(b,id);
    };
    op(-121,Cmd::Shuffle,Icon::Shuffle,cfg.shuffle,true);op(-66,Cmd::Prev,Icon::Prev,false,false);
    op(66,Cmd::Next,Icon::Next,false,false);op(121,Cmd::Repeat,Icon::Repeat,cfg.repeat,true);
    op(161,Cmd::Lyrics,Icon::Lyrics,lyricsOpen,true);
    float rr=l.wide?29.f:27.f;
    bool playing=audio.playing();Color p=hovering(Cmd::Play)?mix(c[Accent],on(c[Accent]),.108f):c[Accent];
    ui.circle(pt(x,y),rr,p);ui.icon(playing?Icon::Pause:Icon::Play,pt(x+(playing?0.f:1.3f),y),25,on(p));add(box(x-rr,y-rr,2*rr,2*rr),Cmd::Play);
    float vx=vg.left-18;ui.icon(cfg.mute||cfg.volume==0?Icon::Mute:Icon::Volume,pt(vx,my(vg)),16.5f,hovering(Cmd::Mute)?c[Ink]:c[Secondary]);add(box(vx-13,my(vg)-12,26,24),Cmd::Mute);
    float v=w(vg)*cfg.volume*.01f;
    ui.round(vg,2,bed);if(v>0)ui.round(box(vg.left,vg.top,v,4),2,cfg.mute?edge(c[Bg],.3f):c[Secondary]);
    if(hovering(Cmd::Volume)||drag==Cmd::Volume)ui.circle(pt(vg.left+v,my(vg)),4.3f,c[Accent]);
    add(box(vg.left-4,vg.top-8,w(vg)+8,20),Cmd::Volume);
    ui.text(cfg.mute?L"Без звука":std::to_wstring(cfg.volume)+L"%",box(vg.right+8,my(vg)-9,74,18),11,c[Secondary]);
    if(hovering(Cmd::Mini))ui.text(L"Мини-плеер · Ctrl+M",box(l.W-189,l.footer-10,162,20),11,c[Secondary],Align::Right);
    else if(hovering(Cmd::Lyrics))ui.text(lyricsOpen?L"Скрыть текст · Ctrl+T":L"Текст песни · Ctrl+T",box(l.W-176,l.footer-10,149,20),11,c[Secondary],Align::Right);
    else if(const auto* t=item())ui.text(t->extension+L" · "+std::to_wstring(selected+1)+L" / "+std::to_wstring(tracks.size()),box(l.W-176,l.footer-10,149,20),11,c[Secondary],Align::Right);
}
void App::drawNotice(){
    if(notice.empty())return;
    float width=std::min(l.W-44.f,float(notice.size())*6.55f+45.f);auto r=box((l.W-width)*.5f,l.eq.top-41,width,31);
    ui.round(r,8,c[PanelColor]);ui.border(inset(r,.5f),8,edge(c[PanelColor],.22f));ui.circle(pt(r.left+14,my(r)),3.1f,noticeDanger?warning():c[Accent]);ui.text(notice,box(r.left+25,r.top,w(r)-34,h(r)),12,c[Ink]);
}
void App::paneTitle(wstring_view title,wstring_view subtitle,Icon icon,bool back){
    auto p=l.pane;
    auto r=box(p.left+18,p.top+17,36,36);
    if(back)button(r,Cmd::Back,{},Icon::Back);
    else{auto bg=mix(c[Card],c[Accent],.155f);ui.round(r,8,bg);ui.icon(icon,pt(mx(r),my(r)),18,accentOn(bg));}
    float x=r.right+11;
    ui.text(title,box(x,p.top+10,p.right-x-51,31),21,c[Ink],Align::Left,650);
    ui.text(subtitle,box(x,p.top+39,p.right-x-42,20),12,c[Secondary]);
    auto b=box(p.right-45,p.top+13,30,32);
    if(hovering(Cmd::Close)|| (sheet==Sheet::Download&&keyFocus&&dlTab==FocusClose))ui.round(b,7,c[Card]);
    if(sheet==Sheet::Download&&keyFocus&&dlTab==FocusClose)ui.border(inset(b,.5f),8,c[Accent]);
    ui.icon(Icon::Close,pt(mx(b),my(b)),16,c[Secondary]);add(b,Cmd::Close);
}
void App::toggle(Rect r,Cmd cmd,wstring_view label,bool active){
    if(hovering(cmd))ui.round(r,6,edge(c[PanelColor],.051f));
    ui.text(label,box(r.left,r.top,w(r)-51,h(r)),13,c[Ink]);
    auto s=box(r.right-39,my(r)-10,39,20);auto bg=active?c[Accent]:edge(c[Card],.20f);
    ui.round(s,10,bg);ui.circle(pt(active?s.right-10:s.left+10,my(s)),7,active?on(bg):c[Ink]);add(r,cmd);
}
void App::drawSettings(){
    auto p=l.pane;float x=p.left+20,y=p.top,ww=w(p)-40;
    paneTitle(L"Настройки",L"Библиотека и оформление",Icon::Settings);
    ui.text(L"Папка с музыкой",box(x,y+66,ww*.45f,20),13,c[Secondary],Align::Left,550);
    ui.text(scan?L"Обновляю список…":L"Список обновляется сам",box(x+ww*.46f,y+66,ww*.54f,20),11,c[Secondary],Align::Right);
    button(box(x,y+88,ww-130,32),Cmd::Choose,cfg.folder.empty()?L"Не выбрана":cfg.folder,Icon::Dir,false,false,2);
    button(box(x+ww-122,y+88,32,32),Cmd::Reload,{},Icon::Refresh,false,bool(scan));
    button(box(x+ww-82,y+88,82,32),Cmd::Choose,L"Обзор…",Icon::None,true,false,3);
    toggle(box(x,y+124,ww,25),Cmd::Recurse,L"Искать во вложенных папках",cfg.recurse);
    toggle(box(x,y+151,ww,25),Cmd::Large,L"Большая пластинка в широком окне",cfg.big);
    ui.text(L"Вид плеера",box(x,y+178,ww,19),13,c[Secondary],Align::Left,550);
    float half=(ww-8)*.5f;
    button(box(x,y+198,half,32),Cmd::CoverMode,L"Пластинка",Icon::None,false,!cfg.sleeve,0);
    button(box(x+half+8,y+198,half,32),Cmd::CoverMode,L"Обложка + винил",Icon::None,false,cfg.sleeve,1);
    toggle(box(x,y+237,ww,26),Cmd::CoverPulse,L"Пульсация обложки",cfg.coverPulse);
    const auto pulseHint=cfg.sleeve?L"Вместе с винилом":ww>=395?L"Для режима «Обложка + винил»":L"С обложкой";
    ui.text(pulseHint,box(x+148,y+237,ww-199,26),11,c[Secondary],Align::Right);
    ui.line(pt(x,y+269),pt(x+ww,y+269),edge(c[PanelColor],.13f));
    ui.text(L"Оформление",box(x,y+273,ww*.52f,24),15,c[Ink],Align::Left,610);
    ui.text(L"F11 — на весь экран",box(x+ww*.55f,y+273,ww*.45f,24),11,c[Secondary],Align::Right);
    toggle(box(x,y+299,ww,26),Cmd::AccentMode,L"Цвет под трек",cfg.trackAccent);
    if(ww>=360)ui.text(L"Акцент из обложки",box(x+ww-190,y+299,139,26),11,c[Secondary],Align::Right);
    for(int i=0;i<Presets;i++){
        auto r=box(x+(i%2)*(half+8),y+330+32*(i/2),half,29);const auto& q=themes[i];bool active=cfg.theme==i;
        Color bg=c[Card];if(active||hovering(Cmd::Preset,i))bg=mix(bg,active?c[Accent]:c[Ink],active?.14f:.069f);
        ui.round(r,7,bg);if(active)ui.border(inset(r,.5f),7,c[Accent]);
        auto s=box(r.left+8,my(r)-7.5f,18,15);ui.round(s,4,q.c[Bg]);ui.border(inset(s,.5f),4,mix(q.c[Bg],q.c[Ink],.24f),.8f);ui.circle(pt(mx(s),my(s)),3.4f,swatch(i,i<2?cfg.wave:cfg.retro));
        ui.text(q.title,box(r.left+32,r.top,w(r)-(active?49.f:37.f),h(r)),12,c[Ink],Align::Left,active?610:450);
        if(active)ui.icon(Icon::Yes,pt(r.right-10,my(r)),11,accentOn(bg));
        add(r,Cmd::Preset,i);
    }
    float sy=y+439;
    if(cfg.theme==Custom){ui.circle(pt(x+8,sy+5),7,cfg.custom[Accent]);ui.text(L"Цвет акцента — в редакторе темы",box(x+24,sy-8,ww-24,26),12,c[Secondary]);}
    else{
        static constexpr const wchar_t* names[2][7]{{L"Индиго",L"Зелёный",L"Янтарный",L"Малиновый",L"Голубой",L"Фиолетовый",L"Оранжевый"},{L"Жёлтый",L"Красный",L"Зелёный",L"Синий",L"Фиолетовый",L"Бирюзовый",L"Оранжевый"}};
        int a=cfg.theme<2?cfg.wave:cfg.retro;
        int shown=hot.c==Cmd::Swatch?std::clamp(hot.n,0,6):a;
        ui.text(L"Акцент",box(x,sy-13,90,20),13,c[Ink],Align::Left,550);ui.text(names[cfg.theme>=2][shown],box(x,sy+5,90,17),11,c[Secondary]);
        float dx=std::clamp((ww-91)/7,25.f,36.f);
        for(int i=0;i<7;i++){float xx=x+ww-12-(6-i)*dx;auto q=pt(xx,sy+4);ui.circle(q,7.4f,swatch(cfg.theme,i));if(i==a||hovering(Cmd::Swatch,i))ui.ring(q,10.7f,i==a?c[Ink]:c[Secondary],1.15f);add(box(xx-12,sy-8,24,25),Cmd::Swatch,i);}
    }
    auto r=box(x,y+466,ww,36);button(r,Cmd::CustomEdit,L"Своя тема",Icon::Palette,false,cfg.theme==Custom);ui.line(pt(r.right-16,my(r)-3),pt(r.right-13,my(r)),c[Secondary]);ui.line(pt(r.right-13,my(r)),pt(r.right-16,my(r)+3),c[Secondary]);
    button(box(x,y+498,ww,25),Cmd::AudioSettings,L"Звук и переходы",Icon::Volume);
}
void App::edit(Field f,wstring_view label,bool valid){
    auto r=l.inputs[f];bool focus=GetFocus()==edits[f];
    if(!label.empty())ui.text(label,box(r.left,r.top-24,w(r),20),13,c[Ink],Align::Left,550);
    ui.round(r,8,c[Card]);Color invalid=luma(c[Card])>.41f?0xab381e:0xff977d;
    ui.border(inset(r,.5f),8,valid?(focus?c[Accent]:edge(c[Card],.126f)):invalid,focus?1.35f:1.f);add(r,Cmd::Edit,f);
}
void App::drawTheme(){
    auto p=l.pane;float x=p.left+20,y=p.top,ww=w(p)-40;
    paneTitle(L"Своя тема",L"Цвета меняются в реальном времени",Icon::Palette,true);
    ui.text(L"Цветовые роли",box(x,y+66,115,22),13,c[Secondary],Align::Left,550);
    ui.text(L"Насыщенность и яркость",box(l.sv.left,y+66,w(l.sv),22),13,c[Secondary],Align::Left,550);
    for(int i=0;i<Roles;i++){
        auto r=box(x,y+94+i*33,119,28);bool a=i==role;auto bg=c[Card];if(a||hovering(Cmd::Role,i))bg=mix(bg,a?c[Accent]:c[Ink],a?.14f:.072f);
        ui.round(r,7,bg);if(a)ui.border(inset(r,.5f),7,c[Accent]);auto sw=box(r.left+8,my(r)-7,14,14);ui.round(sw,4,cfg.custom[i]);ui.border(inset(sw,.4f),4,edge(bg,.26f),.8f);
        ui.text(labels[i],box(r.left+28,r.top,w(r)-33,h(r)),13,c[Ink],Align::Left,a?600:450);add(r,Cmd::Role,i);
    }
    ui.picker(l.sv,l.hue,color);add(l.sv,Cmd::HsvSquare);add(l.hue,Cmd::Hue);
    edit(Hex,validHex?L"HEX · #RRGGBB":L"Нужны 6 HEX-цифр",validHex);
    auto hr=l.inputs[Hex];button(box(hr.right+8,hr.top,l.sv.right-hr.right-8,h(hr)),Cmd::NativeColor,L"Палитра…");
    button(box(x,y+329,119,28),Cmd::ResetColor,L"Сбросить цвет");
    ui.text(L"Предпросмотр",box(x,y+362,ww*.56f,20),13,c[Secondary],Align::Left,550);ui.text(L"Ctrl+C / Ctrl+V",box(x+ww*.57f,y+363,ww*.43f,20),11,c[Secondary],Align::Right);
    auto b=box(x,y+386,ww,52);ui.round(b,8,c[Bg]);ui.border(inset(b,.5f),8,edge(c[Bg],.18f));
    auto art=box(b.left+7,b.top+7,39,38);ui.round(art,6,c[Card]);Pt q=pt(mx(art),my(art));ui.circle(q,14,c[Vinyl]);ui.ring(q,11,mix(c[Vinyl],on(c[Vinyl]),.24f));ui.circle(q,4.5f,c[Accent]);
    ui.text(L"Волна",box(art.right+10,b.top+6,w(b)-99,21),14,c[Ink],Align::Left,600);ui.text(L"Оформление плеера",box(art.right+10,b.top+26,w(b)-99,17),11,c[Secondary]);
    Pt play=pt(b.right-25,my(b));ui.circle(play,14,c[Accent]);ui.icon(Icon::Play,play,14,on(c[Accent]));
    ui.text(L"Цвета сохраняются автоматически",box(x,y+442,ww,18),11,c[Secondary],Align::Center);
}
#include "catalog_draw.inl"
void App::drawRecycleCard(){
    const auto card=l.recycleCard;const auto x=card.left+12.f,y=card.top;
    const auto warm=warning(),paper=mix(c[Card],warm,.075f);
    const auto& path=recyclePrompt->source.fullPath;
    ui.round(card,10,paper);ui.border(inset(card,.5f),10,mix(paper,warm,.34f));
    auto icon=box(x,y+10.f,28,28);ui.round(icon,7,mix(paper,warm,.14f));
    ui.icon(Icon::Trash,pt(mx(icon),my(icon)),16,warm);
    ui.text(L"Переместить в Корзину?",box(x+37,y+7,w(card)-59,22),13,c[Ink],Align::Left,650);
    ui.text(leaf(path),box(x+37,y+28,w(card)-59,19),12,c[Ink],Align::Left,530);
    const auto last=path.find_last_of(L"\\/");
    ui.text(last==path.npos?L"Корзина Windows":path.substr(0,last+1),box(x+37,y+48,w(card)-59,14),10,c[Secondary]);
    const auto yes=box(card.right-114,y+70,102,27),no=box(yes.left-85,y+70,77,27);
    button(no,Cmd::RecycleNo,L"Отмена",Icon::None,false,false,0,false,keyFocus&&!recycleYes);
    const bool focus=keyFocus&&recycleYes;
    ui.round(yes,7,mix(paper,warm,hovering(Cmd::RecycleYes)?.28f:.17f));
    if(focus)ui.border(inset(yes,.5f),7,warm,1.3f);
    ui.icon(Icon::Trash,pt(yes.left+13,my(yes)),12,warm);
    ui.text(L"В Корзину",box(yes.left+24,yes.top,w(yes)-29,h(yes)),12,warm,Align::Left,650);
    add(yes,Cmd::RecycleYes);
}
void App::drawTracks(){
    auto p=l.pane;
    paneTitle(L"Треки",(scan&&tracks.empty())?L"Сканирую папки…":L"В медиатеке · "+std::to_wstring(tracks.size()),Icon::List);
    constexpr const wchar_t* tabs[]{L"Все",L"Избранное",L"История",L"Далее"};
    const float unit=(w(p)-45)/4.f;for(int i=0;i<4;i++)button(box(p.left+15+i*(unit+5),p.top+66,unit,29),Cmd::Shelf,tabs[i],Icon::None,false,int(shelf)==i,i,bool(recyclePrompt));
    edit(Search);auto s=l.inputs[Search];ui.icon(Icon::Search,pt(s.left+14,my(s)),15,c[Secondary]);
    if(!search.empty())button(box(s.right-29,s.top+4,24,26),Cmd::Clear,{},Icon::Close);
    auto r=l.rows;ui.line(pt(r.left+3,r.top-8),pt(r.right-3,r.top-8),edge(c[PanelColor],.14f));
    if(filtered.empty()){
        ui.icon(Icon::List,pt(mx(r),r.top+43),25,c[Secondary]);
        constexpr const wchar_t* empty[]{L"Пока нет треков",L"Избранное пока пусто",L"История пока пуста",L"Очередь пуста"};
        constexpr const wchar_t* hint[]{L"Добавьте файлы в папку с музыкой",L"Нажмите сердце рядом с треком",L"Здесь появятся прослушанные треки",L"Нажмите + рядом с треком"};
        ui.text(scan&&shelf==Shelf::All?L"Ищу аудиофайлы…":search.empty()?empty[int(shelf)]:L"Ничего не найдено",box(r.left+7,r.top+61,w(r)-14,28),15,c[Ink],Align::Center,600);
        if(!scan)ui.text(search.empty()?hint[int(shelf)]:L"Попробуйте другой запрос",box(r.left+5,r.top+91,w(r)-10,25),12,c[Secondary],Align::Center);
    }else{
        ui.clip(r);
        for(int i=scroll;i<int(filtered.size());i++){
            float y=r.top+(i-scroll)*48.f;if(y>=r.bottom)break;
            int index=filtered[i];if(index<0||index>=int(tracks.size()))continue;
            const auto& t=tracks[index];auto b=box(r.left+1,y+1,w(r)-9,45);
            const bool active=index==selected,hotRow=trackHit(hot.c)&&hot.n==index;
            const bool focus=i==cursor&&(GetFocus()==edits[Search]||(keyFocus&&GetFocus()==win));
            const bool armed=recyclePrompt&&samePath(t.path,recyclePrompt->listedPath);
            const bool held=heldFile(t.path);
            if(active||hotRow||focus||held||armed)ui.round(b,8,mix(c[Card],armed?warning():active?c[Accent]:c[Ink],active?.14f:armed?.10f:.055f));
            if(armed)ui.border(inset(b,.5f),8,mix(c[PanelColor],warning(),.5f));
            if(active&&audio.playing())ui.icon(Icon::Wave,pt(b.left+15,my(b)),11,accentOn(c[Card]));
            else if(held)ui.icon(Icon::Clock,pt(b.left+15,my(b)),13,c[Secondary]);
            else ui.text(std::to_wstring(shelf==Shelf::All?index+1:i+1),box(b.left+1,b.top,27,h(b)),11,c[Secondary],Align::Center,500);
            const auto titleColor=held?c[Secondary]:active?accentOn(c[Card]):c[Ink];
            const bool next=shelf==Shelf::Next;
            const float rhs=b.right-4;
            const float y0=my(b)-12;
            const auto clock=box(rhs-(next?139:115),b.top,39,h(b));
            const float textWidth=clock.left-b.left-37;
            ui.text(t.title,box(b.left+32,b.top+4,textWidth,21),13,titleColor,Align::Left,610);
            ui.text(t.artist.empty()?L"Неизвестный исполнитель":t.artist,box(b.left+32,b.top+24,textWidth,17),11,c[Secondary]);
            ui.text(t.duration>0?timecode(t.duration):t.extension,clock,11,c[Secondary],Align::Right);
            if(!recyclePrompt&&!held){b.bottom=std::min(b.bottom,r.bottom);add(b,Cmd::Row,index);}
            auto action=[&](float right,Cmd cmd,Icon icon,bool active,bool visible){
                if(!visible||y0>=r.bottom)return;
                auto key=box(right-22,y0,22,24);
                const auto color=cmd==Cmd::Recycle?warning():accentOn(c[Card]);
                const bool overKey=hovering(cmd,index);
                if(overKey||active)ui.round(key,6,mix(c[Card],color,overKey?.18f:.082f));
                ui.icon(icon,pt(mx(key),my(key)),15,overKey||active?color:c[Secondary]);
                if(!recyclePrompt&&!held){key.bottom=std::min(key.bottom,r.bottom);add(key,cmd,index);}
            };
            const bool fav=listening.favorite(t.path);
            action(rhs-(next?72:48),Cmd::Favorite,fav?Icon::HeartFill:Icon::Heart,fav,true);
            if(next){
                action(rhs-48,Cmd::QueueUp,Icon::Up,false,true);
                action(rhs-24,Cmd::QueueDown,Icon::Down,false,true);
                action(rhs,Cmd::QueueRemove,Icon::Close,false,true);
            }else{
                const bool queued=includesPath(listening.queue,t.path);
                action(rhs-24,Cmd::Queue,queued?Icon::Yes:Icon::Plus,queued,index!=selected);
                action(rhs,Cmd::Recycle,Icon::Trash,false,!recycleWork&&!recyclePrompt&&(hotRow||(focus&&keyFocus&&GetFocus()==win)));
            }
        }
        ui.unclip();
        if(int(filtered.size())>pageSize()){
            float sh=std::max(23.f,h(r)*pageSize()/filtered.size()),y=r.top+(h(r)-sh)*scroll/(filtered.size()-pageSize());
            ui.round(box(r.right-3,r.top+1,3,h(r)-2),1.5f,edge(c[PanelColor],.092f));ui.round(box(r.right-3,y,3,sh),1.5f,edge(c[PanelColor],.32f));
        }
    }
    if(recyclePrompt){drawRecycleCard();return;}
    wstring line=recycleWork?L"Перемещаю файл в Корзину…":noticeUntil?notice:hot.c==Cmd::Recycle?L"Переместить файл в Корзину Windows":
        hot.c==Cmd::Favorite?L"В избранное / убрать":hot.c==Cmd::Queue?L"Добавить в очередь":hot.c==Cmd::QueueRemove?L"Убрать из очереди":
        hot.c==Cmd::QueueUp?L"Раньше в очереди":hot.c==Cmd::QueueDown?L"Позже в очереди":
        search.empty()?(shelf==Shelf::Next?L"Сначала добавленные вручную, затем по порядку":L"Сердце — избранное · + — в очередь"):L"Найдено: "+std::to_wstring(filtered.size());
    ui.text(line,box(p.left+14,p.bottom-23,w(p)-28,17),11,noticeUntil&&noticeDanger&&!recycleWork?warning():c[Secondary],Align::Center);
}
