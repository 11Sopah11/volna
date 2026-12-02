#include "../catalog_model.h"
#include <cassert>
#include <iostream>

namespace {
std::wstring lower(std::wstring s){
    for(auto& c:s){
        if((c>=L'A'&&c<=L'Z')||(c>=L'А'&&c<=L'Я'))c+=32;
        else if(c==L'Ё')c=L'ё';
    }
    return s;
}
struct Track {
    int id;
    catalog::Title naming;
    std::wstring artistNames,artistIds,artistQuery;
};
Track item(int id,std::wstring_view title,std::wstring_view version={},std::wstring names=L"ntlx\x1ftrax",std::wstring ids=L"15\x1f" L"21"){
    return {id,catalog::splitTitle(title,version,lower),std::move(names),std::move(ids),L"NTLX Trax"};
}
}
int main(){
    using namespace catalog;
    for(auto bad:{"","-1","0","7","641","no"," 192","192kbps","320.0","9999999999999999999999"})assert(!bitrate(bad));
    for(unsigned n:{8u,128u,192u,256u,320u,384u})assert(bitrate(std::to_string(n))==n);
    std::vector<unsigned> formats={96,192,256,320,128,224};
    std::stable_sort(formats.begin(),formats.end(),closer);
    assert((formats==std::vector<unsigned>{320,256,224,192,128,96}));
    assert(closer(256,192)&&closer(384,256)&&!closer(0,320)&&!closer(320,320));
    const auto song=[](auto s,auto v){return splitTitle(s,v,lower);};
    auto p=song(L" MONTAGEM\u00a0POLYCHROME HARDSTYLE (Super Slowed) ",L"Super Slowed");
    assert(p.display==L"MONTAGEM POLYCHROME HARDSTYLE (Super Slowed)"&&p.version==L"HARDSTYLE · Super Slowed"&&p.base==L"MONTAGEM POLYCHROME");
    assert(song(L"MONTAGEM POLYCHROME (An Edit)",L"").version==L"An Edit");
    assert(song(L"MONTAGEM POLYCHROME (feat. somebody)",L"").version.empty());
    assert(song(L"HARDSTYLE",L"").base==L"HARDSTYLE");
    p=song(L"ДОЖДЬ",L"Версия для концерта");
    assert(p.display==L"ДОЖДЬ (Версия для концерта)"&&p.key==L"дождь"&&!p.primary);
    p=song(L"Дождь — ЗАМЕДЛЕННАЯ ВЕРСИЯ",L"");
    assert(p.base==L"Дождь"&&p.version==L"ЗАМЕДЛЕННАЯ ВЕРСИЯ");
    assert(song(L"One title — Original Mix",L"").primary);
    assert(roster({L"trax",L"ntlx",L"trax"})==roster({L"ntlx",L"trax"}));
    const std::vector<Track> f={
        item(11,L"MONTAGEM POLYCHROME HARDSTYLE"),
        item(21,L"Montagem Polychrome",L"",L"ntlx\x1ftrax",L"33"),
        item(10,L"MONTAGEM POLYCHROME"),
        item(12,L"montagem polychrome (Slowed)"),
        item(13,L"MONTAGEM  POLYCHROME",L"Super Slowed"),
        item(31,L"Same plain title"),item(32,L"Same plain title"),
        item(41,L"Unclear",L"",L"",L""),item(42,L"Unclear",L"Slowed",L"",L"")
    };
    const auto groups=group(f);
    assert(groups.size()==6);
    assert((groups[0].tracks==std::vector<int>{2,0,3,4}));
    assert(f[groups[0].main()].id==10);
    assert(!groups[1].variants()&&f[groups[1].main()].id==21);
    assert(f[groups[2].main()].id==31&&f[groups[3].main()].id==32);
    const auto closed=rows(groups,-1), open=rows(groups,0);
    assert(closed.size()==6&&closed[0].header()&&!closed[1].header());
    assert(open.size()==10&&open[0].header()&&open[0].top==0);
    assert(open[1].variant&&f[open[1].track].id==10&&open[1].top==TrackHeight+Gap);
    assert(open[2].variant&&f[open[2].track].id==11);
    assert(open[4].variant&&f[open[4].track].id==13);
    assert(!open[5].variant&&f[open[5].track].id==21&&open[5].top==open[4].bottom()+Gap);
    auto ext=item(71,L"EXTINC7",L"",L"pomoc\x1fzurvyy",L"300\x1f" L"400");ext.artistQuery=L"Zurvyy pomoc";
    auto slow=item(72,L"EXTINC7 (Slowed)",L"",ext.artistNames,ext.artistIds);
    auto super=item(73,L"EXTINC7",L"Super Slowed",L"pomoc\x1fzurvyy new name",ext.artistIds);
    auto different=item(74,L"EXTINC7 (Slowed)",L"",ext.artistNames,L"309\x1f" L"409");
    assert(related(ext,slow)&&related(ext,super)&&!related(ext,different));
    assert(discoverySeed(std::vector<Track>{ext},L"EXTINC7",lower)==0);
    assert(discoverySeed(std::vector<Track>{ext},L"Zurvyy, pomoc EXTINC7",lower)==0);
    assert(discoverySeed(std::vector<Track>{ext},L"EXTINC7 pomoc",lower)==0);
    assert(discoverySeed(std::vector<Track>{ext,super},L"EXTINC7 (Super Slowed)",lower)==1);
    assert(discoverySeed(std::vector<Track>{slow},L"extinc7 slowed",lower)==0);
    assert(discoverySeed(std::vector<Track>{ext},L"Zurvyy",lower)<0);
    assert(discoverySeed(std::vector<Track>{ext},L"EXTINC",lower)<0);
    assert(group(std::vector<Track>{super,slow,ext,different})[0].tracks==std::vector<int>({2,0,1}));
    std::cout<<"CATALOG_MODEL_PASS: bitrates, version parsing, artist IDs, original first, visible rows and EXTINC7 discovery seed\n";
}
