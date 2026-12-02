void App::stopLyricLookup(){
    if(lyricJob){lyricJob->cancel=true;lyricJob.reset();}
}
void App::resetLyricViewport(){
    lyricEdges.clear();lyricMeasureWidth=0;lyricLead=lyricMax=lyricY=lyricTarget=0;
    lyricActive=-1;lyricFollow=true;
    auto line=[](Cmd cmd){return cmd==Cmd::LyricLine||cmd==Cmd::LyricScroll||cmd==Cmd::LyricFollow;};
    std::erase_if(buttons,[&](const Hit& hit){return line(hit.c)||hit.c==Cmd::LyricRefresh;});
    if(line(hot.c))hot={};
    if(line(down.c)||down.c==Cmd::LyricRefresh)down={};
    if(drag==Cmd::LyricScroll){drag=Cmd::None;if(GetCapture()==win)ReleaseCapture();}
}
void App::lyricsTrackChanged(){
    stopLyricLookup();resetLyricViewport();lyricDoc={};lyricSource=LyricSource::None;lyricStatus.clear();lyricWarning=false;
    if(lyricsOpen)startLyricLookup(false);
}
void App::toggleLyrics(){
    lyricsOpen=!lyricsOpen;
    if(lyricsOpen){if(!lyricJob)startLyricLookup(false);}
    else{stopLyricLookup();if(drag==Cmd::LyricScroll){drag=Cmd::None;if(GetCapture()==win)ReleaseCapture();}}
    paint();
}
void App::startLyricLookup(bool refresh){
    auto* current=item();
    if(!lyricsOpen||closing||!current||lyricJob||heldFile(current->path)||
       (recyclePrompt&&samePath(recyclePrompt->listedPath,current->path)))return;
    auto job=std::make_shared<LyricJob>();job->serial=++lyricSerial;job->track=*current;
    lyricStatus.clear();lyricWarning=false;
    try{
        lyricJobs.push_back(job);lyricJob=job;
        std::thread([job,r=relay,refresh]{
            LyricLookup result;
            try{result=findLyrics(job->track,refresh,job->cancel);}
            catch(...){result.error=true;result.message=L"Не удалось открыть текст песни";}
            if(job->cancel)result={};
            {std::lock_guard lock(job->m);job->result=std::move(result);}
            r->notify(LyricMsg,job->serial);
        }).detach();
    }catch(...){std::erase(lyricJobs,job);lyricJob.reset();lyricWarning=true;lyricStatus=L"Не удалось начать поиск текста";}
    paint();
}
LyricCommit App::installLyricsTag(LyricWrite& plan){
    auto installed=plan.install();
    if(installed!=LyricCommit::Busy||!audio.loaded()||!samePath(plan.path,selectedPath))return installed;
    // Streaming audio can hold the old MP3 without delete sharing. Reopen only
    // when needed; keep pause/play, repeat, the cursor and the vinyl animation.
    audio.cancelPreload(true,true);syncPlayback();upcomingId=0;upcoming.clear();nextDirty=true;
    if(!releaseFileLevel(plan.path))return LyricCommit::Busy;
    if(!samePath(plan.path,selectedPath))return plan.install();
    const auto ms=audio.position();const bool live=audio.playing(),ended=handledEnd;
    audio.unload();installed=plan.install();
    if(audio.load(selectedPath,false,playbackId,trackLevel(selectedPath))){
        audio.seek(ms);if(live)audio.toggle();handledEnd=ended;
    }else toast(L"Не удалось возобновить чтение MP3",5600,true);
    nextDirty=true;startLevel();return installed;
}
void App::lyricEvent(uint32_t id){
    auto at=std::find_if(lyricJobs.begin(),lyricJobs.end(),[&](const auto& job){return job->serial==id;});
    if(at==lyricJobs.end())return;
    auto job=*at;lyricJobs.erase(at);
    auto accepted=lyricJob==job;
    if(accepted)lyricJob.reset();
    LyricLookup result;
    {std::lock_guard lock(job->m);result=std::move(job->result);}
    if(closing){result={};finishClose();return;}
    if(!accepted||job->cancel||!samePath(job->track.path,selectedPath)||heldFile(job->track.path))return;
    const auto& path=job->track.path;
    if(result.audioBefore&&!sameLyricFile(path,*result.audioBefore)){
        lyricWarning=true;lyricStatus=L"Файл трека изменился. Найдите текст заново.";paint();return;
    }
    lyricWarning=result.error;lyricStatus=std::move(result.message);
    if(result.source==LyricSource::Online){
        const bool protectedFile=!result.audioBefore||(recyclePrompt&&samePath(path,recyclePrompt->listedPath));
        if(protectedFile||!result.sidecar){
            lyricStatus=L"Текст найден, но не сохранён рядом с треком";lyricWarning=true;
        }else{
            const auto saved=result.sidecar->install();
            if(saved!=LyricCommit::Done){
                lyricStatus=saved==LyricCommit::Changed?L"Локальный текст не перезаписан":L"Не удалось сохранить файл текста";lyricWarning=true;
            }else if(result.embedExpected){
                const bool embedded=result.id3&&installLyricsTag(*result.id3)==LyricCommit::Done;
                lyricStatus=embedded?L"Сохранено: .lrc и тег ID3":L".lrc сохранён · не удалось записать ID3";lyricWarning=!embedded;
            }else lyricStatus=result.text.synced?L"Сохранено рядом с треком: .lrc":L"Сохранено рядом с треком: .txt";
        }
    }
    if(!result.text.lines.empty()){
        // A plain-only online response must not discard already loaded local timecodes.
        if(lyricDoc.synced&&!result.text.synced&&result.source==LyricSource::Online){
            if(!lyricWarning)lyricStatus=L"Найден .txt · прежние таймкоды сохранены";
        }else{
            lyricDoc=std::move(result.text);lyricSource=result.source;resetLyricViewport();
            lyricActive=currentLyric(lyricDoc,lyricClock());
        }
    }
    paint();
}
int App::lyricClock()const{
    const double seconds=audio.heardPosition();return std::isfinite(seconds)?int(std::clamp(seconds*1000.+.5,0.,86400000.)):0;
}
void App::lyricReflow(Rect area,int size){
    const float width=std::max(40.f,w(area)-(lyricDoc.synced?82.f:27.f));
    if(lyricEdges.empty()||lyricMeasureWidth!=width||lyricFontSize!=size){
        lyricMeasureWidth=width;lyricFontSize=size;lyricEdges.clear();lyricEdges.reserve(lyricDoc.lines.size()+1);lyricEdges.push_back(0);
        constexpr int weight=600;
        for(const auto& row:lyricDoc.lines){
            const float rowHeight=row.text.empty()?(lyricDoc.synced?22.f:18.f):std::max(float(size)+16,std::ceil(ui.textHeight(row.text,width,size,weight))+15.f);
            lyricEdges.push_back(lyricEdges.back()+rowHeight);
        }
    }
    const float room=std::max(0.f,h(area));
    lyricLead=lyricDoc.synced&&lyricEdges.size()>1?std::max(0.f,(room-lyricEdges[1])*.5f):0.f;
    const float tail=lyricDoc.synced&&lyricEdges.size()>1?std::max(0.f,(room-lyricEdges.back()+lyricEdges[lyricEdges.size()-2])*.5f):0.f;
    lyricMax=std::max(0.f,lyricLead+lyricEdges.back()+tail-room);
    lyricY=std::clamp(lyricY,0.f,lyricMax);lyricTarget=std::clamp(lyricTarget,0.f,lyricMax);
    if(lyricFollow)lyricCenter();
}
void App::lyricCenter(){
    if(!lyricDoc.synced||lyricEdges.size()!=lyricDoc.lines.size()+1||lyricEdges.size()<2)return;
    if(lyricActive<0){lyricTarget=0;return;}
    int i=lyricActive;
    while(i>0&&lyricDoc.lines[i].text.empty())--i;
    lyricTarget=std::clamp(lyricLead+(lyricEdges[i]+lyricEdges[i+1]-h(l.lyricBody))*.5f,0.f,lyricMax);
}
void App::followLyrics(){lyricFollow=true;lyricActive=currentLyric(lyricDoc,lyricClock());lyricCenter();paint();}
void App::scrollLyrics(float where,bool immediate){
    if(lyricMax<=0)return;
    lyricFollow=false;lyricTarget=std::clamp(where,0.f,lyricMax);
    if(immediate)lyricY=lyricTarget;
    paint();
}
void App::seekLyric(size_t n){
    if(!lyricsOpen||!audio.loaded()||!lyricDoc.synced||n>=lyricDoc.lines.size()||lyricDoc.lines[n].ms<0)return;
    seekTo(lyricDoc.lines[n].ms/1000.);
}
Rect App::lyricScrollRail()const{
    auto r=l.lyricBody;float dy=10.f*(1.f-lyricReveal);
    return box(r.right-8,r.top+2+dy,6,std::max(0.f,h(r)-4));
}
Rect App::lyricThumb()const{
    auto r=lyricScrollRail();const float size=h(r),body=h(l.lyricBody);
    if(size<=0||lyricMax<=0)return {};
    const auto extent=std::min(size,std::max(23.f,size*body/(body+lyricMax)));
    return box(r.left,r.top+(size-extent)*lyricY/lyricMax,w(r),extent);
}
bool App::tickLyrics(float dt){
    bool changed=false;
    auto ease=[&](float& v,float goal,float speed,float epsilon){
        if(v==goal)return;
        const auto delta=goal-v;
        v=std::abs(delta)<epsilon?goal:v+delta*(1.f-std::exp(-dt*speed));changed=true;
    };
    ease(lyricReveal,lyricsOpen?1.f:0.f,18.f,.007f);
    if(lyricReveal>0&&sheet==Sheet::Player){
        const int next=audio.loaded()?currentLyric(lyricDoc,lyricClock()):-1;
        if(lyricActive!=next){lyricActive=next;if(lyricFollow)lyricCenter();changed=true;}
        ease(lyricY,lyricTarget,13.f,.3f);
    }
    return changed;
}
void App::finishClose(){if(closing&&!work&&!recycleWork&&lyricJobs.empty())DestroyWindow(win);}
