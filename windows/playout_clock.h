#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>

namespace playout {
inline constexpr uint64_t TicksPerSecond=10000000; // QPC time unit returned by WASAPI: 100 ns.

// The endpoint's position and frequency can be in bytes, not PCM frames.
inline uint64_t asFrames(uint64_t position,uint64_t frequency,unsigned rate){
    return (position/frequency)*rate+(position%frequency)*rate/frequency;
}

struct Stamp {
    uint64_t epoch=0,origin=0,submitted=0,played=0,qpc=0;
    unsigned rate=0,period=0;
    bool advancing=false;
};

inline std::optional<uint64_t> at(const Stamp& s,uint64_t now){
    if(!s.rate||!s.qpc||s.played<s.origin||s.played>s.submitted)return {};
    const uint64_t elapsed=now>s.qpc?now-s.qpc:0;
    const uint64_t period=uint64_t(s.period)*TicksPerSecond/s.rate;
    if(elapsed>std::clamp<uint64_t>(2*period,400000,1000000))return {}; // Stopped/disconnected clock.
    // Interpolate from the audio clock, at most one device period, and never
    // invent unsubmitted samples or advance a startup/stalled cursor.
    const auto delta=s.advancing?std::min(elapsed,period)*s.rate/TicksPerSecond:0;
    return s.played+std::min(delta,s.submitted-s.played);
}
}
