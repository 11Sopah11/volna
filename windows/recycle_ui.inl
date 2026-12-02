wstring recycleText(RecycleStatus status){
    switch(status){
        case RecycleStatus::Moved:return L"Файл перемещён в Корзину Windows";
        case RecycleStatus::Missing:return L"Файла уже нет в папке";
        case RecycleStatus::Changed:return L"Файл изменился. Выберите его заново";
        case RecycleStatus::Unavailable:return L"Корзина недоступна для этого файла";
        case RecycleStatus::Cancelled:return L"Перемещение отменено";
        case RecycleStatus::Failed:return L"Не удалось переместить файл в Корзину";
    }
    return {};
}
void App::askRecycle(int index){
    if(closing||sheet!=Sheet::Tracks||recyclePrompt||recycleWork||index<0||index>=int(tracks.size()))return;
    const auto path=tracks[index].path;
    RecycleStatus failure{};auto source=findRecycleSource(path,failure);
    if(!source){toast(recycleText(failure),5600,true);if(failure==RecycleStatus::Missing)rescan();return;}
    recyclePrompt=RecyclePrompt{std::move(*source),path};
    recycleYes=false;hot={};down={};SetFocus(win);layout();paint();
}
void App::cancelRecycle(){
    if(!recyclePrompt)return;
    recyclePrompt.reset();recycleYes=false;hot={};down={};layout();paint();
}
void App::confirmRecycle(){
    if(closing||recycleWork||!recyclePrompt)return;
    syncPlayback();
    auto& prompt=*recyclePrompt;
    // An upcoming stream can own the file too, even when its row isn't selected.
    audio.cancelPreload(true,true);syncPlayback();upcomingId=0;upcoming.clear();nextDirty=true;
    if(!releaseFileLevel(prompt.listedPath))return;
    const int index=findTrack(prompt.listedPath);
    if(index<0){cancelRecycle();toast(L"Трека уже нет в списке",5000,true);return;}
    auto job=std::make_shared<RecycleWork>();
    job->prompt=std::move(prompt);job->where=index;
    job->wasSelected=samePath(selectedPath,job->prompt.listedPath);
    job->wasLoaded=job->wasSelected&&audio.loaded();
    job->wasPlaying=job->wasLoaded&&audio.playing();
    job->position=job->wasLoaded?audio.position():0.;
    if(job->wasSelected&&tracks.size()>1)job->successor=tracks[(index+1)%tracks.size()].path;
    recycleWork=job;cancelRecycle();
    if(job->wasSelected)stopLyricLookup();
    if(job->wasLoaded){audio.unload();handledEnd=true;updateSleeve(GetTickCount64());}
    // The audio/decoder handle is closed before asking the Shell to move the file.
    try{
        std::thread([job,r=relay,owner=win]{
            auto result=RecycleStatus::Failed;
            try{result=recycleFile(owner,job->prompt.source);}catch(...){ }
            job->result.store(result,std::memory_order_release);r->notify(RecycleMsg);
        }).detach();
    }catch(...){PostMessageW(win,RecycleMsg,0,0);}
    paint();
}
void App::recycled(){
    if(!recycleWork)return;
    auto job=std::move(recycleWork);
    if(closing){finishClose();return;}
    auto state=job->result.load(std::memory_order_acquire);
    const auto& path=job->prompt.listedPath;
    const bool stillCurrent=job->wasSelected&&samePath(selectedPath,path);
    if(state==RecycleStatus::Moved||state==RecycleStatus::Missing){
        ++revision;
        consume(path);erasePath(listening.favorites,path);sessionSoon(); // Ignore snapshots started before the operation; they can still contain this path.
        const int oldIndex=findTrack(path);
        std::erase_if(tracks,[&](const Track& t){return samePath(t.path,path);});
        std::erase_if(extras,[&](const Track& t){return samePath(t.path,path);});
        std::erase_if(downloadStamps,[&](const auto& pair){return !pair.second.path.empty()&&samePath(pair.second.path,path);});
        selected=stillCurrent?-1:findTrack(selectedPath);
        filter(false,true);
        if(stillCurrent){
            if(tracks.empty()){clearCurrent();}
            else{
                int next=findTrack(job->successor);
                if(next<0)next=std::max(0,oldIndex>=0?oldIndex:job->where)%int(tracks.size());
                // Ignore shuffle/repeat here. Continue with the actual following row.
                select(next,job->wasPlaying,false);
            }
        }
        toast(recycleText(state),4800,state!=RecycleStatus::Moved);
    }else{
        if(stillCurrent&&job->wasLoaded){
            if(select(findTrack(path),false,false)){seekTo(job->position);if(job->wasPlaying)play();}
        }
        if(stillCurrent&&!job->wasLoaded&&lyricsOpen&&lyricDoc.lines.empty())startLyricLookup(false);
        toast(recycleText(state),6100,state!=RecycleStatus::Cancelled);
    }
    nextDirty=true;startLevel();rescan();
}

bool App::recycleKey(UINT k,int editId){
    if(recyclePrompt){
        switch(k){
            case VK_ESCAPE:cancelRecycle();return true;
            case VK_TAB:case VK_RIGHT:case VK_LEFT:
                recycleYes=k==VK_TAB?!recycleYes:k==VK_RIGHT;keyFocus=true;SetFocus(win);paint();return true;
            case VK_RETURN:case VK_SPACE:
                if(editId>=0)return false;
                if(recycleYes)confirmRecycle();else cancelRecycle();return true;
            default:return false;
        }
    }
    if(k==VK_TAB&&editId==Search){SetFocus(win);keyFocus=true;ensureVisible(cursor);paint();return true;}
    if(k==VK_TAB&&editId<0){SetFocus(edits[Search]);keyFocus=true;paint();return true;}
    if(k==VK_DELETE&&editId<0&&!filtered.empty()&&cursor>=0&&cursor<int(filtered.size())){
        if(shelf==Shelf::Next)editQueue(filtered[cursor],0);else askRecycle(filtered[cursor]);return true;
    }
    return false;
}
