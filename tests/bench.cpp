#include <vidcore/vidcore.h>
#include <chrono>
#include <iostream>
#include <vector>
#include <cmath>
int main(){
    auto a=vc_get_api(1);if(!a)return 1;
    vc_config cfg{sizeof(cfg),VC_CPU_ONLY,32ull<<20,2};auto c=a->create(&cfg);if(!c)return 2;
    vc_id src=0,id=0;if(a->add_test_source(c,1280,720,2000000,&src))return 3;
    vc_clip_desc d{sizeof(d),VC_VIDEO|VC_AUDIO,0,src,0,2000000,0,0,0,1,0,1,0,1,1};if(a->add_clip(c,&d,&id))return 4;
    using clock=std::chrono::steady_clock;auto start=clock::now();
    for(int i=0;i<60;++i){vc_frame* f=nullptr;if(a->render(c,i*33333,1280,720,&f))return 5;a->release_frame(f);}
    auto seconds=std::chrono::duration<double>(clock::now()-start).count();std::cout<<"Synthetic 720p CPU render: "<<60/seconds<<" frames/s ("<<seconds*1000/60<<" ms/frame)\n";
    std::vector<float> data(480*2);start=clock::now();for(int i=0;i<200;++i)if(a->mix_audio(c,i*10000,480,data.data()))return 6;
    std::cout<<"200 x 10ms synthetic audio blocks: "<<std::chrono::duration<double,std::milli>(clock::now()-start).count()<<" ms\n";
    vc_stats st{};st.struct_size=sizeof(st);a->stats(c,&st);std::cout<<"Idle frame pool: "<<st.frame_pool_bytes<<" bytes\n";a->destroy(c);
    std::cout<<"Not a real media codec or target laptop benchmark.\n";
}
