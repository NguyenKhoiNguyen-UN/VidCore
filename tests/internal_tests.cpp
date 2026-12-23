#include "internal.hpp"
#include "audio_ring.hpp"
#include <iostream>
#include <random>
#include <set>
int main(){
    vc::Snapshot s;std::mt19937 random(417);
    for(int i=0;i<10000;++i){vc::Clip c{};c.id=i+1;c.desc.start=random()%10000000;c.desc.duration=1+random()%2000000;c.desc.flags=VC_VIDEO;c.desc.track=random()%9;s.clips.push_back(c);}
    s.reindex();
    for(int i=0;i<1000;++i){vc_time t=random()%12000000,end=t+1+random()%200000;auto got=s.at(t,end,VC_VIDEO);std::set<vc_id> want,actual;
        for(auto& c:s.clips)if(c.desc.start<end&&c.desc.start+c.desc.duration>t)want.insert(c.id);
        for(auto* c:got)actual.insert(c->id);if(actual!=want){std::cerr<<"interval index mismatch\n";return 1;}
    }
    float in[19],a[19],b[19];for(size_t i=0;i<19;++i){in[i]=float(i)*.01f;a[i]=b[i]=.1f;}
    vc::mix_add_scalar(a,in,19,.7f);vc::mix_add(b,in,19,.7f,vc::cpu_caps().avx2);
    for(size_t i=0;i<19;++i)if(std::abs(a[i]-b[i])>1e-6f)return 2;
    if(vc::frame_time(30000,30000,1001)!=1001000000)return 3;
    for(uint64_t i=0;i<10000;++i)if(vc::time_sample(vc::sample_time(i))!=i)return 4;
    vc::AudioRing ring(4);float data[8]={1,1,2,2,3,3,4,4},output[8]{};
    ring.push(0,data,4);if(ring.pop(output,3)!=3||output[4]!=3)return 5;
    ring.push(4,data,3);if(ring.pop(output,4)!=4||output[0]!=4||output[6]!=3)return 6;
    if(ring.pop(output,2)!=0||output[0]!=0)return 7;
    ring.push(9,data,2);if(ring.pop(output,2)!=2||output[2]!=2)return 8;
    std::cout<<"PASS randomized interval queries, SIMD scalar parity, rational frame time, audio SPSC ring\n";
}
