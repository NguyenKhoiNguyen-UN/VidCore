#include "internal.hpp"
namespace vc {
void compose_cpu(const std::vector<Layer>& layers,Frame& out){
    for(const auto& layer:layers){
        auto& f=*layer.frame;auto p=layer.p; if(p.opacity<=0)continue;
        const float fit=std::min(float(out.w)/f.w,float(out.h)/f.h)*p.scale;
        if(!(fit>0))continue;
        const float rad=p.rotation*0.0174532925199433f,co=std::cos(rad)/fit,si=std::sin(rad)/fit;
        const float cx=out.w*(.5f+p.x),cy=out.h*(.5f+p.y);
        if(f.w==out.w&&f.h==out.h&&p.x==0&&p.y==0&&p.scale==1&&p.rotation==0&&p.opacity==1&&p.brightness==0&&p.saturation==1){
            // Decoded video and generated test frames are opaque in v0.1.
            std::memcpy(out.data.data(),f.data.data(),out.data.size());continue;
        }
        for(uint32_t y=0;y<out.h;++y){
            float dy=float(y)+.5f-cy,dx=.5f-cx;
            float sx=co*dx+si*dy+f.w*.5f,sy=-si*dx+co*dy+f.h*.5f;
            for(uint32_t x=0;x<out.w;++x,sx+=co,sy-=si){
                if(sx<0||sy<0||sx>=f.w||sy>=f.h)continue;
                const auto* in=f.data.data()+(size_t(uint32_t(sy))*f.w+uint32_t(sx))*4;
                auto* d=out.data.data()+(size_t(y)*out.w+x)*4;
                const float alpha=p.opacity*(in[3]/255.f);
                const float lum=.0722f*in[0]+.7152f*in[1]+.2126f*in[2];
                for(int k=0;k<3;++k){float v=std::clamp(lum+(in[k]-lum)*p.saturation+255*p.brightness,0.f,255.f);d[k]=uint8_t(std::clamp(v*alpha+d[k]*(1-alpha)+.5f,0.f,255.f));}
                d[3]=255;
            }
        }
    }
}
}
