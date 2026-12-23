#include <vidcore/vidcore.h>
#include <filesystem>
#include <iostream>
#include <vector>
#include <cmath>
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<": "<<#x<<" / "<<a->last_error()<<"\n";return 1;}}while(false)
namespace {
int cancelled(void*,uint64_t done,uint64_t){return done>=2;}
}
int main(){
    auto a=vc_get_api(1);if(!a)return 1;
    vc_hardware h{};h.struct_size=sizeof(h);CHECK(a->hardware(&h)==VC_OK&&h.ffmpeg);
    vc_config cfg{sizeof(cfg),VC_CPU_ONLY,16ull<<20,2};auto c=a->create(&cfg);CHECK(c);
    vc_id src=0,id=0;CHECK(a->add_test_source(c,320,180,1200000,&src)==VC_OK);
    vc_clip_desc clip{sizeof(clip),VC_VIDEO|VC_AUDIO,0,src,0,1200000,0,0,0,1,0,1,0,1,1};CHECK(a->add_clip(c,&clip,&id)==VC_OK);
    vc_export_config out{sizeof(out),320,180,25,1,500000,96000,0,0,1200000};
    std::filesystem::path result="vc-media-test.mp4",cancel="vc-cancel-test.mp4";std::filesystem::remove(result);std::filesystem::remove(cancel);
    CHECK(a->export_mp4(c,cancel.string().c_str(),&out,cancelled,nullptr)==VC_CANCELLED&&!std::filesystem::exists(cancel));
    CHECK(a->export_mp4(c,result.string().c_str(),&out,nullptr,nullptr)==VC_OK&&std::filesystem::file_size(result)>1000);
    CHECK(a->export_mp4(c,result.string().c_str(),&out,nullptr,nullptr)==VC_IO);
    vc_media_info mi{};mi.struct_size=sizeof(mi);vc_id decoded=0;
    CHECK(a->import_file(c,result.string().c_str(),&decoded,&mi)==VC_OK&&mi.video&&mi.audio&&mi.width==320&&mi.height==180&&mi.duration>=1100000);
    vc_frame* f=nullptr;vc_frame_info fi{};fi.struct_size=sizeof(fi);
    CHECK(a->thumbnail(c,decoded,600000,160,90,&f)==VC_OK);CHECK(a->frame_info(f,&fi)==VC_OK&&fi.bgra[0]>80);a->release_frame(f);
    CHECK(a->thumbnail(c,decoded,200000,160,90,&f)==VC_OK);a->release_frame(f);
    CHECK(a->remove_clip(c,id)==VC_OK);
    clip.source=decoded;clip.duration=1000000;CHECK(a->add_clip(c,&clip,&id)==VC_OK);
    std::vector<float> audio(4800*2);CHECK(a->mix_audio(c,300000,4800,audio.data())==VC_OK);float peak=0;for(float x:audio)peak=std::max(peak,std::abs(x));CHECK(peak>.03f&&peak<.5f);
    a->destroy(c);
    // Windows can try D3D11 composition + D3D11VA decode, but a VM may
    // legitimately fall back to CPU. Require a valid frame, report backend.
    vc_config automatic{sizeof(automatic),0,16ull<<20,2};c=a->create(&automatic);CHECK(c);
    CHECK(a->import_file(c,result.string().c_str(),&decoded,&mi)==VC_OK);clip.source=decoded;clip.brightness=.05f;CHECK(a->add_clip(c,&clip,&id)==VC_OK);
    CHECK(a->render(c,400000,320,180,&f)==VC_OK&&a->frame_info(f,&fi)==VC_OK);
    std::cout<<"Automatic backend: "<<(fi.render_backend==VC_RENDER_D3D11?"D3D11":"CPU")<<" decode flags="<<fi.decode_flags<<"\n";a->release_frame(f);a->destroy(c);
    std::filesystem::remove(result);std::cout<<"PASS real H.264/AAC MP4 export, cancellation, import, seek, decode and audio mix\n";
}
