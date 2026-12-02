void App::drawSound(){
    const auto p=l.pane;const float x=p.left+20,y=p.top,ww=w(p)-40;
    paneTitle(L"Звук и переходы",L"Громкость и следующий трек",Icon::Volume,true);
    toggle(box(x,y+73,ww,30),Cmd::Normalize,L"Нормализация громкости",cfg.normalize);
    ui.text(L"Выравнивает громкость при воспроизведении.\nАудиофайлы не меняются.",box(x,y+105,ww,42),12,c[Secondary],Align::Left,400,true);
    const wstring detail=!cfg.normalize?L"Исходная громкость":levelJob?L"Измеряю громкость в фоне…":item()&&includesPath(badLevel,selectedPath)?L"У этого трека не удалось измерить громкость":L"Цель −17 LUFS · усиление с запасом от перегрузки";
    ui.text(detail,box(x,y+151,ww,24),11,accentOn(c[PanelColor]));
    ui.line(pt(x,y+183),pt(x+ww,y+183),edge(c[PanelColor],.15f));
    ui.text(L"Переходы между треками",box(x,y+193,ww,25),15,c[Ink],Align::Left,610);
    constexpr const wchar_t* modes[]{L"Авто",L"Без пауз",L"Кроссфейд"};
    const float unit=(ww-12)/3;
    for(int i=0;i<3;++i)button(box(x+i*(unit+6),y+228,unit,35),Cmd::Transition,modes[i],Icon::None,false,cfg.transitions==i,i);
    constexpr const wchar_t* descriptions[]{L"Треки одного альбома идут без паузы.\nМежду другими треками — плавное сведение.",L"Следующий трек начинается сразу,\nбез наложения на предыдущий.",L"До трёх секунд наложения.\nУ коротких треков переход короче."};
    ui.text(descriptions[cfg.transitions],box(x,y+273,ww,70),12,c[Secondary],Align::Left,400,true);
}
void App::drawMini(){
    const auto W=l.W,H=l.H;
    ui.rect(box(0,0,W,H),c[Bg]);ui.round(box(8,8,W-16,H-16),12,c[PanelColor]);
    const auto jacket=box(17,22,75,75);const auto disc=pt(96,59.5f);
    vinyl(disc,34);ui.drawJacket(jacket,8,edge(c[Card],.30f),mix(c[Card],c[Accent],.13f));
    if(!ui.hasArt())ui.icon(Icon::Note,pt(mx(jacket),my(jacket)),25,accentOn(c[Card]));
    const auto* t=item();const float tx=134;
    ui.text(t?t->title:L"Волна",box(tx,16,W-tx-48,23),16,c[Ink],Align::Left,650);
    ui.text(t&&!t->artist.empty()?wstring_view(t->artist):restored.empty()?L"Мини-плеер · поверх окон":L"Позиция восстановлена",box(tx,39,W-tx-16,19),11,c[Secondary]);
    button(box(W-41,15,25,26),Cmd::Mini,{},Icon::Restore);
    button(box(tx,65,30,32),Cmd::Prev,{},Icon::Prev);
    button(box(tx+36,63,39,36),Cmd::Play,{},audio.playing()?Icon::Pause:Icon::Play,true);
    button(box(tx+81,65,30,32),Cmd::Next,{},Icon::Next);
    if(t){const bool liked=listening.favorite(selectedPath);button(box(tx+117,65,27,32),Cmd::Favorite,{},liked?Icon::HeartFill:Icon::Heart,false,liked,selected);}
    auto vg=l.vol;
    const Color bed=mix(c[PanelColor],c[Ink],.15f);
    ui.icon(cfg.mute||cfg.volume==0?Icon::Mute:Icon::Volume,pt(vg.left+10,74),15,c[Secondary]);add(box(vg.left-.5f,65,22,20),Cmd::Mute);
    ui.text(std::to_wstring(cfg.volume)+L"%",box(vg.left+20,64,w(vg)-20,20),10,c[Secondary],Align::Right);
    ui.round(vg,2,bed);if(cfg.volume)ui.round(box(vg.left,vg.top,w(vg)*cfg.volume*.01f,4),2,cfg.mute?edge(c[Card]):c[Accent]);
    add(box(vg.left-2,vg.top-6,w(vg)+4,14),Cmd::Volume);
    auto s=l.seek;const double pos=drag==Cmd::Seek?seekDraft*trackDuration:audio.heardPosition();
    const float fill=trackDuration>0?std::clamp(float(pos/trackDuration),0.f,1.f):0;
    ui.round(s,2,bed);if(fill>0)ui.round(box(s.left,s.top,w(s)*fill,4),2,c[Accent]);
    if(trackDuration>0){if(hovering(Cmd::Seek)||drag==Cmd::Seek)ui.circle(pt(s.left+w(s)*fill,my(s)),4,c[Accent]);add(box(s.left-2,s.top-6,w(s)+4,14),Cmd::Seek);}
    ui.text(timecode(pos),box(s.left,s.bottom+2,59,15),10,c[Secondary]);
    ui.text(timecode(trackDuration),box(s.right-59,s.bottom+2,59,15),10,c[Secondary],Align::Right);
    wstring_view hint=hovering(Cmd::Mini)?L"Обычный вид · Ctrl+M":!notice.empty()?wstring_view(notice):L"Поверх окон";
    ui.text(hint,box(s.left+61,s.bottom+2,w(s)-122,15),10,noticeDanger&&!notice.empty()?warning():c[Secondary],Align::Center);
}
void App::drawLrc(){
    const auto p=l.pane,area=l.editRows;const float x=p.left+16,y=p.top;
    paneTitle(L"Редактор LRC",draft.title,Icon::Pen);
    const bool live=audio.playing();const double pos=audio.heardPosition();
    button(box(x,y+70,35,29),Cmd::Play,{},live?Icon::Pause:Icon::Play,true);
    const auto rail=l.seek;const float fraction=trackDuration>0?std::clamp(float((drag==Cmd::Seek?seekDraft*trackDuration:pos)/trackDuration),0.f,1.f):0.f;
    ui.round(rail,2,edge(c[Card],.19f));if(fraction>0)ui.round(box(rail.left,rail.top,w(rail)*fraction,4),2,c[Accent]);
    if(trackDuration>0)add(box(rail.left-2,rail.top-7,w(rail)+4,16),Cmd::Seek);
    ui.text(lrcTimeLabel(int(std::clamp(pos*1000.,0.,86400000.))),box(p.right-95,y+70,78,29),13,c[Ink],Align::Right,650);
    ui.text(draft.text?L"1 / 2 · Введите или вставьте текст":L"2 / 2 · Отметьте начало каждой строки",box(x,y+110,w(p)-32,27),14,c[Ink],Align::Left,610);
    if(draft.text){edit(LrcInput);}
    else{
        ui.round(area,8,c[Card]);ui.clip(area);
        const int begin=std::clamp(draft.top,0,std::max(0,int(draft.rows.size())-1));
        for(int i=begin;i<int(draft.rows.size());++i){
            auto r=box(area.left+2,area.top+float(i-begin)*33,w(area)-4,33);
            if(r.top>=area.bottom)break;
            const bool cur=i==draft.row;
            const auto bg=cur?mix(c[Card],c[Accent],.19f):hovering(Cmd::LrcRow,i)?edge(c[Card],.06f):c[Card];
            ui.round(inset(r,1.f),6,bg);
            const auto& row=draft.rows[i];
            ui.text(lrcTimeLabel(row.ms),box(r.left+8,r.top,73,h(r)),12,row.ms<0?c[Secondary]:accentOn(bg),Align::Left,650);
            ui.text(row.text,box(r.left+82,r.top,w(r)-88,h(r)),13,c[Ink],Align::Left,cur?650:450);
            r.bottom=std::min(r.bottom,area.bottom);add(r,Cmd::LrcRow,i);
        }
        ui.unclip();
    }
    const float by=p.bottom-69,ww=w(p)-32;
    if(draft.text){
        button(box(x,by,ww,34),Cmd::LrcRows,L"К разметке",Icon::None,true);
    }else{
        const float unit=(ww-16)/4.f;
        button(box(x,by,unit,34),Cmd::LrcText,L"Текст");
        button(box(x+unit+5,by,unit,34),Cmd::LrcSeek,L"К метке",Icon::None,false,false,0,draft.rows.empty()||draft.rows[draft.row].ms<0);
        button(box(x+2*(unit+5),by,unit,34),Cmd::LrcStamp,L"Метка");
        button(box(x+3*(unit+5),by,unit,34),Cmd::LrcSave,L"Сохр. .lrc",Icon::None,true);
    }
    const wstring_view hint=draft.message.empty()?(draft.text?L"Пустые строки между куплетами пропускаются":L"Enter — метка · Backspace — убрать · Ctrl+S — сохранить"):wstring_view(draft.message);
    ui.text(hint,box(x,by+38,ww,22),11,draft.message.empty()?c[Secondary]:accentOn(c[PanelColor]),Align::Center,450);
}
