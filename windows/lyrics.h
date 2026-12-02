#pragma once
#include "media.h"
#include <optional>

inline constexpr size_t LyricsByteLimit=512*1024;
inline constexpr size_t LyricsCharLimit=128*1024;
struct LyricLine {int ms=-1;std::wstring text;};
struct LyricText {std::vector<LyricLine> lines;bool synced=false;};
LyricText parseLyrics(std::wstring_view raw,bool lrc);
std::wstring plainLyrics(const LyricText& doc);
int currentLyric(const LyricText& doc,int ms);
std::wstring id3Text(std::string_view bytes,unsigned encoding,bool inheritedLittle=false);

enum class LyricSource { None,Lrc,Text,Embedded,Online };
struct LyricMark {BY_HANDLE_FILE_INFORMATION info{};};
std::optional<LyricMark> lyricMark(const std::wstring& path);
bool sameLyricFile(const std::wstring& path,const LyricMark& mark);
std::wstring lyricSibling(const std::wstring& path,std::wstring_view suffix);

enum class LyricCommit { Done,Busy,Changed,Failed };
struct LyricWrite {
    std::wstring path,staging;
    std::optional<LyricMark> before;
    ~LyricWrite();
    LyricCommit install();
};
std::unique_ptr<LyricWrite> prepareSidecar(const std::wstring& path,std::wstring_view text,const std::optional<LyricMark>& before);
std::unique_ptr<LyricWrite> prepareUslt(const std::wstring& mp3,std::wstring_view text,const LyricMark& before,const std::atomic<bool>& stop);
std::wstring readLyricSidecar(const std::wstring& path);

struct LyricLookup {
    LyricText text;
    LyricSource source=LyricSource::None;
    std::wstring message;
    bool error=false,embedExpected=false;
    std::optional<LyricMark> audioBefore;
    std::unique_ptr<LyricWrite> sidecar,id3;
};
LyricLookup findLyrics(const Track& track,bool refresh,const std::atomic<bool>& stop);
