#pragma once
#include "base.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cwchar>
using Color=uint32_t;
enum Role{Bg,PanelColor,Card,Ink,Secondary,Accent,Vinyl,Roles};
using Colors=std::array<Color,Roles>;
inline constexpr std::array<std::wstring_view,Roles> labels{L"Фон",L"Панели",L"Карточки",L"Текст",L"Подписи",L"Акцент",L"Пластинка"};
inline constexpr const wchar_t* colorKeys[]{L"Background",L"Panels",L"Cards",L"Text",L"SecondaryText",L"Accent",L"Vinyl"};
struct Preset{const wchar_t* title;Colors c;bool light;};
// Gruvbox color scheme by morhetz (MIT), https://github.com/morhetz/gruvbox.
inline constexpr Preset themes[]{
    {L"Волна Тёмная",{0x101217,0x171a22,0x1c202c,0xebeffa,0xa4adbf,0x747dff,0x0d1016},false},
    {L"Волна Светлая",{0xf2f4fa,0xe8ecf6,0xffffff,0x20263b,0x505d79,0x515fcf,0x222638},true},
    {L"Gruvbox Dark",{0x282828,0x32302f,0x3c3836,0xebdbb2,0xbdae93,0xfabd2f,0x1d2021},false},
    {L"Gruvbox Hard",{0x1d2021,0x282828,0x3c3836,0xfbf1c7,0xbdae93,0xfabd2f,0x181a1b},false},
    {L"Gruvbox Soft",{0x32302f,0x3c3836,0x504945,0xebdbb2,0xd5c4a1,0xfabd2f,0x282828},false},
    {L"Gruvbox Light",{0xfbf1c7,0xf2e5bc,0xebdbb2,0x3c3836,0x665c54,0xb57614,0x32302f},true}
};
inline constexpr int Presets=int(std::size(themes)),Custom=Presets;
inline constexpr Color waves[2][7]{{0x747dff,0x29cc9a,0xffb548,0xff6383,0x68bfff,0xb194fa,0xff9668},{0x515fcf,0x137854,0xab5800,0xbb3052,0x0b699a,0x7646ba,0xb7471b}};
inline constexpr Color gruv[2][7]{{0xfabd2f,0xfb4934,0xb8bb26,0x83a598,0xd3869b,0x8ec07c,0xfe8019},{0xb57614,0x9d0006,0x79740e,0x076678,0x8f3f71,0x427b58,0xaf3a03}};
inline Color swatch(int i,int a){bool light=themes[i].light;unsigned n=unsigned(a)<=6?unsigned(a):0;return i<2?waves[light][n]:gruv[light][n];}
inline Colors colors(int i,int a){auto p=themes[i].c;p[Accent]=swatch(i,a);return p;}
inline int channel(Color c,int shift){return (c>>shift)&255u;}
inline Color rgb(int r,int g,int b){return Color((r<<16)|(g<<8)|b);}
inline COLORREF winColor(Color c){return RGB(channel(c,16),channel(c,8),channel(c,0));}
inline Color fromWin(COLORREF c){return rgb(GetRValue(c),GetGValue(c),GetBValue(c));}
inline Color mix(Color a,Color b,float t){auto f=[&](int shift){return int(std::lround(channel(a,shift)*(1.f-t)+channel(b,shift)*t));};return rgb(f(16),f(8),f(0));}
inline float luma(Color c){auto f=[](float x){x/=255.f;return x<.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);};return .2126f*f(channel(c,16))+.7152f*f(channel(c,8))+.0722f*f(channel(c,0));}
inline Color on(Color c){return luma(c)>.19f?0x101116:0xffffff;}
inline std::wstring hex(Color c){wchar_t out[12];std::swprintf(out,12,L"#%06lX",static_cast<unsigned long>(c));return out;}
inline bool hexColor(std::wstring_view s,Color& c){if(s.starts_with(L"#"))s.remove_prefix(1);if(s.size()!=6)return false;Color r=0;for(wchar_t b:s){int n=b>=L'0'&&b<=L'9'?b-L'0':b>=L'A'&&b<=L'F'?b-L'A'+10:b>=L'a'&&b<=L'f'?b-L'a'+10:-1;if(n<0)return false;r=r*16+n;}c=r;return true;}
struct Hsv{float h=0,s=0,v=0;};
inline Hsv hsv(Color c){float r=channel(c,16)/255.f,g=channel(c,8)/255.f,b=channel(c,0)/255.f;float high=std::max({r,g,b}),low=std::min({r,g,b}),d=high-low,h=0;if(d>0){h=(high==r?(g-b)/d:high==g?2+(b-r)/d:4+(r-g)/d)/6;if(h<0)h+=1;}return {h,high?d/high:0,high};}
inline Color rgb(Hsv c){float h=c.h*6,i=std::floor(h),a=c.v*(1-c.s),b=c.v*(1-c.s*(h-i)),d=c.v*(1-c.s*(1-(h-i)));auto n=[](float v){return std::clamp(int(v*255+.5f),0,255);};switch(int(i)%6){case 0:return rgb(n(c.v),n(d),n(a));case 1:return rgb(n(b),n(c.v),n(a));case 2:return rgb(n(a),n(c.v),n(d));case 3:return rgb(n(a),n(b),n(c.v));case 4:return rgb(n(d),n(a),n(c.v));default:return rgb(n(c.v),n(a),n(b));}}
struct Settings {
    std::wstring ini,music,folder;
    bool recurse=true,big=true,sleeve=false,coverPulse=true,trackAccent=false,repeat=false,shuffle=false,mute=false,customSaved=false;
    bool normalize=true;
    int transitions=0; // 0 automatic, 1 gapless, 2 crossfade.
    int volume=80,theme=0,wave=0,retro=0,customBase=0;
    Colors custom=themes[0].c;
    Colors palette()const{return theme==Custom?custom:colors(theme,theme<2?wave:retro);}
    void load();void save()const;
};
