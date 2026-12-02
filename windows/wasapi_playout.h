#pragma once
#include "playout_clock.h"
#include <audioclient.h>
#include <cstring>

// Included after miniaudio.h and bass_pulse.h. Wrap only the private WASAPI
// context's start/write/stop callbacks; leave decoding, routing and submission
// with the pinned miniaudio backend. Nothing in the decoder is a playout clock.
class WasapiPlayout {
public:
    static constexpr uint64_t Capacity=1u<<18;
private:
    ma_context context{};
    ma_backend_callbacks stock{};
    bool open=false;
    const std::atomic<float>& gain;
    std::array<std::atomic<bass::Stereo>,Capacity> pcm{};
    static_assert(std::atomic<bass::Stereo>::is_always_lock_free);
    std::atomic<uint64_t> stagedFrames{0},runningEpoch{0};
    // One writer (the WASAPI worker) publishes an all-or-nothing clock stamp.
    std::atomic<uint64_t> sequence{0},lease{0},origin{0},submitted{0},played{0},qpc{0};
    std::atomic<unsigned> hz{0},period{0};
    std::atomic<bool> advancing{false};

    // Only touched on the WASAPI worker, including GetService and Release.
    Com<IAudioClock> clock;
    uint64_t frequency=0,epoch=0,base=0,written=0,lastPosition=0,lastCommitted=0;

    static WasapiPlayout& self(ma_device* d){return *static_cast<WasapiPlayout*>(d->pContext->pUserData);}
    void publish(const playout::Stamp& s){
        ++sequence;
        lease=s.epoch;origin=s.origin;submitted=s.submitted;played=s.played;qpc=s.qpc;
        hz=s.rate;period=s.period;advancing=s.advancing;
        ++sequence;
    }
    void invalidate(){publish(playout::Stamp{epoch});}
    static float value(const uint8_t* q,ma_format format){
        switch(format){
            case ma_format_f32:{float f;std::memcpy(&f,q,sizeof(f));return f;}
            case ma_format_s16:{int16_t i;std::memcpy(&i,q,sizeof(i));return float(i)/32768.f;}
            case ma_format_s32:{int32_t i;std::memcpy(&i,q,sizeof(i));return float(i)/2147483648.f;}
            case ma_format_s24:{int i=q[0]|(q[1]<<8)|(q[2]<<16);if(i&0x800000)i-=0x1000000;return float(i)/8388608.f;}
            case ma_format_u8:return (int(q[0])-128)/128.f;
            default:return 0.f;
        }
    }
    void stage(const ma_device* d,const void* frames,ma_uint32 n){
        const auto format=d->playback.internalFormat;
        const unsigned b=ma_get_bytes_per_sample(format),c=d->playback.internalChannels;
        stagedFrames.store(written+n,std::memory_order_release);
        if(!frames||!b||!c)return;
        unsigned left=0,right=c>1?1:0;
        for(unsigned i=0;i<c;++i){
            if(d->playback.internalChannelMap[i]==MA_CHANNEL_FRONT_LEFT)left=i;
            if(d->playback.internalChannelMap[i]==MA_CHANNEL_FRONT_RIGHT)right=i;
        }
        const float g=gain.load(std::memory_order_relaxed),compensate=g>.04f?std::min(6.f,1.f/g):1.f;
        const auto* p=static_cast<const uint8_t*>(frames);
        const auto skip=n>Capacity?n-Capacity:0;
        p+=skip*b*c;
        for(uint64_t i=skip;i<n;++i,p+=b*c){
            const auto sample=bass::Stereo{value(p+left*b,format)*compensate,value(p+right*b,format)*compensate};
            pcm[(written+i)&(Capacity-1)].store(sample,std::memory_order_relaxed);
        }
    }
    void sampleClock(const ma_device* d){
        const auto mapped=d->wasapi.mappedBufferPlaybackLen;
        const unsigned rate=d->playback.internalSampleRate;
        if(!clock||!frequency||!rate||mapped>written-base){invalidate();return;}
        // Pending bytes in the mapped packet have not passed ReleaseBuffer.
        const uint64_t committed=written-mapped;
        // A device packet can be filled by several small converter writes.
        // Do not replace a fresh moving-clock sample with the same position
        // while the next packet is still being filled.
        if(committed==lastCommitted)return;
        lastCommitted=committed;
        UINT64 position=0,stamp=0;
        if(clock->GetPosition(&position,&stamp)!=S_OK||!stamp){invalidate();return;}
        const uint64_t frame=playout::asFrames(position,frequency,rate);
        // Refuse unknown/discontinuous positions instead of falling back to the
        // writer (which would paint newly buffered samples early).
        if(frame<lastPosition||frame>committed-base){invalidate();return;}
        publish({epoch,base,committed,base+frame,stamp,rate,d->wasapi.periodSizeInFramesPlayback,frame>lastPosition});
        lastPosition=frame;
    }
    static ma_result startDevice(ma_device* d){
        auto& s=self(d);
        ++s.epoch;s.base=s.written;s.lastCommitted=s.base;s.lastPosition=s.frequency=0;
        s.stagedFrames.store(s.written,std::memory_order_release);s.invalidate();
        s.runningEpoch.store(s.epoch,std::memory_order_release);
        const auto result=s.stock.onDeviceStart(d);
        if(result!=MA_SUCCESS){s.runningEpoch.store(0,std::memory_order_release);return result;}
        auto* client=static_cast<IAudioClient*>(d->wasapi.pAudioClientPlayback);
        if(client&&SUCCEEDED(client->GetService(__uuidof(IAudioClock),reinterpret_cast<void**>(s.clock.put())))){
            UINT64 frequency=0;
            if(SUCCEEDED(s.clock->GetFrequency(&frequency)))s.frequency=frequency;
        }
        return result;
    }
    static ma_result stopDevice(ma_device* d){
        auto& s=self(d);
        s.runningEpoch.store(0,std::memory_order_release);s.invalidate();s.clock.reset();s.frequency=0;
        return s.stock.onDeviceStop(d);
    }
    static ma_result writeDevice(ma_device* d,const void* frames,ma_uint32 n,ma_uint32* sent){
        auto& s=self(d);
        const bool capture=s.frequency!=0;
        if(capture)s.stage(d,frames,n);
        ma_uint32 count=0;
        const auto result=s.stock.onDeviceWrite(d,frames,n,&count);
        if(sent)*sent=count;
        s.written+=count;
        if(capture&&result==MA_SUCCESS)s.sampleClock(d);else s.invalidate();
        return result;
    }
public:
    explicit WasapiPlayout(const std::atomic<float>& volume):gain(volume){}
    ~WasapiPlayout(){detach();}
    bool attach(ma_context*& result){
        static_assert(MA_VERSION_MAJOR==0&&MA_VERSION_MINOR==11&&MA_VERSION_REVISION==23,
            "Recheck the native WASAPI packet and worker lifecycle when updating miniaudio");
        auto config=ma_context_config_init();config.pUserData=this;
        const ma_backend wasapi=ma_backend_wasapi;
        if(ma_context_init(&wasapi,1,&config,&context)!=MA_SUCCESS)return false;
        open=true;stock=context.callbacks;
        if(!stock.onDeviceWrite||!stock.onDeviceStart||!stock.onDeviceStop||stock.onDeviceDataLoop){detach();return false;}
        context.callbacks.onDeviceStart=startDevice;
        context.callbacks.onDeviceStop=stopDevice;
        context.callbacks.onDeviceWrite=writeDevice;
        result=&context;
        return true;
    }
    bool attach(ma_engine_config& engine){return attach(engine.pContext);}
    uint64_t activeEpoch()const{return runningEpoch.load(std::memory_order_acquire);}
    void detach(){runningEpoch.store(0,std::memory_order_release);if(open){ma_context_uninit(&context);open=false;}}
    uint64_t staged()const{return stagedFrames.load(std::memory_order_acquire);}
    auto read(uint64_t frame)const{return pcm[frame&(Capacity-1)].load(std::memory_order_relaxed);}
    playout::Stamp snapshot()const{
        for(int attempt=0;attempt<3;++attempt){
            const auto n=sequence.load();if(n&1)continue;
            const playout::Stamp s{lease.load(),origin.load(),submitted.load(),played.load(),qpc.load(),hz.load(),period.load(),advancing.load()};
            if(n==sequence.load())return s;
        }
        return {};
    }
    static uint64_t now(){
        static const uint64_t frequency=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return uint64_t(f.QuadPart);}();
        LARGE_INTEGER t{};if(!frequency||!QueryPerformanceCounter(&t))return 0;
        const uint64_t ticks=t.QuadPart;
        return (ticks/frequency)*playout::TicksPerSecond+(ticks%frequency)*playout::TicksPerSecond/frequency;
    }
};
