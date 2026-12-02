#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace transport {
inline constexpr unsigned Rate=48000;
inline constexpr size_t Block=512;
struct Read {size_t count=0;bool eof=false;};

inline uint64_t overlap(uint64_t requested,uint64_t length,uint64_t upcoming){
    return std::min({requested,length/2,upcoming/2});
}
struct Ramp {
    float value=1,target=1,delta=0;
    unsigned left=0;
    void reset(float g){value=target=g;left=0;}
    void set(float g,unsigned frames=Rate/2){
        if(g==target)return;
        if(!frames){reset(g);return;}
        target=g;left=frames;delta=(target-value)/left;
    }
    float next(){if(left){value+=delta;if(!--left)value=target;}return value;}
};

// A Deck supplies id, length, position, level, available(), read() and rewind().
// Storage and decoder lifetimes are managed off the audio thread. Promotion is
// just a pointer move; it can happen between two samples of one output packet.
template<class Deck> struct Mixer {
    Deck *current=nullptr,*next=nullptr,*retired=nullptr;
    uint64_t fade=0,mixed=0,requested=0;
    bool run=false,eof=false,repeat=false;
    std::array<float,2*Block> b{};
    bool fading()const{return fade!=0;}
    bool playing()const{return current&&run&&!eof;}
    void resetTransition(){fade=mixed=0;}
    void promote(){
        retired=current;current=next;next=nullptr;resetTransition();eof=false;
    }
    template<class Mark> void render(float* out,size_t count,Mark mark){
        std::fill_n(out,2*count,0.f);
        size_t done=0;
        while(done<count&&current&&run){
            if(eof){if(next&&next->available()&&!retired)promote();else break;}
            size_t n=std::min(Block,count-done);
            auto* primary=out+2*done;
            const uint64_t at=current->position,id=current->id;
            const bool armed=next&&!retired;
            if(armed&&requested&&!fading()){
                const uint64_t f=overlap(requested,current->length,next->length);
                if(f>1){
                    const uint64_t start=current->length-f;
                    if(at<start)n=size_t(std::min<uint64_t>(n,start-at));
                    else if(at+1<current->length&&next->available())fade=std::min(f,current->length-at);
                }
            }
            bool blending=false;
            if(fading()){
                n=size_t(std::min<uint64_t>(n,fade-mixed));
                const auto available=next->available();
                if(available){n=size_t(std::min<uint64_t>(available,n));blending=true;}
            }
            const auto a=current->read(primary,n);
            size_t paired=0;
            if(blending&&a.count)paired=next->read(b.data(),a.count).count;
            for(size_t i=0;i<a.count;++i){
                const float ga=current->level.next();
                const float x=i<paired?float(++mixed)/float(fade):0.f;
                const float gb=i<paired?x*next->level.next():0.f;
                primary[2*i]=primary[2*i]*(ga*(1.f-x))+(i<paired?b[2*i]*gb:0.f);
                primary[2*i+1]=primary[2*i+1]*(ga*(1.f-x))+(i<paired?b[2*i+1]*gb:0.f);
            }
            if(a.count){mark(done,a.count,id,at,true);done+=a.count;}
            if(armed&&(a.eof||(fading()&&mixed==fade))&&next->available()){
                promote();continue;
            }
            if(a.eof){
                // A decoder may return EOF together with its final valid frames.
                // If there is already a repeat deck, it wins over this fallback.
                if(repeat&&current->position&&current->rewind()){resetTransition();if(a.count)continue;}
                else eof=true;
                break;
            }
            if(!a.count||a.count<n)break; // Starvation, not end of track.
        }
        if(done<count)mark(done,count-done,current?current->id:0,current?current->position:0,false);
    }
};
}
