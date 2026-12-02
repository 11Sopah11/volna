#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace loudness {
inline constexpr unsigned Rate=48000;
inline constexpr float Pending=.48f;
struct Report {float lufs=0,peak=0,gain=1;};

class Meter {
    struct Filter {
        double s1=0,s2=0;
        double apply(double x,double b0,double b1,double b2,double a1,double a2){
            const auto y=b0*x+s1;
            s1=b1*x-a1*y+s2;s2=b2*x-a2*y;return y;
        }
    };
    struct Channel {
        Filter shelf,highpass;
        double power(double x){
            const auto y=shelf.apply(x,1.535124859587,-2.691696189406,1.198392810852,-1.690659293182,.732480774216);
            const auto z=highpass.apply(y,1,-2,1,-1.990047454834,.990072250366);
            return z*z;
        }
    };
    Channel left,right;
    std::array<double,4> previous{};
    std::vector<double> blocks;
    unsigned slot=0,inBlock=0,filled=0;
    uint64_t frames=0;
    double partial=0,total=0;
    float peak=0;
    static double powerAt(double lufs){return std::pow(10.,(lufs+.691)/10.);}
    static double level(double power){return -.691+10.*std::log10(std::max(1.e-20,power));}
public:
    void add(const float* samples,size_t n){
        for(size_t i=0;i<n;++i){
            float l=samples[2*i],r=samples[2*i+1];
            if(!std::isfinite(l))l=0;
            if(!std::isfinite(r))r=0;
            peak=std::max({peak,std::abs(l),std::abs(r)});
            const double power=left.power(l)+right.power(r);partial+=power;total+=power;
            if(++inBlock==Rate/10){
                previous[slot]=partial;slot=(slot+1)%previous.size();partial=0;inBlock=0;
                if(filled<previous.size())++filled;
                if(filled==previous.size())blocks.push_back((previous[0]+previous[1]+previous[2]+previous[3])/(Rate*.4));
            }
            ++frames;
        }
    }
    Report result()const{
        const double absolute=powerAt(-70.);
        auto mean=[&](double gate){double sum=0;size_t n=0;for(const double p:blocks)if(p>=gate){sum+=p;++n;}return n?sum/n:0.;};
        const double pass=blocks.empty()?(frames?total/frames:0.):mean(absolute);
        const double gated=blocks.empty()?pass:mean(std::max(absolute,pass*.1));
        if(gated<absolute||peak<=0)return {-70.f,peak,1.f};
        const auto value=level(gated);
        const double requested=std::pow(10.,(-17.-value)/20.);
        // Limit boost and leave a sample-peak margin; no changes to the file.
        return {float(value),peak,float(std::min(std::clamp(requested,.063,4.),.87/double(peak)))};
    }
};
}
