#include "internal.hpp"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libavutil/version.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}
namespace vc {
namespace {
constexpr AVRational micros{1,1000000}, samples{1,48000};
std::string ff_error(int rc){char b[AV_ERROR_MAX_STRING_SIZE]{};av_strerror(rc,b,sizeof(b));return b;}
void ffcheck(int rc,const char* what){if(rc<0)throw Error(VC_IO,std::string(what)+": "+ff_error(rc));}
struct FormatClose{void operator()(AVFormatContext* p)const{avformat_close_input(&p);}};
struct CodecFree{void operator()(AVCodecContext* p)const{avcodec_free_context(&p);}};
struct FrameFree{void operator()(AVFrame* p)const{av_frame_free(&p);}};
struct PacketFree{void operator()(AVPacket* p)const{av_packet_free(&p);}};
struct SwsFree{void operator()(SwsContext* p)const{sws_freeContext(p);}};
struct SwrFree{void operator()(SwrContext* p)const{swr_free(&p);}};
using FormatPtr=std::unique_ptr<AVFormatContext,FormatClose>;
using CodecPtr=std::unique_ptr<AVCodecContext,CodecFree>;
using AvFramePtr=std::unique_ptr<AVFrame,FrameFree>;
using PacketPtr=std::unique_ptr<AVPacket,PacketFree>;
using SwsPtr=std::unique_ptr<SwsContext,SwsFree>;
using SwrPtr=std::unique_ptr<SwrContext,SwrFree>;
AvFramePtr frame(){AvFramePtr f(av_frame_alloc());require(bool(f),"AVFrame allocation failed",VC_FAILED);return f;}
PacketPtr packet(){PacketPtr p(av_packet_alloc());require(bool(p),"AVPacket allocation failed",VC_FAILED);return p;}
CodecPtr codec_context(const AVCodec* codec){CodecPtr p(avcodec_alloc_context3(codec));require(bool(p),"codec allocation failed",VC_FAILED);return p;}
std::string utf8_path(const std::filesystem::path& p){auto s=p.u8string();return std::string(s.begin(),s.end());}
std::filesystem::path path_utf8(const std::string& p){return std::filesystem::path(std::u8string(p.begin(),p.end()));}
FormatPtr input(const std::string& path){
    // Convert to an absolute regular local path; block network protocols and
    // restrict demuxers to ordinary media containers (no playlists/concat).
    auto local=std::filesystem::absolute(path_utf8(path));require(std::filesystem::is_regular_file(local),"input file missing",VC_IO);
    auto name=utf8_path(local);AVFormatContext* raw=nullptr;AVDictionary* opts=nullptr;
    av_dict_set(&opts,"protocol_whitelist","file",0);
    av_dict_set(&opts,"format_whitelist","mov,mp4,m4a,3gp,3g2,mj2,matroska,webm,avi,wav,mp3,ogg,flac,aac,mpegts,mpeg,asf",0);
    av_dict_set(&opts,"probesize","8000000",0);
    av_dict_set(&opts,"analyzeduration","5000000",0);
    int rc=avformat_open_input(&raw,name.c_str(),nullptr,&opts);av_dict_free(&opts);FormatPtr fmt(raw);ffcheck(rc,"open media");
    ffcheck(avformat_find_stream_info(fmt.get(),nullptr),"read stream info");return fmt;
}
int stream_index(AVFormatContext* f,AVMediaType type){return av_find_best_stream(f,type,-1,-1,nullptr,0);}
vc_time get_epoch(AVFormatContext* f){
    if(f->start_time!=AV_NOPTS_VALUE)return f->start_time;
    vc_time first=std::numeric_limits<vc_time>::max();
    for(unsigned i=0;i<f->nb_streams;++i){auto* s=f->streams[i];if(s->start_time!=AV_NOPTS_VALUE)first=std::min(first,av_rescale_q(s->start_time,s->time_base,micros));}
    return first==std::numeric_limits<vc_time>::max()?0:first;
}
class Decoder{
    FormatPtr fmt_;
    CodecPtr ctx_;
    PacketPtr packet_=packet();
    int index_=-1;
    bool eof_=false,flushed_=false,pending_=false;
    vc_time epoch_=0,next_ts_=0;
    static AVPixelFormat choose(AVCodecContext*,const AVPixelFormat* p){
        for(auto i=p;*i!=AV_PIX_FMT_NONE;++i)if(*i==AV_PIX_FMT_D3D11)return *i;
        for(auto i=p;*i!=AV_PIX_FMT_NONE;++i){auto* d=av_pix_fmt_desc_get(*i);if(d&&!(d->flags&AV_PIX_FMT_FLAG_HWACCEL))return *i;}
        return AV_PIX_FMT_NONE;
    }
public:
    Decoder(const std::string& path,AVMediaType type,bool hw){
        fmt_=input(path);index_=stream_index(fmt_.get(),type);require(index_>=0,"stream missing",VC_NOT_FOUND);
        auto* stream=fmt_->streams[index_];const AVCodec* dec=avcodec_find_decoder(stream->codecpar->codec_id);
        require(dec,"decoder unavailable",VC_UNSUPPORTED);ctx_=codec_context(dec);
        ffcheck(avcodec_parameters_to_context(ctx_.get(),stream->codecpar),"decoder parameters");
        ctx_->pkt_timebase=stream->time_base;ctx_->thread_count=type==AVMEDIA_TYPE_VIDEO?2:1;
#if defined(_WIN32)
        if(hw&&type==AVMEDIA_TYPE_VIDEO){
            bool supported=false;
            for(int i=0;;++i){auto* cfg=avcodec_get_hw_config(dec,i);if(!cfg)break;if(cfg->device_type==AV_HWDEVICE_TYPE_D3D11VA&&(cfg->methods&AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)&&cfg->pix_fmt==AV_PIX_FMT_D3D11){supported=true;break;}}
            if(supported){AVBufferRef* device=nullptr;
                if(av_hwdevice_ctx_create(&device,AV_HWDEVICE_TYPE_D3D11VA,nullptr,nullptr,0)>=0){ctx_->hw_device_ctx=device;ctx_->get_format=choose;ctx_->thread_count=1;}}
        }
#else
        (void)hw;
#endif
        ffcheck(avcodec_open2(ctx_.get(),dec,nullptr),"open decoder");
        epoch_=get_epoch(fmt_.get());
    }
    AVCodecContext* ctx()const{return ctx_.get();}
    AVStream* stream()const{return fmt_->streams[index_];}
    vc_time ts(const AVFrame& f)const{return f.best_effort_timestamp==AV_NOPTS_VALUE?next_ts_:av_rescale_q(f.best_effort_timestamp,stream()->time_base,micros)-epoch_;}
    void seek(vc_time t){
        auto target=av_rescale_q(t+epoch_,micros,stream()->time_base);
        ffcheck(av_seek_frame(fmt_.get(),index_,target,AVSEEK_FLAG_BACKWARD),"seek media");
        avcodec_flush_buffers(ctx_.get());av_packet_unref(packet_.get());pending_=eof_=flushed_=false;next_ts_=t;
    }
    bool next(AVFrame& f,const Cancel& c){
        av_frame_unref(&f);
        for(;;){
            check_cancel(c);
            int rc=avcodec_receive_frame(ctx_.get(),&f);
            if(rc==0){vc_time at=ts(f);vc_time step=33333;
                if(f.nb_samples>0&&f.sample_rate>0)step=av_rescale_q(f.nb_samples,AVRational{1,f.sample_rate},micros);
                else if(f.duration>0)step=av_rescale_q(f.duration,stream()->time_base,micros);
                next_ts_=at+std::max<vc_time>(step,1);
                // Preserve synthetic fallback timestamp with the stream basis.
                if(f.best_effort_timestamp==AV_NOPTS_VALUE)f.best_effort_timestamp=av_rescale_q(at+epoch_,micros,stream()->time_base);
                return true;
            }
            if(rc==AVERROR_EOF)return false;
            if(rc!=AVERROR(EAGAIN))ffcheck(rc,"decode frame");
            if(pending_){rc=avcodec_send_packet(ctx_.get(),packet_.get());if(rc==AVERROR(EAGAIN))throw Error(VC_IO,"decoder made no progress");ffcheck(rc,"feed decoder");av_packet_unref(packet_.get());pending_=false;continue;}
            if(eof_){if(flushed_)return false;rc=avcodec_send_packet(ctx_.get(),nullptr);if(rc!=AVERROR_EOF)ffcheck(rc,"flush decoder");flushed_=true;continue;}
            for(;;){check_cancel(c);rc=av_read_frame(fmt_.get(),packet_.get());if(rc==AVERROR_EOF){eof_=true;break;}ffcheck(rc,"read packet");
                if(packet_->stream_index==index_){pending_=true;break;}av_packet_unref(packet_.get());}
        }
    }
};
class FileReader final:public Reader{
    Source source_;bool hw_;
    std::unique_ptr<Decoder> video_,audio_;
    AvFramePtr before_=frame(),after_=frame(),temp_=frame();
    bool have_before_=false,have_after_=false,video_eof_=false;
    vc_time last_video_=-1;
    SwsPtr sws_;
    uint64_t audio_chunk_=UINT64_MAX;
    std::vector<float> audio_cache_;
    void reset_video(bool hw){video_=std::make_unique<Decoder>(source_.path,AVMEDIA_TYPE_VIDEO,hw);have_before_=have_after_=video_eof_=false;last_video_=-1;}
    void seek_video(vc_time t){video_->seek(t);av_frame_unref(before_.get());av_frame_unref(after_.get());have_before_=have_after_=video_eof_=false;}
    FramePtr decode_video(vc_time t,uint32_t w,uint32_t h,FramePool& pool,const Cancel& cancel){
        if(!video_)reset_video(hw_);
        if((last_video_<0&&t>300000)||(last_video_>=0&&(t<last_video_||t-last_video_>1500000)))seek_video(t);
        // Hold the most recent frame at or before the desired presentation time,
        // and one lookahead frame. No fixed-FPS seeking assumptions.
        while(!video_eof_){
            if(have_after_&&video_->ts(*after_)>t)break;
            if(have_after_){av_frame_unref(before_.get());av_frame_move_ref(before_.get(),after_.get());have_before_=true;have_after_=false;}
            if(!video_->next(*after_,cancel)){video_eof_=true;break;}
            have_after_=true;
        }
        last_video_=t;AVFrame* src=have_before_?before_.get():have_after_?after_.get():nullptr;require(src,"no decoded frame",VC_IO);
        const bool was_hardware=src->format==AV_PIX_FMT_D3D11;
        if(was_hardware||src->hw_frames_ctx){
            av_frame_unref(temp_.get());ffcheck(av_hwframe_transfer_data(temp_.get(),src,0),"download hardware frame");ffcheck(av_frame_copy_props(temp_.get(),src),"copy frame properties");src=temp_.get();
        }
        auto out=pool.get(w,h);out->ts=t;out->decode_flags=was_hardware?VC_DECODE_D3D11VA:VC_DECODE_SOFTWARE;
        auto* sws=sws_getCachedContext(sws_.release(),src->width,src->height,AVPixelFormat(src->format),int(w),int(h),AV_PIX_FMT_BGRA,SWS_FAST_BILINEAR,nullptr,nullptr,nullptr);
        require(sws,"create pixel converter",VC_FAILED);sws_.reset(sws);
        // Preserve matrix/range where known; output is opaque SDR BGRA.
        int matrix=src->colorspace==AVCOL_SPC_BT709?SWS_CS_ITU709:src->colorspace==AVCOL_SPC_BT2020_NCL?SWS_CS_BT2020:SWS_CS_ITU601;
        const int* coefficients=sws_getCoefficients(matrix);
        sws_setColorspaceDetails(sws,coefficients,src->color_range==AVCOL_RANGE_JPEG,coefficients,1,0,1<<16,1<<16);
        uint8_t* dst[]={out->data.data(),nullptr,nullptr,nullptr};int stride[]={int(w*4),0,0,0};
        require(sws_scale(sws,src->data,src->linesize,0,src->height,dst,stride)==int(h),"scale failed",VC_IO);
        for(size_t i=3;i<out->data.size();i+=4)out->data[i]=255;
        return out;
    }
    void chunk(uint64_t base,const Cancel& cancel){
        audio_cache_.assign(48000*2,0.f);audio_chunk_=UINT64_MAX;
        if(source_.info.duration>0&&base>=time_sample(source_.info.duration)){audio_chunk_=base;return;}
        if(!audio_)audio_=std::make_unique<Decoder>(source_.path,AVMEDIA_TYPE_AUDIO,false);
        vc_time target=sample_time(base);audio_->seek(std::max<vc_time>(0,target-150000));
        auto f=frame();SwrPtr swr;int64_t next=-1;int in_rate=0;AVSampleFormat in_fmt=AV_SAMPLE_FMT_NONE;
        std::vector<float> converted;
        while(audio_->next(*f,cancel)){
            check_cancel(cancel);require(f->sample_rate>0&&f->ch_layout.nb_channels>0,"invalid audio frame",VC_IO);
            if(!swr||in_rate!=f->sample_rate||in_fmt!=AVSampleFormat(f->format)){
                SwrContext* raw=nullptr;AVChannelLayout stereo=AV_CHANNEL_LAYOUT_STEREO;
                auto layout=f->ch_layout;
                int rc=swr_alloc_set_opts2(&raw,&stereo,AV_SAMPLE_FMT_FLT,48000,&layout,AVSampleFormat(f->format),f->sample_rate,0,nullptr);swr.reset(raw);ffcheck(rc,"create resampler");ffcheck(swr_init(swr.get()),"initialize resampler");in_rate=f->sample_rate;in_fmt=AVSampleFormat(f->format);next=-1;
            }
            int64_t pts=av_rescale_q(audio_->ts(*f),micros,samples);
            int64_t delay=swr_get_delay(swr.get(),in_rate);int64_t estimate=av_rescale_rnd(delay+f->nb_samples,48000,in_rate,AV_ROUND_UP);
            require(estimate>0&&estimate<=480000,"audio frame too large",VC_IO);
            if(next<0||std::abs(next-pts)>9600)next=pts-av_rescale_rnd(delay,48000,in_rate,AV_ROUND_NEAR_INF);
            converted.resize(size_t(estimate)*2);uint8_t* dst[]={reinterpret_cast<uint8_t*>(converted.data())};
            // FFmpeg uses a read-only array of plane pointers.
            std::vector<const uint8_t*> planes(size_t(av_sample_fmt_is_planar(AVSampleFormat(f->format))?f->ch_layout.nb_channels:1));
            for(size_t i=0;i<planes.size();++i)planes[i]=f->extended_data[i];
            int n=swr_convert(swr.get(),dst,int(estimate),planes.data(),f->nb_samples);ffcheck(n,"resample audio");
            int64_t begin=std::max<int64_t>(next,int64_t(base)),end=std::min<int64_t>(next+n,int64_t(base+48000));
            if(begin<end)std::memcpy(audio_cache_.data()+(begin-int64_t(base))*2,converted.data()+(begin-next)*2,size_t(end-begin)*2*sizeof(float));
            next+=n;if(next>=int64_t(base+48000))break;
        }
        audio_chunk_=base;
    }
public:
    FileReader(Source s,bool hw):source_(std::move(s)),hw_(hw){}
    FramePtr video(vc_time t,uint32_t w,uint32_t h,FramePool& pool,const Cancel& c)override{
        try{return decode_video(t,w,h,pool,c);}catch(const Error& e){
            // Cancelled seek/decoder can leave lookahead stale; reset lazily.
            if(e.code==VC_CANCELLED){video_.reset();last_video_=-1;throw;}
            if(!hw_)throw;hw_=false;video_.reset();last_video_=-1;return decode_video(t,w,h,pool,c);
        }
    }
    void audio(uint64_t first,uint32_t n,float* out,const Cancel& c)override{
        std::fill_n(out,size_t(n)*2,0.f);
        uint32_t offset=0;
        while(offset<n){check_cancel(c);uint64_t pos=first+offset,base=(pos/48000)*48000;
            if(audio_chunk_!=base)chunk(base,c);uint32_t take=std::min(n-offset,uint32_t(base+48000-pos));
            std::memcpy(out+size_t(offset)*2,audio_cache_.data()+size_t(pos-base)*2,size_t(take)*2*sizeof(float));offset+=take;}
    }
};
struct Output{
    AVFormatContext* p=nullptr;
    ~Output(){if(p){if(p->pb)avio_closep(&p->pb);avformat_free_context(p);}}
};
struct TempFile{
    std::filesystem::path path;bool keep=false;
    ~TempFile(){if(!keep){std::error_code e;std::filesystem::remove(path,e);}}
};
CodecPtr make_video_encoder(const vc_export_config& cfg,bool hardware){
    std::vector<std::pair<const char*,bool>> candidates;
#ifdef _WIN32
    if(hardware)candidates.emplace_back("h264_mf",true);
    candidates.emplace_back("h264_mf",false);
#else
    (void)hardware;
#endif
    candidates.emplace_back("libopenh264",false);
    std::string errors;
    for(auto [name,hw]:candidates){
        auto* encoder=avcodec_find_encoder_by_name(name);if(!encoder)continue;
        auto c=codec_context(encoder);c->width=int(cfg.width);c->height=int(cfg.height);c->time_base={int(cfg.fps_den),int(cfg.fps_num)};c->framerate={int(cfg.fps_num),int(cfg.fps_den)};
        c->pix_fmt=std::strcmp(name,"h264_mf")==0?AV_PIX_FMT_NV12:AV_PIX_FMT_YUV420P;c->bit_rate=cfg.video_bitrate;c->gop_size=std::max(1,int(double(cfg.fps_num)/cfg.fps_den*2));c->max_b_frames=0;c->thread_count=2;c->flags|=AV_CODEC_FLAG_GLOBAL_HEADER;
        c->color_primaries=AVCOL_PRI_BT709;c->color_trc=AVCOL_TRC_BT709;c->colorspace=AVCOL_SPC_BT709;c->color_range=AVCOL_RANGE_MPEG;
        AVDictionary* opts=nullptr;if(std::strcmp(name,"h264_mf")==0)av_dict_set(&opts,"hw_encoding",hw?"1":"0",0);
        int rc=avcodec_open2(c.get(),encoder,&opts);av_dict_free(&opts);if(rc>=0)return c;
        errors+=std::string(name)+(hw?" hardware: ":": ")+ff_error(rc)+"; ";
    }
    throw Error(VC_UNSUPPORTED,"no available H.264 encoder: "+errors);
}
void encode(AVFormatContext* out,AVCodecContext* enc,AVStream* stream,AVFrame* f,AVPacket* pkt){
    ffcheck(avcodec_send_frame(enc,f),"send encoder frame");
    for(;;){int rc=avcodec_receive_packet(enc,pkt);if(rc==AVERROR(EAGAIN)||rc==AVERROR_EOF)break;ffcheck(rc,"receive encoded packet");
        av_packet_rescale_ts(pkt,enc->time_base,stream->time_base);pkt->stream_index=stream->index;
        rc=av_interleaved_write_frame(out,pkt);av_packet_unref(pkt);ffcheck(rc,"write packet");}
}
}
bool media_available(){return true;}
std::string media_version(){return std::string(av_version_info())+" / "+avcodec_license();}
vc_media_info probe_file(const std::string& path){
    auto fmt=input(path);vc_media_info info{};info.struct_size=sizeof(info);
    int v=stream_index(fmt.get(),AVMEDIA_TYPE_VIDEO),a=stream_index(fmt.get(),AVMEDIA_TYPE_AUDIO);
    require(v>=0||a>=0,"no video or audio stream",VC_UNSUPPORTED);
    vc_time dur=fmt->duration!=AV_NOPTS_VALUE?std::max<vc_time>(0,fmt->duration):0;
    if(v>=0){auto* s=fmt->streams[v];auto* p=s->codecpar;require(p->width>0&&p->height>0,"invalid video dimensions",VC_IO);info.video=1;info.width=p->width;info.height=p->height;auto fps=av_guess_frame_rate(fmt.get(),s,nullptr);if(fps.num>0&&fps.den>0){info.fps_num=fps.num;info.fps_den=fps.den;}copy_str(info.video_codec,avcodec_get_name(p->codec_id));if(s->duration!=AV_NOPTS_VALUE)dur=std::max(dur,av_rescale_q(s->duration,s->time_base,micros));}
    if(a>=0){auto* s=fmt->streams[a];auto* p=s->codecpar;info.audio=1;info.sample_rate=std::max(0,p->sample_rate);info.channels=std::max(0,p->ch_layout.nb_channels);copy_str(info.audio_codec,avcodec_get_name(p->codec_id));if(s->duration!=AV_NOPTS_VALUE)dur=std::max(dur,av_rescale_q(s->duration,s->time_base,micros));}
    info.duration=std::clamp(dur,vc_time(0),max_time);return info;
}
std::unique_ptr<Reader> open_reader(const Source& s,bool hw){return std::make_unique<FileReader>(s,hw);}
void export_media(Session& session,const Snapshot& s,const std::string& path,const vc_export_config& cfg,vc_progress_fn cb,void* user){
    auto final=std::filesystem::absolute(path_utf8(path));require(!std::filesystem::exists(final),"output already exists",VC_IO);require(std::filesystem::is_directory(final.parent_path()),"output folder missing",VC_IO);
    auto suffix=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto tmp_name=final.filename().u8string()+u8".part-"+std::u8string(suffix.begin(),suffix.end());
    TempFile temp{final.parent_path()/tmp_name};
    // Use a same-directory temporary file and publish only after muxer completion.
    auto tmp=utf8_path(temp.path);Output output;ffcheck(avformat_alloc_output_context2(&output.p,nullptr,"mp4",tmp.c_str()),"create MP4");require(output.p,"create MP4 failed",VC_FAILED);
    auto video=make_video_encoder(cfg,cfg.prefer_hardware!=0);auto* vs=avformat_new_stream(output.p,nullptr);require(vs,"allocate video stream",VC_FAILED);vs->time_base=video->time_base;ffcheck(avcodec_parameters_from_context(vs->codecpar,video.get()),"video stream parameters");
    const AVCodec* aac=avcodec_find_encoder(AV_CODEC_ID_AAC);require(aac,"AAC encoder unavailable",VC_UNSUPPORTED);
    auto audio=codec_context(aac);audio->sample_rate=48000;audio->sample_fmt=AV_SAMPLE_FMT_FLTP;audio->time_base={1,48000};audio->bit_rate=cfg.audio_bitrate;AVChannelLayout stereo=AV_CHANNEL_LAYOUT_STEREO;ffcheck(av_channel_layout_copy(&audio->ch_layout,&stereo),"audio channel layout");audio->flags|=AV_CODEC_FLAG_GLOBAL_HEADER;ffcheck(avcodec_open2(audio.get(),aac,nullptr),"open AAC encoder");
    auto* as=avformat_new_stream(output.p,nullptr);require(as,"allocate audio stream",VC_FAILED);as->time_base=audio->time_base;ffcheck(avcodec_parameters_from_context(as->codecpar,audio.get()),"audio stream parameters");
    ffcheck(avio_open(&output.p->pb,tmp.c_str(),AVIO_FLAG_WRITE),"open MP4 output");ffcheck(avformat_write_header(output.p,nullptr),"write MP4 header");
    auto vf=frame(),af=frame();auto pkt=packet();vf->format=video->pix_fmt;vf->width=video->width;vf->height=video->height;vf->color_primaries=video->color_primaries;vf->color_trc=video->color_trc;vf->colorspace=video->colorspace;vf->color_range=video->color_range;ffcheck(av_frame_get_buffer(vf.get(),32),"allocate video frame");
    af->format=audio->sample_fmt;af->sample_rate=audio->sample_rate;af->nb_samples=audio->frame_size>0?audio->frame_size:1024;ffcheck(av_channel_layout_copy(&af->ch_layout,&audio->ch_layout),"frame channel layout");ffcheck(av_frame_get_buffer(af.get(),0),"allocate audio frame");
    SwsPtr sws(sws_getContext(video->width,video->height,AV_PIX_FMT_BGRA,video->width,video->height,video->pix_fmt,SWS_FAST_BILINEAR,nullptr,nullptr,nullptr));require(bool(sws),"allocate encoder converter",VC_FAILED);
    auto* coeff=sws_getCoefficients(SWS_CS_ITU709);sws_setColorspaceDetails(sws.get(),coeff,1,coeff,0,0,1<<16,1<<16);
    const uint64_t frames=uint64_t(av_rescale_rnd(cfg.duration,cfg.fps_num,int64_t(cfg.fps_den)*1000000,AV_ROUND_UP)),audio_samples=time_sample(cfg.duration);
    uint64_t afirst=0;std::vector<float> mixed(size_t(af->nb_samples)*2);
    auto send_audio=[&]{ffcheck(av_frame_make_writable(af.get()),"writable audio frame");std::fill(mixed.begin(),mixed.end(),0);
        uint32_t count=uint32_t(std::min<uint64_t>(af->nb_samples,audio_samples-afirst));if(count)session.mix(s,cfg.start+sample_time(afirst),count,mixed.data());
        auto* left=reinterpret_cast<float*>(af->data[0]);auto* right=reinterpret_cast<float*>(af->data[1]);
        for(int i=0;i<af->nb_samples;++i){left[i]=mixed[i*2];right[i]=mixed[i*2+1];}af->pts=int64_t(afirst);encode(output.p,audio.get(),as,af.get(),pkt.get());afirst+=af->nb_samples;};
    if(cb&&cb(user,0,frames))throw Error(VC_CANCELLED,"export cancelled");
    for(uint64_t i=0;i<frames;++i){
        auto offset=frame_time(i,cfg.fps_num,cfg.fps_den);auto f=session.render(s,cfg.start+offset,cfg.width,cfg.height);
        ffcheck(av_frame_make_writable(vf.get()),"writable video frame");const uint8_t* src[]={f->data.data(),nullptr,nullptr,nullptr};int lines[]={int(f->w*4),0,0,0};require(sws_scale(sws.get(),src,lines,0,int(f->h),vf->data,vf->linesize)==int(f->h),"encode conversion failed",VC_IO);
        vf->pts=int64_t(i);encode(output.p,video.get(),vs,vf.get(),pkt.get());
        const uint64_t through=std::min(audio_samples,time_sample(frame_time(i+1,cfg.fps_num,cfg.fps_den)));
        while(afirst<through)send_audio();
        if(cb&&cb(user,i+1,frames))throw Error(VC_CANCELLED,"export cancelled");
    }
    while(afirst<audio_samples)send_audio();
    encode(output.p,video.get(),vs,nullptr,pkt.get());encode(output.p,audio.get(),as,nullptr,pkt.get());ffcheck(av_write_trailer(output.p),"finish MP4");ffcheck(avio_closep(&output.p->pb),"close MP4");
    require(!std::filesystem::exists(final),"output created during export",VC_IO);
    std::filesystem::rename(temp.path,final);temp.keep=true;
}
}
