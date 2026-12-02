#pragma once
#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace catalog {
inline constexpr unsigned PreferredBitrate=320;
inline unsigned bitrate(std::string_view text){
    if(text.empty())return 0;
    unsigned n=0;
    const auto r=std::from_chars(text.data(),text.data()+text.size(),n);
    return r.ec==std::errc{}&&r.ptr==text.data()+text.size()&&n>=8&&n<=640?n:0;
}
inline bool closer(unsigned a,unsigned b){
    const auto distance=[](unsigned n){return n>PreferredBitrate?n-PreferredBitrate:PreferredBitrate-n;};
    if(!a)return false;
    if(!b)return true;
    const auto da=distance(a),db=distance(b);
    return da<db||(da==db&&a>b);
}
inline bool space(wchar_t c){return c==L' '||c==L'\t'||c==L'\r'||c==L'\n'||c==0xa0||(c>=0x2000&&c<=0x200a)||c==0x202f;}
inline std::wstring compact(std::wstring_view s){
    std::wstring out;bool blank=false;
    for(auto c:s){
        if(space(c)){blank=!out.empty();continue;}
        if(blank)out+=L' ';
        out+=c;blank=false;
    }
    return out;
}
inline std::wstring roster(std::vector<std::wstring> names){
    std::sort(names.begin(),names.end());names.erase(std::unique(names.begin(),names.end()),names.end());
    std::wstring out;
    for(const auto& n:names)if(!n.empty()){
        if(!out.empty())out+=L'\x1f';
        out+=n;
    }
    return out;
}
inline bool speedVersion(std::wstring_view s){
    for(auto known:{L"slowed",L"slowed down",L"super slowed",L"ultra slowed",L"extra slowed",L"mega slowed",L"extreme slowed",L"slow version",
        L"slowed + reverb",L"slowed & reverb",L"slowed and reverb",L"slowed+reverb",L"slowed&reverb",L"slowed reverb",
        L"sped up",L"sped-up",L"speed up",L"speed-up",L"super sped up",L"speed up version",L"nightcore",L"hardstyle",L"hard style",
        L"замедленная версия",L"ускоренная версия",L"суперзамедленная версия",L"замедленная",L"ускоренная",L"хардстайл"})if(s==known)return true;
    return false;
}
inline bool originalVersion(std::wstring_view s){return s==L"original"||s==L"original mix"||s==L"original version"||s==L"оригинал"||s==L"оригинальная версия";}
inline bool markedVersion(std::wstring_view s){
    if(speedVersion(s)||originalVersion(s))return true;
    for(auto known:{L"remix",L"edit",L"radio edit",L"extended",L"extended mix",L"extended version",L"instrumental",L"acapella",L"a cappella",
        L"acoustic",L"acoustic version",L"live",L"live version",L"clean",L"explicit",L"demo",L"remaster",L"remastered",
        L"ремикс",L"инструментал",L"акустика",L"акустическая версия",L"лайв",L"ремастер",L"радиоверсия"})if(s==known)return true;
    return s.size()<=54&&(s.ends_with(L" remix")||s.ends_with(L" edit")||s.ends_with(L" mix")||s.ends_with(L" ремикс")||
        s.ends_with(L" remaster")||s.starts_with(L"remastered ")||s.starts_with(L"live at "));
}
struct Title {
    std::wstring display,base,key,version;
    bool primary=true;
};

template<class Casefold> Title splitTitle(std::wstring_view title,std::wstring_view version,Casefold fold){
    Title p;p.display=p.base=compact(title);
    const auto label=compact(version),explicitKey=fold(label);
    std::vector<std::wstring> labels;
    for(int i=0;i<4&&!p.base.empty();++i){
        size_t cut=p.base.npos;
        std::wstring found;
        const auto accept=[&](size_t from,std::wstring_view suffix,bool marked){
            if(from==0||suffix.empty()||from==p.base.npos)return false;
            auto s=compact(suffix);const auto key=fold(s);
            if(key.empty()||(!(key==explicitKey)&&!(marked?markedVersion(key):speedVersion(key))))return false;
            if(compact(std::wstring_view(p.base).substr(0,from)).empty())return false;
            cut=from;found=std::move(s);return true;
        };
        auto s=std::wstring_view(p.base);
        // Brackets and separated suffixes can name styles as well as speed variants.
        if(s.back()==L')'||s.back()==L']'){
            const auto mark=s.find_last_of(s.back()==L')'?L'(':L'[');
            if(mark!=s.npos)accept(mark,s.substr(mark+1,s.size()-mark-2),true);
        }
        if(cut==s.npos){
            for(auto sep:{std::wstring_view(L" - "),std::wstring_view(L" – "),std::wstring_view(L" — "),std::wstring_view(L" · ")}){
                const auto at=s.rfind(sep);
                if(at!=s.npos&&at>=1)accept(at,s.substr(at+sep.size()),true);
                if(cut!=s.npos)break;
            }
        }
        // A bare HARDSTYLE or SUPER SLOWED suffix is common in the catalog.
        // Do not strip arbitrary words, years, or parenthesized artist credits.
        if(cut==s.npos){
            for(size_t at=s.find(L' ');at!=s.npos;at=s.find(L' ',at+1)){
                if(s.size()-at>76)continue;
                if(accept(at,s.substr(at+1),false))break;
            }
        }
        if(cut==s.npos)break;
        labels.push_back(std::move(found));p.base=compact(s.substr(0,cut));
    }
    if(!label.empty()&&std::none_of(labels.begin(),labels.end(),[&](const auto& v){return fold(v)==explicitKey;})){
        p.display+=L" ("+label+L")";labels.insert(labels.begin(),label);
    }
    for(auto it=labels.rbegin();it!=labels.rend();++it){
        if(!p.version.empty())p.version+=L" · ";
        p.version+=*it;
    }
    p.key=fold(p.base);
    p.primary=p.version.empty()||originalVersion(fold(p.version));
    return p;
}

// Identity sets are authoritative when both are present, independent of credit order
// or renamed display names. Otherwise require the full normalized roster, not one artist.
template<class Track> bool related(const Track& a,const Track& b){
    if(a.naming.key.empty()||a.naming.key!=b.naming.key)return false;
    if(!a.artistIds.empty()&&!b.artistIds.empty())return a.artistIds==b.artistIds;
    return !a.artistNames.empty()&&a.artistNames==b.artistNames;
}
inline std::wstring creditQuery(std::wstring_view s){
    std::wstring result(s);std::replace(result.begin(),result.end(),L',',L' ');return compact(result);
}
template<class Track,class Casefold> int discoverySeed(const std::vector<Track>& tracks,std::wstring_view query,Casefold fold){
    const auto term=fold(compact(query));
    const auto base=splitTitle(term,L"",fold).key;
    const auto combined=creditQuery(term);
    int fallback=-1;
    for(int i=0;i<int(tracks.size());i++){
        const auto& t=tracks[i];
        if(t.naming.key.empty()||(t.artistNames.empty()&&t.artistIds.empty()))continue;
        if(term==fold(t.naming.display))return i;
        if(fallback!=-1)continue;
        if(base==t.naming.key){fallback=i;continue;}
        auto hasTitle=[&](const std::wstring& remainder){
            return remainder==fold(t.naming.display)||splitTitle(remainder,L"",fold).key==t.naming.key;
        };
        auto hasCredit=[&](const std::wstring& credit){
            if(credit.empty())return false;
            return (combined.starts_with(credit+L" ")&&hasTitle(combined.substr(credit.size()+1)))||
                   (combined.ends_with(L" "+credit)&&hasTitle(combined.substr(0,combined.size()-credit.size()-1)));
        };
        if(hasCredit(fold(creditQuery(t.artistQuery)))){fallback=i;continue;}
        size_t start=0;
        while(start<t.artistNames.size()){
            const auto sep=t.artistNames.find(L'\x1f',start);
            if(hasCredit(creditQuery(std::wstring_view(t.artistNames).substr(start,sep==t.artistNames.npos?sep:sep-start)))){fallback=i;break;}
            if(sep==t.artistNames.npos)break;
            start=sep+1;
        }
    }
    return fallback;
}

struct Group {
    std::vector<int> tracks;
    bool variants()const{return tracks.size()>1;}
    int main()const{return tracks.front();}
};
// Never group solely by title. Unmarked duplicate titles still remain separate
// results; a bucket must contain a marked version and compatible artist credits.
template<class Track> std::vector<Group> group(const std::vector<Track>& tracks){
    std::vector<Group> groups;
    std::vector<bool> used(tracks.size());
    for(int i=0;i<int(tracks.size());++i){
        if(used[i])continue;
        const auto& a=tracks[i];Group g{{i}};
        auto ids=a.artistIds;
        bool marked=!a.naming.version.empty();
        if(!a.naming.key.empty()&&(!a.artistNames.empty()||!a.artistIds.empty()))for(int j=i+1;j<int(tracks.size());++j){
            const auto& b=tracks[j];
            if(used[j]||!related(a,b))continue;
            if(!ids.empty()&&!b.artistIds.empty()&&ids!=b.artistIds)continue;
            if(ids.empty())ids=b.artistIds;
            marked=marked||!b.naming.version.empty();g.tracks.push_back(j);
        }
        if(!marked)g.tracks.resize(1);
        for(int j:g.tracks)used[j]=true;
        if(g.variants()){
            const auto original=std::find_if(g.tracks.begin(),g.tracks.end(),[&](int j){return tracks[j].naming.primary;});
            if(original!=g.tracks.end())std::rotate(g.tracks.begin(),original,original+1);
        }
        groups.push_back(std::move(g));
    }
    return groups;
}
inline constexpr float TrackHeight=110,VariantHeight=84,Gap=6;
struct Row {
    int group=0,track=-1;
    bool variant=false;
    float top=0,height=0;
    bool header()const{return track<0;}
    float bottom()const{return top+height;}
};
inline std::vector<Row> rows(const std::vector<Group>& groups,int expanded){
    std::vector<Row> out;float y=0;
    for(int i=0;i<int(groups.size());++i){
        const auto& g=groups[i];
        out.push_back({i,g.variants()?-1:g.main(),false,y,TrackHeight});y+=TrackHeight+Gap;
        if(g.variants()&&i==expanded)for(int t:g.tracks){
            out.push_back({i,t,true,y,VariantHeight});y+=VariantHeight+Gap;
        }
    }
    return out;
}
}
