#include "internal.hpp"
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#elif defined(__linux__)
#include <unistd.h>
#endif
namespace vc {
CpuCaps cpu_caps(){
    CpuCaps x;x.threads=std::max(1u,std::thread::hardware_concurrency());
#if defined(_WIN32)
    MEMORYSTATUSEX m{};m.dwLength=sizeof(m);if(GlobalMemoryStatusEx(&m))x.memory=m.ullTotalPhys;
#if defined(_M_X64) || defined(_M_IX86)
    int info[4]{};__cpuid(info,0);int max=info[0];if(max>=1){__cpuid(info,1);x.sse42=(info[2]&(1<<20))!=0;
        if(max>=7&&(info[2]&(1<<27))&&(info[2]&(1<<28))&&(_xgetbv(0)&6)==6){__cpuidex(info,7,0);x.avx2=(info[1]&(1<<5))!=0;}}
#endif
#elif defined(__linux__)
    auto p=sysconf(_SC_PHYS_PAGES),s=sysconf(_SC_PAGE_SIZE);if(p>0&&s>0)x.memory=uint64_t(p)*uint64_t(s);
#if defined(__x86_64__) || defined(__i386__)
    __builtin_cpu_init();x.avx2=__builtin_cpu_supports("avx2");x.sse42=__builtin_cpu_supports("sse4.2");
#endif
#endif
    return x;
}
void mix_add_scalar(float* o,const float* in,size_t n,float gain){for(size_t i=0;i<n;++i)o[i]+=in[i]*gain;}
void mix_add(float* o,const float* in,size_t n,float gain,bool avx){
#if defined(VC_HAVE_AVX_KERNEL)
    if(avx){mix_add_avx(o,in,n,gain);return;}
#else
    (void)avx;
#endif
    mix_add_scalar(o,in,n,gain);
}
}
