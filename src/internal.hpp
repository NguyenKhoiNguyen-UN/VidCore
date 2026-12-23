#pragma once
#include <vidcore/vidcore.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
namespace vc {
constexpr vc_time max_time=7LL*24*60*60*1000000;
constexpr uint32_t max_dim=4096, max_audio_frames=480000;
struct Error:std::runtime_error{int code;Error(int c,std::string m):runtime_error(std::move(m)),code(c){}};
inline void require(bool ok,const char* message,int code=VC_INVALID){if(!ok)throw Error(code,message);}
inline bool valid_time(vc_time t){return t>=0&&t<=max_time;}
inline bool valid_size(uint32_t w,uint32_t h){return w>0&&h>0&&w<=max_dim&&h<=max_dim&&uint64_t(w)*h<=uint64_t(4096)*2160;}
inline uint64_t pixels_bytes(uint32_t w,uint32_t h){return uint64_t(w)*h*4;}
inline vc_time frame_time(uint64_t f,uint32_t num,uint32_t den){require(num&&den&&num<=240000&&den<=10000,"invalid FPS");return vc_time((f*1000000ULL*den)/num);}
inline vc_time sample_time(uint64_t f){return vc_time(f*1000000ULL/VC_AUDIO_RATE);}
inline uint64_t time_sample(vc_time t){return (uint64_t(t)*VC_AUDIO_RATE+500000)/1000000;}
inline bool cancelled(const std::function<bool()>& c){return c&&c();}
inline void check_cancel(const std::function<bool()>& c){if(cancelled(c))throw Error(VC_CANCELLED,"cancelled");}
using Cancel=std::function<bool()>;
template<size_t N> inline void copy_str(char (&out)[N],const std::string& value){std::memset(out,0,N);std::memcpy(out,value.data(),std::min(N-1,value.size()));}
struct Frame{
    uint32_t w=0,h=0,backend=VC_RENDER_CPU,decode_flags=0;
    vc_time ts=0;
    uint64_t revision=0;
    std::vector<uint8_t> data;
};
using FramePtr=std::shared_ptr<Frame>;
class FramePool:public std::enable_shared_from_this<FramePool>{
    mutable std::mutex m_;
    std::vector<std::unique_ptr<Frame>> free_;
    uint64_t bytes_=0,limit_;
public:
    explicit FramePool(uint64_t limit):limit_(limit){}
    FramePtr get(uint32_t w,uint32_t h);
    uint64_t bytes()const{std::lock_guard lock(m_);return bytes_;}
};
struct Source{vc_id id=0;std::string path;vc_media_info info{};bool test=false;};
struct Clip{vc_id id=0;vc_clip_desc desc{};std::vector<vc_keyframe> keys;};
struct Snapshot{
    uint64_t revision=1;
    std::map<vc_id,Source> sources;
    std::vector<Clip> clips;
    std::vector<size_t> sorted;
    std::vector<vc_time> max_end;
    size_t tree_base=1;
    vc_time duration=0;
    void reindex();
    std::vector<const Clip*> at(vc_time t,vc_time end,uint32_t flags)const;
};
struct Params{float x,y,scale,rotation,opacity,brightness,saturation,gain;};
Params evaluate(const Clip&,vc_time);
bool valid_parameter(uint32_t,float);
void validate_clip(const Snapshot&,const vc_clip_desc&);
struct CpuCaps{bool avx2=false,sse42=false;uint64_t memory=0;uint32_t threads=1;};
CpuCaps cpu_caps();
void mix_add(float* out,const float* in,size_t samples,float gain,bool use_avx);
void mix_add_avx(float*,const float*,size_t,float);
void mix_add_scalar(float*,const float*,size_t,float);
void platform_hardware(vc_hardware&);
class Reader{
public:
    virtual ~Reader()=default;
    virtual FramePtr video(vc_time,uint32_t,uint32_t,FramePool&,const Cancel&)=0;
    virtual void audio(uint64_t first,uint32_t count,float*,const Cancel&)=0;
};
vc_media_info probe_file(const std::string&);
std::unique_ptr<Reader> open_reader(const Source&,bool hardware);
std::unique_ptr<Reader> test_reader(const Source&);
bool media_available();
std::string media_version();
struct Layer{FramePtr frame;Params p;};
class Gpu{
public:
    virtual ~Gpu()=default;
    virtual bool compose(const std::vector<Layer>&,Frame&)=0;
};
std::unique_ptr<Gpu> make_gpu();
void compose_cpu(const std::vector<Layer>&,Frame&);
class Session{
    struct Entry{std::unique_ptr<Reader> reader;uint64_t touch;};
    std::unordered_map<vc_id,Entry> readers_;
    uint64_t tick_=0;uint32_t limit_;bool hw_,avx_;uint32_t flags_;
    std::shared_ptr<FramePool> pool_;
    std::unique_ptr<Gpu> gpu_;
    bool gpu_tried_=false;
    FramePtr last_frame_;
    Reader& reader(const Source&);
public:
    Session(std::shared_ptr<FramePool> pool,uint32_t flags,uint32_t limit,bool avx):
        limit_(limit),hw_(!(flags&VC_NO_HW_DECODE)&&!(flags&VC_CPU_ONLY)),avx_(avx),flags_(flags),pool_(std::move(pool)){}
    FramePtr thumbnail(const Source&,vc_time,uint32_t,uint32_t,const Cancel& = {});
    FramePtr render(const Snapshot&,vc_time,uint32_t,uint32_t,const Cancel& = {});
    void mix(const Snapshot&,vc_time,uint32_t,float*,const Cancel& = {});
    void source_audio(const Source&,uint64_t,uint32_t,float*,const Cancel& = {});
};
void export_media(Session&,const Snapshot&,const std::string&,const vc_export_config&,vc_progress_fn,void*);
class AudioPlayer{
public:
    virtual ~AudioPlayer()=default;
    virtual void stop() noexcept=0;
    virtual vc_time position()const noexcept=0;
};
std::unique_ptr<AudioPlayer> start_audio(std::shared_ptr<const Snapshot>,std::shared_ptr<FramePool>,uint32_t,uint32_t,bool,vc_time);
}
struct vc_frame{vc::FramePtr value;};
