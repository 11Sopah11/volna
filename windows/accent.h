#pragma once
#include "theme.h"
#include <optional>

struct Hsl { float hue=0,saturation=0,light=0; };
inline Hsl colorHsl(Color c) {
    const auto a=hsv(c);
    const float chroma=a.v*a.s,l=a.v-chroma*.5f,range=1.f-std::abs(2.f*l-1.f);
    return {a.h,range>.00001f?std::clamp(chroma/range,0.f,1.f):0.f,l};
}
inline Color fromHsl(Hsl x) {
    float v=x.light+x.saturation*std::min(x.light,1.f-x.light);
    return rgb(Hsv{x.hue,v>0.f?2.f*(1.f-x.light/v):0.f,v});
}
inline Hsl hashedTrackColor(std::wstring_view artist,std::wstring_view title) {
    const auto key=utf8(lower(trim(artist)+L"\x1f"+trim(title)));
    uint32_t seed=2166136261u;
    for(unsigned char ch:key){seed^=ch;seed*=16777619u;}
    // Final mixing keeps short, similar track names from clustering together on the hue wheel.
    seed^=seed>>16;seed*=0x7feb352du;seed^=seed>>15;seed*=0x846ca68bu;seed^=seed>>16;
    return {float(seed%3600)/3600.f,.74f+.12f*float((seed>>24)&255)/255.f,.49f};
}
inline Color themedTrackColor(Hsl natural,Color background,Color panel) {
    const float bg=luma(background),p=luma(panel);
    const bool dark=(bg*.65f+p*.35f)<.34f;
    const float comfort=dark?.61f:.406f;
    natural.saturation=std::clamp(natural.saturation,.58f,.91f);
    natural.light=std::clamp(comfort+(natural.light-.5f)*.19f,dark?.51f:.27f,dark?.72f:.49f);
    auto contrast=[](float x,float y){return (std::max(x,y)+.05f)/(std::min(x,y)+.05f);};
    auto score=[&](Color color){const float ink=luma(color);return std::min(contrast(ink,bg),contrast(ink,p));};
    Color best=fromHsl(natural);float highest=score(best);
    if(highest>=3.1f)return best;
    const float origin=natural.light;
    for(int direction:{dark?1:-1,dark?-1:1}){
        for(int i=1;i<=18;i++){
            const float light=std::clamp(origin+direction*.024f*i,.17f,.82f);
            Color result=fromHsl({natural.hue,natural.saturation,light});const float s=score(result);
            if(s>=3.1f)return result;
            if(s>highest){best=result;highest=s;}
            if(light<=.17f||light>=.82f)break;
        }
    }
    return best;
}
std::optional<Hsl> dominantCoverColor(IWICImagingFactory* factory,IWICBitmapSource* image);
