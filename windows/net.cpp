#include "net.h"
#include <winhttp.h>
#include <shlwapi.h>
#include <array>
#include <cwchar>

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_OPTION_DECOMPRESSION
#define WINHTTP_OPTION_DECOMPRESSION 118
#define WINHTTP_DECOMPRESSION_FLAG_ALL 3
#endif
namespace {
struct Url { std::wstring host,path; INTERNET_PORT port=0; bool secure=false; };
bool crack(const std::wstring& s,Url& out) {
    if(s.size()>12000||s.empty()||s.find_first_of(L"\r\n\t\\")!=s.npos||s.find(L'\0')!=s.npos)return false;
    URL_COMPONENTSW u{};u.dwStructSize=sizeof u;
    u.dwHostNameLength=u.dwUrlPathLength=u.dwExtraInfoLength=u.dwUserNameLength=u.dwPasswordLength=DWORD(-1);
    if(!WinHttpCrackUrl(s.c_str(),DWORD(s.size()),0,&u)||u.dwUserNameLength||u.dwPasswordLength||!u.dwHostNameLength)return false;
    if(u.nScheme!=INTERNET_SCHEME_HTTP&&u.nScheme!=INTERNET_SCHEME_HTTPS)return false;
    out.host=lower(std::wstring(u.lpszHostName,u.dwHostNameLength));out.port=u.nPort;out.secure=u.nScheme==INTERNET_SCHEME_HTTPS;
    out.path=u.dwUrlPathLength?std::wstring(u.lpszUrlPath,u.dwUrlPathLength):L"/";
    if(u.dwExtraInfoLength)out.path.append(u.lpszExtraInfo,u.dwExtraInfoLength);
    if(auto p=out.path.find(L'#');p!=out.path.npos)out.path.resize(p);
    return true;
}
bool allowed(const Url& u,Host kind) {
#ifdef VOLNA_FIXTURE
    if(!u.secure&&u.host==L"127.0.0.1"&&u.port==8913&&kind!=Host::Packages)return true;
#endif
    if(!u.secure||u.port!=443)return false;
    if(kind==Host::Api)return u.host==L"api.music.yandex.net";
    if(kind==Host::Packages)return u.host==L"files.pythonhosted.org"||u.host==L"www.python.org"||u.host==L"pypi.org";
    for(auto suffix:{L".yandex.net",L".yandex.ru",L".yandex.com",L".yandexcloud.net",L".yandex-music.net"})if(u.host.ends_with(suffix))return true;
    return false;
}
struct Internet {
    HINTERNET p;
    explicit Internet(HINTERNET x):p(x){}
    ~Internet(){if(p)WinHttpCloseHandle(p);}
    operator HINTERNET()const{return p;}
};
std::wstring netError(){return L"Ошибка соединения (WinHTTP "+std::to_wstring(GetLastError())+L").";}
bool redirect(DWORD code){return code==301||code==302||code==303||code==307||code==308;}
std::wstring redirectUrl(const std::wstring& url,HINTERNET h) {
    std::array<wchar_t,12288> target{},loc{};DWORD n=DWORD(loc.size()*sizeof(wchar_t));
    if(!WinHttpQueryHeaders(h,WINHTTP_QUERY_LOCATION,WINHTTP_HEADER_NAME_BY_INDEX,loc.data(),&n,WINHTTP_NO_HEADER_INDEX))return {};
    n=DWORD(target.size());
    if(FAILED(UrlCombineW(url.c_str(),loc.data(),target.data(),&n,URL_DONT_ESCAPE_EXTRA_INFO|URL_DONT_SIMPLIFY)))return {};
    return target.data();
}
}

bool allowedUrl(const std::wstring& u,Host kind){Url c;return crack(u,c)&&allowed(c,kind);}
Net::Net(const std::atomic<bool>& flag,int shortTimeoutMs):stop(flag) {
    session=WinHttpOpen(L"Yandex-Music-API",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(!session)session=WinHttpOpen(L"Yandex-Music-API",WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(session){
        if(shortTimeoutMs>0)WinHttpSetTimeouts(session,shortTimeoutMs,shortTimeoutMs,shortTimeoutMs,shortTimeoutMs);
        else WinHttpSetTimeouts(session,8000,10000,10000,16000);
    }
}
Net::~Net(){if(session)WinHttpCloseHandle(session);}
Response Net::get(const std::wstring& start,Host kind,size_t limit,const std::wstring& auth,Sink sink,bool probe) {
    Response res;
    auto fail=[&](std::wstring s){res.issue=std::move(s);return std::move(res);};
    auto url=start;
    if(!session)return fail(L"Не удалось запустить WinHTTP.");
    if(!auth.empty()&&kind!=Host::Api)return fail(L"Неверный адрес запроса авторизации.");
    for(int i=0;i<8;i++) {
        if(stop)return fail(L"Операция отменена.");
        Url u;
        if(!crack(url,u)||!allowed(u,kind))return fail(L"Сервис вернул небезопасную или некорректную ссылку.");
        Internet connection(WinHttpConnect(session,u.host.c_str(),u.port,0));
        if(!connection)return fail(netError());
        // The service signs the escaped path. Do not normalize its escapes a second time.
        Internet req(WinHttpOpenRequest(connection,L"GET",u.path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,
            (u.secure?WINHTTP_FLAG_SECURE:0)|WINHTTP_FLAG_ESCAPE_DISABLE|WINHTTP_FLAG_ESCAPE_DISABLE_QUERY));
        if(!req)return fail(netError());
        DWORD noRedirect=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if(!WinHttpSetOption(req,WINHTTP_OPTION_REDIRECT_POLICY,&noRedirect,sizeof noRedirect))return fail(netError());
        DWORD autologon=WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
        WinHttpSetOption(req,WINHTTP_OPTION_AUTOLOGON_POLICY,&autologon,sizeof autologon);
        if(!sink&&!probe&&kind!=Host::Packages){DWORD flags=WINHTTP_DECOMPRESSION_FLAG_ALL;WinHttpSetOption(req,WINHTTP_OPTION_DECOMPRESSION,&flags,sizeof flags);}
        auto hdr=auth;
        if(probe)hdr+=L"Range: bytes=0-2047\r\n";
        if(!WinHttpSendRequest(req,hdr.empty()?WINHTTP_NO_ADDITIONAL_HEADERS:hdr.c_str(),DWORD(hdr.size()),WINHTTP_NO_REQUEST_DATA,0,0,0)||!WinHttpReceiveResponse(req,nullptr))return fail(netError());
        DWORD sz=sizeof res.status;
        if(!WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&res.status,&sz,WINHTTP_NO_HEADER_INDEX))return fail(netError());
        if(redirect(res.status)&&kind!=Host::Api){url=redirectUrl(url,req);if(url.empty())return fail(L"Перенаправление сервиса не содержит адреса.");continue;}
        if(res.status!=200&&!(probe&&res.status==206))return res;
        wchar_t n[64]{};sz=sizeof(n);uint64_t expected=0;
        if(WinHttpQueryHeaders(req,WINHTTP_QUERY_CONTENT_LENGTH,WINHTTP_HEADER_NAME_BY_INDEX,n,&sz,WINHTTP_NO_HEADER_INDEX))expected=_wcstoui64(n,nullptr,10);
        if(expected>limit&&!probe)return fail(L"Ответ превышает допустимый размер.");
        if(!sink&&expected&&expected<=limit)res.bytes.reserve(size_t(expected));
        std::array<uint8_t,65536> buf;
        size_t count=0;
        for(;;) {
            if(stop)return fail(L"Операция отменена.");
            DWORD bytes=0,cap=probe?DWORD(std::min<size_t>(buf.size(),limit-count)):DWORD(buf.size());
            if(!cap)break;
            if(!WinHttpReadData(req,buf.data(),cap,&bytes))return fail(netError());
            if(!bytes)break;
            count+=bytes;
            if(count>limit)return fail(L"Ответ превышает допустимый размер.");
            if(sink){if(!sink(buf.data(),bytes,count,size_t(expected)))return fail(L"Не удалось сохранить данные или ответ не является MP3.");}
            else res.bytes.insert(res.bytes.end(),buf.data(),buf.data()+bytes);
        }
        if(!probe&&expected&&count!=expected)return fail(L"Соединение оборвалось: получены не все данные.");
        return res;
    }
    return fail(L"Слишком много перенаправлений при загрузке.");
}
std::wstring queryEscape(std::wstring_view w){
    auto s=utf8(w);static constexpr wchar_t Hex[]=L"0123456789ABCDEF";std::wstring r;
    for(unsigned char c:s)if((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~')r+=wchar_t(c);
    else {r+=L'%';r+=Hex[c>>4];r+=Hex[c&15];}return r;
}
std::wstring explainNet(const Response& r,std::wstring_view stage) {
    if(!r.issue.empty())return r.issue;
    if(r.status==401)return L"Яндекс Музыка не приняла данный токен (HTTP 401).";
    if(r.status==403)return L"Яндекс Музыка отказала в доступе (HTTP 403). Проверьте доступность трека для аккаунта.";
    if(r.status==429)return L"Слишком много запросов (HTTP 429). Попробуйте чуть позже.";
    return std::wstring(stage)+L" (HTTP "+std::to_wstring(r.status)+L").";
}
