#include "lyrics.h"
#include <algorithm>
#include <limits>

namespace {
constexpr size_t MaxLines=1600;
constexpr size_t MaxLineChars=1024;
constexpr int MaxTime=60*60*24*1000;

bool number(std::wstring_view s,int& n){
    if(s.empty()||s.size()>8)return false;
    n=0;
    for(auto c:s){if(c<L'0'||c>L'9')return false;n=n*10+int(c-L'0');}
    return true;
}
int lrcTime(std::wstring_view v){
    auto colon=v.find(L':');if(colon==v.npos)return -1;
    int m=0,s=0,f=0;if(!number(v.substr(0,colon),m)||m>1440)return -1;
    v.remove_prefix(colon+1);
    auto sep=v.find_first_of(L".:");
    if(!number(v.substr(0,sep),s)||s>=60)return -1;
    if(sep!=v.npos){
        auto n=v.substr(sep+1);
        if(n.size()>3||!number(n,f))return -1;
        for(size_t k=n.size();k<3;k++)f*=10;
    }
    int ms=(m*60+s)*1000+f;return ms<=MaxTime?ms:-1;
}
void cleanChars(std::wstring& out,wchar_t ch){
    if(ch==L'\t'){out+=L' ';return;}
    if(ch==0||ch==0xfeff||(ch<32&&ch!=L'\n'&&ch!=L'\r'))return;
    out+=ch;
}
std::wstring words(std::wstring_view s,bool enhanced){
    std::wstring out;out.reserve(std::min(s.size(),MaxLineChars));
    for(size_t i=0;i<s.size()&&out.size()<MaxLineChars;i++){
        if(enhanced&&s[i]==L'<'){
            auto end=s.find(L'>',i+1);
            if(end!=s.npos&&end-i<=18&&lrcTime(s.substr(i+1,end-i-1))>=0){i=end;continue;}
        }
        if(enhanced&&s[i]==L'['&&s.substr(i,7)==L"[pause]"){i+=6;continue;}
        cleanChars(out,s[i]);
    }
    if(!out.empty()&&out.back()>=0xd800&&out.back()<=0xdbff)out.pop_back();
    return trim(out);
}
bool offsetTag(std::wstring_view s,int& offset){
    if(!s.starts_with(L"offset:"))return false;
    auto v=trim(s.substr(7));bool negative=!v.empty()&&v.front()==L'-';
    if(!v.empty()&&(v.front()==L'-'||v.front()==L'+'))v.erase(0,1);
    int n;if(number(v,n))offset=std::clamp(negative?-n:n,-MaxTime,MaxTime);
    return true;
}
bool metaTag(std::wstring_view s){
    for(auto prefix:{L"ar:",L"al:",L"ti:",L"au:",L"by:",L"length:",L"re:",L"ve:",L"la:",L"artist:",L"title:",L"tool:"})if(s.starts_with(prefix))return true;
    return false;
}
void givePlain(std::vector<LyricLine>& rows,std::wstring text){
    if(rows.size()<MaxLines&&(!text.empty()||(!rows.empty()&&!rows.back().text.empty())))rows.push_back({-1,std::move(text)});
}
}

LyricText parseLyrics(std::wstring_view raw,bool lrc){
    if(raw.size()>LyricsCharLimit)return {};
    if(!raw.empty()&&raw.front()==0xfeff)raw.remove_prefix(1);
    std::vector<LyricLine> timed,plain;int offset=0;
    while(!raw.empty()&&plain.size()<MaxLines&&timed.size()<MaxLines){
        auto end=raw.find_first_of(L"\n\r");auto line=raw.substr(0,end);
        if(end==raw.npos)raw={};else{
            auto skip=end+1;if(raw[end]==L'\r'&&skip<raw.size()&&raw[skip]==L'\n')++skip;raw.remove_prefix(skip);
        }
        auto row=trim(line);std::wstring_view content=row;
        std::array<int,32> times{};size_t count=0;bool metadata=false;
        if(lrc)while(content.starts_with(L"[")&&count<times.size()){
            auto close=content.find(L']');if(close==content.npos||close>80)break;
            auto tag=content.substr(1,close-1);int at=lrcTime(tag);
            if(at<0){
                auto flat=lower(std::wstring(tag));
                if(!offsetTag(flat,offset)&&!metaTag(flat))break;
                metadata=true;
            }else times[count++]=at;
            content.remove_prefix(close+1);
            while(content.starts_with(L" ")||content.starts_with(L"\t"))content.remove_prefix(1);
        }
        auto text=words(content,lrc);
        if(count){for(size_t i=0;i<count&&timed.size()<MaxLines;i++)timed.push_back({times[i],text});}
        else if(!metadata||!text.empty())givePlain(plain,std::move(text));
    }
    if(std::any_of(timed.begin(),timed.end(),[](const LyricLine& l){return !l.text.empty();})){
        for(auto& row:timed)row.ms=std::clamp(row.ms+offset,0,MaxTime);
        std::stable_sort(timed.begin(),timed.end(),[](const auto& a,const auto& b){return a.ms<b.ms;});
        std::vector<LyricLine> normalized;
        for(auto& line:timed){
            if(!normalized.empty()&&normalized.back().ms==line.ms){
                auto& previous=normalized.back().text;
                if(!line.text.empty()&&line.text!=previous){if(!previous.empty())previous+=L'\n';if(previous.size()+line.text.size()<=MaxLineChars)previous+=line.text;}
            }else normalized.push_back(std::move(line));
        }
        return {std::move(normalized),true};
    }
    while(!plain.empty()&&plain.back().text.empty())plain.pop_back();
    return {std::move(plain),false};
}
std::wstring plainLyrics(const LyricText& doc){
    std::wstring out;bool blank=false;
    for(const auto& row:doc.lines){
        if(row.text.empty()){blank=!out.empty();continue;}
        if(out.size()+row.text.size()+2>LyricsCharLimit)break;
        if(!out.empty())out+=blank?L"\n\n":L"\n";
        out+=row.text;blank=false;
    }
    return out;
}
int currentLyric(const LyricText& doc,int ms){
    if(!doc.synced)return -1;
    return int(std::upper_bound(doc.lines.begin(),doc.lines.end(),ms,[](int a,const LyricLine& b){return a<b.ms;})-doc.lines.begin())-1;
}
std::wstring id3Text(std::string_view bytes,unsigned encoding,bool inheritedLittle){
    if(bytes.empty()||bytes.size()>LyricsByteLimit)return {};
    if(encoding==3){
        auto at=bytes.find('\0');return wide(bytes.substr(0,at));
    }
    std::wstring text;text.reserve(bytes.size()/(encoding==0?1:2));
    if(encoding==0){for(unsigned char c:bytes){if(!c)break;text+=wchar_t(c);}return text;}
    if(encoding!=1&&encoding!=2)return {};
    bool little=encoding==1&&inheritedLittle;
    if(bytes.starts_with("\xff\xfe")){little=true;bytes.remove_prefix(2);}else if(bytes.starts_with("\xfe\xff")){little=false;bytes.remove_prefix(2);}
    for(size_t i=0;i+1<bytes.size();i+=2){
        auto a=static_cast<unsigned char>(bytes[i]),b=static_cast<unsigned char>(bytes[i+1]);
        wchar_t c=static_cast<wchar_t>(little?a|(b<<8):(a<<8)|b);if(!c)break;text+=c;
    }
    return text;
}
