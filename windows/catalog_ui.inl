void App::stopCatalog(){
    if(catalogJob){catalogJob->cancel=true;catalogJob.reset();}
    if(coversJob){coversJob->cancel=true;coversJob.reset();}
}
void App::searchOnline(){
    if(closing||catalogJob)return;
    const auto query=trim(editText(edits[Query]));auto token=trim(editText(edits[Token]));
    stopCatalog();++catalogSerial;results.clear();catalogGroups.clear();catalogRows.clear();expandedCatalog=-1;
    ui.clearThumbs();catalogScroll=0;catalogIndex=0;
    foundOnce=true;findError=false;findMessage.clear();hot={};down={};
    if(query.empty()||utf8(query).empty()){
        findError=true;findMessage=L"Введите исполнителя или название трека.";
        SetFocus(edits[Query]);paint();return;
    }
    if(!validMusicToken(token)){
        findError=true;findMessage=L"Введите OAuth-токен без пробелов.";
        SetFocus(edits[Token]);paint();return;
    }
    auto job=std::make_shared<CatalogJob>();job->serial=catalogSerial;job->query=query;catalogJob=job;
    try{
        std::thread([job,r=relay,token=std::move(token)]{
            CatalogPage page;
            try{page=searchCatalog(job->query,token,job->cancel);}
            catch(...){page.error=L"Не удалось обработать ответ каталога.";}
            if(job->cancel)return;
            {std::lock_guard lock(job->m);job->result=std::move(page);}
            r->notify(SearchMsg,job->serial);
        }).detach();
    }catch(...){catalogJob.reset();findError=true;findMessage=L"Не удалось запустить поиск.";}
    paint();
}
void App::catalogEvent(uint32_t serial){
    if(!catalogJob||catalogJob->serial!=serial||closing)return;
    auto job=std::move(catalogJob);CatalogPage page;
    {std::lock_guard lock(job->m);page=std::move(job->result);}
    findError=!page.error.empty();findMessage=std::move(page.error);results=std::move(page.tracks);
    catalogGroups=catalog::group(results);catalogRows=catalog::rows(catalogGroups,expandedCatalog);
    if(!findError&&results.empty())findMessage=L"Попробуйте другой запрос.";
    if(!results.empty()){reconcileDownloads();loadCovers();}
    paint();
}
void App::loadCovers(){
    if(coversJob)coversJob->cancel=true;
    auto job=std::make_shared<CoversJob>();job->serial=catalogSerial;
    for(const auto& t:results)job->urls.push_back(coverAddress(t.cover,L"100x100"));
    coversJob=job;
    for(unsigned i=0;i<std::min<size_t>(3,job->urls.size());i++)try{
        std::thread([r=relay,job]{
            try{
                Net http(job->cancel);
                while(!job->cancel){
                    unsigned index=job->next++;
                    if(index>=job->urls.size())break;
                    if(job->urls[index].empty())continue;
                    auto cover=http.get(job->urls[index],Host::MusicMedia,1024*1024);
                    if(!cover.ok()||job->cancel)continue;
                    bool post;
                    {std::lock_guard lock(job->m);job->ready.emplace_back(index,std::move(cover.bytes));post=!job->posted;job->posted=true;}
                    if(post&&!r->notify(ThumbMsg,job->serial))break;
                }
            }catch(...){ /* The row retains its cover placeholder. */ }
        }).detach();
    }catch(...){break;}
}
void App::coversEvent(uint32_t serial){
    if(!coversJob||coversJob->serial!=serial||closing)return;
    std::vector<std::pair<unsigned,Bytes>> ready;
    {std::lock_guard lock(coversJob->m);ready.swap(coversJob->ready);coversJob->posted=false;}
    for(auto& [index,data]:ready)if(index<results.size())ui.setThumb(index,data);
    if(sheet==Sheet::Download)paint();
}
const Stamp& App::stamp(const CatalogTrack& t)const{
    static const Stamp idle;auto it=downloadStamps.find(t.id);return it==downloadStamps.end()?idle:it->second;
}
bool App::queueable(const CatalogTrack& t)const{auto phase=stamp(t).phase;return phase==Phase::Idle||phase==Phase::Failed;}
int App::queueableCount()const{
    return int(std::count_if(catalogGroups.begin(),catalogGroups.end(),[this](const auto& g){return !g.variants()&&queueable(results[g.main()]);}));
}
bool App::hasCatalogVersions()const{return std::any_of(catalogGroups.begin(),catalogGroups.end(),[](const auto& g){return g.variants();});}
void App::activateCatalogRow(int index,bool download){
    if(index<0||index>=int(catalogRows.size()))return;
    const auto row=catalogRows[index];
    dlTab=FocusRows;catalogIndex=index;
    if(!row.header()){
        if(download)queueDownload(row.track);else paint();
        return;
    }
    const bool expand=expandedCatalog!=row.group;
    expandedCatalog=expand?row.group:-1;
    const float inside=std::max(0.f,row.top-catalogScroll);
    catalogRows=catalog::rows(catalogGroups,expandedCatalog);
    const auto it=std::find_if(catalogRows.begin(),catalogRows.end(),[&](const auto& r){return r.group==row.group&&r.header();});
    if(it!=catalogRows.end()){
        catalogIndex=int(it-catalogRows.begin());
        // Open the header at the top, exposing the choices even in a short pane.
        setCatalogScroll(expand?it->top:it->top-inside);
    }
    hot={};down={};paint();
}
void App::reconcileDownloads(){
    for(const auto& t:results){auto it=downloadStamps.find(t.id);if(it!=downloadStamps.end()&&it->second.phase==Phase::Saved&&!exists(it->second.path))downloadStamps.erase(it);}
}
void App::queueDownload(int index){
    if(closing||catalogJob||(index>=0&&index>=int(results.size())))return;
    reconcileDownloads();
    const auto token=trim(editText(edits[Token]));const auto folder=downloadFolder();
    unsigned slots=waiting.size()<80?unsigned(80-waiting.size()):0;
    const bool full=slots<unsigned(index<0?queueableCount():1);
    auto append=[&](const CatalogTrack& t){
        if(!queueable(t))return;
        auto& state=downloadStamps[t.id];
        if(!validMusicToken(token)){state={Phase::Failed,0,L"Введите OAuth-токен без пробелов.",{}};return;}
        if(full){state={Phase::Failed,0,L"Очередь заполнена. Дождитесь загрузок.",{}};return;}
        state={Phase::Queued,0,L"Ожидает загрузки",{}};
        waiting.push_back({t,token,folder,!audio.loaded()});
    };
    if(index<0){
        // Batch only unambiguous tracks. A family is never downloaded as a batch.
        for(const auto& group:catalogGroups)if(!group.variants())append(results[group.main()]);
    }else append(results[index]);
    if(!validMusicToken(token))SetFocus(edits[Token]);
    kickDownloads();paint();
}
void App::kickDownloads(){
    if(closing||work||waiting.empty())return;
    auto next=std::move(waiting.front());waiting.pop_front();
    auto job=std::make_shared<Work>();job->id=next.track.id;job->autoplay=next.autoplay;
    downloadStamps[job->id]={Phase::Loading,0,L"Готовлю загрузку…",{}};
    launchWork(job,std::move(next));
}
void App::installLibrary(){
    if(closing||work||libraryReady)return;
    libraryMessage=L"Подготовка библиотеки…";libraryProgress=0;
    auto job=std::make_shared<Work>();job->library=true;launchWork(job);
}
void App::launchWork(const std::shared_ptr<Work>& job,QueuedTrack request){
    work=job;
    try{
        std::thread([r=relay,job,request=std::move(request)]{
            const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED|COINIT_DISABLE_OLE1DDE);
            auto notify=[&](wstring status,float ratio){
                bool post;
                {std::lock_guard lock(job->m);job->status=std::move(status);job->ratio=std::max(job->ratio,ratio);post=!job->posted;job->posted=true;}
                if(post)r->notify(JobMsg);
            };
            Downloaded done;
            try{
                if(job->library)done.error=installMusicLibrary(notify,job->cancel);
                else done=downloadSong(request.track,request.folder,request.token,notify,job->cancel);
            }catch(...){done.error=job->library?L"Не удалось установить библиотеку.":L"Не удалось завершить загрузку трека.";}
            if(SUCCEEDED(com))CoUninitialize();
            bool post;
            {std::lock_guard lock(job->m);job->result=std::move(done);post=!job->posted;job->posted=true;}
            if(post)r->notify(JobMsg);
        }).detach();
    }catch(...){
        {std::lock_guard lock(job->m);job->result=Downloaded{{},{},L"Не удалось создать задачу загрузки."};job->posted=true;}
        PostMessageW(win,JobMsg,0,0);
    }
    paint();
}
void App::workEvent(){
    if(!work)return;
    auto job=work;wstring message;float fraction;std::optional<Downloaded> done;
    {std::lock_guard lock(job->m);job->posted=false;message=job->status;fraction=job->ratio;done=std::move(job->result);}
    if(closing){if(done){work.reset();finishClose();}return;}
    if(job->library){if(!message.empty())libraryMessage=std::move(message);libraryProgress=fraction;}
    else{
        auto& st=downloadStamps[job->id];st.fraction=fraction;if(!message.empty())st.message=std::move(message);
    }
    if(done){
        work.reset();
        if(job->library){
            libraryReady=done->error.empty()&&musicLibraryReady();
            libraryMessage=libraryReady?L"Компонент yandex-music установлен":done->error.empty()?L"Не удалось проверить библиотеку.":std::move(done->error);
            if(sheet!=Sheet::Download)toast(libraryMessage,5200);
        }else if(done->ok()){
            auto quality=mp3Quality(done->bitrate);
            if(!done->warning.empty())quality+=L" · "+done->warning;
            downloadStamps[job->id]={Phase::Saved,1.f,std::move(quality),done->file};
            addTrack(done->file,true);
            if(job->autoplay&&!audio.loaded())select(findTrack(done->file),true);
            if(sheet==Sheet::Player)toast(mp3Quality(done->bitrate)+L" · "+leaf(done->file));
        }else{
            if(done->error.empty())done->error=L"Не удалось скачать трек.";
            downloadStamps[job->id]={Phase::Failed,0,std::move(done->error),{}};
            if(sheet==Sheet::Player)toast(downloadStamps[job->id].message,6000);
        }
        kickDownloads();
    }
    paint();
}
void App::openDownloadFolder(){
    dlTab=FocusFolder;
    auto path=downloadFolder();
    if(path.empty()||!makeDir(path)||reinterpret_cast<INT_PTR>(ShellExecuteW(win,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32){
        libraryMessage=L"Не удалось открыть папку медиатеки.";paint();
    }
}
float App::maxCatalogScroll()const{
    return catalogRows.empty()?0.f:std::max(0.f,catalogRows.back().bottom()-h(l.catalogRows));
}
void App::setCatalogScroll(float position){
    float offset=std::clamp(position,0.f,maxCatalogScroll());
    if(offset!=catalogScroll){catalogScroll=offset;if(hot.c!=Cmd::CatalogScroll)hot={};if(drag!=Cmd::CatalogScroll)down={};paint();}
}
Rect App::scrollbar()const{
    auto r=l.catalogRows;return box(r.right+2,r.top,8,h(r));
}
Rect App::scrollThumb()const{
    auto r=scrollbar();float max=maxCatalogScroll();
    float len=std::min(h(r),std::max(25.f,h(r)*h(r)/std::max(1.f,max+h(r))));
    return box(r.left,r.top+(max>0.f?(h(r)-len)*catalogScroll/max:0.f),w(r),len);
}
void App::scrollToCatalogIndex(int i){
    if(i<0||i>=int(catalogRows.size()))return;
    const auto& row=catalogRows[i];
    if(row.top<catalogScroll||h(l.catalogRows)<row.height)setCatalogScroll(row.top);
    else if(row.bottom()-catalogScroll>h(l.catalogRows))setCatalogScroll(row.bottom()-h(l.catalogRows));
}
bool App::catalogKey(UINT k,int field){
    if(k==VK_TAB){
        keyFocus=true;
        const int dir=(GetKeyState(VK_SHIFT)&0x8000)?-1:1;
        do{dlTab=(dlTab+dir+FocusCount)%FocusCount;}while(
            (dlTab==FocusRows&&catalogRows.empty())||(dlTab==FocusFind&&catalogJob)||
            (dlTab==FocusAll&&!queueableCount())||(dlTab==FocusLibrary&&(work||libraryReady))||
            (dlTab==FocusFolder&&downloadFolder().empty()));
        SetFocus(dlTab==FocusQuery?edits[Query]:dlTab==FocusToken?edits[Token]:win);
        if(dlTab==FocusRows)scrollToCatalogIndex(catalogIndex);
        paint();return true;
    }
    if(k==VK_RETURN||(k==VK_SPACE&&field<0&&dlTab>=0)){
        if(field==Query||field==Token||dlTab==FocusFind||dlTab<0)searchOnline();
        else switch(dlTab){
            case FocusReveal:reveal(!showToken);break;
            case FocusAll:queueDownload(-1);break;
            case FocusRows:activateCatalogRow(catalogIndex,true);break;
            case FocusLibrary:installLibrary();break;
            case FocusFolder:openDownloadFolder();break;
            case FocusClose:changeSheet(Sheet::Player);break;
            default:searchOnline();break;
        }
        paint();return true;
    }
    if(field<0&&!catalogRows.empty()){
        const int last=int(catalogRows.size())-1;
        const auto rowAt=[&](float y){
            const auto it=std::find_if(catalogRows.begin(),catalogRows.end(),[&](const auto& r){return r.bottom()>y;});
            return it==catalogRows.end()?last:int(it-catalogRows.begin());
        };
        int i=dlTab==FocusRows?std::clamp(catalogIndex,0,last):rowAt(catalogScroll);
        const auto row=catalogRows[i];
        switch(k){
            case VK_HOME:i=0;break;
            case VK_END:i=last;break;
            case VK_UP:if(dlTab==FocusRows)--i;break;
            case VK_DOWN:if(dlTab==FocusRows)++i;break;
            case VK_NEXT:i=std::max(i+1,rowAt(row.top+h(l.catalogRows)));break;
            case VK_PRIOR:i=std::min(i-1,rowAt(row.top-h(l.catalogRows)));break;
            case VK_RIGHT:
                if(row.header()&&expandedCatalog!=row.group){keyFocus=true;activateCatalogRow(i,false);return true;}
                if(row.header())++i;
                break;
            case VK_LEFT:
                if(row.group==expandedCatalog){
                    const auto parent=std::find_if(catalogRows.begin(),catalogRows.end(),[&](const auto& r){return r.group==row.group&&r.header();});
                    if(parent!=catalogRows.end()){keyFocus=true;activateCatalogRow(int(parent-catalogRows.begin()),false);return true;}
                }
                break;
            default:return false;
        }
        catalogIndex=std::clamp(i,0,last);
        keyFocus=true;dlTab=FocusRows;scrollToCatalogIndex(catalogIndex);paint();return true;
    }
    return false;
}
