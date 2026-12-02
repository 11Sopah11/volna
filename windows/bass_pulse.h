#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bass {
inline constexpr unsigned HopMs=10,HistoryMs=1000,CooldownMs=240,ReleaseMs=160;
inline constexpr float Lift=.05f,ThresholdRatio=1.55f,RearmRatio=.65f;
inline constexpr float MinEnergy=.003f,MinRise=.002f;

class Trigger {
    std::array<float,HistoryMs/HopMs> history{};
    double sum=0;
    size_t head=0,count=0;
    float peak=0,low=0,previous=0;
    uint64_t lastStrike=0;
    bool armed=true,struck=false;
    void remember(float energy){
        if(count==history.size())sum-=history[head];else ++count;
        history[head]=energy;sum+=energy;head=(head+1)%history.size();
    }
public:
    void reset(float energy=0,bool keepCooldown=false){
        head=count=0;sum=0;peak=0;low=previous=energy;armed=true;
        if(!keepCooldown){lastStrike=0;struck=false;}
        remember(energy);
    }
    float mean()const{return count?float(sum/count):0.f;}
    bool step(float energy,uint64_t timeMs){
        if(!std::isfinite(energy)||energy<0.f)energy=0.f;
        const float threshold=std::max(MinEnergy,ThresholdRatio*mean());
        const bool rising=energy>previous;
        previous=energy;remember(energy);
        if(!armed){
            peak=std::max(peak,energy); // Use the whole attack's peak, not just its first rising hop.
            if(energy<RearmRatio*peak){armed=true;low=energy;}
            return false;
        }
        low=std::min(low,energy);
        // A decay below 65% only primes the latch; the falling tail can never fire.
        if(!rising||energy<=threshold||energy-low<=MinRise)return false;
        armed=false;peak=energy;
        // Consume even a suppressed attack, so it cannot fire late at the end of cooldown.
        if(struck&&timeMs-lastStrike<CooldownMs)return false;
        lastStrike=timeMs;struck=true;return true;
    }
};

struct Stereo {float left=0,right=0;};

class BandWindow {
    // Band power in 55–115 Hz (three narrow DFT slices), from the causal
    // Hann window ending at a played frame, not from the decoder or EQ.
    static constexpr float Low=55.f,High=115.f;
    static constexpr unsigned Bins=3;
    static constexpr float BinWidth=(High-Low)/Bins;
    static constexpr double Pi=3.14159265358979323846;
    struct Coeff {float real,imag;};
    std::array<std::vector<Coeff>,Bins> kernels;
    std::vector<Stereo> pcm;
public:
    static constexpr unsigned WindowMs=44;
    void configure(unsigned rate){
        const unsigned n=(rate*WindowMs+999)/1000;
        pcm.resize(n);
        double sum=0;
        for(unsigned i=0;i<n;i++)sum+=.5-.5*std::cos(2*Pi*i/(n-1));
        const double norm=2*std::sqrt(BinWidth*n/(1.5*rate))/sum;
        for(unsigned k=0;k<Bins;k++){
            const double f=Low+(k+.5)*BinWidth;
            auto& kernel=kernels[k];kernel.resize(n);
            for(unsigned i=0;i<n;i++){
                const double w=norm*(.5-.5*std::cos(2*Pi*i/(n-1)));
                const double a=2*Pi*f*i/rate;
                kernel[i]={float(w*std::cos(a)),float(w*std::sin(a))};
            }
        }
    }
    template<class Read> float energy(uint64_t end,uint64_t start,const Read& read){
        const auto n=pcm.size();
        const size_t missing=n-std::min<uint64_t>(n,end-start);
        std::fill_n(pcm.begin(),missing,Stereo{});
        uint64_t frame=end-(n-missing);
        for(size_t i=missing;i<n;++i)pcm[i]=read(frame++);
        float left=0,right=0;
        for(const auto& kernel:kernels){
            float lr=0,li=0,rr=0,ri=0;
            for(size_t i=0;i<n;i++){
                lr+=pcm[i].left*kernel[i].real;li+=pcm[i].left*kernel[i].imag;
                rr+=pcm[i].right*kernel[i].real;ri+=pcm[i].right*kernel[i].imag;
            }
            left+=lr*lr+li*li;right+=rr*rr+ri*ri;
        }
        return std::max(left,right);
    }
};

class Detector {
    BandWindow band;
    Trigger trigger;
    unsigned rate=0;
    uint64_t start=0,nextHop=1;
    bool prime=false;
public:
    static constexpr unsigned MaxBacklogMs=80,RecentMs=30;
    void configure(unsigned hz){
        rate=0;trigger.reset();
        if(hz<8000||hz>384000)return;
        band.configure(hz);rate=hz;
    }
    void reset(uint64_t frame,bool newTrack=false){
        start=frame;trigger.reset(0.f,true);prime=!newTrack;
        // Seed a new baseline after seek/resume instead of mistaking a splice for a kick.
        nextHop=newTrack?1:(BandWindow::WindowMs+HopMs-1)/HopMs+2;
    }
    template<class Read> bool poll(uint64_t played,const Read& read){
        if(!rate||played<=start)return false;
        const uint64_t hopsPerSec=1000/HopMs;
        const uint64_t newest=((played-start+1)*hopsPerSec-1)/rate;
        if(newest<nextHop)return false;
        if(newest-nextHop>=MaxBacklogMs/HopMs){nextHop=newest;prime=true;}
        bool hit=false;
        for(;nextHop<=newest;++nextHop){
            const uint64_t end=start+nextHop*rate/hopsPerSec;
            const float energy=band.energy(end,start,read);
            if(prime){trigger.reset(energy,true);prime=false;continue;}
            if(trigger.step(energy,end*1000/rate)&&(newest-nextHop)*HopMs<=RecentMs)hit=true;
        }
        return hit;
    }
};

class Pulse {
    uint64_t since=0;
    bool started=false;
public:
    void reset(){since=0;started=false;}
    void strike(uint64_t now){since=now;started=true;}
    bool active(uint64_t now)const{return started&&now-since<ReleaseMs;}
    float render(uint64_t now)const{
        if(!active(now))return 0.f;
        const float t=float(now-since)/ReleaseMs,u=1.f-t;
        return Lift*u*u*std::exp(-2.f*t); // A single snap and a damped, zero-slope finish.
    }
};
}
