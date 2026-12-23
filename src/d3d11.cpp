#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include "internal.hpp"
namespace vc {
namespace {
using Microsoft::WRL::ComPtr;
void hr(HRESULT code,const char* what){if(FAILED(code))throw Error(VC_FAILED,std::string(what)+" HRESULT "+std::to_string(uint32_t(code)));}
struct Device{
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
    Device(){
        D3D_FEATURE_LEVEL level{};
        hr(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&dev,&level,&ctx),"create hardware D3D11 device");
        require(level>=D3D_FEATURE_LEVEL_11_0,"D3D11 feature level 11 required",VC_UNSUPPORTED);
    }
};
constexpr char shader[]=R"(
cbuffer Parameters : register(b0) {
 float2 outSize; float2 srcSize;
 float2 center; float2 inverseRotation;
 float invScale; float opacity; float brightness; float saturation;
};
Texture2D<float4> image:register(t0);
SamplerState linearSampler:register(s0);
float4 vs(uint id:SV_VertexID):SV_Position {
 float2 p=float2((id<<1)&2,id&2);
 return float4(p*float2(2,-2)+float2(-1,1),0,1);
}
float4 ps(float4 position:SV_Position):SV_Target {
 float2 d=position.xy-center;
 float2 xy=float2(inverseRotation.x*d.x+inverseRotation.y*d.y,-inverseRotation.y*d.x+inverseRotation.x*d.y)*invScale+srcSize*0.5;
 if(any(xy<0.0)||any(xy>=srcSize))discard;
 float4 c=image.Sample(linearSampler,xy/srcSize);
 float l=dot(c.rgb,float3(0.2126,0.7152,0.0722));
 c.rgb=saturate(l+(c.rgb-l)*saturation+brightness);
 c.a*=opacity;return c;
}
)";
ComPtr<ID3DBlob> compile(const char* entry,const char* profile){
    ComPtr<ID3DBlob> code,errors;auto r=D3DCompile(shader,sizeof(shader)-1,"VidCore compositor",nullptr,nullptr,entry,profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
    if(FAILED(r)){std::string msg=errors?std::string(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize()):"shader compile failed";throw Error(VC_FAILED,msg);}
    return code;
}
class Compositor final:public Gpu{
    Device d_;
    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> ps_;
    ComPtr<ID3D11BlendState> blend_;
    ComPtr<ID3D11SamplerState> sampler_;
    ComPtr<ID3D11RasterizerState> raster_;
    ComPtr<ID3D11Buffer> constants_;
    ComPtr<ID3D11Texture2D> target_,readback_,source_;
    ComPtr<ID3D11RenderTargetView> rtv_;
    ComPtr<ID3D11ShaderResourceView> srv_;
    uint32_t width_=0,height_=0,sw_=0,sh_=0;
    struct Constants{float out[2],src[2],center[2],rot[2],inv_scale,opacity,brightness,saturation;};
    static_assert(sizeof(Constants)==48);
    D3D11_TEXTURE2D_DESC desc(uint32_t w,uint32_t h){
        D3D11_TEXTURE2D_DESC x{};x.Width=w;x.Height=h;x.MipLevels=1;x.ArraySize=1;x.Format=DXGI_FORMAT_B8G8R8A8_UNORM;x.SampleDesc.Count=1;x.Usage=D3D11_USAGE_DEFAULT;return x;
    }
    void target(uint32_t w,uint32_t h){
        if(width_==w&&height_==h&&rtv_)return;
        d_.ctx->OMSetRenderTargets(0,nullptr,nullptr);rtv_.Reset();target_.Reset();readback_.Reset();
        auto x=desc(w,h);x.BindFlags=D3D11_BIND_RENDER_TARGET;hr(d_.dev->CreateTexture2D(&x,nullptr,&target_),"create render target");hr(d_.dev->CreateRenderTargetView(target_.Get(),nullptr,&rtv_),"create RTV");
        x.BindFlags=0;x.Usage=D3D11_USAGE_STAGING;x.CPUAccessFlags=D3D11_CPU_ACCESS_READ;hr(d_.dev->CreateTexture2D(&x,nullptr,&readback_),"create staging target");
        width_=w;height_=h;
    }
    void source(const Frame& f){
        if(sw_!=f.w||sh_!=f.h||!srv_){srv_.Reset();source_.Reset();auto x=desc(f.w,f.h);x.BindFlags=D3D11_BIND_SHADER_RESOURCE;hr(d_.dev->CreateTexture2D(&x,nullptr,&source_),"create input texture");hr(d_.dev->CreateShaderResourceView(source_.Get(),nullptr,&srv_),"create input SRV");sw_=f.w;sh_=f.h;}
        d_.ctx->UpdateSubresource(source_.Get(),0,nullptr,f.data.data(),f.w*4,0);
    }
public:
    Compositor(){
        auto vs=compile("vs","vs_5_0"),ps=compile("ps","ps_5_0");hr(d_.dev->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),nullptr,&vs_),"create vertex shader");hr(d_.dev->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),nullptr,&ps_),"create pixel shader");
        D3D11_BLEND_DESC b{};auto& s=b.RenderTarget[0];s.BlendEnable=TRUE;s.SrcBlend=D3D11_BLEND_SRC_ALPHA;s.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;s.BlendOp=D3D11_BLEND_OP_ADD;s.SrcBlendAlpha=D3D11_BLEND_ONE;s.DestBlendAlpha=D3D11_BLEND_INV_SRC_ALPHA;s.BlendOpAlpha=D3D11_BLEND_OP_ADD;s.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_ALL;hr(d_.dev->CreateBlendState(&b,&blend_),"create blend state");
        D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_MIN_MAG_MIP_POINT;sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;sd.MaxLOD=D3D11_FLOAT32_MAX;sd.ComparisonFunc=D3D11_COMPARISON_NEVER;sd.MaxAnisotropy=1;hr(d_.dev->CreateSamplerState(&sd,&sampler_),"create sampler");
        D3D11_RASTERIZER_DESC rd{};rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;hr(d_.dev->CreateRasterizerState(&rd,&raster_),"create rasterizer");
        D3D11_BUFFER_DESC cd{};cd.ByteWidth=sizeof(Constants);cd.Usage=D3D11_USAGE_DEFAULT;cd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;hr(d_.dev->CreateBuffer(&cd,nullptr,&constants_),"create constants");
    }
    bool compose(const std::vector<Layer>& layers,Frame& out)override{
        try{
            target(out.w,out.h);auto* context=d_.ctx.Get();auto* rtv=rtv_.Get();context->OMSetRenderTargets(1,&rtv,nullptr);constexpr float black[]={0,0,0,1};context->ClearRenderTargetView(rtv,black);
            D3D11_VIEWPORT viewport{0,0,float(out.w),float(out.h),0,1};context->RSSetViewports(1,&viewport);context->RSSetState(raster_.Get());
            context->IASetInputLayout(nullptr);context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);context->VSSetShader(vs_.Get(),nullptr,0);context->PSSetShader(ps_.Get(),nullptr,0);context->OMSetBlendState(blend_.Get(),nullptr,0xffffffff);
            auto* sampler=sampler_.Get();auto* cb=constants_.Get();context->PSSetSamplers(0,1,&sampler);context->PSSetConstantBuffers(0,1,&cb);
            for(auto& l:layers){
                auto& f=*l.frame;auto p=l.p;source(f);auto* srv=srv_.Get();context->PSSetShaderResources(0,1,&srv);
                float fit=std::min(float(out.w)/f.w,float(out.h)/f.h)*p.scale,rad=p.rotation*.0174532925199433f;
                Constants c{{float(out.w),float(out.h)},{float(f.w),float(f.h)},{out.w*(.5f+p.x),out.h*(.5f+p.y)},{std::cos(rad),std::sin(rad)},1/fit,p.opacity,p.brightness,p.saturation};
                context->UpdateSubresource(constants_.Get(),0,nullptr,&c,0,0);context->Draw(3,0);ID3D11ShaderResourceView* empty=nullptr;context->PSSetShaderResources(0,1,&empty);
            }
            context->OMSetRenderTargets(0,nullptr,nullptr);context->CopyResource(readback_.Get(),target_.Get());D3D11_MAPPED_SUBRESOURCE m{};hr(context->Map(readback_.Get(),0,D3D11_MAP_READ,0,&m),"readback composed frame");
            for(uint32_t y=0;y<out.h;++y)std::memcpy(out.data.data()+size_t(y)*out.w*4,static_cast<const uint8_t*>(m.pData)+size_t(y)*m.RowPitch,size_t(out.w)*4);
            context->Unmap(readback_.Get(),0);return true;
        }catch(...){return false;}
    }
};
}
std::unique_ptr<Gpu> make_gpu(){try{return std::make_unique<Compositor>();}catch(...){return {};}}
void platform_hardware(vc_hardware& h){
    h.wasapi=1;copy_str(h.adapter,"No D3D11 hardware device");
    try{Device d;h.d3d11=1;ComPtr<IDXGIDevice> dx;ComPtr<IDXGIAdapter> adapter;
        if(SUCCEEDED(d.dev.As(&dx))&&SUCCEEDED(dx->GetAdapter(&adapter))){DXGI_ADAPTER_DESC desc{};if(SUCCEEDED(adapter->GetDesc(&desc))){
            char name[128]{};WideCharToMultiByte(CP_UTF8,0,desc.Description,-1,name,sizeof(name),nullptr,nullptr);copy_str(h.adapter,name);
        }}
        ComPtr<ID3D11VideoDevice> video;if(SUCCEEDED(d.dev.As(&video))&&video->GetVideoDecoderProfileCount()>0)h.d3d11va_candidate=1;
    }catch(...){}
}
}
