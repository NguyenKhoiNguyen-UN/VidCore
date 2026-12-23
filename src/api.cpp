#include "internal.hpp"
namespace {
thread_local std::string last_error;
template<class F>int guard(F&& f) noexcept{
    try{last_error.clear();f();return VC_OK;}
    catch(const vc::Error& e){try{last_error=e.what();}catch(...){}return e.code;}
    catch(const std::exception& e){try{last_error=e.what();}catch(...){}return VC_FAILED;}
    catch(...){return VC_FAILED;}
}
template<class T>void check_struct(const T* p){vc::require(p&&p->struct_size>=sizeof(T),"missing / undersized structure");}
}
struct vc_context{
    std::mutex project_mutex,sync_mutex,preview_mutex,audio_mutex;
    std::shared_ptr<const vc::Snapshot> project=std::make_shared<vc::Snapshot>();
    std::shared_ptr<vc::FramePool> pool;
    uint32_t flags=0,reader_limit=2;uint64_t cache_budget=0;
    bool avx=false;
    std::unique_ptr<vc::Session> sync;
    std::unique_ptr<vc::AudioPlayer> audio;
    struct Request{uint64_t id;vc_time time;uint32_t w,h;std::shared_ptr<const vc::Snapshot> snapshot;};
    std::condition_variable cv;
    std::optional<Request> pending;
    vc::FramePtr result;
    std::string preview_error;
    uint64_t result_id=0;
    int result_status=VC_PENDING;
    std::atomic<uint64_t> latest{0},completed{0},discarded{0};
    std::atomic<bool> stopping{false},exporting{false};
    vc_id next=1;
    std::thread worker;
    vc_context(const vc_config& cfg){
        auto caps=vc::cpu_caps();flags=cfg.flags;avx=caps.avx2;
        cache_budget=cfg.cache_bytes?std::clamp<uint64_t>(cfg.cache_bytes,8ull<<20,512ull<<20):(caps.memory>=8ull<<30?96ull<<20:32ull<<20);
        reader_limit=cfg.max_open_readers?std::clamp(cfg.max_open_readers,1u,8u):(caps.memory>=8ull<<30?4u:2u);
        pool=std::make_shared<vc::FramePool>(cache_budget);
        sync=std::make_unique<vc::Session>(pool,flags,reader_limit,avx);
        worker=std::thread([this]{run();});
    }
    ~vc_context(){
        stopping=true;cv.notify_all();if(worker.joinable())worker.join();
        if(audio)audio->stop();
    }
    std::shared_ptr<const vc::Snapshot> snapshot(){std::lock_guard l(project_mutex);return project;}
    template<class F>void mutate(F f){
        std::lock_guard lock(project_mutex);auto next_project=std::make_shared<vc::Snapshot>(*project);
        f(*next_project);next_project->reindex();next_project->revision=project->revision+1;project=std::move(next_project);
    }
    void run() noexcept{
        try{
            vc::Session session(pool,flags,reader_limit,avx);
            while(!stopping){
                Request r{};
                {
                    std::unique_lock lock(preview_mutex);cv.wait(lock,[&]{return stopping||pending.has_value();});if(stopping)break;
                    r=std::move(*pending);pending.reset();
                }
                vc::FramePtr f;int status=VC_OK;std::string error;
                try{f=session.render(*r.snapshot,r.time,r.w,r.h,[&]{return stopping||latest.load()!=r.id;});}
                catch(const vc::Error& e){status=e.code;error=e.what();}
                catch(const std::exception& e){status=VC_FAILED;error=e.what();}
                catch(...){status=VC_FAILED;error="preview worker failed";}
                {
                    std::lock_guard lock(preview_mutex);
                    if(stopping||latest.load()!=r.id){++discarded;continue;}
                    result=std::move(f);result_id=r.id;result_status=status;preview_error=std::move(error);++completed;
                }
            }
        }catch(...){
            std::lock_guard lock(preview_mutex);result_id=latest;result_status=VC_FAILED;preview_error.clear();
        }
    }
};
namespace {
const char* error_text(){return last_error.c_str();}
int get_hardware(vc_hardware* out){return guard([&]{check_struct(out);vc_hardware h{};h.struct_size=sizeof(h);auto c=vc::cpu_caps();
    h.logical_threads=c.threads;h.physical_memory_mb=uint32_t(std::min<uint64_t>(c.memory>>20,UINT32_MAX));h.avx2=c.avx2;h.sse42=c.sse42;
    h.ffmpeg=vc::media_available();vc::copy_str(h.codec_version,vc::media_version());vc::platform_hardware(h);*out=h;});}
vc_context* create(const vc_config* p){
    vc_context* out=nullptr;guard([&]{vc_config c{};c.struct_size=sizeof(c);if(p){check_struct(p);c=*p;}
        vc::require((c.flags&~(VC_CPU_ONLY|VC_NO_HW_DECODE))==0,"invalid engine flags");out=new vc_context(c);});return out;
}
void destroy(vc_context* c){delete c;}
int import_file(vc_context* c,const char* path,vc_id* id,vc_media_info* info){return guard([&]{
    vc::require(c&&path&&*path&&id,"invalid import request");check_struct(info);
    // Local regular files only: no network URLs, playlists or device inputs.
    auto file=std::filesystem::path(reinterpret_cast<const char8_t*>(path));vc::require(std::filesystem::is_regular_file(file),"not a local regular file",VC_IO);
    auto meta=vc::probe_file(path);vc_id new_id=0;
    c->mutate([&](vc::Snapshot& s){vc::require(s.sources.size()<100000,"source limit");new_id=c->next++;s.sources.emplace(new_id,vc::Source{new_id,path,meta,false});});
    *id=new_id;*info=meta;
});}
int test_source(vc_context* c,uint32_t w,uint32_t h,vc_time duration,vc_id* id){return guard([&]{
    vc::require(c&&id&&vc::valid_size(w,h)&&vc::valid_time(duration)&&duration>0,"invalid test source");vc_media_info info{};info.struct_size=sizeof(info);info.width=w;info.height=h;info.video=1;info.audio=1;info.sample_rate=48000;info.channels=2;info.fps_num=30;info.fps_den=1;info.duration=duration;vc::copy_str(info.video_codec,"synthetic");vc::copy_str(info.audio_codec,"sine");
    vc_id n=0;c->mutate([&](vc::Snapshot& s){vc::require(s.sources.size()<100000,"source limit");n=c->next++;s.sources.emplace(n,vc::Source{n,"",info,true});});*id=n;
});}
int source_info(vc_context* c,vc_id id,vc_media_info* out){return guard([&]{vc::require(c,"null context");check_struct(out);auto p=c->snapshot();auto it=p->sources.find(id);vc::require(it!=p->sources.end(),"source not found",VC_NOT_FOUND);*out=it->second.info;});}
int add_clip(vc_context* c,const vc_clip_desc* d,vc_id* id){return guard([&]{vc::require(c&&id,"invalid clip request");check_struct(d);vc_id n=0;c->mutate([&](vc::Snapshot& s){vc::validate_clip(s,*d);vc::require(s.clips.size()<100000,"clip limit");n=c->next++;s.clips.push_back({n,*d,{}});});*id=n;});}
int update_clip(vc_context* c,vc_id id,const vc_clip_desc* d){return guard([&]{vc::require(c,"null context");check_struct(d);c->mutate([&](vc::Snapshot& s){vc::validate_clip(s,*d);auto it=std::find_if(s.clips.begin(),s.clips.end(),[&](auto& v){return v.id==id;});vc::require(it!=s.clips.end(),"clip not found",VC_NOT_FOUND);it->desc=*d;std::erase_if(it->keys,[&](auto& k){return k.offset>d->duration;});});});}
int remove_clip(vc_context* c,vc_id id){return guard([&]{vc::require(c,"null context");c->mutate([&](vc::Snapshot& s){vc::require(std::erase_if(s.clips,[&](auto& v){return v.id==id;})!=0,"clip not found",VC_NOT_FOUND);});});}
int keyframe(vc_context* c,vc_id id,const vc_keyframe* k){return guard([&]{vc::require(c&&k&&vc::valid_time(k->offset)&&k->interpolation<=2&&vc::valid_parameter(k->parameter,k->value),"invalid keyframe");
    c->mutate([&](vc::Snapshot& s){auto it=std::find_if(s.clips.begin(),s.clips.end(),[&](auto& v){return v.id==id;});vc::require(it!=s.clips.end(),"clip not found",VC_NOT_FOUND);vc::require(k->offset<=it->desc.duration,"keyframe outside clip");
        auto less=[](const auto& a,const auto& b){return a.parameter!=b.parameter?a.parameter<b.parameter:a.offset<b.offset;};
        auto pos=std::lower_bound(it->keys.begin(),it->keys.end(),*k,less);
        if(pos!=it->keys.end()&&pos->parameter==k->parameter&&pos->offset==k->offset)*pos=*k;
        else{vc::require(it->keys.size()<16384,"keyframe limit");it->keys.insert(pos,*k);}
    });});}
int clear_keys(vc_context* c,vc_id id,uint32_t param){return guard([&]{vc::require(c&&param<=8,"invalid clear_keys request");c->mutate([&](vc::Snapshot& s){auto it=std::find_if(s.clips.begin(),s.clips.end(),[&](auto& v){return v.id==id;});vc::require(it!=s.clips.end(),"clip not found",VC_NOT_FOUND);std::erase_if(it->keys,[&](auto& k){return param==0||k.parameter==param;});});});}
vc_time duration(vc_context* c){vc_time result=0;guard([&]{vc::require(c,"null context");result=c->snapshot()->duration;});return result;}
int render(vc_context* c,vc_time t,uint32_t w,uint32_t h,vc_frame** out){return guard([&]{vc::require(c&&out,"invalid render request");*out=nullptr;auto s=c->snapshot();std::lock_guard lock(c->sync_mutex);*out=new vc_frame{c->sync->render(*s,t,w,h)};});}
int frame_info(const vc_frame* f,vc_frame_info* out){return guard([&]{vc::require(f&&f->value,"null frame");check_struct(out);auto& x=*f->value;*out={sizeof(*out),x.w,x.h,x.w*4,x.backend,x.ts,x.data.data(),x.revision,x.decode_flags};});}
void release_frame(vc_frame* f){delete f;}
int request_preview(vc_context* c,vc_time t,uint32_t w,uint32_t h,uint64_t* id){return guard([&]{
    vc::require(c&&id&&vc::valid_time(t)&&vc::valid_size(w,h),"invalid preview request");
    auto s=c->snapshot();std::lock_guard lock(c->preview_mutex);auto n=c->latest.fetch_add(1)+1;if(c->pending)++c->discarded;c->pending=vc_context::Request{n,t,w,h,std::move(s)};
    c->result.reset();c->result_id=0;c->result_status=VC_PENDING;*id=n;c->cv.notify_one();
});}
int poll_preview(vc_context* c,uint64_t id,vc_frame** out){return guard([&]{
    vc::require(c&&id&&out,"invalid poll request");*out=nullptr;std::lock_guard lock(c->preview_mutex);
    vc::require(id==c->latest.load(),"preview superseded",VC_CANCELLED);
    vc::require(c->result_id==id,"preview pending",VC_PENDING);
    if(c->result_status!=VC_OK)throw vc::Error(c->result_status,c->preview_error);
    vc::require(bool(c->result),"preview result already consumed",VC_NOT_FOUND);*out=new vc_frame{std::move(c->result)};
});}
int mix_audio(vc_context* c,vc_time t,uint32_t n,float* out){return guard([&]{vc::require(c,"null context");auto s=c->snapshot();std::lock_guard lock(c->sync_mutex);c->sync->mix(*s,t,n,out);});}
int audio_start(vc_context* c,vc_time t){return guard([&]{vc::require(c&&vc::valid_time(t),"invalid playback position");std::lock_guard lock(c->audio_mutex);if(c->audio){c->audio->stop();c->audio.reset();}c->audio=vc::start_audio(c->snapshot(),c->pool,c->flags,c->reader_limit,c->avx,t);});}
int audio_stop(vc_context* c){return guard([&]{vc::require(c,"null context");std::lock_guard lock(c->audio_mutex);if(c->audio){c->audio->stop();c->audio.reset();}});}
vc_time audio_position(vc_context* c){vc_time t=0;guard([&]{vc::require(c,"null context");std::lock_guard lock(c->audio_mutex);if(c->audio)t=c->audio->position();});return t;}
int export_mp4(vc_context* c,const char* path,const vc_export_config* cfg,vc_progress_fn cb,void* user){return guard([&]{
    vc::require(c&&path&&*path,"invalid export path");check_struct(cfg);
    vc::require(vc::valid_size(cfg->width,cfg->height)&&cfg->width%2==0&&cfg->height%2==0&&cfg->fps_num&&cfg->fps_den&&cfg->fps_num<=240000&&cfg->fps_den<=10000&&double(cfg->fps_num)/cfg->fps_den>=1&&double(cfg->fps_num)/cfg->fps_den<=120,"invalid export resolution/FPS");
    vc::require(cfg->video_bitrate>=100000&&cfg->video_bitrate<=100000000&&cfg->audio_bitrate>=16000&&cfg->audio_bitrate<=512000,"invalid export bitrate");
    vc::require(vc::valid_time(cfg->start)&&vc::valid_time(cfg->duration),"invalid export range");
    bool expected=false;vc::require(c->exporting.compare_exchange_strong(expected,true),"export already running",VC_BUSY);
    struct Reset{std::atomic<bool>& a;~Reset(){a=false;}}reset{c->exporting};
    auto s=c->snapshot();vc::require(cfg->start<s->duration,"empty export");
    auto range=*cfg;if(c->flags&VC_CPU_ONLY)range.prefer_hardware=0;if(!range.duration)range.duration=s->duration-range.start;vc::require(range.duration<=s->duration-range.start,"export range exceeds timeline");
    vc::Session session(c->pool,c->flags,c->reader_limit,c->avx);vc::export_media(session,*s,path,range,cb,user);
});}
int thumbnail(vc_context* c,vc_id id,vc_time t,uint32_t w,uint32_t h,vc_frame** out){return guard([&]{vc::require(c&&out,"invalid thumbnail request");*out=nullptr;auto s=c->snapshot();auto it=s->sources.find(id);vc::require(it!=s->sources.end(),"source not found",VC_NOT_FOUND);std::lock_guard lock(c->sync_mutex);*out=new vc_frame{c->sync->thumbnail(it->second,t,w,h)};});}
int waveform(vc_context* c,vc_id id,vc_time start,vc_time duration,uint32_t bins,float* out){return guard([&]{
    vc::require(c&&out&&bins>0&&bins<=8192&&vc::valid_time(start)&&duration>0&&duration<=60LL*1000000&&start<=vc::max_time-duration,"invalid waveform range (max 60s per request)");
    auto s=c->snapshot();auto it=s->sources.find(id);vc::require(it!=s->sources.end(),"source not found",VC_NOT_FOUND);vc::require(it->second.info.audio,"source has no audio");
    std::lock_guard lock(c->sync_mutex);std::fill_n(out,bins,0.f);uint64_t first=vc::time_sample(start),total=std::max<uint64_t>(1,vc::time_sample(duration));std::vector<float> buffer(48000*2);
    for(uint64_t offset=0;offset<total;offset+=48000){uint32_t n=uint32_t(std::min<uint64_t>(48000,total-offset));c->sync->source_audio(it->second,first+offset,n,buffer.data());for(uint32_t i=0;i<n;++i){auto b=std::min<uint64_t>(bins-1,(offset+i)*bins/total);out[b]=std::max(out[b],std::max(std::abs(buffer[i*2]),std::abs(buffer[i*2+1])));}}
});}
int stats(vc_context* c,vc_stats* out){return guard([&]{vc::require(c,"null context");check_struct(out);auto s=c->snapshot();*out={sizeof(*out),uint32_t(s->sources.size()),uint32_t(s->clips.size()),c->reader_limit,s->revision,c->cache_budget,c->pool->bytes(),c->latest,c->completed,c->discarded};});}
int add_clips(vc_context* c,const vc_clip_desc* clips,size_t count,vc_id* ids){return guard([&]{
    vc::require(c&&clips&&ids&&count&&count<=100000,"invalid bulk clip request");std::vector<vc_id> added;added.reserve(count);
    c->mutate([&](vc::Snapshot& s){vc::require(count<=100000-s.clips.size(),"clip limit");for(size_t i=0;i<count;++i)vc::validate_clip(s,clips[i]);s.clips.reserve(s.clips.size()+count);for(size_t i=0;i<count;++i){auto n=c->next++;s.clips.push_back({n,clips[i],{}});added.push_back(n);}});
    std::copy(added.begin(),added.end(),ids);
});}
const vc_api table={VC_ABI_VERSION,sizeof(vc_api),VC_VERSION,error_text,get_hardware,create,destroy,import_file,test_source,source_info,add_clip,update_clip,remove_clip,keyframe,clear_keys,duration,render,frame_info,release_frame,request_preview,poll_preview,mix_audio,audio_start,audio_stop,audio_position,export_mp4,thumbnail,waveform,stats,add_clips};
}
extern "C" VC_API const vc_api* vc_get_api(uint32_t abi){return abi==VC_ABI_VERSION?&table:nullptr;}
