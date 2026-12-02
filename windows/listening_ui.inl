namespace {
bool includesPath(const std::vector<wstring>& paths,wstring_view path){return std::any_of(paths.begin(),paths.end(),[&](const auto& p){return samePath(p,path);});}
bool erasePath(std::vector<wstring>& paths,wstring_view path){return std::erase_if(paths,[&](const auto& p){return samePath(p,path);})!=0;}
wstring albumKey(const Track& t){
    if(t.album.empty())return {};
    const auto dir=wstring_view(t.path).substr(0,t.path.find_last_of(L"/\\"));
    // Album artist allows multi-disc albums in sibling folders. Otherwise use the
    // folder to avoid joining unrelated releases named e.g. «Greatest Hits».
    return lower(t.album)+L'\x1f'+(t.albumArtist.empty()?lower(wstring(dir)):L"artist:"+lower(t.albumArtist));
}
bool albumTransition(const Track& a,const Track& b){
    const auto ak=albumKey(a);return !ak.empty()&&ak==albumKey(b);
}
}
void App::sessionSoon(){sessionDirty=true;if(!closing)SetTimer(win,Save,280,nullptr);}
void App::writeSession(bool force){
    if(audio.loaded()&&audio.trackId()==playbackId&&!selectedPath.empty()){
        const auto at=uint64_t(std::clamp(audio.heardPosition()*1000.+.5,0.,864000000.));
        if(listening.ms!=at||!samePath(listening.track,selectedPath)){listening.track=selectedPath;listening.ms=at;sessionDirty=true;}
    }
    if((force||sessionDirty)&&listening.save())sessionDirty=false;
    lastCheckpoint=GetTickCount64();
}
void App::restorePlayback(){
    const wstring path=listening.track;
    if(path.empty())return;
    const auto at=listening.ms;
    if(!audioStamp(path)){
        listening.track.clear();listening.ms=0;sessionSoon();
        toast(L"Последний файл недоступен · очередь сохранена",5800,true);return;
    }
    addTrack(path,true);
    if(select(findTrack(path),false,false)){
        seekTo(at/1000.);restored=path;
        toast(L"Позиция восстановлена · пробел",3800);
    }
}
void App::arrange(int n){
    if(n<0||n>=int(tracks.size()))return;
    std::vector<int> order;
    const auto view=sheet==Sheet::Tracks?shelf:Shelf::All;
    if(view==Shelf::Favorites||view==Shelf::Recent){
        std::unordered_map<wstring,int> index;for(int i=0;i<int(tracks.size());++i)index.emplace(lower(tracks[i].path),i);
        for(const auto& p:view==Shelf::Favorites?listening.favorites:listening.history){auto i=index.find(lower(p));if(i!=index.end())order.push_back(i->second);}
    }else{
        // Preserve the familiar library order between albums. Keep each album
        // together and sort its tracks by disc/track tags (or natural filenames).
        std::unordered_map<wstring,size_t> lookup;
        std::vector<std::vector<int>> groups;
        for(int i=0;i<int(tracks.size());++i){
            auto k=albumKey(tracks[i]);
            if(!k.empty()){
                auto [g,added]=lookup.emplace(std::move(k),groups.size());
                if(!added){groups[g->second].push_back(i);continue;}
            }
            groups.push_back({i});
        }
        order.reserve(tracks.size());
        for(auto& group:groups){
            if(group.size()>1&&std::all_of(group.begin(),group.end(),[&](int i){return tracks[i].number!=0;}))
                std::stable_sort(group.begin(),group.end(),[&](int i,int j){
                    auto& a=tracks[i];auto& b=tracks[j];const auto ad=std::max(1u,a.disc),bd=std::max(1u,b.disc);
                    return ad!=bd?ad<bd:a.number<b.number;
                });
            order.insert(order.end(),group.begin(),group.end());
        }
    }
    listening.sequence.clear();
    if(cfg.shuffle){std::erase(order,n);std::shuffle(order.begin(),order.end(),rng);}
    else if(auto it=std::find(order.begin(),order.end(),n);it!=order.end())order.erase(order.begin(),it+1);
    else order.clear();
    for(int i:order){if(listening.sequence.size()==Listening::SequenceLimit)break;listening.sequence.push_back(tracks[i].path);}
    listening.arranged=!scan||tracks.size()>1;nextDirty=true;sessionSoon();
}
void App::consume(wstring_view path){
    const bool removed=listening.removeQueue(path);
    if(erasePath(listening.sequence,path)||removed)sessionSoon();
}
void App::selectedTrack(int n,bool fresh,bool started){
    selected=n;selectedPath=tracks[n].path;restored.clear();handledEnd=false;
    listening.track=selectedPath;listening.ms=0;
    if(fresh){angle=0;bassBeat.reset();}
    trackDuration=audio.duration();if(trackDuration<=0)trackDuration=tracks[n].duration;else tracks[n].duration=trackDuration;
    if(started)listening.heard(selectedPath);
    if(!std::any_of(extras.begin(),extras.end(),[&](const Track& t){return samePath(t.path,selectedPath);}))extras.push_back(tracks[n]);
    if(fresh){ui.setArt(trackArtwork(selectedPath));lyricsTrackChanged();}
    updateSleeve(GetTickCount64(),fresh&&audio.loaded());refreshAccent();
    filter(sheet==Sheet::Tracks,true);sessionSoon();nextDirty=true;startLevel();paint();
}
void App::clearCurrent(){
    selected=-1;selectedPath.clear();playbackId=upcomingId=0;upcoming.clear();restored.clear();
    listening.track.clear();listening.ms=0;sessionSoon();
    audio.unload();ui.setArt({});trackDuration=0;angle=0;handledEnd=false;
    updateSleeve(GetTickCount64());refreshAccent();lyricsTrackChanged();
}
bool App::select(int n,bool start,bool build){
    if(n<0||n>=int(tracks.size())||heldFile(tracks[n].path))return false;
    if(sheet==Sheet::Lrc)return false;
    const wstring path=tracks[n].path;
    const bool fresh=!audio.loaded()||!samePath(selectedPath,path);
    const uint64_t id=++serial;
    upcomingId=0;upcoming.clear();audio.looping(cfg.repeat);
    const bool ok=audio.load(path,start,id,trackLevel(path));playbackId=audio.loaded()?id:0;
    if(ok){if(build)arrange(n);consume(path);}
    selectedTrack(n,fresh||!ok,ok&&start);
    if(!ok)toast(L"Не удалось воспроизвести файл. Проверьте формат и аудиовыход.",5600,true);
    return ok;
}
bool App::syncPlayback(){
    if(!playbackId)return false;
    const auto id=audio.trackId();
    if(!id||id==playbackId||id!=upcomingId)return false;
    const auto path=std::exchange(upcoming,wstring{});upcomingId=0;
    playbackId=id;audio.settle();
    int n=findTrack(path);
    if(n<0){addTrack(path,true);n=findTrack(path);}
    if(n>=0){
        const bool fresh=!samePath(path,selectedPath);
        if(fresh)consume(path);
        selectedTrack(n,fresh,true);
    }
    return true;
}
void App::scheduleNext(){
    if(!nextDirty||!playbackId||closing||sheet==Sheet::Lrc||recycleWork)return;
    nextDirty=false;
    auto first=[&](std::vector<wstring>& list)->wstring{
        for(auto it=list.begin();it!=list.end();){
            if(samePath(*it,selectedPath)||heldFile(*it)||includesPath(badNext,*it)){++it;continue;}
            if(audioStamp(*it))return *it;
            it=list.erase(it);sessionSoon();
        }
        return {};
    };
    wstring path=cfg.repeat?selectedPath:first(listening.queue);
    if(path.empty()&&!cfg.repeat)path=first(listening.sequence);
    if(path.empty()){
        if(upcomingId&&audio.cancelPreload()){upcomingId=0;upcoming.clear();}
        return;
    }
    if(cfg.repeat&&includesPath(badNext,path))return;
    int n=findTrack(path);if(n<0){addTrack(path,true);n=findTrack(path);}
    const bool album=n>=0&&item()&&albumTransition(*item(),tracks[n]);
    const unsigned fade=cfg.repeat||cfg.transitions==1||(cfg.transitions==0&&album)?0:3000;
    if(samePath(upcoming,path)&&upcomingId&&fade==upcomingFade)return;
    const uint64_t id=++serial;
    if(audio.preload(playbackId,id,path,fade,trackLevel(path))){upcoming=std::move(path);upcomingId=id;upcomingFade=fade;startLevel();}
}
void App::seekTo(double sec){
    syncPlayback();if(!audio.loaded())return;
    audio.seek(sec);handledEnd=false;nextDirty=true;sessionSoon();if(lyricsOpen)followLyrics();paint();
}
void App::play(){
    syncPlayback();
    if(!audio.loaded()){if(!tracks.empty()||!listening.queue.empty()||!listening.sequence.empty())step(1,true);return;}
    if(audio.toggle()){
        handledEnd=false;
        if(audio.playing()){restored.clear();listening.heard(selectedPath);filter(false,true);}
        sessionSoon();nextDirty=true;updateSleeve(GetTickCount64());paint();
    }else toast(L"Аудиовыход недоступен",5100,true);
}
void App::step(int d,bool manual){
    syncPlayback();
    if(sheet==Sheet::Lrc)return;
    if(d<0&&manual&&audio.position()>3){seekTo(0);return;}
    if(d>0){
        auto nextFrom=[&](const auto& list){
            const auto paths=list; // Selecting consumes the path from its queue.
            for(const auto& path:paths)if(!samePath(path,selectedPath)&&!heldFile(path)&&!includesPath(badNext,path)&&audioStamp(path)){
                int n=findTrack(path);if(n<0){addTrack(path,true);n=findTrack(path);}
                if(select(n,true,false))return true;
                if(!includesPath(badNext,path))badNext.push_back(path);
            }
            return false;
        };
        if(nextFrom(listening.queue)||nextFrom(listening.sequence))return;
    }
    if(!manual||tracks.empty())return;
    const int size=int(tracks.size());
    int n=selected<0?0:(selected+d+size)%size;
    if(d<0&&selected>=0){
        const auto& h=listening.history;
        if(h.size()>1&&samePath(h.front(),selectedPath)){const int prev=findTrack(h[1]);if(prev>=0)n=prev;}
    }
    for(int i=0;i<size;++i,n=(n+d+size)%size)if(!heldFile(tracks[n].path)&&audioStamp(tracks[n].path)){select(n,true);return;}
}
void App::showShelf(Shelf next){
    if(recyclePrompt||shelf==next)return;
    shelf=next;scroll=0;cursor=-1;hot={};down={};filter(false);paint();
}
void App::favoriteTrack(int n){
    if(n<0||n>=int(tracks.size())||heldFile(tracks[n].path))return;
    const auto& path=tracks[n].path;
    if(!listening.favorite(path)&&listening.favorites.size()>=Listening::FavoritesLimit){toast(L"Список избранного заполнен",3600,true);return;}
    listening.toggleFavorite(path);sessionSoon();
    if(shelf==Shelf::Favorites)filter(false,true);
    paint();
}
void App::queueTrack(int n){
    if(n<0||n>=int(tracks.size())||heldFile(tracks[n].path)||n==selected)return;
    const auto& path=tracks[n].path;
    if(listening.enqueue(path)){nextDirty=true;sessionSoon();toast(L"Добавлено в очередь «Далее»",2600);}
    else if(listening.queue.size()>=Listening::QueueLimit)toast(L"Очередь заполнена",3500,true);
    else toast(L"Трек уже в очереди",2200);
}
void App::editQueue(int n,int move){
    if(n<0||n>=int(tracks.size())||shelf!=Shelf::Next)return;
    const wstring path=tracks[n].path;
    bool changed=false;
    if(!move){changed=listening.removeQueue(path);changed=erasePath(listening.sequence,path)||changed;}
    else if(includesPath(listening.queue,path))changed=listening.moveQueue(path,move);
    else{
        auto& list=listening.sequence;
        auto it=std::find_if(list.begin(),list.end(),[&](const auto& p){return samePath(p,path);});
        if(it!=list.end()){
            const auto dest=(it-list.begin())+move;
            if(dest>=0&&size_t(dest)<list.size()){std::iter_swap(it,list.begin()+dest);changed=true;}
            else if(move<0&&listening.queue.size()<Listening::QueueLimit){changed=listening.enqueue(path);if(changed)list.erase(it);}
        }
    }
    if(changed){nextDirty=true;sessionSoon();filter(false,true);}
}
float App::trackLevel(const wstring& path)const{
    if(!cfg.normalize||includesPath(badLevel,path))return 1.f;
    auto saved=listening.level(path);return saved?*saved:loudness::Pending;
}
void App::updateLevels(){
    syncPlayback();if(playbackId)audio.level(playbackId,trackLevel(selectedPath));if(upcomingId)audio.level(upcomingId,trackLevel(upcoming));
    if(!cfg.normalize&&levelJob)levelJob->cancel=true;
    else startLevel();
}
void App::startLevel(){
    if(closing||!cfg.normalize||recycleWork)return;
    if(levelJob){if(!samePath(levelJob->path,selectedPath)&&!samePath(levelJob->path,upcoming))levelJob->cancel=true;return;}
    auto needs=[&](const wstring& path){return !path.empty()&&!includesPath(badLevel,path)&&!listening.level(path).has_value();};
    const wstring path=playbackId&&needs(selectedPath)?selectedPath:upcomingId&&needs(upcoming)?upcoming:wstring{};
    if(path.empty())return;
    const auto before=audioStamp(path);if(!before)return;
    auto job=std::make_shared<LevelJob>();job->serial=++levelSerial;job->path=path;job->stamp=*before;levelJob=job;
    try{
        std::thread([job,r=relay]{
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
            const auto com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            std::optional<loudness::Report> value;
            try{value=Audio::measure(job->path,job->cancel);}catch(...){ }
            if(SUCCEEDED(com))CoUninitialize();
            {std::lock_guard lock(job->lock);job->result=value;}
            if(job->done)SetEvent(job->done.get());
            r->notify(LevelMsg,job->serial);
        }).detach();
    }catch(...){levelJob.reset();badLevel.push_back(path);}
}
void App::levelEvent(uint32_t id){
    if(!levelJob||levelJob->serial!=id)return;
    auto job=std::move(levelJob);
    if(closing||job->cancel){startLevel();return;}
    std::optional<loudness::Report> result;{std::lock_guard lock(job->lock);result=job->result;}
    const auto stamp=audioStamp(job->path);
    if(!stamp||*stamp!=job->stamp)return;
    if(result){listening.remember({job->path,*stamp,result->gain,result->lufs});sessionSoon();}
    else badLevel.push_back(job->path);
    updateLevels();paint();
}
bool App::releaseFileLevel(const wstring& path){
    if(!levelJob||!samePath(levelJob->path,path))return true;
    levelJob->cancel=true;
    if(!levelJob->done||WaitForSingleObject(levelJob->done.get(),350)!=WAIT_OBJECT_0){toast(L"Файл ещё анализируется · попробуйте ещё раз",4200,true);return false;}
    return true;
}
