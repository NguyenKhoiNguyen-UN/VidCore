#include <immintrin.h>
#include <cstddef>
namespace vc{
void mix_add_avx(float* o,const float* in,size_t n,float gain){
    size_t i=0;auto g=_mm256_set1_ps(gain);
    for(;i+8<=n;i+=8)_mm256_storeu_ps(o+i,_mm256_add_ps(_mm256_loadu_ps(o+i),_mm256_mul_ps(_mm256_loadu_ps(in+i),g)));
    for(;i<n;++i)o[i]+=in[i]*gain;
}
}
