#pragma once
#include <algorithm>
#include <cstdint>
#include <cmath>

namespace sleeve {
inline constexpr float Rim=.482f;
inline constexpr float Travel=.735f;
inline constexpr float Park=.88f;
inline constexpr unsigned OutMs=450;
inline constexpr unsigned InMs=260;
inline constexpr float MaximumSpan=.5f+Travel+Rim;

// The right side is measured from the outer rim, not from the center of either object.
struct Horizontal {
    float jacket=0,disc=0,left=0,right=0;
};
inline Horizontal center(float windowCenter,float side,float extension){
    const float dx=side*Travel*std::clamp(extension,0.f,1.f);
    const float left=std::min(-side*.5f,dx-Rim*side);
    const float right=std::max(side*.5f,dx+Rim*side);
    const float jacket=windowCenter-(left+right)*.5f;
    return {jacket,jacket+dx,jacket+left,jacket+right};
}

class Motion {
    enum class State { Empty, Rest, Playing };
    State state=State::Empty;
    float from=0,to=0;
    uint64_t began=0;
    unsigned length=0;
    void aim(float dest,unsigned duration,uint64_t now){
        from=value(now);to=dest;began=now;length=std::abs(from-to)>.0002f?duration:0;
    }
public:
    float value(uint64_t now)const{
        if(!length)return to;
        const float t=now<=began?0.f:std::min(1.f,float(now-began)/length);
        const float u=1.f-t;
        return to+(from-to)*u*u*u; // Cubic ease-out, with zero final velocity.
    }
    bool moving(uint64_t now)const{return length&&now<began+length;}
    // Returns true on a state change, including the first frame of a new record.
    bool update(uint64_t now,bool loaded,bool playing,bool newTrack=false){
        const auto next=loaded?(playing?State::Playing:State::Rest):State::Empty;
        if(!newTrack&&next==state)return false;
        const auto before=state;state=next;
        if(newTrack&&loaded){from=to=0;began=now;length=0;}
        switch(next){
            case State::Playing:aim(1.f,OutMs,now);break;
            case State::Rest:
                if(newTrack||before==State::Empty)aim(Park,OutMs,now);
                else aim(std::min(Park,value(now)*.91f),InMs,now); // Never move outwards on an early pause.
                break;
            case State::Empty:aim(0.f,InMs,now);break;
        }
        return true;
    }
};
}
