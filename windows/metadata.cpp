#include "media.h"
#include "lyrics.h"
#include <shlwapi.h>
#include <algorithm>
#include <array>
#include <cwctype>
#include <cstring>
#include <set>
#include <span>

namespace {
constexpr size_t CoverLimit=18u*1024*1024;
using Read=std::span<const uint8_t>;
uint32_t be(Read b){uint32_t n=0;for(auto c:b)n=n*256+c;return n;}
uint64_t be64(Read b){uint64_t n=0;for(auto c:b)n=n*256+c;return n;}
uint32_t le(Read b){uint32_t n=0;for(auto i=b.size();i>0;i--)n=n*256+b[i-1];return n;}
uint32_t safe(Read b){uint32_t n=0;for(auto c:b)n=n*128+(c&127);return n;}
bool starts(Read b,std::string_view text){return b.size()>=text.size()&&std::memcmp(b.data(),text.data(),text.size())==0;}
class File {
    Handle f;
public:
    uint64_t size=0;
    explicit File(const std::wstring& path):f(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)){
        LARGE_INTEGER d{};if(f&&GetFileSizeEx(f.get(),&d)&&d.QuadPart>0)size=d.QuadPart;
    }
    bool get(uint64_t offset,void* dst,size_t n){LARGE_INTEGER p{};p.QuadPart=offset;DWORD got=0;return f&&offset<=size&&n<=size-offset&&SetFilePointerEx(f.get(),p,nullptr,FILE_BEGIN)&&ReadFile(f.get(),dst,DWORD(n),&got,nullptr)&&got==n;}
    Bytes get(uint64_t offset,size_t n){if(n>CoverLimit||offset>size||n>size-offset)return {};Bytes b(n);if(n&&!get(offset,b.data(),n))b.clear();return b;}
};
std::wstring tidy(std::wstring s){auto z=s.find(L'\0');if(z!=s.npos)s.resize(z);for(auto& c:s)if(c<32)c=L' ';return trim(s);}
std::wstring latin(Read b){std::wstring s;for(auto c:b){if(!c)break;s+=wchar_t(c);}return tidy(std::move(s));}
std::wstring string(Read b){if(b.empty())return {};auto s=wide({reinterpret_cast<const char*>(b.data()),b.size()});return tidy(std::move(s));}
unsigned tagNumber(std::wstring_view value){
    unsigned n=0;for(auto c:value){if(c<L'0'||c>L'9')break;n=n*10+unsigned(c-L'0');if(n>9999)return 0;}return n;
}
std::wstring idText(Read b){
    if(b.empty())return {};
    int enc=b.front();b=b.subspan(1);
    if(enc==0)return latin(b);
    if(enc==3)return string(b);
    if(enc!=1&&enc!=2)return {};
    bool little=false;
    if(b.size()>=2){if(b[0]==255&&b[1]==254){little=true;b=b.subspan(2);}else if(b[0]==254&&b[1]==255)b=b.subspan(2);else little=enc==1;}
    std::wstring out;
    for(size_t i=0;i+1<b.size();i+=2){wchar_t c=little?wchar_t(b[i]|(b[i+1]<<8)):wchar_t((b[i]<<8)|b[i+1]);if(!c)break;out+=c;}
    return tidy(std::move(out));
}
bool picture(Read b){return starts(b,"\xFF\xD8\xFF")||starts(b,"\x89PNG\x0D\x0A\x1A\x0A")||starts(b,"GIF8")||(starts(b,"RIFF")&&b.size()>12&&starts(b.subspan(8),"WEBP"));}
void setPic(Bytes* art,Read b,bool preferred=false){if(art&&b.size()>24&&b.size()<=CoverLimit&&(art->empty()||preferred)&&picture(b))art->assign(b.begin(),b.end());}
size_t zEnd(Read b,size_t start,size_t step){for(size_t j=start;j+step<=b.size();j+=step)if(!b[j]&&(step==1||!b[j+1]))return j+step;return b.size();}
void apic(Bytes* art,Read d,bool old){
    if(!art||d.size()<8)return;
    auto at=old?4:zEnd(d,1,1);if(at>=d.size())return;
    bool front=d[at]==3;at=zEnd(d,at+1,d[0]==1||d[0]==2?2:1);setPic(art,d.subspan(at),front);
}
std::wstring decodeUslt(Read d){
    if(d.size()<6||d[0]>3)return {};
    const auto step=d[0]==1||d[0]==2?2u:1u;
    const auto at=zEnd(d,4,step);if(at>=d.size())return {};
    bool little=d[0]==1&&(d[4]!=254||d[5]!=255);
    return id3Text({reinterpret_cast<const char*>(d.data()+at),d.size()-at},d[0],little);
}
Bytes removeUnsync(Read b){Bytes o;o.reserve(b.size());for(size_t i=0;i<b.size();i++){o.push_back(b[i]);if(b[i]==255&&i+1<b.size()&&b[i+1]==0)++i;}return o;}
void id3(File& file,uint64_t pos,Track& m,Bytes* art,std::wstring* lyrics=nullptr){
    auto head=file.get(pos,10);if(head.size()!=10||!starts(head,"ID3"))return;
    uint8_t version=head[3],flags=head[5];if(version<2||version>4||((flags&64)&&version==2))return;
    size_t n=safe(Read(head).subspan(6,4));if(!n||n>CoverLimit||pos+10+n>file.size)return;
    bool globalUnsync=(flags&128)&&version<4;
    auto all=globalUnsync?removeUnsync(file.get(pos+10,n)):Bytes{};
    if(globalUnsync&&all.empty())return;
    if(globalUnsync)n=all.size();
    auto read=[&](size_t at,size_t count)->Bytes{
        if(at>n||count>n-at)return {};
        if(globalUnsync)return Bytes(all.begin()+at,all.begin()+at+count);
        return file.get(pos+10+at,count);
    };
    size_t off=0;
    if((flags&64)&&version>=3){auto ext=read(0,4);if(ext.size()!=4)return;off=version==4?safe(ext):be(ext)+4;}
    size_t hsize=version==2?6:10;
    while(off+hsize<=n){
        auto h=read(off,hsize);if(h.size()!=hsize||h[0]==0)break;
        std::string f(h.begin(),h.begin()+(version==2?3:4));
        size_t len=version==2?be(Read(h).subspan(3,3)):version==4?safe(Read(h).subspan(4,4)):be(Read(h).subspan(4,4));
        off+=hsize;if(len>n-off)break;
        bool pic=f=="APIC"||f=="PIC";
        const bool unsynced=(f=="USLT"||f=="ULT")&&lyrics&&lyrics->empty()&&len<=LyricsByteLimit;
        std::wstring* target=f=="TIT2"||f=="TT2"?&m.title:f=="TPE1"||f=="TP1"?&m.artist:f=="TALB"||f=="TAL"?&m.album:nullptr;
        unsigned* number=f=="TRCK"||f=="TRK"?&m.number:f=="TPOS"||f=="TPA"?&m.disc:nullptr;
        if(f=="TPE2"||f=="TP2")target=&m.albumArtist;
        if(f=="TLEN"&&len<=64){auto ms=idText(read(off,len));wchar_t* end=nullptr;auto v=std::wcstod(ms.c_str(),&end);if(end!=ms.c_str()&&v>0&&v<86400000.)m.duration=v/1000.;}
        if(len&&((pic&&art)||unsynced||(target&&len<=16384)||(number&&len<=64))){
            uint8_t opt=hsize==10?h[9]:0;
            if((version==3&&(opt&192))||(version==4&&(opt&12))) {off+=len;continue;}
            auto d=read(off,len);if(version==4&&((opt&2)||(flags&128)))d=removeUnsync(d);
            size_t skip=(version==4?((opt&64)?1:0)+((opt&1)?4:0):(opt&32)?1:0);
            if(skip<d.size()){
                if(pic)apic(art,Read(d).subspan(skip),version==2);
                else if(unsynced)*lyrics=decodeUslt(Read(d).subspan(skip));
                else if(number)*number=tagNumber(idText(Read(d).subspan(skip)));
                else *target=idText(Read(d).subspan(skip));
            }
        }
        off+=len;
    }
}
void flacPic(Read b,Bytes* art){
    if(!art||b.size()<32)return;
    auto type=be(b.first(4));auto mime=be(b.subspan(4,4));if(mime>b.size()-8)return;
    b=b.subspan(8+mime);if(b.size()<24)return;
    auto desc=be(b.first(4));if(desc>b.size()-24)return;
    b=b.subspan(20+desc);auto size=be(b.first(4));if(size>b.size()-4)return;
    setPic(art,b.subspan(4,size),type==3);
}
Bytes decode64(std::string_view s){
    Bytes v;if(s.size()>CoverLimit)return v;v.reserve(s.size()*3/4);unsigned bits=0,acc=0;
    for(unsigned char c:s){int n=c>='A'&&c<='Z'?c-'A':c>='a'&&c<='z'?c-'a'+26:c>='0'&&c<='9'?c-'0'+52:c=='+'?62:c=='/'?63:-1;if(c=='=')break;if(n<0)continue;acc=(acc<<6)|unsigned(n);bits+=6;if(bits>=8){bits-=8;v.push_back(uint8_t(acc>>bits));}}
    return v;
}
void comments(Read b,Track& m,Bytes* art){
    if(b.size()<8)return;
    const auto vendor=le(b.first(4));if(vendor>b.size()-8)return;
    b=b.subspan(4+vendor);size_t count=std::min(5000u,le(b.first(4)));b=b.subspan(4);
    while(count--&&b.size()>=4){
        size_t len=le(b.first(4));b=b.subspan(4);if(len>b.size())return;
        std::string_view t(reinterpret_cast<const char*>(b.data()),len);b=b.subspan(len);auto i=t.find('=');if(i==t.npos)continue;
        auto k=lower(wide(t.substr(0,i)));auto value=t.substr(i+1);
        auto w=[&]{return value.size()<=16384?tidy(wide(value)):std::wstring{};};
        if(k==L"title")m.title=w();else if(k==L"artist")m.artist=w();else if(k==L"album")m.album=w();
        else if(k==L"albumartist"||k==L"album artist")m.albumArtist=w();
        else if(k==L"tracknumber")m.number=tagNumber(w());else if(k==L"discnumber")m.disc=tagNumber(w());
        else if(art&&k==L"metadata_block_picture")flacPic(decode64(value),art);
    }
}
void flac(File& f,Track& m,Bytes* art){
    uint64_t pos=4;
    for(int i=0;i<256&&pos+4<=f.size;i++){
        auto h=f.get(pos,4);if(h.size()!=4)break;
        int code=h[0]&127;size_t len=be(Read(h).subspan(1));pos+=4;if(len>f.size-pos)break;
        if(code==0&&len>=34){auto b=f.get(pos,34);if(b.size()==34){auto x=be64(Read(b).subspan(10,8));auto sample=x>>44;if(sample)m.duration=double(x&0xfffffffffull)/sample;}}
        if(code==4&&len<=CoverLimit)comments(f.get(pos,len),m,art);
        if(code==6&&art)flacPic(f.get(pos,len),art);
        pos+=len;if(h[0]&128)break;
    }
}
void ogg(File& f,Track& m,Bytes* art){
    uint64_t off=0;Bytes packet;
    for(int i=0;i<256&&off+27<f.size;i++){
        auto h=f.get(off,27);if(!starts(h,"OggS"))return;
        auto l=f.get(off+27,h.back());if(l.size()!=h.back())return;
        off+=27+l.size();
        for(auto n:l){
            auto p=f.get(off,n);if(p.size()!=n||packet.size()+n>CoverLimit)return;
            packet.insert(packet.end(),p.begin(),p.end());off+=n;
            if(n<255){
                if(starts(packet,"OpusTags")){comments(Read(packet).subspan(8),m,art);return;}
                if(starts(packet,"\x03vorbis")){comments(Read(packet).subspan(7),m,art);return;}
                packet.clear();
            }
        }
    }
}
void mp4(File& f,uint64_t start,uint64_t end,Track& m,Bytes* art,int depth){
    if(depth>8)return;
    for(uint64_t at=start;at+8<=end;){
        auto h=f.get(at,8);if(h.size()!=8)break;
        uint64_t sz=be(Read(h).first(4)),body=at+8;
        if(sz==1){auto s=f.get(body,8);if(s.size()!=8)break;sz=be64(s);body+=8;}
        if(sz==0)sz=end-at;
        if(sz<body-at||sz>end-at)break;
        uint64_t stop=at+sz;
        std::string_view name(reinterpret_cast<const char*>(h.data()+4),4);
        if(name=="moov"||name=="udta"||name=="meta"||name=="ilst")mp4(f,body+(name=="meta"?4:0),stop,m,art,depth+1);
        if(name=="mvhd"&&stop>=body+32){
            auto b=f.get(body,32);if(b.size()==32){size_t o=b[0]==1?20:12;unsigned hz=be(Read(b).subspan(o,4));auto t=be64(Read(b).subspan(o+4,b[0]==1?8:4));if(hz&&t>0&&t/hz<100000)m.duration=double(t)/hz;}
        }
        bool cover=name=="covr";
        std::wstring* tag=name=="\xa9""nam"?&m.title:name=="\xa9""ART"?&m.artist:name=="aART"?&m.albumArtist:name=="\xa9""alb"?&m.album:nullptr;
        if((name=="trkn"||name=="disk")&&stop>=body+22){
            auto d=f.get(body,22);if(d.size()==22&&starts(Read(d).subspan(4),"data")) (name=="trkn"?m.number:m.disc)=be(Read(d).subspan(18,2));
        }
        if((tag||(cover&&art))&&stop>=body+16){
            auto d=f.get(body,16);
            if(d.size()==16&&starts(Read(d).subspan(4),"data")){
                auto n=be(Read(d).first(4));
                if(n>=16&&n<=stop-body){if(cover)setPic(art,f.get(body+16,n-16),true);else if(n<=16384&&tag->empty())*tag=string(f.get(body+16,n-16));}
            }
        }
        at=stop;
    }
}
void wav(File& f,Track& m,Bytes* art){
    uint32_t byteRate=0,ds=0;
    for(uint64_t p=12;p+8<=f.size;){
        auto h=f.get(p,8);if(h.size()!=8)break;auto len=le(Read(h).subspan(4));auto body=p+8;
        if(len>f.size-body)break;
        if(starts(h,"fmt ")&&len>=16){auto b=f.get(body,16);if(b.size()==16)byteRate=le(Read(b).subspan(8,4));}
        if(starts(h,"data"))ds=len;
        if(starts(h,"id3 ")||starts(h,"ID3 "))id3(f,body,m,art);
        if(starts(h,"LIST")&&len>=12&&len<=65536){auto b=f.get(body,len);if(starts(b,"INFO"))for(size_t t=4;t+8<=b.size();){auto h2=Read(b).subspan(t,8);auto n=le(h2.subspan(4));t+=8;if(n>b.size()-t)break;auto d=Read(b).subspan(t,n);auto s=string(d);if(s.empty())s=latin(d);if(starts(h2,"INAM")&&m.title.empty())m.title=s;else if(starts(h2,"IART")&&m.artist.empty())m.artist=s;else if(starts(h2,"IPRD")&&m.album.empty())m.album=s;t+=n+(n&1u);}}
        p=body+len+(len&1u);
    }
    if(byteRate&&ds)m.duration=double(ds)/byteRate;
}
std::wstring extension(std::wstring_view p){auto i=p.find_last_of(L'.');return i==p.npos?L"":lower(std::wstring(p.substr(i)));}
}
bool audioFile(std::wstring_view p){auto e=extension(p);for(auto s:{L".mp3",L".wav",L".flac",L".ogg",L".opus",L".m4a",L".mp4",L".aac",L".wma",L".aif",L".aiff"})if(e==s)return true;return false;}
Track trackTags(const std::wstring& path,Bytes* art){
    Track m;m.path=path;m.file=leaf(path);m.extension=extension(m.file);if(!m.extension.empty()){m.extension.erase(0,1);CharUpperBuffW(m.extension.data(),DWORD(m.extension.size()));}
    File f(path);auto h=f.get(0,12);
    if(h.size()==12){
        if(starts(h,"fLaC"))flac(f,m,art);
        else if(starts(h,"OggS"))ogg(f,m,art);
        else if(starts(h,"RIFF")&&starts(Read(h).subspan(8),"WAVE"))wav(f,m,art);
        else if(starts(Read(h).subspan(4),"ftyp"))mp4(f,0,f.size,m,art,0);
        else {
            id3(f,0,m,art);
            if(f.size>=128&&(m.title.empty()||m.artist.empty()||m.album.empty())){
                auto b=f.get(f.size-128,128);if(starts(b,"TAG")){if(m.title.empty())m.title=latin(Read(b).subspan(3,30));if(m.artist.empty())m.artist=latin(Read(b).subspan(33,30));if(m.album.empty())m.album=latin(Read(b).subspan(63,30));}
            }
        }
    }
    if(m.artist.empty()&&!m.albumArtist.empty())m.artist=m.albumArtist;
    if(m.title.empty())m.title=m.file.substr(0,m.file.find_last_of(L'.'));
    if(m.artist.empty()){auto d=m.title.find(L" - ");if(d>0&&d!=m.title.npos&&d+3<m.title.size()){m.artist=m.title.substr(0,d);m.title.erase(0,d+3);}}
    return m;
}
Bytes trackArtwork(const std::wstring& p){
    Bytes art;trackTags(p,&art);
    if(art.empty())if(auto at=p.find_last_of(L"/\\");at!=p.npos)for(auto name:{L"cover.jpg",L"cover.png",L"folder.jpg",L"front.jpg"}){
        File f(join(std::wstring_view(p).substr(0,at),name));if(f.size>24&&f.size<=CoverLimit){art=f.get(0,size_t(f.size));if(!art.empty()&&picture(art))break;art.clear();}
    }
    return art;
}
std::wstring embeddedLyrics(const std::wstring& path){
    File file(path);Track ignored;std::wstring text;id3(file,0,ignored,nullptr,&text);return text;
}
bool trackLess(const Track& a,const Track& b){auto f=StrCmpLogicalW(a.file.c_str(),b.file.c_str());return f?f<0:CompareStringOrdinal(a.path.c_str(),-1,b.path.c_str(),-1,TRUE)==CSTR_LESS_THAN;}
Tracks scanFolders(const std::wstring& selected,const std::wstring& music,bool subfolders,const std::atomic<bool>& stop){
    struct Dir{std::wstring path;bool sub;};
    std::vector<Dir> pending;
    if(!selected.empty())pending.push_back({selected,subfolders});
    if(!music.empty()&&!samePath(selected,music))pending.push_back({music,true});
    std::set<std::wstring> files,visited;Tracks out;
    while(!pending.empty()&&!stop){
        auto d=std::move(pending.back());pending.pop_back();
        auto key=lower(d.path);while(key.size()>3&&(key.back()==L'\\'||key.back()==L'/'))key.pop_back();
        if(!visited.insert(key).second)continue;
        WIN32_FIND_DATAW info{};
        HANDLE find=FindFirstFileExW(join(d.path,L"*").c_str(),FindExInfoBasic,&info,FindExSearchNameMatch,nullptr,FIND_FIRST_EX_LARGE_FETCH);
        if(find==INVALID_HANDLE_VALUE)continue;
        try{
            do {
                if(stop)break;
                std::wstring_view name=info.cFileName;if(name==L"."||name==L"..")continue;
                auto path=join(d.path,name);
                if(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY){if(d.sub&&!(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))pending.push_back({std::move(path),true});}
                else if(!(info.dwFileAttributes&FILE_ATTRIBUTE_OFFLINE)&&audioFile(name)&&files.insert(lower(path)).second)out.push_back(trackTags(path));
            } while(FindNextFileW(find,&info));
        }catch(...){FindClose(find);throw;}
        FindClose(find);
    }
    if(!stop)std::sort(out.begin(),out.end(),trackLess);
    return out;
}
