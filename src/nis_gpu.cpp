#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "nis_gpu.h"
#include "video_win.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include "../shaders/nis/NIS_Config.h"

namespace cap::detail {
namespace {
void check(HRESULT hr, const char* message) {
    if (FAILED(hr)) throw std::runtime_error(std::string("NIS ") + message + " (HRESULT " + std::to_string(static_cast<unsigned>(hr)) + ")");
}
std::string embedded(WORD id) {
    HMODULE module=GetModuleHandleW(nullptr);
    HRSRC r=FindResourceW(module,MAKEINTRESOURCEW(id),RT_RCDATA);
    const void* bytes=r ? LockResource(LoadResource(module,r)) : nullptr;
    if(!bytes) throw std::runtime_error("Missing embedded NIS shader");
    return std::string(static_cast<const char*>(bytes),SizeofResource(module,r));
}
Ptr<ID3D11ComputeShader> compileNis(ID3D11Device* d) {
    std::string source=embedded(303);
    const char includeLine[]="#include \"NIS_Scaler.h\"";
    auto pos=source.find(includeLine);
    if(pos==std::string::npos) throw std::runtime_error("Invalid embedded NIS entry point");
    source.replace(pos,sizeof(includeLine)-1,embedded(304));
    Ptr<ID3DBlob> code,errors;
    HRESULT hr=D3DCompile(source.data(),source.size(),"NIS_Main.hlsl",nullptr,nullptr,"main","cs_5_0",
                          D3DCOMPILE_OPTIMIZATION_LEVEL3,0,code.put(),errors.put());
    if(FAILED(hr) && errors) OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
    check(hr,"compile cs_5_0");
    Ptr<ID3D11ComputeShader> shader;
    check(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,shader.put()),"compute shader");
    return shader;
}
struct Image {
    Ptr<ID3D11Texture2D> tex;
    Ptr<ID3D11ShaderResourceView> srv;
    Ptr<ID3D11UnorderedAccessView> uav;
    int w=0,h=0;
    DXGI_FORMAT fmt=DXGI_FORMAT_UNKNOWN;
};
Image makeImage(ID3D11Device* d,int w,int h,DXGI_FORMAT fmt,bool writable,const D3D11_SUBRESOURCE_DATA* init=nullptr) {
    Image i; i.w=w; i.h=h; i.fmt=fmt;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=w; desc.Height=h; desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Format=fmt; desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|(writable ? D3D11_BIND_UNORDERED_ACCESS : 0);
    desc.Usage=init ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
    check(d->CreateTexture2D(&desc,init,i.tex.put()),"texture");
    check(d->CreateShaderResourceView(i.tex.get(),nullptr,i.srv.put()),"SRV");
    if(writable) check(d->CreateUnorderedAccessView(i.tex.get(),nullptr,i.uav.put()),"UAV");
    return i;
}
int extent(double dst,int src) {
    if(!std::isfinite(dst)||dst<=0) throw std::runtime_error("Invalid NIS target");
    const int limit=std::min(2*src,D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION);
    return int(std::round(std::clamp(dst,double(src),double(limit))));
}
}
struct NisGpu::Impl {
    ID3D11Device* device;
    Ptr<ID3D11ComputeShader> shader;
    Ptr<ID3D11Buffer> cb;
    Ptr<ID3D11SamplerState> sampler;
    Image scale,usm,cropped,out;
    explicit Impl(ID3D11Device* d):device(d),shader(compileNis(d)) {
        D3D11_BUFFER_DESC b{}; b.ByteWidth=112; b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        static_assert(offsetof(NISConfig,reserved1)+sizeof(float)==112);
        check(d->CreateBuffer(&b,nullptr,cb.put()),"configuration buffer");
        D3D11_SAMPLER_DESC s{};
        s.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR; s.AddressU=s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        s.MaxLOD=D3D11_FLOAT32_MAX; s.ComparisonFunc=D3D11_COMPARISON_NEVER;
        check(d->CreateSamplerState(&s,sampler.put()),"clamp sampler");
        static_assert(kFilterSize%4==0);
        D3D11_SUBRESOURCE_DATA data{coef_scale,kFilterSize*sizeof(float),0};
        scale=makeImage(d,kFilterSize/4,kPhaseCount,DXGI_FORMAT_R32G32B32A32_FLOAT,false,&data);
        data.pSysMem=coef_usm;
        usm=makeImage(d,kFilterSize/4,kPhaseCount,DXGI_FORMAT_R32G32B32A32_FLOAT,false,&data);
    }
};
NisGpu::NisGpu()=default;
NisGpu::~NisGpu()=default;
NisGpu::Output NisGpu::run(ID3D11Device* d,ID3D11DeviceContext* c,ID3D11ShaderResourceView* in,
                           int width,int height,Crop crop,double targetW,double targetH) {
    if(!d||!c||!in||width<=0||height<=0||width>D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION||height>D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
        throw std::runtime_error("Invalid NIS source");
    crop=clampCrop(crop,width,height);
    int w=width-crop.l-crop.r, h=height-crop.t-crop.b;
    int dw=extent(targetW,w),dh=extent(targetH,h);
    if(!p || p->device!=d) p=std::make_unique<Impl>(d);
    if(hasCrop(crop)) {
        D3D11_SHADER_RESOURCE_VIEW_DESC view{}; in->GetDesc(&view);
        if(view.ViewDimension!=D3D11_SRV_DIMENSION_TEXTURE2D||view.Texture2D.MostDetailedMip!=0)
            throw std::runtime_error("Invalid NIS crop texture view");
        Ptr<ID3D11Resource> src; in->GetResource(src.put());
        if(!p->cropped.tex || p->cropped.w!=w || p->cropped.h!=h || p->cropped.fmt!=view.Format)
            p->cropped=makeImage(d,w,h,view.Format,false);
        D3D11_BOX box{UINT(crop.l),UINT(crop.t),0,UINT(width-crop.r),UINT(height-crop.b),1};
        c->CopySubresourceRegion(p->cropped.tex.get(),0,0,0,0,src.get(),0,&box);
        in=p->cropped.srv.get();
    }
    if(!p->out.tex||p->out.w!=dw||p->out.h!=dh)
        p->out=makeImage(d,dw,dh,DXGI_FORMAT_R8G8B8A8_UNORM,true);
    NISConfig cfg{};
    if(!NVScalerUpdateConfig(cfg,.5f,0,0,w,h,w,h,0,0,dw,dh,dw,dh))
        throw std::runtime_error("Unsupported NIS ratio");
    c->UpdateSubresource(p->cb.get(),0,nullptr,&cfg,0,0);
    auto cb=p->cb.get(); auto sampler=p->sampler.get(); auto uav=p->out.uav.get();
    ID3D11ShaderResourceView* views[]={in,p->scale.srv.get(),p->usm.srv.get()};
    c->CSSetConstantBuffers(0,1,&cb); c->CSSetSamplers(0,1,&sampler);
    c->CSSetShaderResources(0,3,views); c->CSSetUnorderedAccessViews(0,1,&uav,nullptr);
    c->CSSetShader(p->shader.get(),nullptr,0);
    // D3D11 texture writes outside the UAV extent are discarded (partial last tile).
    c->Dispatch((dw+31)/32,(dh+23)/24,1);
    ID3D11ShaderResourceView* none[3]{}; uav=nullptr; cb=nullptr; sampler=nullptr;
    c->CSSetUnorderedAccessViews(0,1,&uav,nullptr); c->CSSetShaderResources(0,3,none);
    c->CSSetShader(nullptr,nullptr,0); c->CSSetConstantBuffers(0,1,&cb); c->CSSetSamplers(0,1,&sampler);
    return {p->out.srv.get(),dw,dh};
}
}
