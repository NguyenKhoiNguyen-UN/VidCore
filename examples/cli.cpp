#include <vidcore/vidcore.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
namespace {
const vc_api* a=vc_get_api(VC_ABI_VERSION);
void check(int result){if(result!=VC_OK)throw std::runtime_error(std::string(a->last_error())+" (code "+std::to_string(result)+")");}
using Context=std::unique_ptr<vc_context,void(*)(vc_context*)>;
using Frame=std::unique_ptr<vc_frame,void(*)(vc_frame*)>;
Context context(bool cpu=false){vc_config c{sizeof(c),cpu?uint32_t(VC_CPU_ONLY):0u,0,0};auto* p=a->create(&c);if(!p)throw std::runtime_error(a->last_error());return Context(p,a->destroy);}
vc_id import(vc_context* c,const std::string& path,vc_media_info& info){vc_id src=0;info.struct_size=sizeof(info);check(a->import_file(c,path.c_str(),&src,&info));return src;}
vc_id insert(vc_context* c,vc_id src,vc_time duration,uint32_t flags,uint32_t track=0){vc_clip_desc desc{sizeof(desc),flags,track,src,0,duration,0,0,0,1,0,1,0,1,1};vc_id id=0;check(a->add_clip(c,&desc,&id));return id;}
int progress(void*,uint64_t done,uint64_t total){if(done==total||done%30==0)std::cout<<"Export "<<done<<"/"<<total<<" frames\n";return 0;}
vc_time time_arg(const std::string& s){double v=std::stod(s);if(!std::isfinite(v)||v<0||v>604800)throw std::runtime_error("invalid seconds");return vc_time(v*1000000);}
void save_ppm(const vc_frame_info& info,const std::string& name){
    auto p=std::filesystem::path(std::u8string(name.begin(),name.end()));if(std::filesystem::exists(p))throw std::runtime_error("output already exists");
    std::ofstream out(p,std::ios::binary);if(!out)throw std::runtime_error("cannot open image output");out<<"P6\n"<<info.width<<" "<<info.height<<"\n255\n";
    for(uint32_t y=0;y<info.height;++y)for(uint32_t x=0;x<info.width;++x){auto* c=info.bgra+size_t(y)*info.stride+x*4;char rgb[]={char(c[2]),char(c[1]),char(c[0])};out.write(rgb,3);}
    if(!out)throw std::runtime_error("image write failed");
}
void print_info(const vc_media_info& i){std::cout<<"Duration: "<<i.duration/1000000.0<<" s\nVideo: "<<i.video_codec<<" "<<i.width<<"x"<<i.height<<" "<<i.fps_num<<"/"<<i.fps_den<<" fps\nAudio: "<<i.audio_codec<<" "<<i.sample_rate<<" Hz "<<i.channels<<" channels\n";}
void usage(){std::cout<<"VidCore "<<VC_VERSION<<" standalone SDK CLI\n"
    <<"  hardware\n  probe <input>\n  thumbnail <input> <seconds> <output.ppm>\n"
    <<"  demo-export <output.mp4> [--cpu]\n  transcode <input> <output.mp4> [--cpu]\n  play-audio <input>\n"
    <<"Outputs must not exist. Run from the extracted portable folder.\n";}
int run(const std::vector<std::string>& args){
    try{
        if(args.size()<2){usage();return 0;}const auto& cmd=args[1];
        if(cmd=="hardware"){
            vc_hardware h{};h.struct_size=sizeof(h);check(a->hardware(&h));
            std::cout<<"VidCore "<<a->version<<" ABI "<<a->abi_version<<"\nLogical CPUs: "<<h.logical_threads<<"\nPhysical RAM: "<<h.physical_memory_mb<<" MiB\nAVX2: "<<h.avx2<<" SSE4.2: "<<h.sse42<<"\nGPU: "<<h.adapter<<" D3D11: "<<h.d3d11<<"\nD3D11VA candidate: "<<h.d3d11va_candidate<<" (codec/driver pending actual frame decode)\nFFmpeg: "<<h.codec_version<<" WASAPI compiled: "<<h.wasapi<<"\n";return 0;
        }
        bool cpu=!args.empty()&&args.back()=="--cpu";auto c=context(cpu);vc_media_info i{};
        if(cmd=="probe"&&args.size()==3){import(c.get(),args[2],i);print_info(i);return 0;}
        if(cmd=="thumbnail"&&args.size()==5){
            auto src=import(c.get(),args[2],i);if(!i.video)throw std::runtime_error("no video");
            uint32_t w=640,h=std::clamp<uint32_t>(uint32_t(double(w)*i.height/std::max(1u,i.width)),1,2160);
            vc_frame* raw=nullptr;check(a->thumbnail(c.get(),src,time_arg(args[3]),w,h,&raw));Frame f(raw,a->release_frame);vc_frame_info fi{};fi.struct_size=sizeof(fi);check(a->frame_info(f.get(),&fi));save_ppm(fi,args[4]);std::cout<<"Decoded source: "<<((fi.decode_flags&VC_DECODE_D3D11VA)?"D3D11VA":"CPU")<<"\n";return 0;
        }
        if(cmd=="demo-export"&&(args.size()==3||(args.size()==4&&cpu))){
            vc_id s=0;check(a->add_test_source(c.get(),1280,720,3000000,&s));auto id=insert(c.get(),s,3000000,VC_VIDEO|VC_AUDIO);
            vc_keyframe k{0,VC_PARAM_SATURATION,0,0},k2{3000000,VC_PARAM_SATURATION,2,1};check(a->set_keyframe(c.get(),id,&k));check(a->set_keyframe(c.get(),id,&k2));
            vc_export_config cfg{sizeof(cfg),1280,720,30,1,3000000,128000,cpu?0u:1u,0,0};check(a->export_mp4(c.get(),args[2].c_str(),&cfg,progress,nullptr));return 0;
        }
        if(cmd=="transcode"&&(args.size()==4||(args.size()==5&&cpu))){
            auto src=import(c.get(),args[2],i);if(i.duration<=0)throw std::runtime_error("unknown duration");print_info(i);insert(c.get(),src,i.duration,(i.video?VC_VIDEO:0)|(i.audio?VC_AUDIO:0));
            vc_export_config cfg{sizeof(cfg),1280,720,30,1,3000000,128000,cpu?0u:1u,0,0};check(a->export_mp4(c.get(),args[3].c_str(),&cfg,progress,nullptr));return 0;
        }
        if(cmd=="play-audio"&&args.size()==3){
            auto src=import(c.get(),args[2],i);if(!i.audio||i.duration<=0)throw std::runtime_error("missing audio/duration");insert(c.get(),src,i.duration,VC_AUDIO);check(a->audio_start(c.get(),0));
            auto limit=std::chrono::steady_clock::now()+std::chrono::microseconds(i.duration)+std::chrono::seconds(2);
            while(a->audio_position(c.get())<i.duration&&std::chrono::steady_clock::now()<limit)std::this_thread::sleep_for(std::chrono::milliseconds(50));
            if(a->audio_position(c.get())<i.duration)throw std::runtime_error("audio playback stopped early");
            check(a->audio_stop(c.get()));return 0;
        }
        usage();return 2;
    }catch(const std::exception& e){std::cerr<<"Error: "<<e.what()<<"\n";return 1;}
}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
    std::vector<std::string> args;
    for(int i=0;i<argc;++i){int n=WideCharToMultiByte(CP_UTF8,0,argv[i],-1,nullptr,0,nullptr,nullptr);if(n<=0)return 2;std::string s(size_t(n),0);WideCharToMultiByte(CP_UTF8,0,argv[i],-1,s.data(),n,nullptr,nullptr);s.pop_back();args.push_back(std::move(s));}
    return run(args);
}
#else
int main(int argc,char** argv){return run(std::vector<std::string>(argv,argv+argc));}
#endif
