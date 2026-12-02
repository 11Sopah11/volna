#include "base.h"
#include "visual.h"
#include "media.h"
#include "sleeve.h"
#include "bass_pulse.h"
#include "recycle.h"
#include "lyrics.h"
#include "listening.h"
#include "music.h"
#include "net.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <mutex>
#include <optional>
#include <thread>
#include <random>
#include <deque>
#include <unordered_map>
#include <unordered_set>

namespace {
using std::wstring;
using std::wstring_view;
constexpr UINT ChangeMsg=WM_APP+51,ScanMsg=WM_APP+52,JobMsg=WM_APP+53,SearchMsg=WM_APP+54,ThumbMsg=WM_APP+55,RecycleMsg=WM_APP+56,LyricMsg=WM_APP+57,LevelMsg=WM_APP+58;
constexpr UINT_PTR Tick=1,Save=2,Debounce=3,AccentTick=4;
constexpr wchar_t Class[]=L"VolnaPlayer.Main";
enum class Sheet { Player, Settings, Sound, Theme, Download, Tracks, Lrc };
enum class Shelf { All, Favorites, Recent, Next };
enum Field { Query, Token, Hex, Search, LrcInput, Fields };
enum CatalogFocus { FocusQuery, FocusFind, FocusToken, FocusReveal, FocusAll, FocusRows, FocusLibrary, FocusFolder, FocusClose, FocusCount };
enum class Cmd { None, Choose, Config, Get, List, Close, Back, Reload, Recurse, Large, AccentMode, CoverMode, CoverPulse, Preset, Swatch, CustomEdit, Role,
    HsvSquare, Hue, NativeColor, ResetColor, Edit, Reveal, Library, Find, Fetch, FetchAll, CatalogRow, CatalogScroll, Music, Play, Pause, Prev, Next, Repeat, Shuffle, Seek, Volume, Mute, Full, Row, Recycle, RecycleNo, RecycleYes, Clear, Lyrics, LyricPanel, LyricRefresh, LyricLine, LyricScroll, LyricFollow,
    Shelf, Favorite, Queue, QueueUp, QueueDown, QueueRemove, AudioSettings, Normalize, Transition, Mini, Lrc, LrcText, LrcRows, LrcStamp, LrcClear, LrcSave, LrcRow, LrcSeek };
struct Hit{Rect r{};Cmd c=Cmd::None;int n=0;};
struct Layout {
    float W=430,H=640,transport=556,footer=617;
    bool wide=false;
    Rect head{},sub{},art{},eq{},seek{},vol{},tracks{},folder{},download{},settings{},full{},pane{},rows{},sv{},hue{},catalogRows{},find{},batch{},catalogHeader{},catalogFooter{},recycleCard{},lyricCard{},lyricBody{},editRows{};
    std::array<Rect,Fields> inputs{},edits{};
};
struct Relay {
    std::mutex m;HWND win=nullptr;
    bool notify(UINT msg,WPARAM p=0) {std::lock_guard lock(m);return win&&PostMessageW(win,msg,p,0);}
    void close(){std::lock_guard lock(m);win=nullptr;}
};
struct Scan { std::atomic<bool> cancel{false};std::mutex m;uint32_t revision=0;Tracks tracks;bool failed=false; };
struct Work {
    std::atomic<bool> cancel{false};std::mutex m;bool library=false,autoplay=false,posted=false;
    wstring id,status;float ratio=0;std::optional<Downloaded> result;
};
struct LyricJob {std::atomic<bool> cancel{false};std::mutex m;uint32_t serial=0;Track track;LyricLookup result;};
struct LevelJob {std::atomic<bool> cancel{false};std::mutex lock;Handle done{CreateEventW(nullptr,TRUE,FALSE,nullptr)};uint32_t serial=0;wstring path;FileStamp stamp;std::optional<loudness::Report> result;};
struct CatalogJob {std::atomic<bool> cancel{false};std::mutex m;uint32_t serial=0;wstring query;CatalogPage result;};
struct CoversJob {
    std::atomic<bool> cancel{false};std::atomic<unsigned> next{0};std::mutex m;
    uint32_t serial=0;bool posted=false;std::vector<wstring> urls;
    std::vector<std::pair<unsigned,Bytes>> ready;
};
enum class Phase { Idle, Queued, Loading, Saved, Failed };
struct Stamp {Phase phase=Phase::Idle;float fraction=0;wstring message,path;};
struct QueuedTrack {CatalogTrack track;wstring token,folder;bool autoplay=false;};
struct RecyclePrompt {RecycleSource source;wstring listedPath;};
struct RecycleWork {
    RecyclePrompt prompt;
    std::atomic<RecycleStatus> result{RecycleStatus::Failed};
    wstring successor;
    int where=-1;
    bool wasSelected=false,wasLoaded=false,wasPlaying=false;
    double position=0;
};
struct Watch {
    Handle stop{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    std::atomic<bool> posted{false};uint32_t serial=0;
};
void watchFolders(std::shared_ptr<Relay> relay,std::shared_ptr<Watch> job,wstring folder,wstring music,bool tree){
    constexpr DWORD flags=FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_DIR_NAME|FILE_NOTIFY_CHANGE_SIZE|FILE_NOTIFY_CHANGE_LAST_WRITE;
    struct Watcher{HANDLE h=INVALID_HANDLE_VALUE;~Watcher(){if(h!=INVALID_HANDLE_VALUE)FindCloseChangeNotification(h);}
        bool open(const wstring& path,bool recursive){if(h!=INVALID_HANDLE_VALUE)FindCloseChangeNotification(h);h=path.empty()?INVALID_HANDLE_VALUE:FindFirstChangeNotificationW(path.c_str(),recursive,flags);return h!=INVALID_HANDLE_VALUE;}};
    Watcher a,b;
    bool two=!music.empty()&&!samePath(folder,music);
    a.open(folder,tree);
    if(two)b.open(music,true);
    if(!job->stop)return;
    auto emit=[&]{if(!job->posted.exchange(true)&&!relay->notify(ChangeMsg,job->serial))job->posted=false;};
    for(;;){
        HANDLE handles[3]{job->stop.get()};Watcher* watchers[3]{};DWORD count=1;
        if(a.h!=INVALID_HANDLE_VALUE){handles[count]=a.h;watchers[count++]=&a;}
        if(b.h!=INVALID_HANDLE_VALUE){handles[count]=b.h;watchers[count++]=&b;}
        bool fallback=(a.h==INVALID_HANDLE_VALUE&&!folder.empty())||(two&&b.h==INVALID_HANDLE_VALUE);
        DWORD index=WaitForMultipleObjects(count,handles,FALSE,fallback?4500u:INFINITE);
        if(index==WAIT_OBJECT_0||index==WAIT_FAILED)break;
        if(index==WAIT_TIMEOUT){if(a.h==INVALID_HANDLE_VALUE)a.open(folder,tree);if(two&&b.h==INVALID_HANDLE_VALUE)b.open(music,true);emit();continue;}
        auto* watcher=watchers[index-WAIT_OBJECT_0];
        if(watcher&&!FindNextChangeNotification(watcher->h))watcher->open(watcher==&a?folder:music,watcher==&a?tree:true);
        emit();
        if(WaitForSingleObject(job->stop.get(),70)==WAIT_OBJECT_0)break;
    }
}
wstring editText(HWND edit){int n=GetWindowTextLengthW(edit);if(n<=0)return {};wstring s(n+1,L'\0');s.resize(GetWindowTextW(edit,s.data(),n+1));return s;}
wstring timecode(double d){int n=std::isfinite(d)?int(std::clamp(d,0.,359999.)):0;wchar_t b[32];if(n>=3600)std::swprintf(b,32,L"%d:%02d:%02d",n/3600,n/60%60,n%60);else std::swprintf(b,32,L"%d:%02d",n/60,n%60);return b;}

class App {
public:
    App(){cfg.load();listening.load(cfg.ini);c=cfg.palette();accentFrom=accentTo=c[Accent];}
    bool open(HINSTANCE inst,int show);
    void args();
private:
    HWND win=nullptr;
    HINSTANCE instance=nullptr;
    UINT dpi=96;
    Settings cfg;
    Listening listening;
    Shelf shelf=Shelf::All;
    bool sessionDirty=false,nextDirty=true;
    uint64_t serial=0,playbackId=0,upcomingId=0,lastCheckpoint=0;
    wstring upcoming,restored;
    unsigned upcomingFade=0;
    std::vector<wstring> badNext,badLevel;
    uint32_t levelSerial=0;
    std::shared_ptr<LevelJob> levelJob;
    Colors c;
    Color accentFrom=0,accentTo=0;
    ULONGLONG accentTime=0;
    Audio audio;
    View ui;
    Layout l;
    Sheet sheet=Sheet::Player;
    std::array<HWND,Fields> edits{};
    HBRUSH inputBG=nullptr;Color brushColor=0xffffffff;
    HFONT font=nullptr;
    bool editSync=false,showToken=false,validHex=true,keyFocus=false;
    int dlTab=-1,role=Bg;
    Hsv color{};COLORREF custom[16]{};
    std::vector<Hit> buttons;
    Hit hot{},down{};
    Cmd drag=Cmd::None;
    bool tracking=false,fullscreen=false,shouldSave=false,closing=false;
    WINDOWPLACEMENT placement{},miniPlacement{};
    LONG_PTR miniStyle=0;bool mini=false;
    LONG_PTR style=0;
    float angle=0,seekDraft=0;
    sleeve::Motion sleeveMotion;
    bass::Pulse bassBeat;
    bool sliding=false,pulsing=false;
    std::array<float,Audio::MaxBars> eq{},peaks{};
    double trackDuration=0;
    bool handledEnd=false;
    ULONGLONG lastTick=0,lastSpectrum=0,noticeUntil=0;
    bool lyricsOpen=false,lyricFollow=true,lyricWarning=false;
    uint32_t lyricSerial=0;
    float lyricReveal=0,lyricY=0,lyricTarget=0,lyricMax=0,lyricLead=0,lyricMeasureWidth=0;
    int lyricActive=-1,lyricFontSize=0;
    LyricText lyricDoc;
    struct LrcDraft {wstring track,path,title,artist,album,message;FileStamp stamp;std::optional<LyricMark> before;std::vector<LyricLine> rows;int row=0,top=0;bool text=true,dirty=false;} draft;
    LyricSource lyricSource=LyricSource::None;
    wstring lyricStatus;
    std::vector<float> lyricEdges;
    std::shared_ptr<LyricJob> lyricJob;
    std::vector<std::shared_ptr<LyricJob>> lyricJobs;
    bool noticeDanger=false;
    std::wstring notice;
    std::optional<RecyclePrompt> recyclePrompt;
    std::shared_ptr<RecycleWork> recycleWork;
    wstring recyclePressPath;
    bool recycleYes=false;
    Tracks tracks,extras;
    std::vector<int> filtered;
    int selected=-1,scroll=0,cursor=-1;
    std::wstring selectedPath,search;
    std::mt19937 rng{unsigned(GetTickCount64())};
    std::shared_ptr<Relay> relay=std::make_shared<Relay>();
    std::shared_ptr<Scan> scan;
    std::shared_ptr<Work> work;
    std::shared_ptr<Watch> watch;
    uint32_t revision=0,watchId=0;
    bool pendingScan=false;
    bool libraryReady=false,foundOnce=false,findError=false;
    uint32_t catalogSerial=0;
    int catalogIndex=0,expandedCatalog=-1;
    float catalogScroll=0,scrollGrab=0,libraryProgress=0;
    wstring findMessage,libraryMessage;
    std::shared_ptr<CatalogJob> catalogJob;
    std::shared_ptr<CoversJob> coversJob;
    std::vector<CatalogTrack> results;
    std::vector<catalog::Group> catalogGroups;
    std::vector<catalog::Row> catalogRows;
    std::deque<QueuedTrack> waiting;
    std::map<wstring,Stamp> downloadStamps;

    static LRESULT CALLBACK window(HWND,UINT,WPARAM,LPARAM);
    static LRESULT CALLBACK fieldProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
    LRESULT msg(UINT,WPARAM,LPARAM);
    bool fields();void updateFont();void layout();void childPositions();void changeSheet(Sheet p,bool toggle=false);
    void reveal(bool state);bool key(UINT k,int field=-1);
    void theme();void refreshHex();void setColor(Color x,bool picker=false);void caption();void captionAccent();void refreshAccent(bool immediate=false);void animateAccent(ULONGLONG now);void saveSoon();void save();
    void fullscreenToggle();void toggleMini();void sizeMini(bool choosePosition);void chooseFolder();void newFolder(const wstring& p);void accept(const wstring& path);
    void updateWatch();void rescan();void scanned();void addTrack(const wstring& path,bool keep);
    void filter(bool showSelected,bool keepPosition=false);void listKey(UINT k);void ensureVisible(int i);void scrollBy(int delta);
    void askRecycle(int index);void cancelRecycle();void confirmRecycle();void recycled();bool recycleKey(UINT k,int editId);
    bool heldFile(wstring_view path)const{return recycleWork&&samePath(path,recycleWork->prompt.listedPath);}
    void toggleLyrics();void lyricsTrackChanged();void resetLyricViewport();void stopLyricLookup();
    void startLyricLookup(bool refresh);void lyricEvent(uint32_t id);LyricCommit installLyricsTag(LyricWrite& plan);
    void drawLyrics();void seekLyric(size_t i);void followLyrics();void scrollLyrics(float where,bool immediate=false);
    int lyricClock()const;bool tickLyrics(float dt);void lyricCenter();void lyricReflow(Rect area,int size);
    Rect lyricScrollRail()const;Rect lyricThumb()const;
    void finishClose();
    void restorePlayback();void sessionSoon();void writeSession(bool force=false);
    void arrange(int index);void scheduleNext();bool syncPlayback();void consume(wstring_view path);
    void showShelf(Shelf s);void favoriteTrack(int index);void queueTrack(int index);void editQueue(int index,int move);
    void selectedTrack(int index,bool fresh,bool started);void seekTo(double seconds);
    float trackLevel(const wstring& p)const;void updateLevels();void startLevel();void levelEvent(uint32_t id);bool releaseFileLevel(const wstring& path);
    bool openLrc();bool leaveLrc();bool lrcKey(UINT k,int editId);void lrcRows();void lrcText();void lrcSelect(int row);void lrcStamp(bool clear=false);void saveLrc();void drawLrc();
    void clearCurrent();bool updateSleeve(ULONGLONG now,bool newTrack=false);
    const Track* item()const{return selected>=0&&selected<int(tracks.size())?&tracks[selected]:nullptr;}
    int findTrack(wstring_view path)const;bool select(int n,bool play,bool arrange=true);void play();void step(int n,bool manual);void volume(int v,bool mute=false);
    void searchOnline();void catalogEvent(uint32_t serial);void stopCatalog();void coversEvent(uint32_t serial);void loadCovers();
    void queueDownload(int item);void kickDownloads();void launchWork(const std::shared_ptr<Work>& job,QueuedTrack request={});
    void installLibrary();void workEvent();void reconcileDownloads();
    const Stamp& stamp(const CatalogTrack&)const;
    bool queueable(const CatalogTrack&)const;
    int queueableCount()const;
    bool hasCatalogVersions()const;void activateCatalogRow(int index,bool download);
    wstring downloadFolder()const{return cfg.folder.empty()?cfg.music:cfg.folder;}
    void openDownloadFolder();
    void setCatalogScroll(float y);float maxCatalogScroll()const;
    Rect scrollbar()const;Rect scrollThumb()const;void scrollToCatalogIndex(int i);
    bool catalogKey(UINT k,int field);
    void toast(wstring text,int ms=4400,bool danger=false);void tick();
    void draw();void drawHeader();void drawRecord();void vinyl(Pt p,float radius);void drawTransport();
    void drawMini();void drawSound();void drawSettings();void drawTheme();void drawDownload();void drawTracks();void drawRecycleCard();void drawNotice();
    void paneTitle(wstring_view a,wstring_view b,Icon icon,bool back=false);
    void button(Rect r,Cmd id,wstring_view text={},Icon icon=Icon::None,bool primary=false,bool active=false,int n=0,bool disabled=false,bool focus=false);
    void edit(Field f,wstring_view label={},bool good=true);
    void toggle(Rect r,Cmd id,wstring_view label,bool yes);
    Color warning()const{return luma(c[PanelColor])>.42f?0xa12d23:0xffaa9b;}
    Color edge(Color base,float n=.16f)const{return mix(base,c[Ink],n);}
    Color accentOn(Color base)const{auto a=luma(c[Accent]),b=luma(base);return (std::max(a,b)+.05f)/(std::min(a,b)+.05f)>3.8f?c[Accent]:mix(c[Ink],c[Accent],.43f);}
    void add(Rect r,Cmd id,int n=0){buttons.push_back({r,id,n});}
    bool hovering(Cmd id,int n=0)const{return hot.c==id&&hot.n==n;}
    Hit hit(Pt p)const{for(auto i=buttons.rbegin();i!=buttons.rend();i++)if(over(i->r,p))return *i;return {};}
    void execute(Hit h,Pt p);void dragTo(Pt p);
    float scale()const{return dpi/96.f;}
    Pt point(LPARAM p)const{return pt(GET_X_LPARAM(p)/scale(),GET_Y_LPARAM(p)/scale());}
    void paint(){InvalidateRect(win,nullptr,FALSE);}
    int editorPage()const{return std::max(1,int(h(l.editRows)/33.f));}
    int pageSize()const{return std::max(1,int(h(l.rows)/48.f));}
};

LRESULT CALLBACK App::window(HWND win,UINT m,WPARAM wp,LPARAM lp){
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(win,GWLP_USERDATA));
    if(m==WM_NCCREATE){self=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);self->win=win;SetWindowLongPtrW(win,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));}
    return self?self->msg(m,wp,lp):DefWindowProcW(win,m,wp,lp);
}
bool App::open(HINSTANCE app,int show){
    instance=app;INITCOMMONCONTROLSEX init{sizeof(init),ICC_STANDARD_CLASSES};InitCommonControlsEx(&init);
    WNDCLASSEXW cls{};cls.cbSize=sizeof(cls);cls.lpfnWndProc=window;cls.hInstance=app;cls.lpszClassName=Class;cls.hIcon=LoadIconW(app,MAKEINTRESOURCEW(1));cls.hIconSm=cls.hIcon;cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);cls.style=CS_DBLCLKS;
    if(!RegisterClassExW(&cls))return false;
    auto initial=GetDpiForSystem();if(!initial)initial=96;
    constexpr DWORD flags=WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN;
    RECT size{0,0,MulDiv(430,initial,96),MulDiv(640,initial,96)},area{};
    AdjustWindowRectExForDpi(&size,flags,FALSE,WS_EX_APPWINDOW,initial);SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    int ww=std::min(size.right-size.left,area.right-area.left),hh=std::min(size.bottom-size.top,area.bottom-area.top);
    auto wnd=CreateWindowExW(WS_EX_APPWINDOW,Class,L"Волна — музыкальный плеер",flags,area.left+(area.right-area.left-ww)/2,area.top+(area.bottom-area.top-hh)/2,ww,hh,nullptr,nullptr,app,this);
    if(!wnd)return false;
    ShowWindow(wnd,show);UpdateWindow(wnd);return true;
}
bool App::fields(){
    const wchar_t* cues[]={L"Исполнитель или название трека",L"OAuth-токен",L"#RRGGBB",L"Название или исполнитель",L"Вставьте текст песни, по одной строке"};
    const int limits[]={340,1024,12,256,int(LyricsCharLimit)};
    for(int i=0;i<Fields;i++){
        edits[i]=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_TABSTOP|WS_CLIPSIBLINGS|(i==LrcInput?ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN|WS_VSCROLL:ES_AUTOHSCROLL)|(i==Token?ES_PASSWORD:0),0,0,0,0,win,reinterpret_cast<HMENU>(INT_PTR(100+i)),instance,nullptr);
        if(!edits[i])return false;
        SetWindowSubclass(edits[i],fieldProc,i+1,reinterpret_cast<DWORD_PTR>(this));
        SendMessageW(edits[i],EM_SETLIMITTEXT,limits[i],0);SendMessageW(edits[i],EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
        SendMessageW(edits[i],EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(cues[i]));
    }
    updateFont();
#ifdef VOLNA_FIXTURE
    // Only synthetic keys for the localhost integration harness.
    SetWindowTextW(edits[Token],L"volna-fixture-key");
#endif
    reveal(false);return true;
}
void App::updateFont(){
    auto f=CreateFontW(-MulDiv(15,dpi,96),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,FF_DONTCARE,L"Segoe UI");
    if(f){for(auto e:edits)if(e)SendMessageW(e,WM_SETFONT,reinterpret_cast<WPARAM>(f),TRUE);if(font)DeleteObject(font);font=f;}
}
void App::layout(){
    RECT r{};GetClientRect(win,&r);l.W=r.right/scale();l.H=r.bottom/scale();auto W=l.W,H=l.H;
    if(mini){l.wide=false;l.pane={};l.edits={};l.inputs={};l.rows={};l.seek=box(15,H-29,W-30,4);l.vol=box(W-73,95,56,4);l.eq=box(0,H-6,W,3);return;}
    l.wide=fullscreen||(cfg.big&&W>=700);
    l.folder=box(38,9,std::max(63.f,std::min(250.f,W-(W>=700?330.f:288.f))),32);
    l.settings=box(W-119,9,105,32);l.download=box(W-214,9,87,32);l.full=W>=700||fullscreen?box(W-289,9,32,32):Rect{};
    l.head=box(23,l.wide?57.f:52.f,W-46,l.wide?34.f:33.f);l.sub=box(23,l.head.bottom,W-46,21);
    l.footer=H-(l.wide?34:23);l.transport=H-(l.wide?44:84);
    float ew=l.wide?std::min(960.f,W*.68f):std::min(466.f,W-96),eh=l.wide?std::clamp(H*.09f,50.f,106.f):42.f,eb=H-(l.wide?114.f:149.f);
    l.eq=box((W-ew)*.5f,eb-eh,ew,eh);
    float sw=l.wide?ew:std::min(490.f,W-56.f);l.seek=box((W-sw)*.5f,eb+10,sw,4);
    l.vol=box(l.wide?std::max(56.f,l.seek.left-96):56.f,l.footer-2,l.wide?117.f:108.f,4);
    float top=l.wide?126.f:132.f,bt=l.eq.top-(l.wide?18.f:15.f);
    float d=l.wide?std::min({std::max(90.f,bt-top),W-190.f,1080.f}):std::min({std::max(96.f,bt-top),W-60.f,W<520?260.f:324.f});
    l.art=box((W-d)*.5f,(bt+top-d)*.5f,d,d);
    const float lyricWidth=std::max(0.f,l.wide?std::min(760.f,W-244.f):std::min(570.f,W-34.f));
    const float lyricTop=l.wide?122.f:145.f,lyricHeight=std::max(0.f,bt-lyricTop-3.f);
    l.lyricCard=box((W-lyricWidth)*.5f,lyricTop,lyricWidth,lyricHeight);
    l.lyricBody=box(l.lyricCard.left+12,lyricTop+59,lyricWidth-24,std::max(0.f,lyricHeight-91.f));
    l.tracks=box(W-112,l.wide?std::clamp(my(l.art)+35.f,139.f,std::max(139.f,H-201.f)):104.f,104,29);
    float pw=std::min(W-26.f,504.f),ph=0,py=58;
    if(sheet==Sheet::Settings)ph=528;
    if(sheet==Sheet::Sound)ph=364;
    if(sheet==Sheet::Lrc){ph=H-72;pw=std::min(W-26.f,700.f);}
    if(sheet==Sheet::Theme){ph=466;py=std::clamp((H-ph)*.5f+13.f,58.f,179.f);}
    if(sheet==Sheet::Download){ph=std::min(810.f,H-68.f);py=std::max(58.f,(H-ph)*.5f);pw=std::min(W-26.f,782.f);}
    l.pane=box((W-pw)*.5f,py,pw,ph);l.edits={};l.inputs={};l.rows={};l.catalogRows={};l.recycleCard={};
    if(sheet==Sheet::Tracks){
        pw=W>=700?367.f:std::clamp(W-54.f,299.f,365.f);l.pane=box(W-pw-12.f,58,pw,std::max(151.f,H-70));auto q=l.pane;
        l.inputs[Search]=box(q.left+15,q.top+103,pw-30,34);l.edits[Search]=box(q.left+43,q.top+111,pw-88,21);
        l.rows=box(q.left+10,q.top+151,pw-20,std::max(0.f,h(q)-177));
        if(recyclePrompt){
            l.recycleCard=box(q.left+12,q.bottom-118,pw-24,106);
            l.rows.bottom=std::max(l.rows.top,l.recycleCard.top-8);
        }
        scroll=std::clamp(scroll,0,std::max(0,int(filtered.size())-pageSize()));
    }else if(sheet==Sheet::Lrc){
        auto q=l.pane;
        l.seek=box(q.left+63,q.top+82,w(q)-165,4);
        l.editRows=box(q.left+16,q.top+155,w(q)-32,std::max(0.f,h(q)-246));
        if(draft.text){l.inputs[LrcInput]=l.editRows;l.edits[LrcInput]=inset(l.editRows,8.f);}
    }else if(sheet==Sheet::Download){
        auto q=l.pane;float x=q.left+18,r=q.right-18;
        l.find=box(r-82,q.top+82,82,38);
        l.inputs[Query]=box(x,q.top+82,w(q)-36-91,38);
        auto field=l.inputs[Query];l.edits[Query]=box(field.left+33,field.top+9,w(field)-43,23);
        l.inputs[Token]=box(x,q.top+149,r-x,33);
        field=l.inputs[Token];l.edits[Token]=box(field.left+12,field.top+7,w(field)-112,22);
        l.catalogHeader=box(x,q.top+191,r-x,34);
        l.batch=box(r-128,q.top+192,128,31);
        l.catalogRows=box(x,q.top+229,r-x-10,std::max(0.f,h(q)-298.f));
        l.catalogFooter=box(x,q.bottom-61,r-x,52);
        catalogScroll=std::clamp(catalogScroll,0.f,maxCatalogScroll());
    }else if(sheet==Sheet::Theme){
        auto q=l.pane;float x=q.left+153, span=q.right-20-x;
        l.sv=box(x,q.top+94,span,147);l.hue=box(x,q.top+255,span,14);
        float ww=std::min(106.f,span-80.f);l.inputs[Hex]=box(x,q.top+296,ww,35);l.edits[Hex]=box(x+8,q.top+304,ww-16,22);
    }
}
void App::childPositions(){
    auto px=[&](float v){return int(std::lround(v*scale()));};
    for(int i=0;i<Fields;i++)if(edits[i]){auto r=l.edits[i];if(w(r)>1&&h(r)>1)SetWindowPos(edits[i],nullptr,px(r.left),px(r.top),px(w(r)),px(h(r)),SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);else if(IsWindowVisible(edits[i]))ShowWindow(edits[i],SW_HIDE);}
}
void App::caption(){
    BOOL dark=luma(c[PanelColor])<.35f;if(FAILED(DwmSetWindowAttribute(win,20,&dark,sizeof(dark))))DwmSetWindowAttribute(win,19,&dark,sizeof(dark));
    DWORD cap=winColor(c[PanelColor]),ink=winColor(c[Ink]),corner=2;
    DwmSetWindowAttribute(win,35,&cap,sizeof cap);DwmSetWindowAttribute(win,36,&ink,sizeof ink);captionAccent();DwmSetWindowAttribute(win,33,&corner,sizeof corner);
}
void App::saveSoon(){shouldSave=true;SetTimer(win,Save,280,nullptr);}
void App::save(){KillTimer(win,Save);if(shouldSave){cfg.save();shouldSave=false;}writeSession();}
void App::captionAccent(){DWORD bd=winColor(mix(edge(c[PanelColor],.19f),c[Accent],.19f));DwmSetWindowAttribute(win,34,&bd,sizeof bd);}
void App::animateAccent(ULONGLONG now){
    if(!accentTime)return;
    float t=std::clamp(float(now-accentTime)/400.f,0.f,1.f);
    const float eased=t*t*(3.f-2.f*t);
    const Color next=mix(accentFrom,accentTo,eased);
    if(c[Accent]!=next){c[Accent]=next;captionAccent();if(!IsIconic(win))paint();}
    if(t>=1.f){accentTime=0;KillTimer(win,AccentTick);}
}
void App::refreshAccent(bool immediate){
    const auto now=GetTickCount64();
    auto target=cfg.palette()[Accent];
    if(cfg.trackAccent&&audio.loaded())if(const auto* t=item()){
        auto seed=ui.coverColor();
        target=themedTrackColor(seed?*seed:hashedTrackColor(t->artist,t->title),c[Bg],c[PanelColor]);
    }
    if(immediate){accentTime=0;c[Accent]=accentTo=accentFrom=target;KillTimer(win,AccentTick);captionAccent();paint();return;}
    animateAccent(now);
    if(target==accentTo)return;
    accentFrom=c[Accent];accentTo=target;
    if(accentFrom==target){accentTime=0;KillTimer(win,AccentTick);return;}
    accentTime=now;SetTimer(win,AccentTick,15,nullptr);
}
void App::theme(){
    auto old=c[Accent];c=cfg.palette();c[Accent]=old;
    refreshAccent(!cfg.trackAccent&&!accentTime);caption();
    for(auto e:edits)if(e&&IsWindowVisible(e))InvalidateRect(e,nullptr,TRUE);
    paint();saveSoon();
}
void App::refreshHex(){editSync=true;auto key=hex(cfg.custom[role]);SetWindowTextW(edits[Hex],key.c_str());editSync=false;validHex=true;}
void App::setColor(Color val,bool picker){cfg.custom[role]=val;if(!picker){auto h=hsv(val);if(h.s==0)h.h=color.h;color=h;}theme();}
void App::reveal(bool yes){showToken=yes;if(edits[Token]){SendMessageW(edits[Token],EM_SETPASSWORDCHAR,yes?0:0x2022,0);InvalidateRect(edits[Token],nullptr,TRUE);}}
void App::changeSheet(Sheet next,bool togglePanel){
    if(togglePanel&&sheet==next)next=Sheet::Player;
    if(sheet==Sheet::Lrc&&next!=Sheet::Lrc&&!leaveLrc())return;
    if(mini&&next!=Sheet::Player)toggleMini();
    if(sheet==Sheet::Download)reveal(false);
    if(sheet==Sheet::Tracks){recyclePrompt.reset();recycleYes=false;recyclePressPath.clear();}
    if(drag!=Cmd::None){drag=Cmd::None;ReleaseCapture();}
    sheet=next;hot={};down={};dlTab=-1;keyFocus=false;SetFocus(win);
    if(next==Sheet::Theme){if(!cfg.customSaved){cfg.customBase=std::clamp(cfg.theme,0,Presets-1);cfg.custom=cfg.palette();cfg.customSaved=true;}cfg.theme=Custom;color=hsv(cfg.custom[role]);refreshHex();theme();}
    layout();childPositions();
    if(next==Sheet::Download){reconcileDownloads();dlTab=FocusQuery;SetFocus(edits[Query]);}
    if(next!=Sheet::Theme)refreshAccent();
    if(next==Sheet::Tracks){filter(true);SetFocus(edits[Search]);}paint();
}
void App::fullscreenToggle(){
    if(mini)toggleMini();
    if(!fullscreen){
        MONITORINFO mi{};mi.cbSize=sizeof mi;if(!GetMonitorInfoW(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&mi))return;
        placement.length=sizeof placement;GetWindowPlacement(win,&placement);style=GetWindowLongPtrW(win,GWL_STYLE);fullscreen=true;
        auto r=mi.rcMonitor;SetWindowLongPtrW(win,GWL_STYLE,(style&~LONG_PTR(WS_OVERLAPPEDWINDOW))|WS_POPUP);
        SetWindowPos(win,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED|SWP_NOOWNERZORDER);
    }else{
        fullscreen=false;SetWindowLongPtrW(win,GWL_STYLE,style);SetWindowPlacement(win,&placement);
        SetWindowPos(win,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_FRAMECHANGED);
    }
    layout();childPositions();paint();
}
void App::chooseFolder(){
    Com<IFileOpenDialog> d;if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_IFileOpenDialog,reinterpret_cast<void**>(d.put())))){toast(L"Не удалось открыть диалог выбора папки.");return;}
    FILEOPENDIALOGOPTIONS opt=0;d->GetOptions(&opt);d->SetOptions(opt|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|FOS_NOCHANGEDIR);
    d->SetTitle(L"Выберите папку с музыкой");d->SetOkButtonLabel(L"Выбрать папку");
    Com<IShellItem> start;if(!cfg.folder.empty()&&SUCCEEDED(SHCreateItemFromParsingName(cfg.folder.c_str(),nullptr,IID_IShellItem,reinterpret_cast<void**>(start.put()))))d->SetFolder(start.get());
    if(FAILED(d->Show(win)))return;
    Com<IShellItem> result;PWSTR path=nullptr;
    if(SUCCEEDED(d->GetResult(result.put()))&&SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH,&path))&&path){wstring p=path;CoTaskMemFree(path);newFolder(p);}
}
void App::newFolder(const wstring& p){cancelRecycle();cfg.folder=p;++revision;saveSoon();updateWatch();rescan();}
void App::args(){int n=0;auto p=CommandLineToArgvW(GetCommandLineW(),&n);if(p){for(int i=1;i<n;i++)accept(p[i]);LocalFree(p);}if(!playbackId)restorePlayback();}
void App::accept(const wstring& input){
    if(sheet==Sheet::Lrc){changeSheet(Sheet::Player);if(sheet==Sheet::Lrc)return;}
    wchar_t absolute[32768]{};const auto len=GetFullPathNameW(input.c_str(),DWORD(std::size(absolute)),absolute,nullptr);
    const wstring p=len&&len<std::size(absolute)?wstring(absolute,len):input;
    auto attr=GetFileAttributesW(p.c_str());if(attr==INVALID_FILE_ATTRIBUTES)return;
    if(attr&FILE_ATTRIBUTE_DIRECTORY)newFolder(p);
    else if(audioFile(p)){addTrack(p,true);select(findTrack(p),true);}
}
void App::updateWatch(){
    if(watch&&watch->stop)SetEvent(watch->stop.get());
    auto job=std::make_shared<Watch>();job->serial=++watchId;watch=job;
    try{std::thread(watchFolders,relay,job,cfg.folder,cfg.music,cfg.recurse).detach();}catch(...){watch.reset();}
}
void App::rescan(){
    if(closing)return;
    if(scan||recycleWork){pendingScan=true;return;}
    pendingScan=false;
    auto job=std::make_shared<Scan>();job->revision=revision;scan=job;
    try{
        std::thread([r=relay,job,a=cfg.folder,b=cfg.music,recurse=cfg.recurse,saved=listening.paths()]{
            Tracks tracks;bool bad=false;
            try{
                tracks=scanFolders(a,b,recurse,job->cancel);
                std::unordered_set<wstring> found;for(const auto& t:tracks)found.insert(lower(t.path));
                for(const auto& p:saved){if(job->cancel)break;if(found.insert(lower(p)).second&&audioStamp(p))tracks.push_back(trackTags(p));}
                std::sort(tracks.begin(),tracks.end(),trackLess);
            }catch(...){bad=true;}
            if(job->cancel)return;
            {std::lock_guard lock(job->m);job->tracks=std::move(tracks);job->failed=bad;}
            r->notify(ScanMsg);
        }).detach();
    }catch(...){scan.reset();toast(L"Не удалось запустить обновление медиатеки.");}
    paint();
}
int App::findTrack(wstring_view path)const{if(!path.empty())for(int i=0;i<int(tracks.size());i++)if(samePath(tracks[i].path,path))return i;return -1;}
void App::scanned(){
    if(!scan)return;
    auto job=std::move(scan);syncPlayback();
    if(recycleWork){pendingScan=true;return;}
    if(job->revision==revision){
        {std::lock_guard lock(job->m);if(!job->failed)tracks=std::move(job->tracks);}
        for(const auto& e:extras)if(exists(e.path)&&findTrack(e.path)<0){auto pos=std::lower_bound(tracks.begin(),tracks.end(),e,trackLess);tracks.insert(pos,e);}
        selected=findTrack(selectedPath);
        if(selected<0&&(!selectedPath.empty()||audio.loaded()))clearCurrent();
        else if(selected>=0&&trackDuration>0)tracks[selected].duration=trackDuration;
        refreshAccent();reconcileDownloads();
        filter(sheet!=Sheet::Tracks,true);
        if(selected>=0&&!listening.arranged)arrange(selected);
        nextDirty=true;
    }
    if(pendingScan)rescan();else paint();
}
void App::addTrack(const wstring& p,bool keep){
    const auto existing=findTrack(p);
    const bool remember=keep&&std::none_of(extras.begin(),extras.end(),[&](const Track& t){return samePath(t.path,p);});
    if(existing>=0){if(remember)extras.push_back(tracks[existing]);return;}
    auto item=trackTags(p);
    if(remember)extras.push_back(item);
    tracks.insert(std::lower_bound(tracks.begin(),tracks.end(),item,trackLess),std::move(item));
    selected=findTrack(selectedPath);filter(true);
}
namespace {
bool trackHit(Cmd c){return c==Cmd::Row||c==Cmd::Recycle||c==Cmd::Favorite||c==Cmd::Queue||c==Cmd::QueueUp||c==Cmd::QueueDown||c==Cmd::QueueRemove;}
}
void App::filter(bool alignSelection,bool keepPosition){
    auto q=lower(trim(search));filtered.clear();
    auto addIndex=[&](int i){auto& a=tracks[i];if(q.empty()||lower(a.title+L" "+a.artist+L" "+a.file+L" "+a.album).find(q)!=q.npos)filtered.push_back(i);};
    if(shelf==Shelf::All){for(int i=0;i<int(tracks.size());++i)addIndex(i);}
    else{
        std::unordered_map<wstring,int> index;for(int i=0;i<int(tracks.size());++i)index.emplace(lower(tracks[i].path),i);
        std::unordered_set<int> added;
        auto append=[&](const auto& paths){for(const auto& path:paths){auto at=index.find(lower(path));if(at!=index.end()&&added.insert(at->second).second)addIndex(at->second);}};
        if(shelf==Shelf::Next){append(listening.queue);append(listening.sequence);}else append(shelf==Shelf::Favorites?listening.favorites:listening.history);
    }
    std::erase_if(buttons,[](const Hit& h){return trackHit(h.c);});
    if(trackHit(hot.c))hot={};
    if(trackHit(down.c)){down={};recyclePressPath.clear();}
    if(!keepPosition&&!alignSelection)scroll=0;
    auto active=alignSelection?std::find(filtered.begin(),filtered.end(),selected):filtered.end();
    cursor=active!=filtered.end()?int(active-filtered.begin()):filtered.empty()?-1:keepPosition?std::clamp(cursor,0,int(filtered.size())-1):0;
    if(active!=filtered.end())ensureVisible(cursor);
    scroll=std::clamp(scroll,0,std::max(0,int(filtered.size())-pageSize()));paint();
}
void App::ensureVisible(int row){if(row<scroll)scroll=row;if(row>=scroll+pageSize())scroll=row-pageSize()+1;scroll=std::clamp(scroll,0,std::max(0,int(filtered.size())-pageSize()));}
void App::scrollBy(int rows){
    const auto next=std::clamp(scroll+rows,0,std::max(0,int(filtered.size())-pageSize()));
    if(scroll==next)return;
    scroll=next;std::erase_if(buttons,[](const Hit& h){return trackHit(h.c);});
    if(trackHit(hot.c))hot={};
    if(trackHit(down.c)){down={};recyclePressPath.clear();}
    paint();
}
void App::listKey(UINT k){
    if(filtered.empty())return;
    if(k==VK_RETURN){if(select(filtered[std::clamp(cursor,0,int(filtered.size())-1)],true,shelf!=Shelf::Next))changeSheet(Sheet::Player);return;}
    keyFocus=true;
    int d=(k==VK_UP||k==VK_PRIOR)?-1:1;if(k==VK_PRIOR||k==VK_NEXT)d*=pageSize();cursor=std::clamp(cursor+d,0,int(filtered.size())-1);ensureVisible(cursor);paint();
}
bool App::updateSleeve(ULONGLONG now,bool newTrack){
    const bool playing=audio.playing();
    const bool beats=cfg.sleeve&&cfg.coverPulse;
    audio.beatDetection(beats);
    return sleeveMotion.update(now,audio.loaded()||(heldFile(selectedPath)&&recycleWork->wasLoaded),playing,newTrack);
}
#include "listening_ui.inl"
void App::volume(int n,bool mute){cfg.volume=std::clamp(n,0,100);cfg.mute=mute;audio.gain(mute?0:cfg.volume/100.f);saveSoon();paint();}
void App::toast(wstring t,int ms,bool danger){notice=std::move(t);noticeDanger=danger;noticeUntil=GetTickCount64()+ms;paint();}

#include "catalog_ui.inl"
#include "recycle_ui.inl"
#include "lyrics_ui.inl"
#include "editor_ui.inl"
#include "mini_ui.inl"
bool App::key(UINT k,int editId){
    bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;
    if(sheet==Sheet::Lrc)return lrcKey(k,editId);
    if(ctrl&&k=='M'){toggleMini();return true;}
    if(ctrl&&k=='E'){openLrc();return true;}
    if(k==VK_F11){fullscreenToggle();return true;}
    if(k==VK_F5){badNext.clear();badLevel.clear();rescan();nextDirty=true;updateLevels();return true;}
    if(sheet==Sheet::Tracks&&recycleKey(k,editId))return true;
    if(k==VK_ESCAPE){if(sheet!=Sheet::Player)changeSheet(sheet==Sheet::Theme||sheet==Sheet::Sound?Sheet::Settings:Sheet::Player);else if(mini)toggleMini();else if(lyricsOpen)toggleLyrics();else if(fullscreen)fullscreenToggle();else return false;return true;}
    if(ctrl&&k=='O'){chooseFolder();return true;}
    if(ctrl&&k=='D'){changeSheet(Sheet::Download,true);return true;}
    if(ctrl&&k=='L'){changeSheet(Sheet::Tracks,true);return true;}
    if(ctrl&&k=='T'&&editId<0){if(mini)toggleMini();if(sheet!=Sheet::Player){changeSheet(Sheet::Player);if(!lyricsOpen)toggleLyrics();}else toggleLyrics();return true;}
    if(ctrl&&k==VK_OEM_COMMA){changeSheet(Sheet::Settings,true);return true;}
    if(sheet==Sheet::Download&&catalogKey(k,editId))return true;
    if(sheet==Sheet::Theme&&editId==Hex&&k==VK_RETURN){if(validHex){refreshHex();SendMessageW(edits[Hex],EM_SETSEL,0,-1);}return true;}
    if(sheet==Sheet::Tracks&&!recyclePrompt&&ctrl&&k>='1'&&k<='4'){showShelf(Shelf(k-'1'));return true;}
    if(sheet==Sheet::Tracks&&!recyclePrompt&&editId<0&&cursor>=0&&cursor<int(filtered.size())){
        if(k=='F'){favoriteTrack(filtered[cursor]);return true;}
        if(k==VK_INSERT&&shelf!=Shelf::Next){queueTrack(filtered[cursor]);return true;}
    }
    if(sheet==Sheet::Tracks&&!recyclePrompt&&(k==VK_UP||k==VK_DOWN||k==VK_RETURN||k==VK_NEXT||k==VK_PRIOR)){listKey(k);return true;}
    if(sheet!=Sheet::Player||editId>=0)return false;
    if(k==VK_SPACE){play();return true;}
    if(k==VK_LEFT||k==VK_RIGHT){int d=k==VK_LEFT?-1:1;if(ctrl)step(d,true);else{seekTo(audio.heardPosition()+5*d);}return true;}
    if(lyricsOpen&&!ctrl&&!mini){
        if(k==VK_UP||k==VK_DOWN||k==VK_PRIOR||k==VK_NEXT){scrollLyrics(lyricTarget+(k==VK_UP||k==VK_PRIOR?-1.f:1.f)*(k==VK_UP||k==VK_DOWN?44.f:h(l.lyricBody)*.85f));return true;}
        if(k==VK_HOME||k==VK_END){scrollLyrics(k==VK_HOME?0.f:lyricMax);return true;}
    }
    if(k==VK_UP||k==VK_DOWN){volume(cfg.volume+(k==VK_UP?5:-5));return true;}
    return false;
}
LRESULT CALLBACK App::fieldProc(HWND e,UINT m,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR context){
    auto& a=*reinterpret_cast<App*>(context);int f=int(id)-1;
    if(m==WM_KEYDOWN&&a.key(UINT(w),f))return 0;
    if(m==WM_MOUSEWHEEL&&(a.sheet==Sheet::Download||a.sheet==Sheet::Tracks))return SendMessageW(a.win,m,w,l);
    if(m==WM_CHAR&&((w=='\r'&&f!=LrcInput)||w=='\t'||w==27||w==19))return 0;
    if(m==WM_SETFOCUS){if(a.sheet==Sheet::Download&&(f==Query||f==Token))a.dlTab=f==Query?FocusQuery:FocusToken;a.paint();}
    if(m==WM_KILLFOCUS)a.paint();
    if(m==WM_LBUTTONDOWN)a.keyFocus=false;
    if(m==WM_NCDESTROY)RemoveWindowSubclass(e,fieldProc,id);
    return DefSubclassProc(e,m,w,l);
}
void App::dragTo(Pt pos){
    if(drag==Cmd::LyricScroll){const auto r=lyricScrollRail();scrollLyrics((pos.y-r.top-scrollGrab)/std::max(1.f,h(r)-h(lyricThumb()))*lyricMax,true);return;}
    if(drag==Cmd::CatalogScroll){auto r=scrollbar();setCatalogScroll((pos.y-r.top-scrollGrab)/std::max(1.f,h(r)-h(scrollThumb()))*maxCatalogScroll());return;}
    auto r=drag==Cmd::Seek?l.seek:drag==Cmd::Volume?l.vol:drag==Cmd::HsvSquare?l.sv:l.hue;
    float f=std::clamp((pos.x-r.left)/std::max(1.f,w(r)),0.f,1.f);
    if(drag==Cmd::Volume)volume(int(f*100+.5f));
    else if(drag==Cmd::Seek){seekDraft=f;paint();}
    else if(drag==Cmd::HsvSquare||drag==Cmd::Hue){
        if(drag==Cmd::Hue)color.h=std::min(.99999f,f);else{color.s=f;color.v=std::clamp((r.bottom-pos.y)/h(r),0.f,1.f);}
        setColor(rgb(color),true);refreshHex();
    }
}
void App::execute(Hit a,Pt p){
    switch(a.c){
        case Cmd::None:if(sheet!=Sheet::Player&&p.y>50&&!over(l.pane,p))changeSheet(Sheet::Player);break;
        case Cmd::Choose:chooseFolder();break;
        case Cmd::Config:changeSheet(Sheet::Settings,true);break;
        case Cmd::Get:changeSheet(Sheet::Download,true);break;
        case Cmd::List:changeSheet(Sheet::Tracks,true);break;
        case Cmd::Close:changeSheet(Sheet::Player);break;
        case Cmd::Back:changeSheet(Sheet::Settings);break;
        case Cmd::Reload:badNext.clear();badLevel.clear();rescan();nextDirty=true;updateLevels();break;
        case Cmd::Recurse:cfg.recurse=!cfg.recurse;newFolder(cfg.folder);break;
        case Cmd::Large:cfg.big=!cfg.big;saveSoon();layout();childPositions();break;
        case Cmd::AccentMode:cfg.trackAccent=!cfg.trackAccent;refreshAccent();saveSoon();break;
        case Cmd::CoverMode:if(cfg.sleeve!=(a.n!=0)){cfg.sleeve=a.n!=0;updateSleeve(GetTickCount64(),cfg.sleeve);saveSoon();}break;
        case Cmd::CoverPulse:cfg.coverPulse=!cfg.coverPulse;updateSleeve(GetTickCount64());saveSoon();break;
        case Cmd::Preset:cfg.theme=a.n;theme();break;
        case Cmd::Swatch:if(cfg.theme<2)cfg.wave=a.n;else cfg.retro=a.n;theme();break;
        case Cmd::CustomEdit:changeSheet(Sheet::Theme);break;
        case Cmd::Role:role=a.n;color=hsv(cfg.custom[role]);refreshHex();break;
        case Cmd::NativeColor:{CHOOSECOLORW choice{};choice.lStructSize=sizeof choice;choice.hwndOwner=win;choice.rgbResult=winColor(cfg.custom[role]);choice.lpCustColors=custom;choice.Flags=CC_FULLOPEN|CC_RGBINIT|CC_SOLIDCOLOR;if(ChooseColorW(&choice)){setColor(fromWin(choice.rgbResult));refreshHex();}break;}
        case Cmd::ResetColor:setColor(colors(cfg.customBase,cfg.customBase<2?cfg.wave:cfg.retro)[role]);refreshHex();break;
        case Cmd::Edit:SetFocus(edits[a.n]);break;
        case Cmd::Reveal:reveal(!showToken);dlTab=FocusReveal;break;
        case Cmd::Find:dlTab=FocusFind;searchOnline();break;
        case Cmd::Library:dlTab=FocusLibrary;installLibrary();break;
        case Cmd::Fetch:activateCatalogRow(a.n,true);break;
        case Cmd::FetchAll:dlTab=FocusAll;queueDownload(-1);break;
        case Cmd::CatalogRow:activateCatalogRow(a.n,false);break;
        case Cmd::Music:openDownloadFolder();break;
        case Cmd::Play:play();break;
        case Cmd::Prev:step(-1,true);break;
        case Cmd::Next:step(1,true);break;
        case Cmd::Lyrics:if(mini)toggleMini();toggleLyrics();break;
        case Cmd::Mini:toggleMini();break;
        case Cmd::AudioSettings:changeSheet(Sheet::Sound);break;
        case Cmd::Normalize:cfg.normalize=!cfg.normalize;updateLevels();saveSoon();break;
        case Cmd::Transition:cfg.transitions=a.n;nextDirty=true;saveSoon();break;
        case Cmd::Shelf:showShelf(Shelf(a.n));break;
        case Cmd::Favorite:favoriteTrack(a.n);break;
        case Cmd::Queue:queueTrack(a.n);break;
        case Cmd::QueueUp:editQueue(a.n,-1);break;
        case Cmd::QueueDown:editQueue(a.n,1);break;
        case Cmd::QueueRemove:editQueue(a.n,0);break;
        case Cmd::Lrc:openLrc();break;
        case Cmd::LrcText:lrcText();break;
        case Cmd::LrcRows:lrcRows();break;
        case Cmd::LrcStamp:lrcStamp();break;
        case Cmd::LrcClear:lrcStamp(true);break;
        case Cmd::LrcSave:saveLrc();break;
        case Cmd::LrcRow:lrcSelect(a.n);break;
        case Cmd::LrcSeek:if(!draft.rows.empty()&&draft.rows[draft.row].ms>=0)seekTo(draft.rows[draft.row].ms/1000.);break;
        case Cmd::LyricRefresh:startLyricLookup(true);break;
        case Cmd::LyricLine:seekLyric(size_t(a.n));break;
        case Cmd::LyricFollow:followLyrics();break;
        case Cmd::Repeat:cfg.repeat=!cfg.repeat;audio.looping(cfg.repeat);nextDirty=true;saveSoon();break;
        case Cmd::Shuffle:cfg.shuffle=!cfg.shuffle;if(selected>=0)arrange(selected);saveSoon();break;
        case Cmd::Mute:volume(cfg.volume,!cfg.mute);break;
        case Cmd::Full:fullscreenToggle();break;
        case Cmd::Row:if(!recyclePrompt&&select(a.n,true,shelf!=Shelf::Next))changeSheet(Sheet::Player);break;
        case Cmd::Recycle:askRecycle(a.n);break;
        case Cmd::RecycleNo:cancelRecycle();break;
        case Cmd::RecycleYes:confirmRecycle();break;
        case Cmd::Clear:SetWindowTextW(edits[Search],L"");SetFocus(edits[Search]);break;
        default:break;
    }paint();
}
void App::tick(){
    const auto now=GetTickCount64();const float dt=lastTick?std::min((now-lastTick)*.001f,.12f):.016f;lastTick=now;
    if(closing)return;
    bool update=syncPlayback();
    if(upcomingId&&audio.preloadFailed(upcomingId)){
        if(!includesPath(badNext,upcoming))badNext.push_back(upcoming);
        upcomingId=0;upcoming.clear();nextDirty=true;
    }
    scheduleNext();
    if(!handledEnd&&audio.ended()){
        handledEnd=true;sessionSoon();update=true;
    }
    update=tickLyrics(dt)||update;
    const bool live=audio.playing();
    const bool change=updateSleeve(now),moving=sleeveMotion.moving(now);
    if(cfg.sleeve&&(change||moving||sliding))update=true;
    sliding=moving;
    if(live){angle=std::fmod(angle+dt*65.f,360.f);update=true;}
    const int bars=l.wide?32:24;
    if((live||*std::max_element(peaks.begin(),peaks.begin()+bars)>.002f)&&(!lastSpectrum||now-lastSpectrum>=28)){
        const float elapsed=lastSpectrum?std::min((now-lastSpectrum)*.001f,.095f):.032f;
        lastSpectrum=now;
        audio.spectrum(bars,eq.data(),peaks.data(),elapsed);
        update=true;
    }
    const bool visible=!IsIconic(win)&&!closing;
    const bool breathing=bassBeat.active(now);
    if(cfg.sleeve&&(breathing||pulsing))update=true;
    pulsing=breathing;
    if(noticeUntil&&now>noticeUntil){noticeUntil=0;notice.clear();update=true;}
    if(live&&now-lastCheckpoint>=5000)writeSession();
    if(update&&visible)paint();
}
LRESULT App::msg(UINT m,WPARAM wp,LPARAM lp){
    switch(m){
        case WM_CREATE:
            dpi=GetDpiForWindow(win);if(!dpi)dpi=96;
            if(!ui.init()||!fields())return -1;
            relay->win=win;libraryReady=musicLibraryReady();audio.looping(cfg.repeat);audio.gain(cfg.mute?0:cfg.volume/100.f);audio.beatDetection(cfg.sleeve&&cfg.coverPulse);
            caption();layout();DragAcceptFiles(win,TRUE);SetTimer(win,Tick,16,nullptr);updateWatch();rescan();return 0;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{PAINTSTRUCT ps{};BeginPaint(win,&ps);if(ui.begin(win,dpi,c[Bg])){draw();ui.end();}EndPaint(win,&ps);return 0;}
        case WM_SIZE:if(wp!=SIZE_MINIMIZED){RECT r{};GetClientRect(win,&r);ui.resize(r,dpi);layout();childPositions();paint();}return 0;
        case WM_DPICHANGED:{dpi=LOWORD(wp);auto r=reinterpret_cast<RECT*>(lp);updateFont();SetWindowPos(win,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);if(mini)sizeMini(false);RECT s{};GetClientRect(win,&s);ui.resize(s,dpi);layout();childPositions();paint();return 0;}
        case WM_GETMINMAXINFO:{
            if(!fullscreen&&!mini){auto mm=reinterpret_cast<MINMAXINFO*>(lp);RECT r{0,0,MulDiv(370,dpi,96),MulDiv(592,dpi,96)};AdjustWindowRectExForDpi(&r,WS_OVERLAPPEDWINDOW,FALSE,WS_EX_APPWINDOW,dpi);MONITORINFO mi{};mi.cbSize=sizeof mi;
                if(GetMonitorInfoW(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&mi)){mm->ptMinTrackSize.x=std::min(r.right-r.left,mi.rcWork.right-mi.rcWork.left);mm->ptMinTrackSize.y=std::min(r.bottom-r.top,mi.rcWork.bottom-mi.rcWork.top);}}
            return 0;
        }
        case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:{
            auto e=reinterpret_cast<HWND>(lp);if(std::find(edits.begin(),edits.end(),e)==edits.end())break;
            HDC dc=reinterpret_cast<HDC>(wp);SetBkMode(dc,OPAQUE);SetBkColor(dc,winColor(c[Card]));SetTextColor(dc,winColor(c[Ink]));
            if(!inputBG||brushColor!=c[Card]){if(inputBG)DeleteObject(inputBG);brushColor=c[Card];inputBG=CreateSolidBrush(winColor(brushColor));}
            return reinterpret_cast<LRESULT>(inputBG);
        }
        case WM_COMMAND:
            if(HIWORD(wp)==EN_CHANGE&&!editSync){int k=LOWORD(wp)-100;if(k==Hex&&sheet==Sheet::Theme){Color n=0;validHex=hexColor(trim(editText(edits[Hex])),n);if(validHex)setColor(n);paint();return 0;}if(k==Search){search=editText(edits[Search]);filter(false);return 0;}if(k==LrcInput&&sheet==Sheet::Lrc){draft.dirty=true;draft.message.clear();paint();return 0;}}
            break;
        case WM_KEYDOWN:if(sheet==Sheet::Lrc&&!draft.text&&wp==VK_RETURN&&(lp&(1ll<<30)))return 0;else if(key(UINT(wp)))return 0;break;
        case WM_APPCOMMAND:switch(GET_APPCOMMAND_LPARAM(lp)){case APPCOMMAND_MEDIA_PLAY_PAUSE:play();return TRUE;case APPCOMMAND_MEDIA_NEXTTRACK:step(1,true);return TRUE;case APPCOMMAND_MEDIA_PREVIOUSTRACK:step(-1,true);return TRUE;case APPCOMMAND_MEDIA_STOP:audio.pause();seekTo(0);updateSleeve(GetTickCount64());return TRUE;default:break;}break;
        case WM_ACTIVATE:if(LOWORD(wp)==WA_INACTIVE){if(showToken)reveal(false);}else if(win&&!closing)SetTimer(win,Debounce,360,nullptr);paint();break;
        case WM_MOUSEMOVE:{auto p=point(lp);if(!tracking){TRACKMOUSEEVENT e{sizeof e,TME_LEAVE,win,0};TrackMouseEvent(&e);tracking=true;}if(drag!=Cmd::None){dragTo(p);return 0;}auto next=hit(p);if(next.c!=hot.c||next.n!=hot.n){hot=next;paint();}return 0;}
        case WM_MOUSELEAVE:tracking=false;hot={};paint();return 0;
        case WM_SETCURSOR:if(LOWORD(lp)==HTCLIENT){SetCursor(LoadCursorW(nullptr,(hot.c==Cmd::None||hot.c==Cmd::LyricPanel)?IDC_ARROW:hot.c==Cmd::Edit?IDC_IBEAM:hot.c==Cmd::Hue||hot.c==Cmd::HsvSquare?IDC_CROSS:IDC_HAND));return TRUE;}break;
        case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:{
            auto p=point(lp);keyFocus=false;down=hot=hit(p);recyclePressPath.clear();
            if(trackHit(down.c)&&down.n>=0&&down.n<int(tracks.size()))recyclePressPath=tracks[down.n].path;
            switch(down.c){
                case Cmd::CatalogScroll:case Cmd::LyricScroll:{auto thumb=down.c==Cmd::CatalogScroll?scrollThumb():lyricThumb();scrollGrab=p.y>=thumb.top&&p.y<thumb.bottom?p.y-thumb.top:h(thumb)*.5f;drag=down.c;SetCapture(win);dragTo(p);break;}
                case Cmd::Volume:case Cmd::Seek:case Cmd::HsvSquare:case Cmd::Hue:drag=down.c;SetCapture(win);dragTo(p);break;
                default:if(down.c!=Cmd::None)SetCapture(win);break;
            }paint();return 0;
        }
        case WM_LBUTTONUP:{
            const auto old=down;const auto was=drag;const auto p=point(lp);const auto action=hit(p);
            const bool sameRecycle=!trackHit(action.c)||(action.n>=0&&action.n<int(tracks.size())&&samePath(recyclePressPath,tracks[action.n].path));
            recyclePressPath.clear();down={};drag=Cmd::None;hot=action;
            if(GetCapture()==win)ReleaseCapture();
            // Transfer focus only after releasing capture: the native EDIT can release
            // its own capture on focus loss, which would otherwise consume this click.
            if(was!=Cmd::None){if(GetFocus()!=win)SetFocus(win);if(was==Cmd::Seek&&trackDuration>0){seekTo(seekDraft*trackDuration);}}
            else if(old.c==action.c&&old.n==action.n&&sameRecycle){if(action.c!=Cmd::Edit&&GetFocus()!=win)SetFocus(win);execute(action,p);}
            paint();return 0;
        }
        case WM_CAPTURECHANGED:down={};recyclePressPath.clear();drag=Cmd::None;return 0;
        case WM_MOUSEWHEEL:{
            float delta=GET_WHEEL_DELTA_WPARAM(wp)/float(WHEEL_DELTA);
            if(sheet==Sheet::Download)setCatalogScroll(catalogScroll-delta*72.f);
            if(sheet==Sheet::Tracks)scrollBy(-int(delta*3));
            if(sheet==Sheet::Lrc&&!draft.text)lrcSelect(draft.row-int(delta*3));
            if(sheet==Sheet::Player){
                POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(win,&p);
                if(!mini&&lyricsOpen&&over(l.lyricCard,pt(p.x/scale(),p.y/scale())))scrollLyrics(lyricTarget-delta*74.f);
                else volume(cfg.volume+int(delta*4));
            }
            return 0;
        }
        case WM_DROPFILES:{auto drop=reinterpret_cast<HDROP>(wp);auto n=std::min(DragQueryFileW(drop,0xffffffff,nullptr,0),100u);for(UINT i=0;i<n;i++){auto size=DragQueryFileW(drop,i,nullptr,0);wstring p(size+1,L'\0');if(size&&DragQueryFileW(drop,i,p.data(),size+1)){p.resize(size);accept(p);}}DragFinish(drop);return 0;}
        case WM_TIMER:if(wp==Tick)tick();else if(wp==Save)save();else if(wp==AccentTick)animateAccent(GetTickCount64());else if(wp==Debounce){KillTimer(win,Debounce);rescan();}return 0;
        case ChangeMsg:if(watch&&watch->serial==uint32_t(wp)){watch->posted=false;if(!closing)SetTimer(win,Debounce,300,nullptr);}return 0;
        case ScanMsg:scanned();return 0;
        case JobMsg:workEvent();return 0;
        case SearchMsg:catalogEvent(uint32_t(wp));return 0;
        case ThumbMsg:coversEvent(uint32_t(wp));return 0;
        case RecycleMsg:recycled();return 0;
        case LyricMsg:lyricEvent(uint32_t(wp));return 0;
        case LevelMsg:levelEvent(uint32_t(wp));return 0;
        case WM_CLOSE:
            if(sheet==Sheet::Lrc&&!leaveLrc())return 0;
            syncPlayback();save();closing=true;if(levelJob)levelJob->cancel=true;stopCatalog();waiting.clear();stopLyricLookup();for(auto& job:lyricJobs)job->cancel=true;
            if(work||recycleWork||!lyricJobs.empty()){if(work)work->cancel=true;save();audio.pause();ShowWindow(win,SW_HIDE);}
            finishClose();return 0;
        case WM_ENDSESSION:if(wp){syncPlayback();save();}break;
        case WM_DESTROY:
            relay->close();if(levelJob)levelJob->cancel=true;stopCatalog();for(auto& job:lyricJobs)job->cancel=true;if(watch&&watch->stop)SetEvent(watch->stop.get());if(scan)scan->cancel=true;if(work)work->cancel=true;
            KillTimer(win,Tick);KillTimer(win,Debounce);KillTimer(win,AccentTick);save();if(font)DeleteObject(font);if(inputBG)DeleteObject(inputBG);PostQuitMessage(0);return 0;
        default:break;
    }
    return DefWindowProcW(win,m,wp,lp);
}
#include "draw.inl"
}

int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR,int show){
    HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);int code=1;
    {App a;if(a.open(inst,show)){a.args();MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}code=int(msg.wParam);}else MessageBoxW(nullptr,L"Не удалось запустить плеер «Волна».",L"Волна",MB_ICONERROR);}
    if(SUCCEEDED(com))CoUninitialize();
    return code;
}
