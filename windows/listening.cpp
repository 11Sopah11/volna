#include "listening.h"
#include "media.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace {
using Json=nlohmann::json;
constexpr uint64_t Limit=4ull*1024*1024,MaxPosition=864000000ull;
bool usable(std::wstring_view p){return !p.empty()&&p.size()<=32760&&p.find(L'\0')==p.npos&&audioFile(p);}
auto locate(auto& list,std::wstring_view path){return std::find_if(list.begin(),list.end(),[&](const auto& p){return samePath(p,path);});}
std::wstring getPath(const Json& j){if(!j.is_string())return {};const auto& s=j.get_ref<const std::string&>();if(s.size()>120000)return {};auto p=wide(s);return usable(p)?p:std::wstring{};}
void readPaths(const Json& j,std::vector<std::wstring>& v,size_t limit){
    if(!j.is_array())return;
    std::unordered_set<std::wstring> seen;
    for(const auto& item:j){if(v.size()>=limit)break;auto p=getPath(item);if(!p.empty()&&seen.insert(lower(p)).second)v.push_back(std::move(p));}
}
Json writePaths(const std::vector<std::wstring>& v){auto j=Json::array();for(const auto& p:v){auto u=utf8(p);if(!u.empty())j.push_back(std::move(u));}return j;}
}
std::optional<FileStamp> audioStamp(const std::wstring& path){
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&a)||a.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_OFFLINE))return {};
    return FileStamp{(uint64_t(a.nFileSizeHigh)<<32)|a.nFileSizeLow,(uint64_t(a.ftLastWriteTime.dwHighDateTime)<<32)|a.ftLastWriteTime.dwLowDateTime};
}
void Listening::load(const std::wstring& ini){
    auto at=ini.find_last_of(L"/\\");if(at==ini.npos)return;
    file=ini.substr(0,at+1)+L"playback.json";
    try{
        Handle in(CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
        LARGE_INTEGER len{};if(!in||!GetFileSizeEx(in.get(),&len)||len.QuadPart<2||uint64_t(len.QuadPart)>Limit)return;
        std::string raw(size_t(len.QuadPart),'\0');DWORD got=0;
        if(!ReadFile(in.get(),raw.data(),DWORD(raw.size()),&got,nullptr)||got!=raw.size())return;
        const auto j=Json::parse(raw,nullptr,false);if(!j.is_object()||j.value("schema",0)!=1)return;
        if(j.contains("track"))track=getPath(j["track"]);
        if(j.contains("ms")&&j["ms"].is_number_unsigned())ms=std::min(MaxPosition,j["ms"].get<uint64_t>());
        if(j.contains("arranged")&&j["arranged"].is_boolean())arranged=j["arranged"].get<bool>();
        if(j.contains("sequence"))readPaths(j["sequence"],sequence,SequenceLimit);
        if(j.contains("queue"))readPaths(j["queue"],queue,QueueLimit);
        if(j.contains("favorites"))readPaths(j["favorites"],favorites,FavoritesLimit);
        if(j.contains("recent"))readPaths(j["recent"],history,HistoryLimit);
        if(j.contains("levels")&&j["levels"].is_array())for(const auto& entry:j["levels"]){
            if(levels.size()==CacheLimit)break;
            if(!entry.is_array()||entry.size()!=5||!entry[1].is_number_unsigned()||!entry[2].is_number_unsigned()||!entry[3].is_number()||!entry[4].is_number())continue;
            auto p=getPath(entry[0]);const auto gain=entry[3].get<float>(),lufs=entry[4].get<float>();
            if(!p.empty()&&std::isfinite(gain)&&std::isfinite(lufs)&&gain>0&&gain<=4)levels.push_back({std::move(p),{entry[1].get<uint64_t>(),entry[2].get<uint64_t>()},gain,lufs});
        }
    }catch(...){ /* Unreadable state never prevents the player from opening. */ }
}
bool Listening::save()const{
    if(file.empty())return false;
    std::wstring part;
    try{
        auto a=Json::array();for(const auto& entry:levels){auto p=utf8(entry.path);if(!p.empty())a.push_back(Json::array({std::move(p),entry.stamp.size,entry.stamp.write,entry.gain,entry.lufs}));}
        auto j=Json{{"schema",1},{"track",utf8(track)},{"ms",ms},{"queue",writePaths(queue)},{"sequence",writePaths(sequence)},{"arranged",arranged},{"favorites",writePaths(favorites)},{"recent",writePaths(history)},{"levels",std::move(a)}};
        auto raw=j.dump();if(raw.size()>Limit)return false;
        auto id=uniqueId();if(id.empty())return false;part=file+L"."+id+L".part";
        Handle out(CreateFileW(part.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        DWORD done=0;bool ok=out&&WriteFile(out.get(),raw.data(),DWORD(raw.size()),&done,nullptr)&&done==raw.size()&&FlushFileBuffers(out.get());
        out.reset();if(ok&&MoveFileExW(part.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
    }catch(...){ }
    if(!part.empty())DeleteFileW(part.c_str());
    return false;
}
std::vector<std::wstring> Listening::paths()const{
    std::vector<std::wstring> result;if(!track.empty())result.push_back(track);
    result.insert(result.end(),queue.begin(),queue.end());result.insert(result.end(),sequence.begin(),sequence.end());result.insert(result.end(),favorites.begin(),favorites.end());result.insert(result.end(),history.begin(),history.end());
    return result;
}
bool Listening::favorite(std::wstring_view path)const{return locate(favorites,path)!=favorites.end();}
bool Listening::toggleFavorite(const std::wstring& path){
    auto i=locate(favorites,path);if(i!=favorites.end()){favorites.erase(i);return false;}
    if(!usable(path)||favorites.size()>=FavoritesLimit)return false;
    favorites.insert(favorites.begin(),path);return true;
}
bool Listening::enqueue(const std::wstring& path){if(!usable(path)||queue.size()>=QueueLimit||locate(queue,path)!=queue.end())return false;queue.push_back(path);return true;}
bool Listening::removeQueue(std::wstring_view path){auto i=locate(queue,path);if(i==queue.end())return false;queue.erase(i);return true;}
bool Listening::moveQueue(std::wstring_view path,int delta){auto i=locate(queue,path);if(i==queue.end())return false;const auto n=i-queue.begin(),to=n+delta;if(to<0||to>=static_cast<std::ptrdiff_t>(queue.size()))return false;std::iter_swap(i,queue.begin()+to);return true;}
void Listening::heard(const std::wstring& path){
    if(!usable(path))return;
    auto i=locate(history,path);if(i==history.begin()&&i!=history.end())return;
    if(i!=history.end())history.erase(i);
    history.insert(history.begin(),path);if(history.size()>HistoryLimit)history.resize(HistoryLimit);
}
std::optional<float> Listening::level(const std::wstring& path)const{
    auto i=std::find_if(levels.begin(),levels.end(),[&](const LoudEntry& e){return samePath(e.path,path);});
    if(i==levels.end())return {};
    const auto now=audioStamp(path);return now&&*now==i->stamp?std::optional<float>(i->gain):std::nullopt;
}
void Listening::remember(LoudEntry entry){
    std::erase_if(levels,[&](const LoudEntry& e){return samePath(e.path,entry.path);});
    levels.insert(levels.begin(),std::move(entry));if(levels.size()>CacheLimit)levels.resize(CacheLimit);
}
