#include "media.h"
#include "bass_pulse.h"
#include "transport_mix.h"
#include <condition_variable>
#include <mutex>
#include <thread>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <cmath>
#include <algorithm>
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#include "miniaudio.h"
#include "wasapi_playout.h"

namespace {
constexpr float pi=3.14159265358979323846f;
constexpr int len=1024;
constexpr unsigned rings=4096; // Fast, independent display EQ.
constexpr unsigned beatSpanMs=bass::BandWindow::WindowMs+bass::Detector::MaxBacklogMs+bass::HopMs;
static_assert(WasapiPlayout::Capacity>beatSpanMs*384);
void fft(float* re,float* im){
    for(int i=1,j=0;i<len;i++){int bit=len>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j){std::swap(re[i],re[j]);std::swap(im[i],im[j]);}}
    for(int n=2;n<=len;n*=2){float a=-2*pi/n,wre=std::cos(a),wim=std::sin(a);for(int i=0;i<len;i+=n){float r=1,j=0;for(int k=0;k<n/2;k++){
        int u=i+k,v=u+n/2;float x=r*re[v]-j*im[v],y=r*im[v]+j*re[v];re[v]=re[u]-x;im[v]=im[u]-y;re[u]+=x;im[u]+=y;float old=r;r=old*wre-j*wim;j=old*wim+j*wre;
    }}}
}
template<class T> T proc(HMODULE module,const char* name){return reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(module,name)));}
struct MediaFoundation {
    HMODULE platform=nullptr,reader=nullptr;
    decltype(&MFShutdown) shutdown=nullptr;
    decltype(&MFCreateSourceReaderFromURL) open=nullptr;
    decltype(&MFCreateMediaType) type=nullptr;
    bool ready=false,attempt=false;
    ~MediaFoundation(){if(ready&&shutdown)shutdown();if(reader)FreeLibrary(reader);if(platform)FreeLibrary(platform);}
    bool init(){
        if(attempt)return ready;
        attempt=true;
        platform=LoadLibraryExW(L"mfplat.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        reader=LoadLibraryExW(L"mfreadwrite.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!platform||!reader)return false;
        auto startup=proc<decltype(&MFStartup)>(platform,"MFStartup");shutdown=proc<decltype(shutdown)>(platform,"MFShutdown");
        type=proc<decltype(type)>(platform,"MFCreateMediaType");open=proc<decltype(open)>(reader,"MFCreateSourceReaderFromURL");
        ready=startup&&type&&open&&SUCCEEDED(startup(MF_VERSION,MFSTARTUP_LITE));return ready;
    }
    bool pcm(const std::wstring& path,std::vector<float>& out,uint32_t& ch,uint32_t& sr,const std::function<bool()>& stop={}){
        if(!init())return false;
        Com<IMFSourceReader> r;Com<IMFMediaType> m,actual;
        constexpr DWORD first=DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
        if(FAILED(open(path.c_str(),nullptr,r.put()))||FAILED(type(m.put())))return false;
        r->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS),FALSE);r->SetStreamSelection(first,TRUE);
        m->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio);m->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM);m->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16);
        if(FAILED(r->SetCurrentMediaType(first,nullptr,m.get()))||FAILED(r->GetCurrentMediaType(first,actual.put()))||FAILED(actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS,&ch))||FAILED(actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,&sr))||!ch||ch>8||sr<8000||sr>384000)return false;
        out.clear();constexpr size_t maximum=64u*1024*1024;
        for(;;){
            if(stop&&stop())return false;
            DWORD flags=0;Com<IMFSample> s;
            if(FAILED(r->ReadSample(first,0,nullptr,&flags,nullptr,s.put()))||flags&MF_SOURCE_READERF_ERROR)return false;
            if(s){
                Com<IMFMediaBuffer> b;BYTE* p=nullptr;DWORD n=0;
                if(SUCCEEDED(s->ConvertToContiguousBuffer(b.put()))&&SUCCEEDED(b->Lock(&p,nullptr,&n))){
                    if(n/2>maximum-out.size()){b->Unlock();return false;}
                    try{auto* q=reinterpret_cast<const int16_t*>(p);for(DWORD i=0;i<n/2;i++)out.push_back(q[i]/32768.f);}catch(...){b->Unlock();throw;}
                    b->Unlock();
                }
            }
            if(flags&MF_SOURCE_READERF_ENDOFSTREAM)break;
        }
        return !out.empty();
    }
};
}namespace {
struct Deck {
    ma_resource_manager_data_stream stream{};
    bool streaming=false;
    std::vector<float> pcm;
    uint64_t id=0,length=0,position=0;
    transport::Ramp level;
    ~Deck(){if(streaming)ma_resource_manager_data_stream_uninit(&stream);}
    size_t available(){
        if(!streaming)return size_t(length-position);
        ma_uint64 n=0;ma_resource_manager_data_stream_get_available_frames(&stream,&n);return size_t(n);
    }
    transport::Read read(float* out,size_t count){
        if(streaming){
            ma_uint64 n=0;const auto r=ma_resource_manager_data_stream_read_pcm_frames(&stream,out,count,&n);
            position+=n;return {size_t(n),r!=MA_SUCCESS&&r!=MA_BUSY};
        }
        const auto n=std::min<size_t>(length-position,count);
        std::copy_n(pcm.data()+2*position,2*n,out);position+=n;
        return {n,position==length};
    }
    bool seek(uint64_t frame){
        if(length)frame=std::min(frame,length-1);
        if(streaming&&ma_resource_manager_data_stream_seek_to_pcm_frame(&stream,frame)!=MA_SUCCESS)return false;
        position=frame;return true;
    }
    bool rewind(){return seek(0);}
};
std::vector<float> fallbackPcm(const std::wstring& path,const std::function<bool()>& stop={}){
    if(stop&&stop())return {};
    MediaFoundation mf;uint32_t ch=0,sr=0;std::vector<float> pcm;
    if(!mf.pcm(path,pcm,ch,sr,stop)||pcm.size()<ch||(stop&&stop()))return {};
    if(ch==2&&sr==transport::Rate)return pcm;
    const auto in=pcm.size()/ch;
    const auto n=ma_convert_frames(nullptr,0,ma_format_f32,2,transport::Rate,nullptr,in,ma_format_f32,ch,sr);
    if(!n||n>32u*1024*1024)return {};
    std::vector<float> converted(size_t(n)*2);
    const auto got=ma_convert_frames(converted.data(),n,ma_format_f32,2,transport::Rate,pcm.data(),in,ma_format_f32,ch,sr);
    converted.resize(size_t(got)*2);return converted;
}
std::unique_ptr<Deck> openDeck(ma_resource_manager& rm,const std::wstring& path,uint64_t id,float level,const std::function<bool()>& stop={}){
    try{
        auto d=std::make_unique<Deck>();d->id=id;d->level.reset(level);
        d->streaming=ma_resource_manager_data_stream_init_w(&rm,path.c_str(),0,nullptr,&d->stream)==MA_SUCCESS;
        if(d->streaming){ma_uint64 n=0;ma_resource_manager_data_stream_get_length_in_pcm_frames(&d->stream,&n);d->length=n;if(!d->available())return {};}
        else{
            d->pcm=fallbackPcm(path,stop);d->length=d->pcm.size()/2;
            if(!d->length)return {};
        }
        if(stop&&stop())return {};
        return d;
    }catch(...){return {};}
}
}
struct Audio::Impl {
    ma_device device{};
    ma_resource_manager resources{};
    bool deviceOK=false,resourcesOK=false;
    std::atomic<float> gain=.8f;
    std::atomic<uint64_t> cursor{0};
    std::array<std::atomic<float>,rings> left{},right{};
    float hann[len]{},hold[Audio::MaxBars]{};
    const unsigned rate=transport::Rate;
    WasapiPlayout output{gain};
    bass::Detector detector;
    bool beatsEnabled=false,analysisDirty=true,freshStart=false;
    unsigned analysisRate=0;
    uint64_t analysisStart=0,analysisEpoch=0;
    void resetBeats(bool fromStart=false){analysisStart=output.staged();freshStart=fromStart;analysisDirty=true;}

    // The lock covers only in-memory mixing, pointer exchange and bookkeeping.
    // File I/O, decoder initialization/destruction and waits are outside it.
    mutable std::mutex mixMutex;
    transport::Mixer<Deck> mix;
    struct Mark {uint64_t at=0,id=0,position=0;uint32_t count=0;bool advancing=false;};
    std::array<Mark,2048> timeline{};
    uint64_t rendered=0,epoch=0,epochStart=0,writes=0,prime=0;
    struct Request {std::wstring path;uint64_t revision=0,from=0,id=0;float level=1;};
    std::condition_variable wake,idle;
    std::thread thread;
    bool quit=false,busy=false;
    std::atomic<uint64_t> revision{0};
    std::optional<Request> request;
    uint64_t want=0,failed=0;
    float wantLevel=1;
    Impl(){for(int i=0;i<len;i++)hann[i]=.5f-.5f*std::cos(2*pi*i/(len-1));}
    void worker(){
        const auto com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        for(;;){
            Request job;
            {
                std::unique_lock lock(mixMutex);wake.wait(lock,[&]{return quit||request.has_value();});
                if(quit)break;
                job=std::move(*request);request.reset();busy=true;
            }
            auto deck=openDeck(resources,job.path,job.id,job.level,[&]{return revision.load()!=job.revision;});
            {
                std::lock_guard lock(mixMutex);
                if(!quit&&revision.load()==job.revision&&mix.current&&mix.current->id==job.from){
                    if(deck){deck->level.reset(wantLevel);mix.next=deck.release();}
                    else failed=job.id;
                }
            }
            deck.reset();
            {std::lock_guard lock(mixMutex);busy=false;idle.notify_all();}
        }
        if(SUCCEEDED(com))CoUninitialize();
    }
    bool initResources(){
        if(resourcesOK)return true;
        auto cfg=ma_resource_manager_config_init();cfg.decodedFormat=ma_format_f32;cfg.decodedChannels=2;
        cfg.decodedSampleRate=rate;cfg.jobThreadCount=2;
        resourcesOK=ma_resource_manager_init(&cfg,&resources)==MA_SUCCESS;
        return resourcesOK;
    }
    static void callback(ma_device* d,void* out,const void*,ma_uint32 n){
        auto& p=*static_cast<Impl*>(d->pUserData);if(!out||!n)return;
        auto* pcm=static_cast<float*>(out);
        {
            std::lock_guard lock(p.mixMutex);
            const auto ep=p.output.activeEpoch();
            if(ep!=p.epoch){
                p.epoch=ep;p.epochStart=p.rendered;
                // Prime a newly opened endpoint with silence. Some outputs begin
                // consuming before the first packet is fully audible; never lose
                // the first samples of the track to that startup transient.
                if(ep)p.prime=p.rate/20;
            }
            const auto pad=size_t(std::min<uint64_t>(n,p.prime));p.prime-=pad;
            auto mark=[&](size_t offset,size_t count,uint64_t id,uint64_t pos,bool advances){
                p.timeline[p.writes++&(p.timeline.size()-1)]={p.rendered+offset,id,pos,uint32_t(count),advances};
            };
            if(pad){
                std::fill_n(pcm,2*pad,0.f);
                const auto* d=p.mix.current;mark(0,pad,d?d->id:0,d?d->position:0,false);
            }
            if(pad<n)p.mix.render(pcm+2*pad,n-pad,[&](size_t offset,size_t count,uint64_t id,uint64_t pos,bool advances){mark(pad+offset,count,id,pos,advances);});
            p.rendered+=n;
        }
        uint64_t i=p.cursor.load(std::memory_order_relaxed);
        const auto gain=p.gain.load(std::memory_order_relaxed);
        for(ma_uint32 f=0;f<n;++f,++i){
            auto safe=[](float x){return std::isfinite(x)?std::clamp(x,-1.f,1.f):0.f;};
            auto l=safe(pcm[2*f]),r=safe(pcm[2*f+1]);
            p.left[i&(rings-1)].store(l,std::memory_order_relaxed);p.right[i&(rings-1)].store(r,std::memory_order_relaxed);
            pcm[2*f]=l*gain;pcm[2*f+1]=r*gain;
        }
        p.cursor.store(i,std::memory_order_release);
    }
    bool startDevice(){
        if(!deviceOK){
            auto cfg=ma_device_config_init(ma_device_type_playback);cfg.playback.format=ma_format_f32;cfg.playback.channels=2;
            cfg.sampleRate=rate;cfg.dataCallback=callback;cfg.pUserData=this;
            ma_context* context=nullptr;
            if(output.attach(context))deviceOK=ma_device_init(context,&cfg,&device)==MA_SUCCESS;
            if(!deviceOK){output.detach();deviceOK=ma_device_init(nullptr,&cfg,&device)==MA_SUCCESS;}
        }
        return deviceOK&&(ma_device_is_started(&device)||ma_device_start(&device)==MA_SUCCESS);
    }
    void invalidateNext(){ // caller holds mixMutex
        ++revision;request.reset();want=failed=0;mix.requested=0;mix.resetTransition();
    }
    ~Impl(){
        if(deviceOK)ma_device_uninit(&device);
        {std::lock_guard lock(mixMutex);quit=true;invalidateNext();}
        wake.notify_all();if(thread.joinable())thread.join();
        delete mix.current;delete mix.next;delete mix.retired;
        if(resourcesOK)ma_resource_manager_uninit(&resources);
    }
};
Audio::Audio():impl(std::make_unique<Impl>()){}
Audio::~Audio()=default;
void Audio::unload(){
    auto& p=*impl;
    std::unique_ptr<Deck> current,next,retired;
    {
        std::lock_guard lock(p.mixMutex);
        p.invalidateNext();p.mix.run=p.mix.eof=false;
        current.reset(std::exchange(p.mix.current,nullptr));next.reset(std::exchange(p.mix.next,nullptr));retired.reset(std::exchange(p.mix.retired,nullptr));
    }
    p.resetBeats();
}
bool Audio::load(const std::wstring& path,bool start,uint64_t id,float level){
    auto& p=*impl;unload();if(!p.initResources())return false;
    auto deck=openDeck(p.resources,path,id,level);if(!deck)return false;
    {std::lock_guard lock(p.mixMutex);p.mix.current=deck.release();}
    return !start||toggle();
}
bool Audio::preload(uint64_t from,uint64_t id,const std::wstring& path,unsigned fadeMs,float level){
    auto& p=*impl;std::unique_ptr<Deck> next,retired;
    if(!p.thread.joinable())try{p.thread=std::thread([&p]{p.worker();});}catch(...){return false;}
    {
        std::lock_guard lock(p.mixMutex);
        if(!p.mix.current||p.mix.current->id!=from||p.mix.fading())return false;
        p.invalidateNext();next.reset(std::exchange(p.mix.next,nullptr));retired.reset(std::exchange(p.mix.retired,nullptr));
        p.mix.requested=uint64_t(fadeMs)*p.rate/1000;p.want=id;p.wantLevel=level;
        p.request=Impl::Request{path,p.revision.load(),from,id,level};
    }
    p.wake.notify_one();return true;
}
bool Audio::cancelPreload(bool force,bool wait){
    auto& p=*impl;std::unique_ptr<Deck> next,retired;
    {
        std::unique_lock lock(p.mixMutex);
        if(!force&&p.mix.fading())return false;
        p.invalidateNext();next.reset(std::exchange(p.mix.next,nullptr));retired.reset(std::exchange(p.mix.retired,nullptr));
        if(wait)p.idle.wait(lock,[&]{return !p.busy;});
    }
    return true;
}
void Audio::settle(){
    auto& p=*impl;std::unique_ptr<Deck> gone;
    {std::lock_guard lock(p.mixMutex);gone.reset(std::exchange(p.mix.retired,nullptr));}
}
uint64_t Audio::trackId()const{auto& p=*impl;std::lock_guard lock(p.mixMutex);return p.mix.current?p.mix.current->id:0;}
bool Audio::preloadFailed(uint64_t id)const{auto& p=*impl;std::lock_guard lock(p.mixMutex);return id&&p.failed==id;}
void Audio::level(uint64_t id,float gain){
    auto& p=*impl;std::lock_guard lock(p.mixMutex);
    if(p.mix.current&&p.mix.current->id==id)p.mix.current->level.set(gain,p.mix.run?p.rate/2:0);
    if(p.mix.next&&p.mix.next->id==id)p.mix.next->level.set(gain,p.mix.fading()?p.rate/2:0);
    if(p.want==id)p.wantLevel=gain;
}
std::optional<loudness::Report> Audio::measure(const std::wstring& path,const std::atomic<bool>& stop){
    if(stop)return {};
    auto cfg=ma_decoder_config_init(ma_format_f32,2,loudness::Rate);
    ma_decoder decoder{};loudness::Meter meter;
    if(ma_decoder_init_file_w(path.c_str(),&cfg,&decoder)==MA_SUCCESS){
        struct Finish {ma_decoder& d;~Finish(){ma_decoder_uninit(&d);}} done{decoder};
        std::array<float,8192> pcm{};
        uint64_t samples=0;
        while(!stop){
            ma_uint64 n=0;auto r=ma_decoder_read_pcm_frames(&decoder,pcm.data(),pcm.size()/2,&n);
            if(n){meter.add(pcm.data(),size_t(n));samples+=n;}
            if(r==MA_AT_END||!n)break;
            if(r!=MA_SUCCESS)return {};
        }
        if(stop||!samples)return {};
    }else{
        auto pcm=fallbackPcm(path,[&]{return stop.load();});if(pcm.empty())return {};
        for(size_t i=0;i<pcm.size()&&!stop;i+=8192)meter.add(pcm.data()+i,std::min<size_t>(8192,pcm.size()-i)/2);
    }
    return stop?std::nullopt:std::optional(meter.result());
}
bool Audio::loaded()const{return trackId()!=0;}
bool Audio::playing()const{auto& p=*impl;std::lock_guard lock(p.mixMutex);return p.mix.playing();}
bool Audio::ended()const{auto& p=*impl;std::lock_guard lock(p.mixMutex);return p.mix.current&&p.mix.eof;}
bool Audio::toggle(){
    auto& p=*impl;
    {
        std::lock_guard lock(p.mixMutex);if(!p.mix.current)return false;
        if(p.mix.playing()){p.mix.run=false;p.resetBeats();return true;}
    }
    if(!p.startDevice())return false;
    {
        std::lock_guard lock(p.mixMutex);
        if(p.mix.eof){if(!p.mix.current->rewind())return false;p.mix.eof=false;}
        p.resetBeats(p.mix.current->position<=1);p.mix.run=true;
    }
    return true;
}
void Audio::pause(){auto& p=*impl;std::lock_guard lock(p.mixMutex);p.mix.run=false;p.resetBeats();}
void Audio::looping(bool loop){auto& p=*impl;std::lock_guard lock(p.mixMutex);p.mix.repeat=loop;}
void Audio::gain(float gain){
    auto& p=*impl;gain=std::clamp(gain,0.f,1.f);gain=gain*gain*.65f+gain*.35f;
    const float old=p.gain.exchange(gain,std::memory_order_relaxed);
    if(old!=gain&&p.beatsEnabled)p.resetBeats();
}
double Audio::duration()const{auto& p=*impl;std::lock_guard lock(p.mixMutex);return p.mix.current?double(p.mix.current->length)/p.rate:0.;}
double Audio::position()const{auto& p=*impl;std::lock_guard lock(p.mixMutex);return p.mix.current?double(p.mix.current->position)/p.rate:0.;}
double Audio::heardPosition()const{
    auto& p=*impl;const auto stamp=p.output.snapshot();const auto clock=playout::at(stamp,WasapiPlayout::now());
    std::lock_guard lock(p.mixMutex);
    const auto* d=p.mix.current;if(!d)return 0.;
    if(clock&&stamp.epoch==p.epoch&&p.mix.playing()){
        const auto frame=p.epochStart+playout::asFrames(*clock-stamp.origin,stamp.rate,p.rate);
        for(uint64_t i=0;i<std::min<uint64_t>(p.writes,p.timeline.size());++i){
            const auto& mark=p.timeline[(p.writes-1-i)&(p.timeline.size()-1)];
            if(mark.at<=frame){if(mark.id==d->id&&frame-mark.at<=mark.count)return double(mark.position+(mark.advancing?frame-mark.at:0))/p.rate;break;}
        }
    }
    return double(d->position)/p.rate;
}
void Audio::seek(double sec){
    if(!std::isfinite(sec))return;
    auto& p=*impl;
    {
        std::lock_guard lock(p.mixMutex);if(!p.mix.current)return;
        const auto frame=uint64_t(std::clamp(sec,0.,864000.)*p.rate);
        if(!p.mix.current->seek(frame))return;
        if(p.mix.fading()&&p.mix.next)p.mix.next->rewind();
        p.mix.resetTransition();p.mix.eof=false;
    }
    p.resetBeats();
}
void Audio::beatDetection(bool enabled){
    auto& p=*impl;
    if(p.beatsEnabled!=enabled){p.beatsEnabled=enabled;p.resetBeats();}
}
bool Audio::takeBeat(){
    auto& p=*impl;
    if(!p.beatsEnabled||!playing())return false;
    const auto clock=p.output.snapshot();
    const auto heard=playout::at(clock,WasapiPlayout::now());
    if(!heard)return false;
    if(p.analysisRate!=clock.rate){
        p.analysisRate=clock.rate;
        // Kernel setup runs on the UI thread only, not in the render worker.
        try{p.detector.configure(clock.rate);}catch(const std::bad_alloc&){}
    }
    if(p.analysisDirty||clock.epoch!=p.analysisEpoch){
        const auto begin=p.analysisDirty?std::max(clock.origin,p.analysisStart):clock.origin;
        p.detector.reset(begin,p.analysisDirty&&p.freshStart);
        p.analysisEpoch=clock.epoch;p.analysisDirty=false;
    }
    const uint64_t span=uint64_t(beatSpanMs)*clock.rate/1000+2;
    const auto oldest=*heard-std::min(*heard-clock.origin,span);
    const auto overrun=[&]{const auto end=p.output.staged();return end<*heard||end-oldest>=WasapiPlayout::Capacity;};
    if(overrun()){p.detector.reset(*heard);return false;}
    const bool hit=p.detector.poll(*heard,[&](uint64_t frame){return p.output.read(frame);});
    const auto current=p.output.snapshot();
    if(overrun()||current.epoch!=clock.epoch||!current.qpc){p.detector.reset(*heard);return false;}
    return hit;
}
void Audio::spectrum(int n,float* amp,float* peaks,float dt){
    auto& p=*impl;float target[MaxBars]{};
    if(playing()){
        float l[len],r[len],li[len]{},ri[len]{};
        const auto w=p.cursor.load(std::memory_order_acquire);
        for(int i=0;i<len;i++){auto k=(w-len+i)&(rings-1);l[i]=p.left[k].load(std::memory_order_relaxed)*p.hann[i];r[i]=p.right[k].load(std::memory_order_relaxed)*p.hann[i];}
        fft(l,li);fft(r,ri);
        float sr=p.rate>=8000?float(p.rate):48000.f;
        float hi=std::min(15500.f,sr*.45f);
        auto vl=[](float a){return std::pow(std::clamp((20*std::log10(std::max(0.000001f,a))+55.f)/44.f,0.f,1.f),1.14f);};
        int half=n/2;
        for(int j=0;j<half;j++){
            float loF=42.f*std::pow(hi/42.f,float(j)/half),hiF=42.f*std::pow(hi/42.f,float(j+1)/half);
            int a=std::clamp(int(loF*len/sr),1,len/2-1),b=std::clamp(int(std::ceil(hiF*len/sr)),a,len/2-1);float ml=0,mr=0;
            for(int k=a;k<=b;k++){ml=std::max(ml,l[k]*l[k]+li[k]*li[k]);mr=std::max(mr,r[k]*r[k]+ri[k]*ri[k]);}
            float tilt=std::pow((loF+hiF)/220.f,.32f)/(len*.25f);
            target[half-1-j]=vl(std::sqrt(ml)*tilt);target[half+j]=vl(std::sqrt(mr)*tilt);
        }
    }
    float attack=1.f-std::exp(-dt*26.f);
    for(int i=0;i<n;i++){
        amp[i]=target[i]>amp[i]?amp[i]+(target[i]-amp[i])*attack:std::max(0.f,amp[i]-dt*(.8f+amp[i]));
        if(amp[i]>=peaks[i]){peaks[i]=amp[i];p.hold[i]=.24f;}
        else if(p.hold[i]>0)p.hold[i]-=dt;
        else peaks[i]=std::max(amp[i],peaks[i]-dt*.93f);
    }
}
