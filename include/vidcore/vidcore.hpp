#pragma once
#include <vidcore/vidcore.h>
#include <memory>
#include <stdexcept>
#include <string>
namespace vidcore {
inline const vc_api& api(){
    auto* p=vc_get_api(VC_ABI_VERSION);
    if(!p||p->struct_size<sizeof(vc_api))throw std::runtime_error("Incompatible VidCore ABI");
    return *p;
}
inline void check(int code){if(code!=VC_OK)throw std::runtime_error(std::string(api().last_error())+" (VidCore "+std::to_string(code)+")");}
struct ContextDeleter{void operator()(vc_context* p)const noexcept {if(p){auto* a=vc_get_api(VC_ABI_VERSION);if(a)a->destroy(p);}}};
struct FrameDeleter{void operator()(vc_frame* p)const noexcept {if(p){auto* a=vc_get_api(VC_ABI_VERSION);if(a)a->release_frame(p);}}};
using Context=std::unique_ptr<vc_context,ContextDeleter>;
using Frame=std::unique_ptr<vc_frame,FrameDeleter>;
inline Context create(vc_config cfg={sizeof(vc_config),0,0,0}){auto* c=api().create(&cfg);if(!c)throw std::runtime_error(api().last_error());return Context(c);}
inline vc_clip_desc clip(vc_id source,vc_time start,vc_time length,uint32_t flags=VC_VIDEO|VC_AUDIO){return {sizeof(vc_clip_desc),flags,0,source,start,length,0,0,0,1,0,1,0,1,1};}
inline Frame render(vc_context* context,vc_time time,uint32_t width,uint32_t height){vc_frame* f=nullptr;check(api().render(context,time,width,height,&f));return Frame(f);}
inline vc_frame_info info(const Frame& f){vc_frame_info i{};i.struct_size=sizeof(i);check(api().frame_info(f.get(),&i));return i;}
}
