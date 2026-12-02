#include "lyrics.h"
#include <algorithm>
#include <array>
#include <span>
#include <cstring>

namespace {
using Read=std::span<const uint8_t>;
constexpr uint64_t MaxMp3=512ull*1024*1024;
constexpr size_t MaxTags=18u*1024*1024;
constexpr std::wstring_view Description=L"Volna / LRCLIB";
constexpr DWORD AllSharing=FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE;

bool regular(DWORD a){return a!=INVALID_FILE_ATTRIBUTES&&!(a&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE));}
bool markOf(HANDLE f,LyricMark& m){return GetFileInformationByHandle(f,&m.info)&&regular(m.info.dwFileAttributes);}
bool identical(const LyricMark& a,const LyricMark& b){
    const auto& x=a.info;const auto& y=b.info;
    return x.dwVolumeSerialNumber==y.dwVolumeSerialNumber&&x.nFileIndexHigh==y.nFileIndexHigh&&x.nFileIndexLow==y.nFileIndexLow&&
        x.nFileSizeHigh==y.nFileSizeHigh&&x.nFileSizeLow==y.nFileSizeLow&&x.nNumberOfLinks==y.nNumberOfLinks&&
        x.dwFileAttributes==y.dwFileAttributes&&CompareFileTime(&x.ftLastWriteTime,&y.ftLastWriteTime)==0&&
        CompareFileTime(&x.ftCreationTime,&y.ftCreationTime)==0;
}
uint64_t total(const LyricMark& m){return (uint64_t(m.info.nFileSizeHigh)<<32)|m.info.nFileSizeLow;}
bool readExact(HANDLE f,void* p,DWORD n){DWORD done=0;return ReadFile(f,p,n,&done,nullptr)&&done==n;}
bool writeExact(HANDLE f,const void* p,DWORD n){DWORD done=0;return WriteFile(f,p,n,&done,nullptr)&&done==n;}
std::wstring temporary(const std::wstring& final){
    auto sep=final.find_last_of(L"\\/");auto id=uniqueId();if(id.empty())return {};
    return (sep==final.npos?L"":final.substr(0,sep+1))+L".volna-lyrics-"+id+L".part";
}
Handle stagingFor(LyricWrite& plan){
    auto path=temporary(plan.path);if(path.empty())return Handle{};
    Handle file(CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(file)plan.staging=std::move(path);
    return file;
}
unsigned sizeField(Read bytes,bool sync){
    unsigned n=0;
    for(uint8_t b:bytes){if(sync&&(b&128))return 0xffffffffu;n=(n<<(sync?7:8))|b;}
    return n;
}
void pushSize(Bytes& to,size_t n,unsigned digits,bool sync){
    const unsigned width=sync?7:8,mask=sync?127:255;
    for(unsigned i=digits;i>0;i--)to.push_back(uint8_t((n>>((i-1)*width))&mask));
}
void utf16(Bytes& into,std::wstring_view s){
    into.insert(into.end(),{0xff,0xfe});
    for(auto c:s){into.push_back(uint8_t(c));into.push_back(uint8_t(c>>8));}
    into.insert(into.end(),{0,0});
}
bool nameGood(Read bytes){return std::all_of(bytes.begin(),bytes.end(),[](uint8_t x){return (x>='A'&&x<='Z')||(x>='0'&&x<='9');});}
bool allZero(Read bytes){return std::all_of(bytes.begin(),bytes.end(),[](uint8_t c){return c==0;});}
bool ownUslt(Read payload){
    const size_t end=6+Description.size()*2;
    if(payload.size()<end+2||payload[0]!=1||payload[1]!='u'||payload[2]!='n'||payload[3]!='d'||payload[4]!=255||payload[5]!=254)return false;
    for(size_t i=0;i<Description.size();i++)if(payload[6+i*2]!=Description[i]||payload[7+i*2]!=0)return false;
    return payload[end]==0&&payload[end+1]==0;
}
bool frameCopy(Read old,unsigned version,Bytes& out){
    const bool oldName=version==2;
    const size_t nameLength=oldName?3:4,headLength=oldName?6:10;
    while(!old.empty()){
        if(old[0]==0)return allZero(old);
        if(old.size()<headLength||!nameGood(old.first(nameLength)))return false;
        const auto size=sizeField(old.subspan(nameLength,oldName?3:4),version==4);
        if(size>old.size()-headLength)return false;
        const auto name=std::string_view(reinterpret_cast<const char*>(old.data()),nameLength);
        const bool owned=name==(oldName?"ULT":"USLT")&&(oldName||(!old[8]&&!old[9]))&&ownUslt(old.subspan(headLength,size));
        if(!owned)out.insert(out.end(),old.begin(),old.begin()+headLength+size);
        old=old.subspan(headLength+size);
    }
    return true;
}
}

std::optional<LyricMark> lyricMark(const std::wstring& path){
    Handle f(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,AllSharing,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
    LyricMark mark;
    if(!f||!markOf(f.get(),mark))return {};
    return mark;
}
bool sameLyricFile(const std::wstring& path,const LyricMark& mark){
    auto now=lyricMark(path);return now&&identical(*now,mark);
}
std::wstring lyricSibling(const std::wstring& path,std::wstring_view suffix){
    auto dot=path.find_last_of(L'.'),sep=path.find_last_of(L"\\/");
    return path.substr(0,dot!=path.npos&&(sep==path.npos||sep<dot)?dot:path.size())+std::wstring(suffix);
}
LyricWrite::~LyricWrite(){if(!staging.empty())DeleteFileW(staging.c_str());}
LyricCommit LyricWrite::install(){
    if(staging.empty())return LyricCommit::Failed;
    if(before&&!sameLyricFile(path,*before))return LyricCommit::Changed;
    DWORD flags=MOVEFILE_WRITE_THROUGH|(before?MOVEFILE_REPLACE_EXISTING:0);
    if(MoveFileExW(staging.c_str(),path.c_str(),flags)){staging.clear();return LyricCommit::Done;}
    const auto e=GetLastError();
    if(e==ERROR_SHARING_VIOLATION||e==ERROR_LOCK_VIOLATION||e==ERROR_ACCESS_DENIED||e==ERROR_USER_MAPPED_FILE)return LyricCommit::Busy;
    if(e==ERROR_FILE_EXISTS||e==ERROR_ALREADY_EXISTS)return LyricCommit::Changed;
    return LyricCommit::Failed;
}
std::unique_ptr<LyricWrite> prepareSidecar(const std::wstring& path,std::wstring_view text,const std::optional<LyricMark>& before){
    auto body=utf8(text);if(body.empty()||body.size()>LyricsByteLimit-3)return {};
    auto edit=std::make_unique<LyricWrite>();edit->path=path;edit->before=before;
    Handle f=stagingFor(*edit);if(!f)return {};
    const uint8_t bom[3]{0xef,0xbb,0xbf};
    if(!writeExact(f.get(),bom,3)||!writeExact(f.get(),body.data(),DWORD(body.size()))||!FlushFileBuffers(f.get()))return {};
    return edit;
}
std::wstring readLyricSidecar(const std::wstring& path){
    Handle f(CreateFileW(path.c_str(),GENERIC_READ,AllSharing,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
    LARGE_INTEGER size{};
    if(!f||!GetFileSizeEx(f.get(),&size)||size.QuadPart<=0||size.QuadPart>static_cast<LONGLONG>(LyricsByteLimit))return {};
    std::string bytes(size_t(size.QuadPart),'\0');if(!readExact(f.get(),bytes.data(),DWORD(bytes.size())))return {};
    std::string_view text=bytes;
    if(text.starts_with("\xff\xfe")||text.starts_with("\xfe\xff"))return id3Text(text,1);
    if(text.starts_with("\xef\xbb\xbf")){text.remove_prefix(3);return wide(text);}
    // UTF-16 without a BOM when an editor saved ASCII timestamps as alternating zero bytes.
    unsigned evenZero=0,oddZero=0;
    for(size_t i=0;i<std::min<size_t>(text.size(),256);i++)if(text[i]=='\0')++(i%2?oddZero:evenZero);
    if(oddZero>=4&&oddZero>4*evenZero)return id3Text(text,1,true);
    if(evenZero>=4&&evenZero>4*oddZero)return id3Text(text,2);
    auto unicode=wide(text);if(!unicode.empty())return unicode;
    const int n=MultiByteToWideChar(1251,0,text.data(),int(text.size()),nullptr,0);
    if(n<=0||n>int(LyricsCharLimit))return {};
    unicode.resize(n);MultiByteToWideChar(1251,0,text.data(),int(text.size()),unicode.data(),n);return unicode;
}
std::unique_ptr<LyricWrite> prepareUslt(const std::wstring& path,std::wstring_view text,const LyricMark& expected,const std::atomic<bool>& stop){
    if(stop||text.empty()||text.size()>LyricsCharLimit||!lower(leaf(path)).ends_with(L".mp3"))return {};
    Handle in(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
    LyricMark mark;
    if(!in||!markOf(in.get(),mark)||!identical(mark,expected)||total(mark)<16||total(mark)>MaxMp3||
       mark.info.dwFileAttributes&FILE_ATTRIBUTE_READONLY||mark.info.nNumberOfLinks!=1)return {};
    Bytes header(10),old,frames;
    if(!readExact(in.get(),header.data(),10))return {};
    unsigned version=3;
    uint64_t readFrom=0;
    if(std::memcmp(header.data(),"ID3",3)==0){
        version=header[3];
        // Extended / globally unsynchronized tags are deliberately left untouched (CRC or offsets may be present).
        if(version<2||version>4||header[4]==255||header[5]!=0)return {};
        auto n=sizeField(Read(header).subspan(6),true);
        if(n>MaxTags||10ull+n+4>total(mark))return {};
        old.resize(n);if(n&&!readExact(in.get(),old.data(),n))return {};
        if(!frameCopy(old,version,frames))return {};
        readFrom=10ull+n;
    }else header={'I','D','3',3,0,0,0,0,0,0};
    LARGE_INTEGER seek{};seek.QuadPart=static_cast<LONGLONG>(readFrom);
    if(!SetFilePointerEx(in.get(),seek,nullptr,FILE_BEGIN))return {};
    std::array<uint8_t,4> mpeg{};
    if(!readExact(in.get(),mpeg.data(),4)||mpeg[0]!=255||(mpeg[1]&0xe0)!=0xe0||(mpeg[1]&0x06)!=0x02||
       (mpeg[1]&0x18)==0x08||(mpeg[2]&0xf0)==0xf0||(mpeg[2]&0x0c)==0x0c)return {};
    if(!SetFilePointerEx(in.get(),seek,nullptr,FILE_BEGIN))return {};
    Bytes tag{1,'u','n','d'};utf16(tag,Description);utf16(tag,text);
    if(version==2)frames.insert(frames.end(),{'U','L','T'});else frames.insert(frames.end(),{'U','S','L','T'});
    pushSize(frames,tag.size(),version==2?3:4,version==4);
    if(version!=2)frames.insert(frames.end(),{0,0});
    frames.insert(frames.end(),tag.begin(),tag.end());
    if(frames.size()+256>MaxTags||stop)return {};
    frames.resize(frames.size()+256,0);
    header.resize(6);pushSize(header,frames.size(),4,true);
    auto edit=std::make_unique<LyricWrite>();edit->path=path;edit->before=mark;
    auto out=stagingFor(*edit);if(!out||!writeExact(out.get(),header.data(),10)||!writeExact(out.get(),frames.data(),DWORD(frames.size())))return {};
    std::array<uint8_t,65536> buffer;
    for(uint64_t left=total(mark)-readFrom;left;){
        if(stop)return {};
        DWORD n=DWORD(std::min<uint64_t>(left,buffer.size()));
        if(!readExact(in.get(),buffer.data(),n)||!writeExact(out.get(),buffer.data(),n))return {};
        left-=n;
    }
    SetFileTime(out.get(),&mark.info.ftCreationTime,nullptr,nullptr);
    if(!FlushFileBuffers(out.get()))return {};
    return edit;
}
