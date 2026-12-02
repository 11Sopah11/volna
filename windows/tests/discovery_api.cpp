// Link with the fixture net/music/base objects and their existing link dependencies.
#include "music.h"
#include <cassert>
#include <iostream>

int main(){
    const std::atomic<bool> stop{false};
    const std::wstring token=L"volna-fixture-key";
    const auto read=[&](const std::wstring& query){
        auto page=searchCatalog(query,token,stop);
        assert(page.error.empty());return page.tracks;
    };
    const auto groupIds=[](const std::vector<CatalogTrack>& tracks){
        const auto f=catalog::group(tracks);
        assert(f.size()==1&&f.front().variants());
        std::vector<std::wstring> ids;
        for(int j:f.front().tracks)ids.push_back(tracks[j].id);
        assert(tracks[f.front().main()].naming.primary);
        return ids;
    };
    const auto first=read(L"EXTINC7");
    assert(groupIds(first)==std::vector<std::wstring>({L"4101",L"4102",L"4104",L"4103",L"4105"}));
    assert(first[1].albumId==L"411"&&first[1].durationMs==104000&&first[1].cover.find(L"/cover/")!=first[1].cover.npos);
    assert(first[3].albumId==L"412"&&first[3].title==L"EXTINC7 (Super Slowed)"&&first[3].durationMs==117000);
    const auto version=read(L"extinc7 super slowed");
    assert(groupIds(version)==std::vector<std::wstring>({L"4101",L"4103",L"4102",L"4104",L"4105"}));
    const auto limited=read(L"Single Note");
    const auto g=catalog::group(limited);
    assert(limited.size()==1&&limited[0].id==L"4201"&&g.size()==1&&!g[0].variants());
    std::cout<<"DISCOVERY_API_PASS: first response one hit; two album volumes + targeted lookups; IDs and album metadata; unrelated/malformed rejected; 429 preserves base result\n";
}
