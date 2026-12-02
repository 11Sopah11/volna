#pragma once
#include "base.h"
#include <optional>

struct FileStamp {uint64_t size=0,write=0;bool operator==(const FileStamp&)const=default;};
std::optional<FileStamp> audioStamp(const std::wstring& path);
struct LoudEntry {std::wstring path;FileStamp stamp;float gain=1,lufs=0;};
struct Listening {
    static constexpr size_t QueueLimit=400,SequenceLimit=3000,FavoritesLimit=2000,HistoryLimit=240,CacheLimit=650;
    std::wstring file,track;
    uint64_t ms=0;
    bool arranged=false;
    std::vector<std::wstring> queue,sequence,favorites,history;
    std::vector<LoudEntry> levels;
    void load(const std::wstring& ini);
    bool save()const;
    std::vector<std::wstring> paths()const;
    bool favorite(std::wstring_view path)const;
    bool toggleFavorite(const std::wstring& path);
    bool enqueue(const std::wstring& path);
    bool removeQueue(std::wstring_view path);
    bool moveQueue(std::wstring_view path,int delta);
    void heard(const std::wstring& path);
    std::optional<float> level(const std::wstring& path)const;
    void remember(LoudEntry entry);
};
