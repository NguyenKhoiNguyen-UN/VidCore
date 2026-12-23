#include "internal.hpp"
namespace vc {
FramePtr FramePool::get(uint32_t w,uint32_t h){
    require(valid_size(w,h),"invalid frame dimensions");
    std::unique_ptr<Frame> item;
    const auto n=pixels_bytes(w,h);
    {
        std::lock_guard lock(m_);
        auto it=std::find_if(free_.begin(),free_.end(),[&](auto& p){return p->data.capacity()>=n&&p->data.capacity()<=n*2;});
        if(it!=free_.end()){bytes_-=(*it)->data.capacity();item=std::move(*it);free_.erase(it);}
    }
    if(!item)item=std::make_unique<Frame>();
    item->w=w;item->h=h;item->backend=VC_RENDER_CPU;item->decode_flags=0;item->ts=0;item->revision=0;item->data.resize(size_t(n));
    auto self=weak_from_this();
    return FramePtr(item.release(),[self](Frame* f) noexcept{
        std::unique_ptr<Frame> p(f);
        if(auto pool=self.lock()){try{
            std::lock_guard lock(pool->m_);
            auto n=p->data.capacity();
            if(n<=pool->limit_&&pool->bytes_+n<=pool->limit_&&pool->free_.size()<24){pool->free_.push_back(std::move(p));pool->bytes_+=n;}
        }catch(...){}}
    });
}
void Snapshot::reindex(){
    sorted.resize(clips.size());duration=0;tree_base=1;
    while(tree_base<clips.size())tree_base*=2;
    max_end.assign(tree_base*2,0);
    for(size_t i=0;i<clips.size();++i)sorted[i]=i;
    std::sort(sorted.begin(),sorted.end(),[&](size_t a,size_t b){return clips[a].desc.start<clips[b].desc.start;});
    for(size_t i=0;i<sorted.size();++i){auto& c=clips[sorted[i]].desc;max_end[tree_base+i]=c.start+c.duration;duration=std::max(duration,c.start+c.duration);}
    for(size_t i=tree_base-1;i>0;--i)max_end[i]=std::max(max_end[i*2],max_end[i*2+1]);
}
std::vector<const Clip*> Snapshot::at(vc_time t,vc_time end,uint32_t flags)const{
    std::vector<const Clip*> out;if(sorted.empty())return out;
    size_t hi=size_t(std::lower_bound(sorted.begin(),sorted.end(),end,[&](size_t i,vc_time time){return clips[i].desc.start<time;})-sorted.begin());
    struct Visit{size_t node,lo,hi;};
    std::array<Visit,64> stack{};size_t n=0;stack[n++]={1,0,tree_base};
    while(n){
        auto v=stack[--n];if(v.lo>=hi||max_end[v.node]<=t)continue;
        if(v.node>=tree_base){auto& c=clips[sorted[v.lo]];if(c.desc.flags&flags)out.push_back(&c);continue;}
        size_t mid=(v.lo+v.hi)/2;stack[n++]={v.node*2+1,mid,v.hi};stack[n++]={v.node*2,v.lo,mid};
    }
    std::sort(out.begin(),out.end(),[](auto a,auto b){return a->desc.track!=b->desc.track?a->desc.track<b->desc.track:a->id<b->id;});
    return out;
}
bool valid_parameter(uint32_t p,float x){
    if(!std::isfinite(x))return false;
    switch(p){case VC_PARAM_X:case VC_PARAM_Y:return std::abs(x)<=4;
    case VC_PARAM_SCALE:return x>=0.01f&&x<=16;
    case VC_PARAM_ROTATION:return std::abs(x)<=36000;
    case VC_PARAM_OPACITY:return x>=0&&x<=1;
    case VC_PARAM_BRIGHTNESS:return x>=-1&&x<=1;
    case VC_PARAM_SATURATION:return x>=0&&x<=4;
    case VC_PARAM_GAIN:return x>=0&&x<=8;default:return false;}
}
void validate_clip(const Snapshot& s,const vc_clip_desc& c){
    require(c.struct_size>=sizeof(c),"clip struct_size mismatch");
    auto it=s.sources.find(c.source);require(it!=s.sources.end(),"source not found",VC_NOT_FOUND);
    require(c.flags&&(c.flags&~(VC_VIDEO|VC_AUDIO))==0&&c.track<=65535,"invalid clip flags/track");
    require(!(c.flags&VC_VIDEO)||it->second.info.video,"source has no video");
    require(!(c.flags&VC_AUDIO)||it->second.info.audio,"source has no audio");
    require(valid_time(c.start)&&valid_time(c.duration)&&c.duration>0&&valid_time(c.source_in)&&c.start<=max_time-c.duration&&c.source_in<=max_time-c.duration,"invalid clip range");
    if(it->second.info.duration>0)require(c.source_in+c.duration<=it->second.info.duration,"clip exceeds source duration");
    float values[]={c.x,c.y,c.scale,c.rotation,c.opacity,c.brightness,c.saturation,c.gain};
    for(uint32_t i=0;i<8;++i)require(valid_parameter(i+1,values[i]),"invalid clip parameter");
}
Params evaluate(const Clip& c,vc_time t){
    auto& d=c.desc;Params p{d.x,d.y,d.scale,d.rotation,d.opacity,d.brightness,d.saturation,d.gain};
    float* dest[]={&p.x,&p.y,&p.scale,&p.rotation,&p.opacity,&p.brightness,&p.saturation,&p.gain};
    auto offset=std::clamp(t-d.start,vc_time(0),d.duration);
    for(uint32_t param=1;param<=8;++param){
        auto it=std::lower_bound(c.keys.begin(),c.keys.end(),param,[](auto& k,uint32_t a){return k.parameter<a;});
        auto end=std::upper_bound(it,c.keys.end(),param,[](uint32_t a,auto& k){return a<k.parameter;});
        if(it==end)continue;
        auto right=std::upper_bound(it,end,offset,[](vc_time a,auto& k){return a<k.offset;});
        if(right==it){*dest[param-1]=it->value;continue;}
        auto left=right-1;
        if(right==end||left->interpolation==1){*dest[param-1]=left->value;continue;}
        float f=float(double(offset-left->offset)/double(right->offset-left->offset));
        if(left->interpolation==2)f=f*f*(3-2*f);
        *dest[param-1]=left->value+(right->value-left->value)*f;
    }
    return p;
}
}
