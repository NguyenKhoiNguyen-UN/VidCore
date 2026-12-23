#include <vidcore/vidcore.h>
#include <iostream>
#include <chrono>
#include <cmath>
#include <vector>
#include <thread>
#include <cstring>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<": "<<#x<<" / "<<a->last_error()<<"\n";return 1;}}while(false)
int main(){
    auto a=vc_get_api(1);if(!a)return 1;
    CHECK(!vc_get_api(999)&&a->struct_size==sizeof(vc_api));vc_hardware hardware{};hardware.struct_size=sizeof(hardware);CHECK(a->hardware(&hardware)==VC_OK);
    vc_config config{sizeof(vc_config),VC_CPU_ONLY,8ull<<20,2};auto c=a->create(&config);CHECK(c);
    vc_id src=0;CHECK(a->add_test_source(c,320,180,6000000,&src)==VC_OK);
    vc_media_info mi{};mi.struct_size=sizeof(mi);CHECK(a->source_info(c,src,&mi)==VC_OK&&mi.width==320&&mi.audio==1);
    vc_clip_desc d{sizeof(d),VC_VIDEO|VC_AUDIO,0,src,1000000,3000000,500000,0,0,1,0,1,0,1,1};vc_id clip=0;
    CHECK(a->add_clip(c,&d,&clip)==VC_OK&&a->duration(c)==4000000);
    vc_frame* f=nullptr;vc_frame_info fi{};fi.struct_size=sizeof(fi);
    CHECK(a->render(c,0,320,180,&f)==VC_OK);CHECK(a->frame_info(f,&fi)==VC_OK&&fi.bgra[0]==0&&fi.bgra[3]==255);a->release_frame(f);
    CHECK(a->render(c,1200000,320,180,&f)==VC_OK);CHECK(a->frame_info(f,&fi)==VC_OK&&fi.bgra[0]>0&&fi.stride==1280&&fi.timestamp==1200000&&fi.decode_flags==VC_DECODE_SYNTHETIC);a->release_frame(f);
    vc_keyframe k{0,VC_PARAM_OPACITY,0,0},k2{1000000,VC_PARAM_OPACITY,0,1};CHECK(a->set_keyframe(c,clip,&k)==VC_OK&&a->set_keyframe(c,clip,&k2)==VC_OK);
    CHECK(a->render(c,1500000,320,180,&f)==VC_OK);CHECK(a->frame_info(f,&fi)==VC_OK&&std::abs(int(fi.bgra[0])-105)<=1);a->release_frame(f);
    CHECK(a->clear_keyframes(c,clip,VC_PARAM_OPACITY)==VC_OK);
    std::vector<float> audio(4800*2),peaks(10);CHECK(a->mix_audio(c,0,4800,audio.data())==VC_OK&&audio[100]==0);
    CHECK(a->mix_audio(c,1300000,4800,audio.data())==VC_OK);float peak=0;for(auto value:audio)peak=std::max(peak,std::abs(value));CHECK(peak>.15f&&peak<.17f);
    CHECK(a->waveform(c,src,0,500000,10,peaks.data())==VC_OK&&peaks[0]>.15f);
    uint64_t one=0,two=0;CHECK(a->request_preview(c,1000000,320,180,&one)==VC_OK);CHECK(a->request_preview(c,2000000,320,180,&two)==VC_OK&&two>one);
    CHECK(a->poll_preview(c,one,&f)==VC_CANCELLED);
    bool received=false;
    for(int i=0;i<200;++i){auto result=a->poll_preview(c,two,&f);if(result==VC_OK){received=true;break;}CHECK(result==VC_PENDING);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    CHECK(received&&a->frame_info(f,&fi)==VC_OK&&fi.timestamp==2000000);a->release_frame(f);
    CHECK(a->render(c,0,0,180,&f)==VC_INVALID);CHECK(a->remove_clip(c,clip)==VC_OK&&a->duration(c)==0);
    // Long overlapping clip plus 10k disjoint clips exercises interval pruning.
    vc_id long_src=0;CHECK(a->add_test_source(c,64,36,2000000000,&long_src)==VC_OK);
    std::vector<vc_clip_desc> clips(10001,d);std::vector<vc_id> ids(clips.size());
    for(size_t i=0;i<clips.size();++i){clips[i].source=long_src;clips[i].flags=VC_VIDEO;clips[i].start=vc_time(i)*100000;clips[i].duration=100000;clips[i].source_in=0;}
    clips[0].duration=1000100000;clips[0].track=0;for(size_t i=1;i<clips.size();++i)clips[i].track=1;
    CHECK(a->add_clips(c,clips.data(),clips.size(),ids.data())==VC_OK);
    vc_stats st{};st.struct_size=sizeof(st);CHECK(a->stats(c,&st)==VC_OK&&st.live_clips==10001&&st.preview_requests==2);
    CHECK(a->render(c,999950000,64,36,&f)==VC_OK&&a->frame_info(f,&fi)==VC_OK&&fi.bgra[3]==255);a->release_frame(f);
    d.duration=-1;CHECK(a->add_clip(c,&d,&clip)==VC_INVALID);
    a->destroy(c);
    std::cout<<"PASS ABI, hardware report, timeline, bulk interval index, keyframes, BGRA render, AVX dispatch/mix, waveform, async cancellation and invalid input\n";
}
