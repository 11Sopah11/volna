#include "transport_mix.h"
#include "loudness.h"
#include <cassert>
#include <cstdio>
#include <numbers>
#include <vector>

struct Clip {
    uint64_t id,length,position=0;
    transport::Ramp level{};
    float value;
    bool busy=false;
    Clip(uint64_t i,uint64_t n,float v):id(i),length(n),value(v){}
    size_t available()const{return busy?0:length-position;}
    transport::Read read(float* dest,size_t n){
        const auto got=std::min(n,available());
        std::fill_n(dest,2*got,value);position+=got;return {got,position==length};
    }
    bool rewind(){position=0;return true;}
};
static bool near(float a,float b){return std::abs(a-b)<1e-5f;}
int main(){
    constexpr auto mark=[](size_t,size_t,uint64_t,uint64_t,bool){};
    for(unsigned packet:{1,127,512,2049,4096}){
        Clip a(1,10007,.25f),b(2,25013,.75f);
        transport::Mixer<Clip> mix;mix.current=&a;mix.next=&b;mix.run=true;
        std::vector<float> out(2*(a.length+b.length+3));
        for(size_t i=0;i<out.size()/2;i+=packet)mix.render(out.data()+2*i,std::min<size_t>(packet,out.size()/2-i),mark);
        assert(mix.current==&b&&mix.retired==&a&&mix.eof);
        for(size_t i=0;i<out.size()/2;++i)assert(out[2*i]==(i<a.length?a.value:i<a.length+b.length?b.value:0));
    }
    for(unsigned packet:{1,337,819,3950}){
        Clip a(1,16023,.6f), b(2,14081,-.6f);
        transport::Mixer<Clip> mix;mix.current=&a;mix.next=&b;mix.requested=4931;mix.run=true;
        const auto f=mix.requested,start=a.length-f,total=a.length+b.length-f;
        std::vector<float> out(2*(total+3));
        for(size_t i=0;i<out.size()/2;i+=packet)mix.render(out.data()+2*i,std::min<size_t>(packet,out.size()/2-i),mark);
        assert(mix.current==&b&&mix.retired==&a&&b.position==b.length);
        for(size_t i=0;i<out.size()/2;++i){
            const float x=std::clamp((double(i)+1-start)/f,0.,1.);
            assert(near(out[2*i],i<total?a.value*(1-x)+b.value*x:0));
        }
    }
    assert(transport::overlap(144000,48000,3200)==1600);
    Clip a(1,1400,.2f),b(2,1000,.5f);transport::Mixer<Clip> mix;
    mix.current=&a;mix.next=&b;mix.run=true;mix.requested=100;
    float chunk[128]{};a.busy=true;mix.render(chunk,64,mark);assert(a.position==0&&mix.playing());
    a.busy=false;mix.render(chunk,64,mark);assert(a.position==64&&chunk[0]==a.value);
    mix.run=false;mix.render(chunk,64,mark);assert(a.position==64&&chunk[0]==0);
    transport::Ramp r;r.reset(.5f);r.set(2.f,3);assert(near(r.next(),1.f)&&near(r.next(),1.5f)&&r.next()==2.f&&r.next()==2.f);
    auto measure=[](float amp,bool peak){
        loudness::Meter m;float pcm[2*480];
        for(int j=0;j<240;++j){for(int k=0;k<480;++k){const float x=amp*std::sin(2*std::numbers::pi*997*(j*480+k)/loudness::Rate);pcm[2*k]=pcm[2*k+1]=x;}if(peak&&j==17)pcm[2]=1.f;m.add(pcm,480);}
        return m.result();
    };
    const auto quiet=measure(.05f,false),loud=measure(.5f,false),silence=measure(0,false),spike=measure(.05f,true);
    assert(std::abs(loud.lufs-quiet.lufs-20)<.001f);
    assert(std::abs(quiet.gain*.05f-loud.gain*.5f)<.0001f);
    assert(silence.gain==1.f&&spike.gain<=.871f);
    std::printf("TRANSPORT_TEST_PASS · loudness %.2f / %.2f LUFS; gains %.4f / %.4f\n",quiet.lufs,loud.lufs,quiet.gain,loud.gain);
}
