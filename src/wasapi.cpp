#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include "audio_ring.hpp"
#include <wrl/client.h>
#include <future>
#include "internal.hpp"
namespace vc {
namespace {
using Microsoft::WRL::ComPtr;
void check(HRESULT hr,const char* what){if(FAILED(hr))throw Error(VC_FAILED,std::string(what)+" HRESULT "+std::to_string(uint32_t(hr)));}
struct Handle{HANDLE h=nullptr;~Handle(){if(h)CloseHandle(h);}};
struct ComInit{HRESULT r=CoInitializeEx(nullptr,COINIT_MULTITHREADED);~ComInit(){if(SUCCEEDED(r))CoUninitialize();}};
class Player final:public AudioPlayer{
    std::shared_ptr<const Snapshot> project_;std::shared_ptr<FramePool> pool_;
    uint32_t flags_,limit_;bool avx_;vc_time start_;
    std::atomic<vc_time> pos_;
    std::atomic<bool> stop_{false};
    Handle stop_event_;
    std::thread worker_;
    void run(std::promise<std::string> init)noexcept{
        bool notified=false;auto notify=[&](std::string error){if(!notified){notified=true;init.set_value(std::move(error));}};
        try{
            ComInit com;check(com.r,"initialize COM");ComPtr<IMMDeviceEnumerator> list;check(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&list)),"audio enumerator");
            ComPtr<IMMDevice> device;check(list->GetDefaultAudioEndpoint(eRender,eMultimedia,&device),"default audio device");
            ComPtr<IAudioClient> client;check(device->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(client.GetAddressOf())),"audio client");
            WAVEFORMATEX fmt{};fmt.wFormatTag=WAVE_FORMAT_IEEE_FLOAT;fmt.nChannels=2;fmt.nSamplesPerSec=48000;fmt.wBitsPerSample=32;fmt.nBlockAlign=8;fmt.nAvgBytesPerSec=384000;
            DWORD stream_flags=AUDCLNT_STREAMFLAGS_EVENTCALLBACK|AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            check(client->Initialize(AUDCLNT_SHAREMODE_SHARED,stream_flags,1000000,0,&fmt,nullptr),"initialize shared WASAPI");
            Handle audio_event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};require(audio_event.h,"audio event creation failed",VC_FAILED);check(client->SetEventHandle(audio_event.h),"set audio event");
            ComPtr<IAudioRenderClient> render;check(client->GetService(IID_PPV_ARGS(&render)),"render service");UINT32 capacity=0;check(client->GetBufferSize(&capacity),"audio buffer size");
            require(capacity>0&&capacity<=max_audio_frames,"unexpected WASAPI buffer",VC_FAILED);
            AudioRing ring(std::max<uint64_t>(16384,uint64_t(capacity)*3));
            std::mutex producer_mutex;std::condition_variable producer_cv;std::atomic<bool> producer_failed{false};
            std::thread producer([&]{
                try{
                    Session session(pool_,flags_|VC_CPU_ONLY,limit_,avx_);std::vector<float> block(1024*2);
                    while(!stop_){
                        uint64_t read=ring.read_pos(),first=std::max(read,ring.write_pos());
                        if(first-read+1024>ring.capacity()){std::unique_lock lock(producer_mutex);producer_cv.wait_for(lock,std::chrono::milliseconds(10));continue;}
                        auto t=start_+sample_time(first);std::fill(block.begin(),block.end(),0.f);
                        if(t<project_->duration){auto take=uint32_t(std::min<uint64_t>(1024,time_sample(project_->duration-t)));if(take)session.mix(*project_,t,take,block.data(),[&]{return stop_.load();});}
                        if(stop_)break;ring.push(first,block.data(),1024);producer_cv.notify_one();
                    }
                }catch(...){if(!stop_)producer_failed=true;producer_cv.notify_one();}
            });
            struct Join{std::atomic<bool>& stop;std::condition_variable& cv;std::thread& thread;~Join(){stop=true;cv.notify_all();if(thread.joinable())thread.join();}} join{stop_,producer_cv,producer};
            {
                std::unique_lock lock(producer_mutex);
                producer_cv.wait_for(lock,std::chrono::seconds(3),[&]{return ring.available()>=capacity||producer_failed||stop_;});
            }
            require(!producer_failed&&ring.available()>=capacity,"audio prebuffer failed",VC_IO);
            uint64_t submitted=0;
            auto fill=[&](UINT32 n){
                if(!n)return;BYTE* bytes=nullptr;check(render->GetBuffer(n,&bytes),"acquire audio buffer");
                // No decoding, allocation, locks or resampling in this event-driven consumer.
                ring.pop(reinterpret_cast<float*>(bytes),n);
                check(render->ReleaseBuffer(n,0),"release audio buffer");submitted+=n;producer_cv.notify_one();
            };
            fill(capacity);check(client->Start(),"start audio");notify("");
            HANDLE events[]={stop_event_.h,audio_event.h};
            while(!stop_&&!producer_failed){
                auto wait=WaitForMultipleObjects(2,events,FALSE,250);
                if(wait==WAIT_OBJECT_0)break;
                if(wait!=WAIT_OBJECT_0+1&&wait!=WAIT_TIMEOUT)throw Error(VC_FAILED,"WASAPI wait failed");
                UINT32 padding=0;check(client->GetCurrentPadding(&padding),"audio padding");
                auto played=submitted>=padding?submitted-padding:0;
                pos_=std::min(project_->duration,start_+sample_time(played));
                if(pos_>=project_->duration)break;
                if(padding<=capacity)fill(capacity-padding);
            }
            client->Stop();
        }catch(const std::exception& e){try{notify(e.what());}catch(...){}}
        catch(...){try{notify("WASAPI worker failed");}catch(...){}}
    }
public:
    Player(std::shared_ptr<const Snapshot> s,std::shared_ptr<FramePool> p,uint32_t flags,uint32_t limit,bool avx,vc_time t):
        project_(std::move(s)),pool_(std::move(p)),flags_(flags),limit_(limit),avx_(avx),start_(t),pos_(t){
        require(t<project_->duration,"empty audio playback");stop_event_.h=CreateEventW(nullptr,TRUE,FALSE,nullptr);require(stop_event_.h,"stop event creation failed",VC_FAILED);
        std::promise<std::string> init;auto future=init.get_future();worker_=std::thread([this,p=std::move(init)]()mutable{run(std::move(p));});
        try{auto message=future.get();if(!message.empty())throw Error(VC_FAILED,message);}
        catch(...){stop();throw;}
    }
    ~Player()override{stop();}
    void stop()noexcept override{stop_=true;if(stop_event_.h)SetEvent(stop_event_.h);if(worker_.joinable())worker_.join();}
    vc_time position()const noexcept override{return pos_.load();}
};
}
std::unique_ptr<AudioPlayer> start_audio(std::shared_ptr<const Snapshot> s,std::shared_ptr<FramePool> p,uint32_t flags,uint32_t limit,bool avx,vc_time t){
    return std::make_unique<Player>(std::move(s),std::move(p),flags,limit,avx,t);
}
}
