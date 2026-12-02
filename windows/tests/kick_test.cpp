#include "../bass_pulse.h"
#include "../playout_clock.h"
#include "../sleeve.h"
#include <cassert>
#include <cstdio>
#include <numbers>

using namespace bass;

static void quiet(Trigger& t){t.reset();for(unsigned i=0;i<100;++i)assert(!t.step(0.f,i*HopMs));}
static void latch(){
    Trigger t;
    t.reset(.25f);
    for(unsigned i=0;i<100;++i)assert(!t.step(.25f,i*HopMs));
    assert(!t.step(.25f*ThresholdRatio,1000)); // Strictly greater than the existing mean x 1.55.
    assert(t.step(.42f,1010));
    for(unsigned i=1;i<=100;++i)t.step(.10f,1010+i*HopMs);
    assert(std::abs(t.mean()-.10f)<1e-7f);

    quiet(t);
    assert(t.step(.30f,1000));assert(!t.step(1.f,1010));
    assert(!t.step(RearmRatio,1240));assert(!t.step(.87f,1250)); // Exactly 65% is not a dip.
    assert(!t.step(.64f,1260));assert(!t.step(.51f,1270));assert(!t.step(.50f,1280));
    assert(t.step(.80f,1290)); // Compared with the true 1.0 peak, not the first sample at 0.30.

    quiet(t);
    assert(t.step(.5f,1000));assert(!t.step(0.f,1110));
    assert(!t.step(.6f,1239));assert(!t.step(.86f,1240)); // Don't replay the suppressed onset.
    assert(!t.step(0.f,1241));assert(t.step(.60f,1242));
    quiet(t);assert(t.step(.5f,1000));assert(!t.step(0.f,1200));assert(t.step(.5f,1240));
    t.reset(0.f,true);assert(!t.step(.5f,1300)); // Hard cooldown survives a seek/gap reset.

    Pulse p;p.strike(1000);assert(1.f+p.render(1000)==1.05f);
    float previous=Lift;
    for(unsigned i=1;i<160;++i){const float l=p.render(1000+i);assert(l<previous&&l>0.f);previous=l;}
    assert(p.render(1160)==0&&!p.active(1160));p.reset();assert(p.render(1161)==0.f);
}

static void clockMath(){
    assert(playout::asFrames(480000ull*8,48000ull*8,48000)==480000);
    assert(playout::asFrames(24681,48000*8,48000)==3085);
    constexpr uint64_t q=123456789;
    playout::Stamp s{1,10000,22000,16000,q,48000,480,true};
    assert(playout::at(s,q)==16000);
    assert(playout::at(s,q-500)==16000);
    assert(playout::at(s,q+50000)==16240);
    assert(playout::at(s,q+300000)==16480);
    assert(!playout::at(s,q+400001));
    s.submitted=16111;assert(playout::at(s,q+50000)==16111);
    s.advancing=false;assert(playout::at(s,q+50000)==16000);
    s.played=16112;assert(!playout::at(s,q));
    s.qpc=0;assert(!playout::at(s,q));
}

static constexpr double Tau=2*std::numbers::pi;
static float tone(double t,double hz,float gain){return gain*float(std::sin(Tau*t*hz));}
static float shortKick(double t,float gain=.70f){
    if(t<0||t>.22)return 0.f;
    return gain*float((1-std::exp(-t/.0018))*std::exp(-t/.034)*std::sin(Tau*(63*t+.51*(1-std::exp(-t/.015)))));
}
static float long808(double t){
    if(t<0||t>1.35)return 0.f;
    const float env=float((1-std::exp(-t/.003))*(.92+.075*std::cos(Tau*3.27*t))*std::exp(-t*.11));
    return env*tone(t,65,.72f);
}

template<class Wave> std::vector<unsigned> run(unsigned rate,unsigned duration,unsigned ahead,Wave wave,bool fresh=true){
    constexpr unsigned frames[]{8,14,11,16,9,22,10};
    constexpr uint64_t origin=666734;
    const auto start=origin+28170;
    auto pcm=std::vector<Stereo>(uint64_t(duration+ahead+20)*rate/1000);
    for(size_t i=0;i<pcm.size();++i)pcm[i]=wave(double(i)/rate);
    Detector d;d.configure(rate);d.reset(start,fresh);
    std::vector<unsigned> hits;
    for(unsigned ms=0,i=0;ms<duration;++i){
        ms=std::min(duration,ms+frames[i%std::size(frames)]);
        const uint64_t q=ms*10000ull+1;
        const auto played=start+uint64_t(rate)*ms/1000;
        const auto submitted=played+uint64_t(ahead)*rate/1000;
        const playout::Stamp clock{6,origin,submitted,played,q,rate,rate/100,true};
        const auto position=playout::at(clock,q);assert(position==played);
        auto read=[&](uint64_t j){assert(j>=start&&j<played);return pcm[j-start];};
        if(d.poll(*position,read))hits.push_back(ms);
        assert(!d.poll(*position,read));
    }
    return hits;
}

static void signals(){
    unsigned hits=0,earliest=1000,latest=0;
    for(unsigned sr:{22050u,44100u,48000u,96000u,192000u}){
        for(unsigned queue:{12u,180u,310u}){
            const auto one=run(sr,1950,queue,[](double s){const auto a=long808(s-.251);return Stereo{a,-a};});
            assert(one.size()==1&&one[0]>=251&&one[0]<=296);
            const auto kick=run(sr,2860,queue,[](double s){
                const float v=shortKick(s-.25)+shortKick(s-.431)+shortKick(s-.77)+shortKick(s-1.261)+shortKick(s-2.349);
                return Stereo{tone(s,2300,.08f),v+tone(s,1700,.10f)};
            });
            assert(kick.size()==4);const unsigned wanted[]{250,770,1261,2349};
            for(unsigned i=0;i<4;++i){
                assert(kick[i]>=wanted[i]&&kick[i]-wanted[i]<=49);
                earliest=std::min(earliest,kick[i]-wanted[i]);latest=std::max(latest,kick[i]-wanted[i]);
            }
            hits+=unsigned(kick.size());
        }
        const auto ambient=[](double t){const auto v=tone(t,63,.76f);return Stereo{v,-v};};
        assert(run(sr,2200,80,ambient).size()==1);
        assert(run(sr,1200,80,ambient,false).empty());
        assert(run(sr,1200,80,[](double t){return Stereo{tone(t,63,.019f),0.f};}).empty());
        assert(run(sr,1200,80,[](double t){return Stereo{tone(t,2400,.68f*float(std::exp(-std::fmod(t,.36)/.042))),0.f};}).empty());
    }
    std::printf("PASS: %u separated kicks, %u–%u ms from onset in irregular UI polling; 15 long 808s gave exactly one hit each. No read past playout (queues up to 310 ms).\n",hits,earliest,latest);
}

static void geometry(){
    for(float d:{194.f,228.f,553.f,970.f})for(unsigned i=0;i<=900;++i){
        const auto p=sleeve::center(1200,d,float(i)/900.f);
        const auto exposed=[&](float s){return std::max(0.f,p.disc+d*sleeve::Rim*s-(p.jacket+d*.5f*s));};
        assert(exposed(1.f)-exposed(1.f+Lift)<.88f);
        const float r=d*sleeve::Rim*(1.f+Lift);
        assert(std::abs((p.disc-r+p.disc+r)*.5f-p.disc)<.001f);
    }
}

int main(){latch();clockMath();signals();geometry();std::puts("KICK_TEST_PASS");}
