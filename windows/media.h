#pragma once
#include "base.h"
#include <array>
#include <memory>
#include <optional>
#include "loudness.h"
struct Track {
    std::wstring path,file,title,artist,album,extension;
    double duration=0.;
    std::wstring albumArtist;
    unsigned disc=0,number=0;
};
bool audioFile(std::wstring_view name);
Track trackTags(const std::wstring& path,Bytes* art=nullptr);
Bytes trackArtwork(const std::wstring& path);
std::wstring embeddedLyrics(const std::wstring& path);
using Tracks=std::vector<Track>;
Tracks scanFolders(const std::wstring& selected,const std::wstring& music,bool subfolders,const std::atomic<bool>& stop);
bool trackLess(const Track& a,const Track& b);
class Audio {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    Audio();~Audio();
    bool load(const std::wstring& path,bool start,uint64_t id=1,float level=1.f);
    bool preload(uint64_t from,uint64_t id,const std::wstring& path,unsigned fadeMs,float level);
    bool cancelPreload(bool force=false,bool wait=false);
    uint64_t trackId()const;
    bool preloadFailed(uint64_t id)const;
    void settle();
    void level(uint64_t id,float gain);
    static std::optional<loudness::Report> measure(const std::wstring& path,const std::atomic<bool>& stop);
    void unload();
    bool loaded()const;
    bool playing()const;
    bool ended()const;
    bool toggle();
    void pause();
    void looping(bool loop);
    void gain(float gain);
    double duration()const;
    double position()const;
    double heardPosition()const;
    void seek(double sec);
    static constexpr int MaxBars=32;
    void spectrum(int n,float* amp,float* peaks,float dt);
    void beatDetection(bool enabled);
    bool takeBeat();
};
