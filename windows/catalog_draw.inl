void App::drawDownload(){
    const auto titleLine=l.catalogHeader;const auto list=l.catalogRows;
    const auto base=c[PanelColor],muted=c[Secondary];
    const auto problem=luma(base)>.4f?0xa13621:0xffab93;
    paneTitle(L"Яндекс Музыка",L"Каталог · MP3, приоритет 320 кбит/с",Icon::Download);
    edit(Query,L"Исполнитель или название трека");
    auto q=l.inputs[Query];ui.icon(Icon::Search,pt(q.left+16,my(q)),15,accentOn(c[Card]));
    button(l.find,Cmd::Find,catalogJob?L"Ищу…":L"Найти",Icon::None,true,false,0,bool(catalogJob),keyFocus&&dlTab==FocusFind);
    edit(Token,L"OAuth-токен Яндекс Музыки");
    auto z=l.inputs[Token];auto eye=box(z.right-96,z.top+4,91,h(z)-8);const bool showFocus=keyFocus&&dlTab==FocusReveal;
    if(hovering(Cmd::Reveal)||showFocus)ui.round(eye,6,edge(c[Card],.075f));
    if(showFocus)ui.border(inset(eye,.5f),6,c[Accent]);
    ui.icon(showToken?Icon::Hide:Icon::Eye,pt(eye.left+13,my(eye)),14,muted);
    ui.text(showToken?L"Скрыть":L"Показать",box(eye.left+26,eye.top,w(eye)-28,h(eye)),12,muted);add(eye,Cmd::Reveal);

    const auto count=catalogGroups.size();
    const bool versions=hasCatalogVersions();
    const auto batch=versions?box(l.batch.right-155,l.batch.top,155,h(l.batch)):l.batch;
    wstring caption=count?L"Результаты · "+std::to_wstring(count):L"Результаты поиска";
    ui.text(caption,box(titleLine.left,titleLine.top,batch.left-titleLine.left-9,h(titleLine)),14,c[Ink],Align::Left,630);
    const auto pending=waiting.size()+(work&&!work->library?1u:0u);
    if(pending&&w(titleLine)>=495){
        auto status=box(batch.left-125,titleLine.top+5,114,h(titleLine)-10);
        ui.round(status,6,mix(c[Card],c[Accent],.115f));
        ui.text(L"В очереди: "+std::to_wstring(pending),status,11,accentOn(c[Card]),Align::Center,550);
    }
    const bool canBatch=queueableCount()>0;
    if(versions&&!canBatch){
        ui.text(L"Выберите версию",batch,11,muted,Align::Right,550);
    }else button(batch,Cmd::FetchAll,versions?L"Все одиночные":L"Скачать все",Icon::Stack,true,false,0,!canBatch,keyFocus&&dlTab==FocusAll);
    if(!count){
        auto panel=box(list.left,list.top,w(titleLine),h(list));
        auto bg=mix(base,c[Card],.58f);ui.round(panel,9,bg);ui.border(inset(panel,.5f),9,edge(bg,.095f));
        const auto center=pt(mx(panel),my(panel)-34.f);
        ui.circle(center,19,mix(bg,findError?problem:c[Accent],.15f));
        ui.icon(catalogJob?Icon::Wave:findError?Icon::Search:foundOnce?Icon::List:Icon::Search,center,18,findError?problem:accentOn(bg));
        const wchar_t* headline=catalogJob?L"Ищу в каталоге…":findError?L"Не удалось найти треки":foundOnce?L"Ничего не найдено":L"Найдите любимый трек";
        wstring subtitle=catalogJob?L"«"+catalogJob->query+L"»":foundOnce?findMessage:L"Введите запрос и нажмите «Найти» или Enter.";
        ui.text(headline,box(panel.left+10,center.y+23,w(panel)-20,23),15,c[Ink],Align::Center,635);
        ui.text(subtitle,box(panel.left+14,center.y+47,w(panel)-28,38),12,findError?problem:muted,Align::Center,440,true);
    }else{
        ui.clip(list);
        auto addClipped=[&](Rect r,Cmd command,int i){
            r.top=std::max(r.top,list.top);r.bottom=std::min(r.bottom,list.bottom);
            if(r.top<r.bottom)add(r,command,i);
        };
        for(int index=0;index<int(catalogRows.size());++index){
            const auto& slot=catalogRows[index];
            if(slot.bottom()<=catalogScroll)continue;
            const float y=list.top+slot.top-catalogScroll;
            if(y>=list.bottom)break;
            const auto& group=catalogGroups[slot.group];
            const bool header=slot.header(),child=slot.variant,expanded=header&&slot.group==expandedCatalog;
            const int track=header?group.main():slot.track;
            const auto& t=results[track];const auto& state=stamp(t);
            const bool focus=keyFocus&&catalogIndex==index&&dlTab==FocusRows;
            const bool hovered=hovering(Cmd::CatalogRow,index)||hovering(Cmd::Fetch,index);
            const bool busy=!header&&state.phase==Phase::Loading;
            const bool failed=!header&&state.phase==Phase::Failed;
            const bool saved=!header&&state.phase==Phase::Saved;
            const bool queued=!header&&state.phase==Phase::Queued;
            const float indent=child?18.f:0.f;
            const auto row=box(list.left+indent,y,w(list)-indent,slot.height);
            auto bg=child?mix(c[Card],base,.33f):c[Card];
            if(busy||focus||expanded)bg=mix(bg,c[Accent],busy?.095f:.10f);
            else if(hovered)bg=edge(bg,.045f);
            if(child){
                const auto x=list.left+7;auto rail=mix(edge(base,.18f),c[Accent],.26f);
                ui.line(pt(x,y-catalog::Gap),pt(x,group.tracks.back()==track?my(row):row.bottom),rail);
                ui.line(pt(x,my(row)),pt(row.left-1,my(row)),rail);
            }
            ui.round(row,9,bg);ui.border(inset(row,.5f),9,focus?c[Accent]:edge(bg,busy||expanded?.20f:.10f),focus?1.5f:1.f);
            float size=child?62.f:100.f;
            auto cover=box(row.left+(child?7.f:5.f),my(row)-size*.5f,size,size);
            if(!ui.drawThumb(unsigned(track),cover,6)){
                auto pl=mix(base,c[Accent],.13f);
                ui.round(cover,6,pl);ui.ring(pt(mx(cover),my(cover)),size*.25f,edge(pl,.085f),1);
                ui.ring(pt(mx(cover),my(cover)),size*.31f,edge(pl,.068f),1);
                ui.icon(Icon::Note,pt(mx(cover),my(cover)),child?17.f:21.f,accentOn(pl));
            }
            addClipped(row,Cmd::CatalogRow,index);
            const float x=cover.right+(child?10.f:13.f),end=row.right-11;
            const bool roomy=w(row)>=495.f;
            const float actionWidth=child?(roomy?118.f:103.f):(roomy?126.f:124.f);
            const float actionY=child?(roomy?19.f:32.f):(roomy?25.f:55.f);
            const auto action=box(end-actionWidth,y+actionY,actionWidth,roomy?34.f:28.f);
            const float textEnd=roomy?action.left-14.f:end;
            const auto drawAction=[&](Cmd command,wstring_view label,Icon icon,bool primary,bool active){
                const size_t hits=buttons.size();
                const bool visible=action.bottom>list.top&&action.top<list.bottom;
                button(action,command,label,icon,primary,active,index,!visible,focus);
                if(buttons.size()>hits){buttons.back().r.top=std::max(action.top,list.top);buttons.back().r.bottom=std::min(action.bottom,list.bottom);}
            };
            if(header){
                const auto n=std::to_wstring(group.tracks.size());
                ui.text(t.naming.base,box(x,y+(roomy?14.f:7.f),textEnd-x,25),roomy?16:15,c[Ink],Align::Left,660);
                ui.text(t.artist,box(x,y+(roomy?43.f:31.f),textEnd-x,19),12,muted);
                drawAction(Cmd::CatalogRow,expanded?wstring(L"Свернуть"):L"Версии · "+n,expanded?Icon::Up:Icon::Down,false,expanded);
                int ready=0,pendingVersions=0;
                for(int j:group.tracks){const auto phase=stamp(results[j]).phase;ready+=phase==Phase::Saved;pendingVersions+=phase==Phase::Queued||phase==Phase::Loading;}
                auto note=ready?L"Скачано "+std::to_wstring(ready)+L" из "+n:
                    pendingVersions?L"В очереди: "+std::to_wstring(pendingVersions):
                    expanded?wstring(L"Выберите вариант ниже"):wstring(L"Оригинал и другие версии");
                if(!ready&&!pendingVersions&&std::none_of(group.tracks.begin(),group.tracks.end(),[&](int j){return results[j].naming.primary;}))note=expanded?L"Выберите вариант ниже":L"Варианты трека";
                ui.text(note,box(x,y+(roomy?73.f:85.f),end-x,roomy?19.f:18.f),roomy?12:11,expanded||ready?accentOn(bg):muted);
                continue;
            }
            const auto labelOf=[](const CatalogTrack& item){return item.naming.primary?wstring(L"Оригинал"):item.naming.version;};
            const auto title=child?labelOf(t):t.title;
            ui.text(title,box(x,y+(child?4.f:roomy?14.f:7.f),textEnd-x,25),child?14:roomy?16:15,c[Ink],Align::Left,640);
            wchar_t time[24]{};
            if(t.durationMs)std::swprintf(time,std::size(time),L"%02u:%02u",t.durationMs/60000,(t.durationMs/1000)%60);
            const float detailY=y+(child?28.f:roomy?43.f:31.f);
            if(child){
                wstring detail=time;
                if(!t.album.empty()){if(!detail.empty())detail+=L" · ";detail+=t.album;}
                if(std::any_of(group.tracks.begin(),group.tracks.end(),[&](int j){
                    return j!=track&&labelOf(results[j])==title&&results[j].durationMs==t.durationMs&&results[j].album==t.album;
                })){if(!detail.empty())detail+=L" · ";detail+=L"ID "+t.id;}
                if(detail.empty())detail=t.artist;
                const float right=action.left-9;
                ui.text(detail,box(x,detailY,std::max(0.f,right-x),19),roomy?12:11,muted);
            }else{
                const auto duration=box(textEnd-54,detailY,54,19);
                ui.text(t.artist,box(x,detailY,std::max(0.f,(t.durationMs?duration.left-8:textEnd)-x),19),12,muted);
                if(t.durationMs){
                    ui.icon(Icon::Clock,pt(duration.left+7,my(duration)),13,muted);
                    ui.text(time,box(duration.left+17,duration.top,37,h(duration)),11,muted,Align::Right,510);
                }
            }
            if(busy||saved||queued){
                auto tint=mix(bg,c[Accent],saved?.16f:busy?.18f:.085f);auto ink=(saved||busy)?accentOn(tint):muted;
                ui.round(action,7,tint);
                ui.icon(saved?Icon::Yes:busy?Icon::Download:Icon::Clock,pt(action.left+16,my(action)),14,ink);
                ui.text(saved?L"Скачано":busy?L"Скачиваю…":L"В очереди",box(action.left+28,action.top,w(action)-31,h(action)),12,ink,Align::Left,600);
            }else drawAction(Cmd::Fetch,failed?L"Повторить":L"Скачать",failed?Icon::Refresh:Icon::Download,!failed,false);
            if(busy){
                ui.text(state.message,box(x,y+(child?(roomy?54.f:59.f):roomy?66.f:83.f),end-x,roomy?19.f:16.f),roomy?12:10,accentOn(bg));
                auto bar=box(x,row.bottom-(child?7.f:roomy?19.f:8.f),end-x,3);
                ui.round(bar,1.5f,edge(bg,.18f));
                ui.round(box(bar.left,bar.top,std::max(3.f,w(bar)*state.fraction),3),1.5f,c[Accent]);
            }else if(failed||(saved&&!state.message.empty())){
                ui.text(state.message,box(x,y+(child?57.f:roomy?68.f:82.f),end-x,child?24.f:roomy?30.f:26.f),roomy?12:10,failed?problem:muted,Align::Left,490,true);
            }
        }
        ui.unclip();
        if(maxCatalogScroll()>0){
            const auto track=scrollbar(),thumb=scrollThumb();
            ui.round(inset(track,.9f),3,edge(base,.12f));
            ui.round(inset(thumb,.6f),3,hovering(Cmd::CatalogScroll)||drag==Cmd::CatalogScroll?c[Accent]:mix(edge(base,.35f),c[Accent],.31f));
            add(track,Cmd::CatalogScroll);
        }
    }
    const auto f=l.catalogFooter;const float lw=std::clamp(w(f)*.55f,181.f,223.f);
    ui.line(pt(f.left,f.top-1),pt(f.right,f.top-1),edge(base,.12f));
    const bool installing=work&&work->library;
    button(box(f.left,f.top+6,lw,27),Cmd::Library,libraryReady?L"Библиотека готова":installing?L"Загрузка библиотеки…":L"Скачать библиотеку",libraryReady?Icon::Yes:Icon::Box,false,false,0,bool(work)||libraryReady,keyFocus&&dlTab==FocusLibrary);
    const float fw=w(f)-lw-8;
    button(box(f.right-fw,f.top+6,fw,27),Cmd::Music,fw>=158?L"Папка медиатеки":L"Папка",Icon::Out,false,false,0,downloadFolder().empty(),keyFocus&&dlTab==FocusFolder);
    auto dir=downloadFolder();const auto label=dir.empty()?L"Папка не выбрана":L"Сохранение: "+(samePath(dir,cfg.music)?wstring(L"Музыка"):leaf(dir));
    const auto& detail=libraryMessage;
    if(installing){
        ui.round(box(f.left,f.bottom-13,lw,3),1.5f,edge(base,.16f));
        ui.round(box(f.left,f.bottom-13,std::max(3.f,lw*libraryProgress),3),1.5f,c[Accent]);
        ui.text(detail,box(f.left+lw+9,f.top+34,fw-1,17),10,muted);
    }else if(!detail.empty()&&!libraryReady){
        ui.text(detail,box(f.left,f.top+34,w(f),17),11,problem);
    }else{
        ui.text(label,box(f.left,f.top+34,w(f),17),11,muted);
    }
}
