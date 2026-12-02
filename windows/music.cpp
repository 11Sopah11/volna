#include "music.h"
#include "net.h"
#include "json.hpp"
#include "tinyxml2.h"
#include <bcrypt.h>
#include <array>
#include <algorithm>
#include <chrono>
#include <cwchar>
#include <cstring>
#include <set>

namespace {
using J=nlohmann::json;
constexpr size_t MiB=1024u*1024u;
const J& member(const J& j,const char* key){static const J empty;if(!j.is_object())return empty;auto p=j.find(key);return p==j.end()?empty:*p;}
std::string str(const J& j){if(j.is_string())return j.get<std::string>();if(j.is_number_integer())return j.dump();return {};}
std::string str(const J& j,const char* key){return str(member(j,key));}
std::wstring val(const J& j,const char* key){auto s=wide(str(j,key));s.erase(std::remove_if(s.begin(),s.end(),[](wchar_t c){return c<32;}),s.end());return trim(s);}
bool digits(std::wstring_view s){return !s.empty()&&s.size()<24&&std::all_of(s.begin(),s.end(),[](wchar_t c){return c>=L'0'&&c<=L'9';});}
bool pathChar(unsigned char c){return (c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='-'||c=='_'||c=='.'||c=='~';}
bool truth(const J& j,const char* key){auto v=member(j,key);return v.is_boolean()?v.get<bool>():v.is_number()&&v!=0;}
std::wstring oauth(const std::wstring& token){return L"Authorization: OAuth "+token+L"\r\nX-Yandex-Music-Client: YandexMusicAndroid/24023621\r\nAccept-Language: ru\r\n";}
std::wstring linkFromXml(const Response& body,std::wstring& error){
    if(!body.ok()){error=explainNet(body,L"Не удалось получить параметры ссылки");return {};}
    tinyxml2::XMLDocument xml(true,tinyxml2::PRESERVE_WHITESPACE);
    if(xml.Parse(body.body().data(),body.body().size())!=tinyxml2::XML_SUCCESS||!xml.RootElement()){
        error=L"Сервис вернул некорректный XML для загрузки MP3.";return {};
    }
    auto get=[&](const char* n){auto* e=xml.RootElement()->FirstChildElement(n);return e&&e->GetText()?trim(wide(e->GetText())):std::wstring{};};
    auto host=get("host"),p=get("path"),stamp=get("ts"),secret=get("s");
    // This is an opaque URL segment, not a decimal Unix time. Yandex routinely returns hexadecimal values.
    if(stamp.empty()||stamp.size()>128||stamp==L"."||stamp==L".."||!std::all_of(stamp.begin(),stamp.end(),[](wchar_t c){return c<128&&pathChar(static_cast<unsigned char>(c));})){
        error=L"Сервис вернул неверное поле ts для ссылки MP3.";return {};
    }
    if(host.empty()||host.size()>260||p.empty()||p[0]!=L'/'||p.find_first_of(L" \r\n\t\\#")!=p.npos||secret.empty()){
        error=L"В ответе сервиса отсутствуют параметры MP3 (host, path или s).";return {};
    }
    auto signData="XGRlBW9FXlekgbPrRHuSiA"+utf8(std::wstring_view(p).substr(1))+utf8(secret);
    auto hash=digest(BCRYPT_MD5_ALGORITHM,signData.data(),signData.size());
    if(hash.empty()){error=L"Не удалось подготовить ссылку на MP3.";return {};}
    std::wstring prefix=L"https://";
#ifdef VOLNA_FIXTURE
    if(host==L"127.0.0.1:8913")prefix=L"http://";
#endif
    auto out=prefix+host+L"/get-mp3/"+wide(hash)+L"/"+stamp+p;
    if(host.find_first_of(L"/\\?@# ")!=host.npos||!allowedUrl(out,Host::MusicMedia)){
        error=L"Сервис вернул неподдерживаемый адрес аудиофайла.";return {};
    }
    return out;
}
bool preview(const J& f){
    const auto& v=member(f,"preview");
    if(v.is_null())return false;
    if(v.is_boolean())return v.get<bool>();
    if(v.is_number())return v!=0;
    if(v.is_string())return v!="false"&&v!="0";
    return true;
}
bool staleMedia(DWORD status){return status==401||status==403||status==404||status==410;}
std::vector<StreamLink> nativeLinks(Net& http,const CatalogTrack& track,const std::wstring& token,std::wstring& error,DWORD& status){
    const auto root=std::wstring(MusicApi)+L"/tracks/"+track.id;
    const auto headers=oauth(token);
    std::vector<StreamLink> links;
    const bool album=digits(track.albumId);
    for(int attempt=0;attempt<(album?2:1);++attempt){
        const auto endpoint=root+((album&&!attempt)?L":"+track.albumId:L"")+L"/download-info";
        const auto reply=http.get(endpoint,Host::Api,2*MiB,headers);status=reply.status;
        if(!reply.ok()){
            error=explainNet(reply,L"Не удалось получить список форматов");
            if(album&&!attempt&&(status==400||status==404))continue;
            break;
        }
        const auto response=J::parse(reply.body(),nullptr,false);
        if(response.is_discarded()){error=L"Некорректный ответ со списком форматов.";break;}
        const auto& formats=member(response,"result");
        if(formats.is_array())for(const auto& f:formats){
            if(lower(val(f,"codec"))!=L"mp3"||preview(f))continue;
            const auto kbps=catalog::bitrate(str(f,"bitrateInKbps"));
            if(!kbps)continue;
            auto address=val(f,"downloadInfoUrl");
            if(!allowedUrl(address,Host::MusicMedia))continue;
            StreamLink plan;plan.bitrate=kbps;
            if(truth(f,"direct")&&address.find(L"/get-mp3/")!=address.npos)plan.url=std::move(address);
            else plan.descriptor=std::move(address);
            links.push_back(std::move(plan));
        }
        if(std::any_of(links.begin(),links.end(),[](const auto& s){return s.bitrate==catalog::PreferredBitrate;}))break;
        error=L"Для этого трека нет доступного полного MP3.";
        // The unqualified endpoint may offer another format for the same track ID.
    }
    std::stable_sort(links.begin(),links.end(),[](const auto& a,const auto& b){return catalog::closer(a.bitrate,b.bitrate);});
    std::set<std::wstring> seen;
    std::erase_if(links,[&](const auto& s){return !seen.insert(s.url.empty()?s.descriptor:s.url).second;});
    if(links.size()>8)links.resize(8);
    return links;
}
std::wstring safeStem(std::wstring name){
    name.erase(std::remove_if(name.begin(),name.end(),[](wchar_t c){return c<32||std::wstring_view(L"\\/:*?\"<>|").find(c)!=std::wstring_view::npos;}),name.end());
    if(name.size()>159)name.resize(159);
    if(!name.empty()&&name.back()>=0xd800&&name.back()<=0xdbff)name.pop_back();
    while(!name.empty()&&(name.back()==L'.'||name.back()==L' '))name.pop_back();
    const auto base=lower(name.substr(0,name.find(L'.')));
    if(base==L"con"||base==L"prn"||base==L"aux"||base==L"nul"||((base.starts_with(L"com")||base.starts_with(L"lpt"))&&base.size()==4))name.insert(0,1,L'_');
    return name.empty()?L"Трек":name;
}
void frame(Bytes& tag,std::string_view name,const Bytes& data) {
    tag.insert(tag.end(),name.begin(),name.end());uint32_t len=uint32_t(data.size());
    for(int s:{24,16,8,0})tag.push_back(uint8_t(len>>s));
    tag.insert(tag.end(),{0,0});tag.insert(tag.end(),data.begin(),data.end());
}
void textFrame(Bytes& tag,std::string_view id,const std::wstring& value){
    if(value.empty())return;
    Bytes b{1,0xff,0xfe};for(auto c:value){b.push_back(uint8_t(c));b.push_back(uint8_t(c>>8));}b.insert(b.end(),{0,0});frame(tag,id,b);
}
Bytes tags(const CatalogTrack& p,const Bytes& jpeg){
    Bytes fs;textFrame(fs,"TIT2",p.title);textFrame(fs,"TPE1",p.artist);textFrame(fs,"TALB",p.album);
    if(!jpeg.empty()){Bytes pic{0,'i','m','a','g','e','/','j','p','e','g',0,3,0};pic.insert(pic.end(),jpeg.begin(),jpeg.end());frame(fs,"APIC",pic);}
    Bytes out{'I','D','3',3,0,0};for(int s:{21,14,7,0})out.push_back((fs.size()>>s)&127);out.insert(out.end(),fs.begin(),fs.end());return out;
}
bool mpegHeader(const uint8_t* h){return h[0]==0xff&&(h[1]&0xe0)==0xe0&&(h[1]&0x18)!=8&&(h[1]&6)==2&&(h[2]&0xf0)>0&&(h[2]&0xf0)!=0xf0&&(h[2]&12)!=12;}
class Mp3Writer {
    Handle out;
    std::wstring tmp;
    std::array<uint8_t,10> id{};
    std::array<uint8_t,4> head{};
    size_t idRead=0,headRead=0,skip=0;
public:
    size_t written=0;
    explicit Mp3Writer(const std::wstring& dir){tmp=join(dir,L".volna-"+uniqueId()+L".part");out.reset(CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));if(!out)tmp.clear();}
    ~Mp3Writer(){out.reset();if(!tmp.empty())DeleteFileW(tmp.c_str());}
    bool write(const uint8_t* p,size_t n){DWORD done=0;return out&&WriteFile(out.get(),p,DWORD(n),&done,nullptr)&&done==n;}
    bool push(const uint8_t* p,size_t n){
        if(idRead<id.size()){
            auto k=std::min(id.size()-idRead,n);std::memcpy(id.data()+idRead,p,k);idRead+=k;p+=k;n-=k;
            if(idRead<id.size())return true;
            if(std::memcmp(id.data(),"ID3",3)==0){
                for(int i=6;i<10;i++){if(id[i]&128)return false;skip=(skip<<7)+id[i];}
                if(id[3]==4&&(id[5]&16))skip+=10;
            } else if(!data(id.data(),id.size()))return false;
        }
        auto k=std::min(n,skip);skip-=k;p+=k;n-=k;return data(p,n);
    }
    std::wstring finish(const std::wstring& dir,const std::wstring& name){
        if(!out||!FlushFileBuffers(out.get()))return {};
        out.reset();
        for(int i=1;i<=99;i++){
            auto file=join(dir,name+(i==1?L"":L" ("+std::to_wstring(i)+L")")+L".mp3");
            if(MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_WRITE_THROUGH)){tmp.clear();return file;}
            auto e=GetLastError();if(e!=ERROR_ALREADY_EXISTS&&e!=ERROR_FILE_EXISTS)break;
        }return {};
    }
private:
    bool data(const uint8_t* p,size_t n){
        if(headRead<head.size()){
            auto k=std::min(head.size()-headRead,n);std::memcpy(head.data()+headRead,p,k);headRead+=k;p+=k;n-=k;
            if(headRead<head.size())return true;
            if(!mpegHeader(head.data())||!write(head.data(),head.size()))return false;
            written=head.size();
        }
        if(n&&!write(p,n))return false;
        written+=n;return true;
    }
};
std::wstring materialize(Net& http,const StreamLink& plan,std::wstring& error,DWORD& status){
    status=0;
    if(!plan.url.empty()&&allowedUrl(plan.url,Host::MusicMedia))return plan.url;
    if(plan.descriptor.empty()){error=L"Нет корректного адреса MP3.";return {};}
    auto data=http.get(plan.descriptor,Host::MusicMedia,256*1024);status=data.status;
    return linkFromXml(data,error);
}
}

bool validMusicToken(const std::wstring& t){return !t.empty()&&t.size()<=1024&&std::all_of(t.begin(),t.end(),[](wchar_t c){return c>=33&&c<127;});}

namespace {
constexpr size_t SearchLimit=20, SupplementLimit=12, ReleaseLimit=2;
constexpr unsigned ExtraRequests=8;

bool readTrack(const J& item,CatalogTrack& t,const J* parent=nullptr){
    t.id=val(item,"id");
    t.naming=catalog::splitTitle(val(item,"title"),val(item,"version"),lower);
    if(!digits(t.id)||t.naming.base.empty())return false;
    t.title=t.naming.display;
    const auto& artists=member(item,"artists");
    if(artists.is_array()&&artists.size()<=40){
        std::vector<std::wstring> names,ids;
        bool complete=true;
        for(const auto& a:artists){
            auto name=catalog::compact(val(a,"name")),id=val(a,"id");
            if(digits(id))ids.push_back(std::move(id));else complete=false;
            if(name.empty())continue;
            if(!t.artist.empty()){t.artist+=L", ";t.artistQuery+=L' ';}
            t.artist+=name;t.artistQuery+=name;names.push_back(lower(std::move(name)));
        }
        t.artistNames=catalog::roster(std::move(names));
        if(complete)t.artistIds=catalog::roster(std::move(ids));
    }
    if(t.artist.empty())t.artist=L"Неизвестный исполнитель";
    t.cover=val(item,"coverUri");
    const auto rememberRelease=[&](const J& album){
        auto id=val(album,"id");
        if(digits(id)&&t.releaseIds.size()<4&&std::find(t.releaseIds.begin(),t.releaseIds.end(),id)==t.releaseIds.end())t.releaseIds.push_back(id);
        if(!t.albumId.empty()||!digits(id))return;
        t.albumId=std::move(id);t.album=val(album,"title");
        if(t.cover.empty())t.cover=val(album,"coverUri");
    };
    const auto& albums=member(item,"albums");
    // Album volumes may omit the nested album. The verified parent is the exact
    // release from which we obtained this track, and supplies the missing fields.
    if(parent)rememberRelease(*parent);
    if(albums.is_array())for(size_t i=0;i<std::min<size_t>(albums.size(),16);i++)rememberRelease(albums[i]);
    if(parent&&t.cover.empty())t.cover=val(*parent,"coverUri");
    auto ms=val(item,"durationMs");
    if(digits(ms)&&ms.size()<=9)t.durationMs=uint32_t(std::wcstoul(ms.c_str(),nullptr,10));
    return true;
}

std::wstring trackSearchUrl(std::wstring_view term){
    return std::wstring(MusicApi)+L"/search?text="+queryEscape(term)+L"&type=track&page=0";
}
const J& trackHits(const J& doc){return member(member(member(doc,"result"),"tracks"),"results");}

void discoverVersions(std::vector<CatalogTrack>& tracks,std::wstring_view query,const std::wstring& headers,const std::atomic<bool>& stop){
    int index=catalog::discoverySeed(tracks,query,lower);
    if(index<0||stop)return;
    const CatalogTrack anchor=tracks[index]; // appending hits below can reallocate the vector
    const auto maxTracks=tracks.size()+SupplementLimit;
    auto identities=anchor.artistIds;
    std::set<std::wstring> seen,queries;
    std::vector<std::wstring> releases=anchor.releaseIds;
    const auto inFamily=[&](const CatalogTrack& t){
        return catalog::related(anchor,t)&&(identities.empty()||t.artistIds.empty()||identities==t.artistIds);
    };
    for(const auto& t:tracks){
        seen.insert(t.id);
        if(!inFamily(t))continue;
        if(identities.empty())identities=t.artistIds;
        for(const auto& a:t.releaseIds)if(releases.size()<4&&std::find(releases.begin(),releases.end(),a)==releases.end())releases.push_back(a);
    }
    const auto hasOriginal=[&]{return std::any_of(tracks.begin(),tracks.end(),[&](const auto& t){return t.naming.primary&&inFamily(t);});};
    const auto accept=[&](const J& item,const J* parent){
        if(stop||tracks.size()>=maxTracks)return;
        CatalogTrack t;
        if(!readTrack(item,t,parent)||seen.contains(t.id)||!inFamily(t))return;
        // Do not insert a second standalone original merely because an album/lookup
        // offers an identical unqualified title with a different ID.
        if(t.naming.primary&&hasOriginal())return;
        seen.insert(t.id);
        if(identities.empty())identities=t.artistIds;
        tracks.push_back(std::move(t));
    };
    using Clock=std::chrono::steady_clock;
    const auto deadline=Clock::now()+std::chrono::seconds(7);
    Net http(stop,2200);
    unsigned sent=0;bool halted=false;
    const auto allowed=[&]{return !stop&&!halted&&tracks.size()<maxTracks&&sent<ExtraRequests&&Clock::now()<deadline;};
    const auto load=[&](const std::wstring& url)->J{
        if(!allowed())return {};
        ++sent;
        const auto r=http.get(url,Host::Api,3*MiB,headers);
        if(r.status==401||r.status==429||r.status==451||(!r.status&&!r.issue.empty()))halted=true;
        return r.ok()?J::parse(r.body(),nullptr,false):J{};
    };
    for(size_t i=0;i<std::min(ReleaseLimit,releases.size())&&allowed();i++){
        const auto doc=load(std::wstring(MusicApi)+L"/albums/"+releases[i]+L"/with-tracks");
        const auto& album=member(doc,"result");
        const auto& volumes=member(album,"volumes");
        if(!volumes.is_array()||val(album,"id")!=releases[i])continue;
        size_t visited=0;
        for(const auto& disc:volumes){
            if(stop||visited>=400||tracks.size()>=maxTracks)break;
            if(!disc.is_array())continue;
            for(const auto& item:disc){
                if(stop||visited++>=400||tracks.size()>=maxTracks)break;
                accept(item,&album);
            }
        }
    }
    if(!allowed())return;
    queries.insert(lower(catalog::compact(query)));
    const auto lookup=[&](std::wstring q){
        q=catalog::compact(q);
        if(!allowed()||q.empty()||q.size()>340||!queries.insert(lower(q)).second)return;
        auto doc=load(trackSearchUrl(q));
        const auto& hits=trackHits(doc);
        if(hits.is_array())for(size_t i=0;i<std::min<size_t>(hits.size(),80)&&!stop&&tracks.size()<maxTracks;i++)accept(hits[i],nullptr);
    };
    const std::array<std::wstring_view,5> labels={L"Slowed",L"Super Slowed",L"Ultra Slowed",L"Sped Up",L"Hardstyle"};
    const auto hasLabel=[&](std::wstring_view label){
        const auto folded=lower(std::wstring(label));
        return std::any_of(tracks.begin(),tracks.end(),[&](const auto& t){return inFamily(t)&&lower(t.naming.version)==folded;});
    };
    if(hasOriginal()&&std::all_of(labels.begin(),labels.end(),hasLabel))return;
    if(!anchor.artistQuery.empty())lookup(anchor.naming.base+L" "+catalog::creditQuery(anchor.artistQuery));
    if(!hasOriginal())lookup(anchor.naming.base);
    // Search is relevance-based, not a family index. Try each missing common label
    // explicitly: the service sometimes returns only one version for the bare title.
    for(const auto label:labels)if(allowed()&&!hasLabel(label))lookup(anchor.naming.base+L" "+std::wstring(label));
}
}

CatalogPage searchCatalog(const std::wstring& query,const std::wstring& token,const std::atomic<bool>& stop){
    if(query.empty())return {{},L"Введите исполнителя или название трека."};
    if(!validMusicToken(token))return {{},L"Введите OAuth-токен Яндекс Музыки без пробелов."};
    Net http(stop);
    const auto headers=oauth(token);
    const auto reply=http.get(trackSearchUrl(query),Host::Api,4*MiB,headers);
    if(!reply.ok())return {{},explainNet(reply,L"Не удалось выполнить поиск")};
    const auto doc=J::parse(reply.body(),nullptr,false);
    if(doc.is_discarded()||!member(doc,"result").is_object())return {{},L"Яндекс Музыка вернула некорректный ответ поиска."};
    CatalogPage page;
    std::set<std::wstring> seen;
    const auto& results=trackHits(doc);
    if(results.is_array())for(const auto& item:results){
        if(stop||page.tracks.size()>=SearchLimit)break;
        CatalogTrack t;
        if(readTrack(item,t)&&seen.insert(t.id).second)page.tracks.push_back(std::move(t));
    }
    // Optional metadata requests must not discard the original successful search.
    try{discoverVersions(page.tracks,query,headers,stop);}catch(const std::exception&){}
    return page;
}
std::wstring coverAddress(const std::wstring& uri,std::wstring_view size){
    if(uri.empty())return {};
    auto u=uri;
    for(size_t n=u.find(L"%%");n!=u.npos;n=u.find(L"%%",n+size.size()))u.replace(n,2,size);
    if(u.starts_with(L"//"))u=L"https:"+u;
    else if(!u.starts_with(L"https://")&&!u.starts_with(L"http://"))u=L"https://"+u;
    return allowedUrl(u,Host::MusicMedia)?u:L"";
}
Downloaded downloadSong(const CatalogTrack& p,const std::wstring& folder,const std::wstring& token,const Progress& notify,const std::atomic<bool>& stop){
    Downloaded out;
    auto fail=[&](std::wstring error){out.error=std::move(error);return std::move(out);};
    if(!digits(p.id))return fail(L"У этого трека нет корректного ID.");
    if(!validMusicToken(token))return fail(L"Введите OAuth-токен Яндекс Музыки без пробелов.");
    auto dir=folder.empty()?musicFolder():folder;
    if(dir.empty()||!makeDir(dir))return fail(L"Папка медиатеки недоступна.");
    Net http(stop);std::wstring error;DWORD status=0;
    notify(L"Проверяю доступные форматы MP3…",.05f);
    auto links=nativeLinks(http,p,token,error,status);
    if(links.empty()&&!stop&&status!=401&&status!=403&&status!=429&&musicLibraryReady()){
        notify(L"Получаю ссылку через библиотеку yandex-music…",.08f);
        links=resolveWithLibrary(p,token,stop);
    }
    if(stop)return fail(L"Загрузка отменена.");
    if(links.empty())return fail(error.empty()?L"Для этого трека нет доступного полного MP3.":error);
    Bytes image;
    if(auto u=coverAddress(p.cover,L"1000x1000");!u.empty()&&!stop){
        notify(L"Скачиваю обложку…",.15f);
        auto r=http.get(u,Host::MusicMedia,12*MiB);if(r.ok())image=jpegCover1000(r.bytes);
    }
    if(!p.cover.empty()&&image.empty())out.warning=L"Обложка недоступна";
    const auto id3=tags(p,image);
    for(const auto& link:links){
        const auto quality=mp3Quality(link.bitrate);
        for(int attempt=0;attempt<2;++attempt){
            if(stop)return fail(L"Загрузка отменена.");
            notify(L"Получаю ссылку · "+quality,.24f);
            DWORD linkStatus=0;
            auto url=materialize(http,link,error,linkStatus);
            if(url.empty()){
                if(staleMedia(linkStatus)||linkStatus==200)break;
                return fail(error);
            }
            Mp3Writer file(dir);
            if(!file.write(id3.data(),id3.size()))return fail(L"Нет доступа на запись в папку медиатеки.");
            ULONGLONG last=0;
            auto result=http.get(url,Host::MusicMedia,160*MiB,{},[&](const uint8_t* buf,size_t n,size_t done,size_t total){
                if(!file.push(buf,n))return false;
                const auto now=GetTickCount64();if(now-last>=90||(total&&done==total)){
                    const float f=total?std::clamp(float(done)/total,0.f,1.f):0.f;
                    wchar_t detail[32];if(total)std::swprintf(detail,std::size(detail),L"%d%%",int(f*100));else std::swprintf(detail,std::size(detail),L"%.1f МБ",double(done)/MiB);
                    notify(quality+L" · "+detail,.27f+.68f*f);last=now;
                }return true;
            });
            if(!result.ok()){
                if(stop)return fail(L"Загрузка отменена.");
                if(staleMedia(result.status)&&result.issue.empty()){
                    error=L"Выбранная ссылка на MP3 больше недоступна.";
                    if(attempt==0&&!link.descriptor.empty())continue;
                    break;
                }
                return fail(explainNet(result,L"Не удалось скачать аудиофайл"));
            }
            if(file.written<512){error=L"Сервис не прислал полный аудиофайл.";break;}
            if(stop)return fail(L"Загрузка отменена.");
            notify(L"Сохраняю · "+quality,.98f);
            out.file=file.finish(dir,safeStem(p.artist+L" - "+p.title));
            if(out.file.empty())return fail(L"Не удалось сохранить MP3 в папку медиатеки.");
            out.bitrate=link.bitrate;
            return out;
        }
    }
    return fail(error.empty()?L"Для этого трека нет доступного полного MP3.":error);
}
