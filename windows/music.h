#pragma once
#include "base.h"
#include "catalog_model.h"

struct CatalogTrack {
    std::wstring id,albumId,title,artist,album,cover;
    uint32_t durationMs=0;
    catalog::Title naming;
    std::wstring artistNames,artistIds,artistQuery;
    std::vector<std::wstring> releaseIds;
};
struct CatalogPage {
    std::vector<CatalogTrack> tracks;
    std::wstring error;
};
struct StreamLink {
    std::wstring descriptor,url;
    unsigned bitrate=0;
    explicit operator bool()const{return bitrate&&(!descriptor.empty()||!url.empty());}
};
struct Downloaded {
    std::wstring file,warning,error;
    unsigned bitrate=0;
    bool ok()const{return !file.empty();}
};

inline std::wstring mp3Quality(unsigned bitrate){return L"MP3 · "+std::to_wstring(bitrate)+L" кбит/с";}

bool validMusicToken(const std::wstring& token);
CatalogPage searchCatalog(const std::wstring& query,const std::wstring& token,const std::atomic<bool>& cancel);
std::wstring coverAddress(const std::wstring& cover,std::wstring_view size);
Downloaded downloadSong(const CatalogTrack& track,const std::wstring& folder,const std::wstring& token,const Progress& notify,const std::atomic<bool>& cancel);
bool musicLibraryReady();
std::wstring installMusicLibrary(const Progress& notify,const std::atomic<bool>& cancel);
std::vector<StreamLink> resolveWithLibrary(const CatalogTrack& track,const std::wstring& token,const std::atomic<bool>& cancel);
