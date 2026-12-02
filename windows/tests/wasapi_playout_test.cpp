#include "base.h"
#include "bass_pulse.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#include "miniaudio.h"
#include "wasapi_playout.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <numbers>
#include <chrono>
#include <thread>

using namespace std::chrono_literals;
static constexpr unsigned Rate=48000;
static std::vector<float> stimulus(){
    std::vector<float> pcm(Rate*9*2);
    for(unsigned i=0;i<Rate*9;++i){
        const double t=double(i)/Rate-.330,u=t>=0?std::fmod(t,.50):0.;
        const double w=(1-std::exp(-u/.002))*std::exp(-u/.031);
        pcm[2*i+1]=float(.70*w*std::sin(2*std::numbers::pi*(63*u+.51*(1-std::exp(-u/.015)))));
    }
    return pcm;
}

int main(int argc,char**argv){
    const unsigned period=argc>1?unsigned(std::atoi(argv[1])):80;
    std::atomic<float> gain{1.f};auto output=std::make_unique<WasapiPlayout>(gain);auto pcm=stimulus();
    ma_engine engine{};auto config=ma_engine_config_init();config.channels=2;config.sampleRate=Rate;config.noAutoStart=MA_TRUE;
    config.periodSizeInMilliseconds=period;
    assert(output->attach(config));assert(ma_engine_init(&config,&engine)==MA_SUCCESS);
    auto pcmConfig=ma_audio_buffer_config_init(ma_format_f32,2,pcm.size()/2,pcm.data(),nullptr);pcmConfig.sampleRate=Rate;
    ma_audio_buffer data{};assert(ma_audio_buffer_init(&pcmConfig,&data)==MA_SUCCESS);
    ma_sound sound{};assert(ma_sound_init_from_data_source(&engine,&data,MA_SOUND_FLAG_NO_SPATIALIZATION,nullptr,&sound)==MA_SUCCESS);
    assert(ma_sound_start(&sound)==MA_SUCCESS);assert(ma_engine_start(&engine)==MA_SUCCESS);
    bass::Detector detector;unsigned rate=0;uint64_t epoch=0;int hits=0;
    double maxLead=0,early=1000,late=0,maxLeadAtHit=0;
    const auto deadline=std::chrono::steady_clock::now()+6s;
    while(std::chrono::steady_clock::now()<deadline){
        const auto s=output->snapshot();const auto play=playout::at(s,WasapiPlayout::now());
        if(play){
            if(!epoch){epoch=s.epoch;rate=s.rate;detector.configure(rate);detector.reset(s.origin,true);std::printf("clock rate=%u period=%u\n",rate,s.period);}
            assert(epoch==s.epoch&&s.rate==rate&&*play<=s.submitted);
            const double ahead=double(output->staged()-*play)*1000/rate;
            maxLead=std::max(maxLead,ahead);
            if(detector.poll(*play,[&](uint64_t i){assert(i<*play);return output->read(i);})){ 
                const double ms=double(*play-s.origin)*1000/rate;
                const double offset=ms-330-std::round((ms-330)/500)*500;
                std::printf("hit %d: endpoint %.1f ms, onset offset %.1f ms, written ahead %.1f ms\n",++hits,ms,offset,ahead);
                assert(offset>=0.&&offset<=66.);
                early=std::min(early,offset);late=std::max(late,offset);maxLeadAtHit=std::max(maxLeadAtHit,ahead);
            }
        }
        std::this_thread::sleep_for(5ms);
    }
    assert(hits==12);if(period>=60)assert(maxLeadAtHit>=40);
    assert(ma_engine_stop(&engine)==MA_SUCCESS);assert(!playout::at(output->snapshot(),WasapiPlayout::now()));
    assert(ma_engine_start(&engine)==MA_SUCCESS);std::this_thread::sleep_for(145ms);
    const auto restarted=output->snapshot();assert(restarted.epoch>epoch&&restarted.origin>0&&playout::at(restarted,WasapiPlayout::now()));
    assert(ma_engine_stop(&engine)==MA_SUCCESS);ma_sound_uninit(&sound);ma_audio_buffer_uninit(&data);ma_engine_uninit(&engine);
    std::printf("WASAPI_CLOCK_PASS: %d kicks at %.1f–%.1f ms from onset, writer led endpoint by up to %.1f ms (%.1f at hits)\n",hits,early,late,maxLead,maxLeadAtHit);
}
