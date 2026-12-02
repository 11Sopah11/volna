#pragma once
#include "base.h"

#ifdef VOLNA_FIXTURE
inline constexpr wchar_t MusicApi[]=L"http://127.0.0.1:8913";
#else
inline constexpr wchar_t MusicApi[]=L"https://api.music.yandex.net";
#endif

enum class Host { Api, MusicMedia, Packages };
struct Response {
    DWORD status=0;
    std::wstring issue;
    Bytes bytes;
    bool ok()const{return status==200&&issue.empty();}
    std::string_view body()const{return {bytes.empty()?"":reinterpret_cast<const char*>(bytes.data()),bytes.size()};}
};
using Sink=std::function<bool(const uint8_t*,size_t,size_t,size_t)>;
class Net {
    void* session=nullptr;
    const std::atomic<bool>& stop;
public:
    explicit Net(const std::atomic<bool>& stop,int shortTimeoutMs=0);
    ~Net();
    Net(const Net&)=delete;Net& operator=(const Net&)=delete;
    Response get(const std::wstring& url,Host host,size_t limit,const std::wstring& auth={},Sink sink={},bool probe=false);
};
bool allowedUrl(const std::wstring& u,Host host);
std::wstring queryEscape(std::wstring_view text);
std::wstring explainNet(const Response& r,std::wstring_view stage);
