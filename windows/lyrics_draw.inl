void App::drawLyrics(){
    if(lyricReveal<=0||h(l.lyricCard)<115.f)return;
    const auto base=c[PanelColor];const float dy=(1.f-lyricReveal)*10.f;
    auto translate=[&](Rect b){b.top+=dy;b.bottom+=dy;return b;};
    const auto card=translate(l.lyricCard),area=translate(l.lyricBody);
    const bool enabled=lyricsOpen&&lyricReveal>.72f&&sheet==Sheet::Player;
    ui.fade(lyricReveal);
    for(int k=5;k>=1;k--)ui.round(box(card.left-k,card.top-.6f*k,w(card)+2*k,h(card)+1.5f*k),15+k,0,.035f);
    ui.round(card,15,base,.965f);ui.border(inset(card,.5f),15,mix(base,c[Accent],.28f));
    if(enabled)add(card,Cmd::LyricPanel);
    const auto icon=box(card.left+13,card.top+14,31,31);const auto fill=mix(base,c[Accent],.17f);
    ui.round(icon,8,fill);ui.icon(Icon::Lyrics,pt(mx(icon),my(icon)),17,accentOn(fill));
    const auto refresh=box(card.right-170,card.top+14,115,30);
    const float tx=icon.right+9,tw=std::max(0.f,refresh.left-tx-6);
    ui.text(L"Текст песни",box(tx,card.top+9,tw,25),18,c[Ink],Align::Left,650);
    wstring source;
    switch(lyricSource){
        case LyricSource::Lrc:source=L"Локальный .lrc";break;
        case LyricSource::Text:source=L"Локальный .txt";break;
        case LyricSource::Embedded:source=L"Встроен в MP3";break;
        case LyricSource::Online:source=L"LRCLIB";break;
        default:source=L"Из файла или LRCLIB";break;
    }
    if(lyricDoc.synced&&lyricSource==LyricSource::Online)source+=L" · таймкоды";
    ui.text(source,box(tx,card.top+32,tw,17),11,c[Secondary]);
    const bool refreshable=enabled&&item()&&!lyricJob&&!heldFile(selectedPath);
    button(refresh,Cmd::LyricRefresh,lyricJob?L"Ищу…":L"Обновить",lyricJob?Icon::Clock:Icon::Refresh,false,false,0,!refreshable);
    button(box(card.right-48,card.top+14,35,30),Cmd::Lrc,{},Icon::Pen,false,false,0,!enabled||!audio.loaded());
    ui.line(pt(card.left+14,area.top-2),pt(card.right-14,area.top-2),edge(base,.11f));
    if(!lyricDoc.lines.empty()){
        const int size=l.wide?24:19;
        lyricReflow(area,size);
        ui.clip(area);
        const float origin=area.top+lyricLead-lyricY;
        const auto first=std::upper_bound(lyricEdges.begin(),lyricEdges.end(),area.top-origin);
        const size_t start=first==lyricEdges.begin()?0:size_t(first-lyricEdges.begin()-1);
        for(size_t i=start;i<lyricDoc.lines.size();i++){
            const float y=origin+lyricEdges[i],height=lyricEdges[i+1]-lyricEdges[i];if(y>=area.bottom)break;
            const auto& row=lyricDoc.lines[i];if(row.text.empty())continue;
            const auto rowbox=box(area.left+2,y+1,w(area)-14,height-2);
            const bool current=int(i)==lyricActive;
            const bool timed=lyricDoc.synced&&row.ms>=0;
            const bool hovered=timed&&hovering(Cmd::LyricLine,int(i));
            auto rowBg=base;
            if(current||hovered){
                rowBg=mix(base,current?c[Accent]:c[Ink],current?.132f:.062f);
                ui.round(rowbox,8,rowBg,current?.99f:.90f);
            }
            if(current)ui.round(box(rowbox.left+2,y+7,3,std::min(27.f,height-12)),1.5f,c[Accent]);
            const auto ink=current?accentOn(rowBg):lyricDoc.synced?mix(c[Ink],c[Secondary],.14f):c[Ink];
            ui.text(row.text,box(area.left+13,y+4,lyricMeasureWidth,height-8),size,ink,Align::Left,600,true);
            if(timed){
                const float hh=std::min(height,41.f);
                ui.text(timecode(row.ms/1000.),box(area.right-60,y,41,hh),11,current?accentOn(rowBg):c[Secondary],Align::Right,500);
                if(enabled&&audio.loaded()){
                    auto hitBox=rowbox;hitBox.top=std::max(y,area.top);hitBox.bottom=std::min(y+height,area.bottom);
                    add(hitBox,Cmd::LyricLine,int(i));
                }
            }
        }
        ui.unclip();
        if(lyricMax>0){
            const auto rail=lyricScrollRail(),thumb=lyricThumb();
            ui.round(rail,3,edge(base,.09f));
            ui.round(thumb,3,drag==Cmd::LyricScroll||hovering(Cmd::LyricScroll)?accentOn(base):edge(base,.34f));
            if(enabled)add(box(rail.left-4,rail.top-2,w(rail)+8,h(rail)+4),Cmd::LyricScroll);
        }
        const auto ft=area.bottom+2;
        ui.line(pt(card.left+14,ft),pt(card.right-14,ft),edge(base,.11f));
        const bool resume=lyricDoc.synced&&!lyricFollow;
        const auto follow=box(card.right-94,card.bottom-27,81,22);
        wstring_view hint=lyricStatus;
        if(lyricJob)hint=L"Повторный поиск в LRCLIB…";
        else if(hovering(Cmd::Lrc))hint=L"Редактор LRC · Ctrl+E";
        else if(hint.empty())hint=lyricDoc.synced?L"Нажмите строку для перемотки":L"Прокрутка колесом или клавишами ↑ ↓";
        ui.text(hint,box(card.left+14,ft+2,(resume?follow.left:card.right-10)-card.left-17,card.bottom-ft-4),11,lyricWarning&&!lyricJob?warning():c[Secondary]);
        if(resume)button(follow,Cmd::LyricFollow,L"К строке",Icon::None,false,true,0,!enabled);
    }else{
        wstring_view top=lyricJob?L"Ищу текст песни…":!item()?L"Выберите трек":lyricStatus.empty()?L"Текст песни пока недоступен":wstring_view(lyricStatus);
        wstring_view sub=lyricJob?L"Локальные файлы и библиотека LRCLIB":!item()?L"Текст появится после выбора трека":L"Можно добавить .lrc или .txt рядом с аудиофайлом";
        const float y=my(area)-4.f;
        ui.icon(lyricJob?Icon::Clock:Icon::Lyrics,pt(mx(area),y-35),25,accentOn(base));
        ui.text(top,box(area.left+3,y-18,w(area)-6,43),16,lyricWarning?warning():c[Ink],Align::Center,650,true);
        ui.text(sub,box(area.left+3,y+26,w(area)-6,32),11,c[Secondary],Align::Center,400,true);
    }
    ui.fade(1.f);
}
