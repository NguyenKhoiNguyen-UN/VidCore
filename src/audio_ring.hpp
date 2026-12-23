#pragma once
#include <atomic>
#include <algorithm>
#include <cstring>
#include <vector>
#include <cstdint>
namespace vc {
// Single producer and single consumer. Absolute sample indices allow the
// consumer to advance over silence on underrun and let producer skip late data.
class AudioRing{
    std::vector<float> data_;
    uint64_t capacity_;
    alignas(64) std::atomic<uint64_t> read_{0};
    alignas(64) std::atomic<uint64_t> write_{0};
public:
    explicit AudioRing(uint64_t frames):data_(size_t(frames)*2),capacity_(frames){}
    uint64_t read_pos()const{return read_.load(std::memory_order_acquire);}
    uint64_t write_pos()const{return write_.load(std::memory_order_acquire);}
    uint64_t available()const {auto r=read_pos(),w=write_pos();return w>r?w-r:0;}
    uint64_t capacity()const{return capacity_;}
    // Producer uses the absolute position returned by max(read_pos,write_pos).
    // If the consumer advanced during generation, skip the stale prefix.
    void push(uint64_t first,const float* in,uint32_t n){
        auto r=read_pos(),w=write_pos(),base=std::max(r,w);
        if(first+n<=base)return;
        if(first<base){uint64_t skip=base-first;first=base;in+=size_t(skip)*2;n-=uint32_t(skip);}
        if(first!=base)return;
        n=uint32_t(std::min<uint64_t>(n,capacity_-(base-r)));
        auto offset=base%capacity_;auto a=std::min<uint64_t>(n,capacity_-offset);
        std::memcpy(data_.data()+size_t(offset)*2,in,size_t(a)*2*sizeof(float));
        if(a<n)std::memcpy(data_.data(),in+size_t(a)*2,size_t(n-a)*2*sizeof(float));
        write_.store(base+n,std::memory_order_release);
    }
    uint32_t pop(float* out,uint32_t n){
        auto r=read_pos(),w=write_pos();uint32_t take=uint32_t(std::min<uint64_t>(n,w>r?w-r:0));
        auto offset=r%capacity_,a=std::min<uint64_t>(take,capacity_-offset);
        std::memcpy(out,data_.data()+size_t(offset)*2,size_t(a)*2*sizeof(float));
        if(a<take)std::memcpy(out+size_t(a)*2,data_.data(),size_t(take-a)*2*sizeof(float));
        std::fill(out+size_t(take)*2,out+size_t(n)*2,0.f);
        read_.store(r+n,std::memory_order_release);return take;
    }
};
}
