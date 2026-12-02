#include "lyrics.h"
#include "net.h"
#include "json.hpp"
#include <winhttp.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <mutex>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
namespace {
using J=nlohmann::json;
using std::wstring;
constexpr size_t MaxResponse=2*1024*1024;
struct Internet {
    HINTERNET h;
    ~Internet(){if(h)WinHttpCloseHandle(h);}
    explicit operator bool()const{return h!=nullptr;}
};
struct Reply {DWORD status=0;J data;bool limited=false;};
std::timed_mutex gate;
ULONGLONG nextRequest=0,blockedUntil=0; // Access protected by gate.

wstring responseHeader(HINTERNET request,DWORD header){
    wchar_t value[256]{};DWORD size=sizeof value;
    return WinHttpQueryHeaders(request,header,WINHTTP_HEADER_NAME_BY_INDEX,value,&size,WINHTTP_NO_HEADER_INDEX)?value:L"";
}
ULONGLONG retryDelay(HINTERNET request,DWORD status){
    auto value=trim(responseHeader(request,WINHTTP_QUERY_RETRY_AFTER));
    wchar_t* end=nullptr;auto seconds=std::wcstoull(value.c_str(),&end,10);
    if(end!=value.c_str()&&!*end&&value.front()!=L'-')return std::min<ULONGLONG>(seconds,315360000ull)*1000;
    SYSTEMTIME when{};FILETIME until{},now{};
    if(WinHttpTimeToSystemTime(value.c_str(),&when)&&SystemTimeToFileTime(&when,&until)){
        GetSystemTimeAsFileTime(&now);
        auto ticks=[](FILETIME f){return (uint64_t(f.dwHighDateTime)<<32)|f.dwLowDateTime;};
        return ticks(until)>ticks(now)?(ticks(until)-ticks(now))/10000:0;
    }
    return status==429?30000:1000;
}
Reply request(const wstring& path,const std::atomic<bool>& stop){
    using namespace std::chrono_literals;
    std::unique_lock lock(gate,std::defer_lock);
    while(!stop&&!lock.try_lock_for(45ms)){}
    if(stop||!lock.owns_lock())return {};
    while(GetTickCount64()<nextRequest&&!stop)Sleep(25);
    if(stop)return {};
    if(GetTickCount64()<blockedUntil)return {429,{},true};
    struct Cooldown{~Cooldown(){nextRequest=GetTickCount64()+375;}} cooldown;
    constexpr wchar_t Agent[]=L"VolnaPlayer/2.2.0 (https://arena.ai/)";
    Internet session{WinHttpOpen(Agent,WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0)};
    if(!session)session.h=WinHttpOpen(Agent,WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(!session||!WinHttpSetTimeouts(session.h,4500,5000,5000,6500))return {};
#ifdef VOLNA_FIXTURE
    Internet conn{WinHttpConnect(session.h,L"127.0.0.1",8914,0)};
    constexpr DWORD scheme=0;
#else
    Internet conn{WinHttpConnect(session.h,L"lrclib.net",INTERNET_DEFAULT_HTTPS_PORT,0)};
    constexpr DWORD scheme=WINHTTP_FLAG_SECURE;
#endif
    if(!conn||stop)return {};
    Internet req{WinHttpOpenRequest(conn.h,L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,
        scheme|WINHTTP_FLAG_ESCAPE_DISABLE|WINHTTP_FLAG_ESCAPE_DISABLE_QUERY)};
    if(!req)return {};
    DWORD options=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
    if(!WinHttpSetOption(req.h,WINHTTP_OPTION_DISABLE_FEATURE,&options,sizeof options))return {};
    constexpr wchar_t Accept[]=L"Accept: application/json\r\n";
    const auto deadline=GetTickCount64()+15000;
    if(!WinHttpSendRequest(req.h,Accept,DWORD(std::size(Accept)-1),WINHTTP_NO_REQUEST_DATA,0,0,0)||stop||!WinHttpReceiveResponse(req.h,nullptr)||stop)return {};
    Reply response;DWORD length=sizeof response.status;
    if(!WinHttpQueryHeaders(req.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&response.status,&length,WINHTTP_NO_HEADER_INDEX))return {};
    if(response.status==429||response.status==503){
        const auto delay=retryDelay(req.h,response.status);
        const auto jitter=delay?GetTickCount64()%std::min<ULONGLONG>(1+delay/4,500):0;
        blockedUntil=GetTickCount64()+delay+jitter;response.limited=response.status==429;
    }
    if(response.status!=200)return response;
    if(!lower(responseHeader(req.h,WINHTTP_QUERY_CONTENT_TYPE)).starts_with(L"application/json"))return {};
    std::string raw;std::array<char,32768> chunk;
    while(!stop&&GetTickCount64()<deadline){
        DWORD n=0;if(!WinHttpReadData(req.h,chunk.data(),DWORD(chunk.size()),&n)||n>MaxResponse-raw.size())return {};
        if(!n){
            // Bound nesting as well as bytes before parsing an untrusted response.
            constexpr auto depth=[](int level,J::parse_event_t,J&){if(level>32)throw std::out_of_range("JSON nesting");return true;};
            try{response.data=J::parse(raw,depth,false);}catch(...){return {};}
            if(response.data.is_discarded())return {};
            return response;
        }
        raw.append(chunk.data(),n);
    }
    return {};
}
wstring field(const J& j,const char* name,size_t limit=LyricsByteLimit){
    auto it=j.find(name);if(it==j.end()||!it->is_string())return {};
    const auto& s=it->get_ref<const std::string&>();return s.size()<=limit?wide(s):wstring{};
}
double seconds(const J& j){auto it=j.find("duration");return it!=j.end()&&it->is_number()?it->get<double>():0.;}
// Compare words rather than ordinal punctuation/spacing, but keep distinguishing words like "live" or "remix".
wstring key(wstring s){
    s=lower(trim(s));if(s.empty())return {};
    std::vector<WORD> type(s.size());
    if(!GetStringTypeW(CT_CTYPE1,s.c_str(),int(s.size()),type.data()))return s;
    wstring out;bool gap=false;
    for(size_t i=0;i<s.size();i++){
        auto ch=s[i];
        if(ch==L'\''||ch==0x2019)continue;
        if((type[i]&(C1_ALPHA|C1_DIGIT))||ch>=0xd800){if(gap&&!out.empty())out+=L' ';out+=ch==L'ё'?L'е':ch;gap=false;}
        else gap=true;
    }
    return out.empty()?s:out;
}
struct Identity {wstring title,artist,album;double duration;};
struct Match {const J* record=nullptr;double score=0;bool instrumental=false;wstring artist;};
Match match(const J& row,const Identity& t){
    if(!row.is_object())return {};
    auto name=field(row,"trackName",2048);if(name.empty())name=field(row,"name",2048);
    if(key(name)!=t.title)return {};
    const auto artist=key(field(row,"artistName",2048));
    if(artist.empty()||(!t.artist.empty()&&artist!=t.artist))return {};
    const auto duration=seconds(row);
    const bool timed=t.duration>0&&duration>0&&std::isfinite(duration);
    const auto diff=timed?std::abs(duration-t.duration):0.;
    if((timed&&diff>std::clamp(t.duration*.024,4.,8.))||(!timed&&t.artist.empty()))return {};
    const auto album=key(field(row,"albumName",2048));
    const auto flag=row.find("instrumental");const bool inst=flag!=row.end()&&flag->is_boolean()&&flag->get<bool>();
    const bool sync=!trim(field(row,"syncedLyrics")).empty();
    if(!inst&&!sync&&trim(field(row,"plainLyrics")).empty())return {};
    const double score=(!album.empty()&&album==t.album?6.:0.)+(timed?14.-diff:0.)+(sync?.18:0.);
    return {&row,score,inst,artist};
}
Match bestMatch(const J& list,const Identity& t){
    if(!list.is_array())return {};
    std::vector<Match> matches;
    for(const auto& row:list)if(auto m=match(row,t);m.record)matches.push_back(std::move(m));
    if(matches.empty())return {};
    auto best=std::max_element(matches.begin(),matches.end(),[](const auto& a,const auto& b){return a.score<b.score;});
    if(t.artist.empty()&&std::any_of(matches.begin(),matches.end(),[&](const auto& m){return m.artist!=best->artist&&m.score>best->score-5.;}))return {};
    return *best;
}
void emptyReply(LyricLookup& result,const Reply& r){
    if(r.limited){result.error=true;result.message=L"Лимит запросов LRCLIB. Попробуйте позже.";}
    else if(r.status==404||r.status==200)result.message=L"Текст песни не найден";
    else{result.error=true;result.message=L"Не удалось связаться с LRCLIB";if(r.status)result.message+=L" · HTTP "+std::to_wstring(r.status);}
}
}

LyricLookup findLyrics(const Track& t,bool refresh,const std::atomic<bool>& stop){
    LyricLookup result;result.audioBefore=lyricMark(t.path);
    const auto lrc=lyricSibling(t.path,L".lrc"),txt=lyricSibling(t.path,L".txt");
    const auto lrcBefore=lyricMark(lrc),txtBefore=lyricMark(txt);
    const auto writable=[&](const auto& stamp){
        return stamp&&(refresh||(!stamp->info.nFileSizeHigh&&!stamp->info.nFileSizeLow))?stamp:std::nullopt;
    };
    if(!refresh){
        result.text=parseLyrics(readLyricSidecar(lrc),true);
        if(!result.text.lines.empty()){result.source=LyricSource::Lrc;return result;}
        if(stop)return {};
        result.text=parseLyrics(readLyricSidecar(txt),false);
        if(!result.text.lines.empty()){result.source=LyricSource::Text;return result;}
        if(stop)return {};
        result.text=parseLyrics(embeddedLyrics(t.path),false);
        if(!result.text.lines.empty()){result.source=LyricSource::Embedded;return result;}
    }
    if(stop)return {};
    const auto title=trim(t.title),artist=trim(t.artist),album=trim(t.album);
    if(title.empty()||title.size()>350||artist.size()>350){result.message=L"Не хватает данных для поиска текста";return result;}
    const auto dur=std::isfinite(t.duration)&&t.duration>=1&&t.duration<=3600?t.duration:0.;
    const Identity identity{key(title),key(artist),key(album),dur};
    Reply response;Match hit;
    if(!artist.empty()){
        auto url=L"/api/get?artist_name="+queryEscape(artist)+L"&track_name="+queryEscape(title);
        if(!album.empty()&&album.size()<=350)url+=L"&album_name="+queryEscape(album);
        if(dur>0)url+=L"&duration="+std::to_wstring(int(std::lround(dur)));
        response=request(url,stop);
        if(response.status==200)hit=match(response.data,identity);
        else if(response.status!=404&&response.status!=400){emptyReply(result,response);return result;}
    }
    if(stop)return {};
    if(!hit.record){
        response=request(L"/api/search?q="+queryEscape(artist.empty()?title:(artist+L" "+title)),stop);
        if(response.status==200)hit=bestMatch(response.data,identity);
    }
    if(stop)return {};
    if(!hit.record){emptyReply(result,response);return result;}
    if(hit.instrumental){result.message=L"Инструментальный трек — без текста";return result;}
    auto synced=field(*hit.record,"syncedLyrics");
    result.text=parseLyrics(synced,true);
    auto plain=plainLyrics(parseLyrics(field(*hit.record,"plainLyrics"),true));
    if(plain.empty())plain=plainLyrics(result.text);
    if(!result.text.synced)result.text=parseLyrics(plain,false);
    if(result.text.lines.empty()){result.message=L"Текст песни не найден";return result;}
    result.source=LyricSource::Online;
    // Stage complete files on this worker; the window thread publishes only if
    // this track and this request are still current. Never stage against a new MP3.
    if(result.audioBefore&&sameLyricFile(t.path,*result.audioBefore)&&!stop){
        if(result.text.synced){
            if(synced.find(L'\0')==wstring::npos)
                result.sidecar=prepareSidecar(lrc,synced,writable(lrcBefore));
            result.embedExpected=lower(t.extension)==L"mp3";
            if(result.embedExpected&&result.sidecar&&!stop)result.id3=prepareUslt(t.path,plain,*result.audioBefore,stop);
        }else result.sidecar=prepareSidecar(txt,plain,writable(txtBefore));
    }
    if(stop)return {};
    return result;
}
