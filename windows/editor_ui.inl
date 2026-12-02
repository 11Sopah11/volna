namespace {
wstring lrcTimeLabel(int ms,bool full=false){
    if(ms<0)return L"—";
    const int cs=(ms+5)/10;
    wchar_t tag[32]{};std::swprintf(tag,32,full?L"[%02d:%02d.%02d]":L"%02d:%02d.%02d",cs/6000,cs/100%60,cs%100);return tag;
}
wstring lrcEditorText(const std::vector<LyricLine>& rows){wstring result;for(const auto& row:rows){if(!result.empty())result+=L"\r\n";result+=row.text;}return result;}
}
bool App::openLrc(){
    if(closing||sheet==Sheet::Lrc)return false;
    syncPlayback();
    if(!item()||!audio.loaded()){toast(L"Сначала откройте трек для разметки",3800,true);return false;}
    if(mini)toggleMini();
    audio.cancelPreload(true);syncPlayback();upcomingId=0;upcoming.clear();audio.looping(false);
    const auto* t=item();if(!t||heldFile(selectedPath)){audio.looping(cfg.repeat);nextDirty=true;return false;}
    const auto stamp=audioStamp(t->path);if(!stamp){audio.looping(cfg.repeat);nextDirty=true;return false;}
    stopLyricLookup();
    draft={};draft.track=t->path;draft.path=lyricSibling(t->path,L".lrc");draft.stamp=*stamp;
    draft.before=lyricMark(draft.path);draft.title=t->title;draft.artist=t->artist;draft.album=t->album;
    LyricText source;
    if(draft.before)source=parseLyrics(readLyricSidecar(draft.path),true);
    if(source.lines.empty())source=lyricDoc;
    if(source.lines.empty())source=parseLyrics(readLyricSidecar(lyricSibling(t->path,L".txt")),false);
    if(source.lines.empty())source=parseLyrics(embeddedLyrics(t->path),false);
    for(const auto& line:source.lines){
        wstring_view rest=line.text;
        while(!rest.empty()&&draft.rows.size()<1600){
            const auto end=rest.find(L'\n');auto content=trim(rest.substr(0,end));
            if(!content.empty())draft.rows.push_back({line.ms,std::move(content)});
            if(end==rest.npos)break;
            rest.remove_prefix(end+1);
        }
    }
    draft.text=!source.synced||draft.rows.empty();
    editSync=true;SetWindowTextW(edits[LrcInput],lrcEditorText(draft.rows).c_str());editSync=false;
    changeSheet(Sheet::Lrc);if(draft.text)SetFocus(edits[LrcInput]);else lrcSelect(0);return true;
}
bool App::leaveLrc(){
    if(draft.dirty&&MessageBoxW(win,L"В разметке есть несохранённые изменения. Закрыть редактор без сохранения?",L"Редактор LRC",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES)return false;
    draft={};editSync=true;SetWindowTextW(edits[LrcInput],L"");editSync=false;
    audio.looping(cfg.repeat);nextDirty=true;
    if(lyricsOpen&&lyricDoc.lines.empty())startLyricLookup(false);
    return true;
}
void App::lrcSelect(int row){
    draft.row=std::clamp(row,0,std::max(0,int(draft.rows.size())-1));
    if(draft.row<draft.top)draft.top=draft.row;
    if(draft.row>=draft.top+editorPage())draft.top=draft.row-editorPage()+1;
    paint();
}
void App::lrcRows(){
    if(!draft.text)return;
    std::vector<LyricLine> rows;const auto input=editText(edits[LrcInput]);wstring_view rest=input;
    while(!rest.empty()){
        auto split=rest.find_first_of(L"\r\n");auto line=trim(rest.substr(0,split));
        if(!line.empty()){
            if(line.size()>1024||rows.size()>=1600){draft.message=L"Максимум 1600 строк, по 1024 символа";paint();return;}
            const auto i=rows.size();const int ms=i<draft.rows.size()&&draft.rows[i].text==line?draft.rows[i].ms:-1;
            rows.push_back({ms,std::move(line)});
        }
        if(split==rest.npos)break;
        auto n=split+1;if(rest[split]==L'\r'&&n<rest.size()&&rest[n]==L'\n')++n;rest.remove_prefix(n);
    }
    if(rows.empty()){draft.message=L"Сначала введите или вставьте текст";paint();return;}
    draft.rows=std::move(rows);draft.text=false;draft.message.clear();draft.top=0;layout();childPositions();SetFocus(win);
    const int n=int(std::find_if(draft.rows.begin(),draft.rows.end(),[](const LyricLine& line){return line.ms<0;})-draft.rows.begin());lrcSelect(n==int(draft.rows.size())?0:n);
}
void App::lrcText(){
    if(draft.text)return;
    draft.text=true;draft.message.clear();editSync=true;SetWindowTextW(edits[LrcInput],lrcEditorText(draft.rows).c_str());editSync=false;
    layout();childPositions();SetFocus(edits[LrcInput]);paint();
}
void App::lrcStamp(bool clear){
    if(draft.text||draft.rows.empty()||audio.trackId()!=playbackId||!samePath(selectedPath,draft.track))return;
    const auto at=clear?-1:int(std::clamp(audio.heardPosition()*1000.+.5,0.,86400000.));
    auto& row=draft.rows[draft.row];if(row.ms!=at){row.ms=at;draft.dirty=true;}
    draft.message.clear();if(!clear)lrcSelect(draft.row+1);else paint();
}
void App::saveLrc(){
    if(draft.text){lrcRows();if(draft.text)return;}
    if(draft.rows.empty())return;
    int last=-1;wstring content;
    auto field=[&](const wchar_t* key,wstring value){
        for(auto& c:value)if(c==L'['||c==L']'||c<32)c=L' ';
        if(!value.empty())content+=L"["+wstring(key)+L":"+trim(value)+L"]\r\n";
    };
    field(L"ti",draft.title);field(L"ar",draft.artist);field(L"al",draft.album);
    for(int i=0;i<int(draft.rows.size());++i){
        const auto& row=draft.rows[i];
        if(row.ms<0||row.ms<last){draft.message=row.ms<0?L"У каждой строки должна быть метка":L"Метки должны идти по возрастанию";lrcSelect(i);return;}
        last=row.ms;content+=lrcTimeLabel(last,true)+row.text+L"\r\n";
    }
    const auto now=audioStamp(draft.track);
    if(!now||*now!=draft.stamp){draft.message=L"Аудиофайл изменился · откройте редактор заново";paint();return;}
    if(content.size()>LyricsCharLimit){draft.message=L"Текст слишком длинный для .lrc";paint();return;}
    auto edit=prepareSidecar(draft.path,content,draft.before);const auto result=edit?edit->install():LyricCommit::Failed;
    if(result!=LyricCommit::Done){
        draft.message=result==LyricCommit::Changed?L".lrc изменился · чужая версия не перезаписана":L"Не удалось сохранить .lrc рядом с треком";paint();return;
    }
    draft.before=lyricMark(draft.path);draft.dirty=false;
    lyricDoc=parseLyrics(content,true);lyricSource=LyricSource::Lrc;lyricStatus=L"Сохранено рядом с треком: .lrc";lyricWarning=false;lyricsOpen=true;
    resetLyricViewport();followLyrics();draft.message=L"Сохранено · аудиофайл не изменён";paint();
}
bool App::lrcKey(UINT k,int editId){
    const bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
    if(ctrl&&k=='S'){saveLrc();return true;}
    if(k==VK_ESCAPE||(ctrl&&k=='E')){changeSheet(Sheet::Player);return true;}
    if(k==VK_F11){fullscreenToggle();return true;}
    if(editId==LrcInput)return false;
    if(k==VK_SPACE){play();return true;}
    if(k==VK_LEFT||k==VK_RIGHT){seekTo(audio.heardPosition()+(k==VK_LEFT?-5:5));return true;}
    if(draft.text)return false;
    if(k==VK_RETURN){lrcStamp();return true;}
    if(k==VK_BACK||k==VK_DELETE){lrcStamp(true);return true;}
    if(k==VK_UP||k==VK_DOWN||k==VK_PRIOR||k==VK_NEXT){lrcSelect(draft.row+(k==VK_UP?-1:k==VK_DOWN?1:k==VK_PRIOR?-editorPage():editorPage()));return true;}
    if(k==VK_HOME||k==VK_END){lrcSelect(k==VK_HOME?0:int(draft.rows.size())-1);return true;}
    return false;
}
