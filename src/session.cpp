#include "internal.hpp"
namespace vc {
namespace {
struct TestReader final:Reader{
    Source src;
    explicit TestReader(Source s):src(std::move(s)){}
    FramePtr video(vc_time t,uint32_t w,uint32_t h,FramePool& pool,const Cancel& cancel)override{
        auto out=pool.get(w,h);out->ts=t;out->decode_flags=VC_DECODE_SYNTHETIC;const uint32_t phase=uint32_t(t/20000);
        constexpr uint8_t bars[8][3]={{210,210,210},{24,190,220},{210,200,25},{30,190,30},{220,30,210},{25,25,225},{210,40,30},{20,20,20}};
        for(uint32_t y=0;y<h;++y){if((y&31)==0)check_cancel(cancel);for(uint32_t x=0;x<w;++x){auto* p=&out->data[(size_t(y)*w+x)*4];auto& b=bars[std::min(7u,x*8/w)];p[0]=b[0];p[1]=b[1];p[2]=b[2];p[3]=255;if(y>h*3/4&&((x+phase)%std::max(1u,w/6))<w/12)p[0]=p[1]=p[2]=240;}}
        return out;
    }
    void audio(uint64_t first,uint32_t count,float* out,const Cancel& cancel)override{
        for(uint32_t i=0;i<count;++i){if((i&1023)==0)check_cancel(cancel);float a=(first+i<time_sample(src.info.duration))?float(.16*std::sin(6.283185307179586*440.0*double((first+i)%48000)/48000)):0;out[i*2]=out[i*2+1]=a;}
    }
};
}
std::unique_ptr<Reader> test_reader(const Source& s){return std::make_unique<TestReader>(s);}
Reader& Session::reader(const Source& s){
    auto it=readers_.find(s.id);if(it!=readers_.end()){it->second.touch=++tick_;return *it->second.reader;}
    if(readers_.size()>=limit_){auto old=std::min_element(readers_.begin(),readers_.end(),[](auto& a,auto& b){return a.second.touch<b.second.touch;});readers_.erase(old);}
    auto r=s.test?test_reader(s):open_reader(s,hw_);
    auto [at,inserted]=readers_.emplace(s.id,Entry{std::move(r),++tick_});(void)inserted;return *at->second.reader;
}
FramePtr Session::thumbnail(const Source& s,vc_time t,uint32_t w,uint32_t h,const Cancel& c){
    require(valid_size(w,h)&&valid_time(t)&&s.info.video,"invalid thumbnail request");
    if(s.info.duration>0)t=std::min(t,s.info.duration-1);
    auto r=reader(s).video(t,w,h,*pool_,c);require(bool(r),"no frame",VC_IO);return r;
}
FramePtr Session::render(const Snapshot& s,vc_time time,uint32_t w,uint32_t h,const Cancel& cancel){
    require(valid_size(w,h)&&valid_time(time),"invalid render request");
    check_cancel(cancel);
    if(last_frame_&&last_frame_->ts==time&&last_frame_->revision==s.revision&&last_frame_->w==w&&last_frame_->h==h)return last_frame_;
    auto output=pool_->get(w,h);output->ts=time;output->revision=s.revision;
    auto clips=s.at(time,time+1,VC_VIDEO);
    // Composite one layer at a time to bound transient memory for dense timelines.
    // GPU implementation batches only a bounded visible set. Very dense scenes
    // use CPU streaming instead of retaining every decoded BGRA layer.
    if(clips.size()>std::min<uint64_t>(8,std::max<uint64_t>(1,(64ull<<20)/pixels_bytes(w,h)))){
        std::fill(output->data.begin(),output->data.end(),0);for(size_t i=3;i<output->data.size();i+=4)output->data[i]=255;
        // compose_cpu preserves the destination; one layer at a time.
        for(auto* clip:clips){check_cancel(cancel);auto p=evaluate(*clip,time);if(p.opacity<=0)continue;
            const auto& src=s.sources.at(clip->desc.source);
            double ratio=double(src.info.width)/std::max(1u,src.info.height);
            uint32_t sw=std::max(1u,uint32_t(std::min(double(w),double(h)*ratio))),sh=std::max(1u,uint32_t(std::min(double(h),double(sw)/ratio)));
            auto f=thumbnail(src,clip->desc.source_in+time-clip->desc.start,sw,sh,cancel);output->decode_flags|=f->decode_flags;compose_cpu({Layer{std::move(f),p}},*output);
        }last_frame_=output;return output;
    }
    std::vector<Layer> layers;layers.reserve(clips.size());
    for(auto* clip:clips){
        check_cancel(cancel);auto p=evaluate(*clip,time);if(p.opacity<=0)continue;const auto& src=s.sources.at(clip->desc.source);
        double ratio=double(src.info.width)/std::max(1u,src.info.height);
        uint32_t sw=std::max(1u,uint32_t(std::min(double(w),double(h)*ratio))),sh=std::max(1u,uint32_t(std::min(double(h),double(sw)/ratio)));
        auto f=thumbnail(src,clip->desc.source_in+time-clip->desc.start,sw,sh,cancel);
        output->decode_flags|=f->decode_flags;layers.push_back({std::move(f),p});
    }
    check_cancel(cancel);
    if(layers.size()==1){
        auto& l=layers.front();auto& p=l.p;
        if(l.frame->w==w&&l.frame->h==h&&p.x==0&&p.y==0&&p.scale==1&&p.rotation==0&&p.opacity==1&&p.brightness==0&&p.saturation==1){
            l.frame->ts=time;l.frame->revision=s.revision;last_frame_=l.frame;return last_frame_;
        }
    }
    if(!(flags_&VC_CPU_ONLY)&&!gpu_tried_){gpu_tried_=true;gpu_=make_gpu();}
    if(gpu_&&gpu_->compose(layers,*output)){output->backend=VC_RENDER_D3D11;last_frame_=output;return output;}
    if(gpu_)gpu_.reset();
    std::fill(output->data.begin(),output->data.end(),0);for(size_t i=3;i<output->data.size();i+=4)output->data[i]=255;
    compose_cpu(layers,*output);last_frame_=output;return output;
}
void Session::source_audio(const Source& s,uint64_t first,uint32_t n,float* data,const Cancel& c){
    require(s.info.audio&&n<=max_audio_frames,"invalid source audio request");
    reader(s).audio(first,n,data,c);
}
void Session::mix(const Snapshot& s,vc_time time,uint32_t n,float* out,const Cancel& cancel){
    require(out&&valid_time(time)&&n>0&&n<=max_audio_frames,"invalid mix request");
    std::fill_n(out,size_t(n)*2,0.f);
    uint64_t first=time_sample(time);auto end=sample_time(first+n)+1;
    auto clips=s.at(time,end,VC_AUDIO);
    std::vector<float> temp;
    for(auto* c:clips){
        check_cancel(cancel);
        uint64_t cs=time_sample(c->desc.start),ce=time_sample(c->desc.start+c->desc.duration);
        auto begin=std::max(first,cs),finish=std::min(first+n,ce);if(begin>=finish)continue;
        uint32_t len=uint32_t(finish-begin);temp.resize(size_t(len)*2);
        auto& src=s.sources.at(c->desc.source);source_audio(src,time_sample(c->desc.source_in)+(begin-cs),len,temp.data(),cancel);
        float* target=out+(begin-first)*2;
        bool animated=std::any_of(c->keys.begin(),c->keys.end(),[](auto& k){return k.parameter==VC_PARAM_GAIN;});
        if(!animated)mix_add(target,temp.data(),size_t(len)*2,c->desc.gain,avx_);
        else for(uint32_t i=0;i<len;++i){float gain=evaluate(*c,sample_time(begin+i)).gain;target[i*2]+=temp[i*2]*gain;target[i*2+1]+=temp[i*2+1]*gain;}
    }
    for(size_t i=0;i<size_t(n)*2;++i)out[i]=std::clamp(out[i],-1.f,1.f);
}
}
