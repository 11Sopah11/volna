#include "accent.h"

std::optional<Hsl> dominantCoverColor(IWICImagingFactory* f,IWICBitmapSource* img){
    if(!f||!img)return {};
    constexpr UINT Side=48;
    Com<IWICBitmapScaler> scale;
    if(FAILED(f->CreateBitmapScaler(scale.put()))||FAILED(scale->Initialize(img,Side,Side,WICBitmapInterpolationModeFant)))return {};
    std::array<uint8_t,Side*Side*4> bytes{};
    if(FAILED(scale->CopyPixels(nullptr,Side*4,UINT(bytes.size()),bytes.data())))return {};
    // Circular, weighted hue histogram. Score vivid clusters by area and saturation,
    // not by the single most saturated pixel (which is often noise or a tiny logo).
    constexpr float Tau=6.2831853071795864769f;
    struct Bin{float votes=0,area=0,s=0,l=0,u=0,v=0;};
    constexpr int Bins=30;
    std::array<Bin,Bins> histogram{};
    for(size_t i=0;i<bytes.size();i+=4){
        int alpha=bytes[i+3];if(alpha<120)continue;
        auto channel=[&](size_t j){return std::min(255,int(bytes[i+j])*255/alpha);};
        auto color=rgb(channel(2),channel(1),channel(0));auto x=colorHsl(color);const auto raw=hsv(color);
        float chroma=raw.v*raw.s;
        if(chroma<.10f||x.saturation<.26f||x.light<.08f||x.light>.92f)continue;
        float visibility=std::clamp((chroma-.065f)*2.7f,0.f,1.f);
        float vote=(alpha/255.f)*x.saturation*x.saturation*(.47f+.53f*visibility);
        float index=x.hue*Bins;int bin=int(index)%Bins;float into=index-int(index);
        auto add=[&](int n,float fraction){
            auto& b=histogram[n];float weight=vote*fraction;b.area+=fraction;b.votes+=weight;
            b.s+=x.saturation*weight;b.l+=x.light*weight;b.u+=std::cos(Tau*x.hue)*weight;b.v+=std::sin(Tau*x.hue)*weight;
        };
        add(bin,1.f-into);add((bin+1)%Bins,into);
    }
    Bin best{};
    for(int i=0;i<Bins;i++){
        Bin joined{};
        for(int j=-1;j<=1;j++){
            const auto& b=histogram[(Bins+i+j)%Bins];float k=j?.77f:1.f;
            joined.votes+=b.votes*k;joined.area+=b.area*k;joined.s+=b.s*k;joined.l+=b.l*k;joined.u+=b.u*k;joined.v+=b.v*k;
        }
        if(joined.votes>best.votes&&joined.area>=Side*Side*.013f)best=joined;
    }
    if(best.votes<2.f)return {};
    float hue=std::atan2(best.v,best.u)/Tau;if(hue<0)hue+=1.f;
    return Hsl{hue,best.s/best.votes,best.l/best.votes};
}
