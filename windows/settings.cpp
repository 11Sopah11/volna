#include "theme.h"
#include <knownfolders.h>
void Settings::load(){
    music=musicFolder();folder=music;
    auto p=knownFolder(FOLDERID_RoamingAppData);if(p.empty())return;
    p=join(p,L"VolnaPlayer");if(!makeDir(p))return;ini=join(p,L"settings.ini");
    auto get=[&](const wchar_t* key,const wchar_t* fallback,const wchar_t* section=L"Player"){
        std::wstring result(32768,L'\0');result.resize(GetPrivateProfileStringW(section,key,fallback,result.data(),DWORD(result.size()),ini.c_str()));return result;
    };
    auto n=[&](const wchar_t* key,int def,const wchar_t* section=L"Player"){return int(GetPrivateProfileIntW(section,key,def,ini.c_str()));};
    folder=get(L"Folder",folder.c_str());recurse=n(L"Subfolders",1)!=0;big=n(L"VinylOnWide",1)!=0;sleeve=n(L"CoverSleeve",0)!=0;coverPulse=n(L"CoverPulse",1)!=0;trackAccent=n(L"TrackAccent",0)!=0;
    normalize=n(L"NormalizeLoudness",1)!=0;transitions=std::clamp(n(L"Transitions",0),0,2);
    repeat=n(L"RepeatOne",0)!=0;shuffle=n(L"Shuffle",0)!=0;mute=n(L"Muted",0)!=0;volume=std::clamp(n(L"Volume",80),0,100);
    theme=std::clamp(n(L"Theme",n(L"DarkMode",1)?0:1),0,Custom);wave=std::clamp(n(L"WaveAccent",n(L"Accent",0)),0,6);retro=std::clamp(n(L"GruvboxAccent",0),0,6);
    customBase=std::clamp(n(L"CustomBase",0,L"Theme"),0,Presets-1);custom=colors(customBase,customBase<2?wave:retro);
    customSaved=n(L"CustomSaved",0,L"Theme")!=0||theme==Custom;
    if(customSaved)for(int i=0;i<Roles;i++)hexColor(get(colorKeys[i],L"",L"Theme"),custom[i]);
}
void Settings::save() const {
    if(ini.empty())return;
    std::wstring s=L"\ufeff[Player]\r\n";
    auto field=[&](const wchar_t* label,const std::wstring& val){s+=label;s+=L"=";s+=val;s+=L"\r\n";};
    auto n=[&](const wchar_t* key,int value){field(key,std::to_wstring(value));};
    field(L"Folder",folder);n(L"Subfolders",recurse);n(L"VinylOnWide",big);n(L"CoverSleeve",sleeve);n(L"CoverPulse",coverPulse);n(L"TrackAccent",trackAccent);n(L"RepeatOne",repeat);n(L"Shuffle",shuffle);n(L"Muted",mute);n(L"Volume",volume);
    n(L"NormalizeLoudness",normalize);n(L"Transitions",transitions);
    n(L"DarkMode",luma(palette()[Bg])<.45f);n(L"Accent",wave);n(L"Theme",theme);n(L"WaveAccent",wave);n(L"GruvboxAccent",retro);
    s+=L"\r\n[Theme]\r\n";n(L"CustomSaved",customSaved);n(L"CustomBase",customBase);if(customSaved)for(int i=0;i<Roles;i++)field(colorKeys[i],hex(custom[i]));
    auto tmp=ini+L".part";
    if(!writeBytes(tmp,s.data(),s.size()*sizeof(wchar_t))||!MoveFileExW(tmp.c_str(),ini.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))DeleteFileW(tmp.c_str());
}
