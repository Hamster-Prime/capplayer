#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "video_gpu.h"
#include "video_win.h"
#include "sr_modes.h"
#include "nis_gpu.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <stdexcept>

namespace cap::detail {
namespace {
const char plainSource[]=
#include "../shaders/display.inl"
;
const char enhancementSource[]=
#include "../shaders/weights.inl"
#include "../shaders/display.inl"
#include "../shaders/video.inl"
;
const char fsrEntrySource[]=
#include "../shaders/fsr.inl"
;
std::string resourceHeader(WORD id){
    const auto module=GetModuleHandleW(nullptr);
    const auto rs=FindResourceW(module,MAKEINTRESOURCEW(id),RT_RCDATA);
    if(!rs)throw std::runtime_error("Missing FSR shader header");
    const auto data=LockResource(LoadResource(module,rs));
    if(!data)throw std::runtime_error("Unreadable FSR shader header");
    return std::string(static_cast<const char*>(data),SizeofResource(module,rs));
}
void ck(HRESULT hr,const char* what){
    if(FAILED(hr)){char code[16]{};std::snprintf(code,sizeof(code),"%08x",(unsigned)hr);throw std::runtime_error(std::string(what)+" "+code);}
}
Ptr<ID3DBlob> compile(const char* entry,const char* profile){
    Ptr<ID3DBlob> b,err;
    bool plain=!std::strcmp(entry,"vs")||!std::strcmp(entry,"plainPS")||!std::strcmp(entry,"aaPS");
    const char* source=plain?plainSource:enhancementSource;
    std::string fsr;
    if(!std::strcmp(entry,"easuPS")||!std::strcmp(entry,"rcasPS")){
        fsr=std::string(plainSource)+"\n#define CAPPLAYER_FSR_NO_PQ 1\n#define A_GPU 1\n#define A_HLSL 1\n#define FSR_EASU_F 1\n#define FSR_RCAS_F 1\n"+
            resourceHeader(301)+"\n"+resourceHeader(302)+"\n"+fsrEntrySource;
        source=fsr.data();
    }
    auto hr=D3DCompile(source,std::strlen(source),nullptr,nullptr,nullptr,entry,profile,
                       D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,0,b.put(),err.put());
    if(FAILED(hr)&&err){OutputDebugStringA(static_cast<const char*>(err->GetBufferPointer()));}
    ck(hr,entry);return b;
}
struct Texture{
    Ptr<ID3D11Texture2D> tex;Ptr<ID3D11ShaderResourceView> srv;Ptr<ID3D11RenderTargetView> rtv;
};
struct Uniform {
    float size[4]{},clip[4]{},view[4]{},controls[4]{},phase[4]{};
};
}
struct Gpu::Data {
    HWND window;Ptr<ID3D11Device> d;Ptr<ID3D11DeviceContext> ctx;
    Ptr<IDXGISwapChain> chain;Ptr<ID3D11RenderTargetView> back;
    Ptr<ID3D11VertexShader> vertex;
    Ptr<ID3D11PixelShader> plain,show,res,coarse,fine,synth,easu,rcas,aa;
    Ptr<ID3D11Buffer> uniform;Ptr<ID3D11SamplerState> linear,point;
    Texture inferredFrame,frames[2], grid1,grid2,generated,residuals;int index=0,count=0,w=0,h=0,vw=0,vh=0;
    NisGpu nis;
    Texture upscaled; // allocated only for the two-pass FSR path
    bool motionReady=false;double pixelAspect=1;
    uint64_t inferredId=0; // id of the RIFE result currently in inferredFrame
    // Ring of in-flight GPU timestamp brackets. Results are read only with
    // DONOTFLUSH, a few frames later: measuring never stalls the render thread.
    struct Timing { Ptr<ID3D11Query> disjoint,begin,end; bool pending=false,flow=false; };
    std::array<Timing,6> timings; size_t timingHead=0; bool timingReady=false;
    bool flowSample=false; double flowGpuMs=0;
    void initTiming(){
        D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP_DISJOINT,0},t{D3D11_QUERY_TIMESTAMP,0};
        for(auto& x:timings)
            if(FAILED(d->CreateQuery(&q,x.disjoint.put()))||FAILED(d->CreateQuery(&t,x.begin.put()))||
               FAILED(d->CreateQuery(&t,x.end.put())))return;
        timingReady=true;
    }
    void pollTiming(){
        if(!timingReady)return;
        // Oldest first (timingHead is the next slot to reuse, i.e. the oldest);
        // stop at the first unfinished bracket (in-order queue).
        for(size_t k=0;k<timings.size();++k){
            auto& x=timings[(timingHead+k)%timings.size()];
            if(!x.pending)continue;
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};UINT64 a=0,b=0;
            if(ctx->GetData(x.disjoint.get(),&dj,sizeof(dj),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK)break;
            if(ctx->GetData(x.begin.get(),&a,sizeof(a),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK||
               ctx->GetData(x.end.get(),&b,sizeof(b),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK)break;
            x.pending=false;
            if(x.flow && !dj.Disjoint && dj.Frequency && b>=a){
                flowGpuMs=double(b-a)*1000./double(dj.Frequency);flowSample=true;
            }
        }
    }
    explicit Data(HWND wnd):window(wnd) {
        D3D_FEATURE_LEVEL chosen{};D3D_FEATURE_LEVEL levels[]={D3D_FEATURE_LEVEL_11_0};
        ck(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                             levels,1,D3D11_SDK_VERSION,d.put(),&chosen,ctx.put()),"D3D11CreateDevice");
        Ptr<IDXGIDevice1> dxgi;Ptr<IDXGIAdapter> adapter;Ptr<IDXGIFactory2> factory;
        ck(d->QueryInterface(__uuidof(IDXGIDevice1),dxgi.ppv()),"IDXGIDevice1");
        ck(dxgi->GetAdapter(adapter.put()),"GetAdapter");
        ck(adapter->GetParent(__uuidof(IDXGIFactory2),factory.ppv()),"IDXGIFactory2");
        dxgi->SetMaximumFrameLatency(1);
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width=desc.Height=2;desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.SampleDesc.Count=1;
        desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=2;
        desc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
        Ptr<IDXGISwapChain1> modern;ck(factory->CreateSwapChainForHwnd(d.get(),window,&desc,nullptr,nullptr,modern.put()),"CreateSwapChainForHwnd");
        ck(modern->QueryInterface(__uuidof(IDXGISwapChain),chain.ppv()),"IDXGISwapChain");
        factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER);
        auto v=compile("vs","vs_5_0");
        ck(d->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,vertex.put()),"Vertex shader");
        shader(plain,"plainPS");
        D3D11_BUFFER_DESC buf{};buf.ByteWidth=sizeof(Uniform);buf.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        ck(d->CreateBuffer(&buf,nullptr,uniform.put()),"Uniform buffer");
        D3D11_SAMPLER_DESC s{};s.AddressU=s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        s.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;s.MaxLOD=D3D11_FLOAT32_MAX;s.ComparisonFunc=D3D11_COMPARISON_NEVER;
        ck(d->CreateSamplerState(&s,linear.put()),"Linear sampler");s.Filter=D3D11_FILTER_MIN_MAG_MIP_POINT;
        ck(d->CreateSamplerState(&s,point.put()),"Point sampler");
        ctx->VSSetShader(vertex.get(),nullptr,0);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11SamplerState* samplers[]={linear.get(),point.get()};
        ctx->PSSetSamplers(0,2,samplers);
        auto cb=uniform.get();ctx->PSSetConstantBuffers(0,1,&cb);
        initTiming();
    }
    void shader(Ptr<ID3D11PixelShader>& dest,const char* entry){
        if(dest)return;
        auto b=compile(entry,"ps_5_0");
        ck(d->CreatePixelShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,dest.put()),entry);
    }
    Texture texture(int tw,int th,DXGI_FORMAT fmt,bool output){
        Texture t;D3D11_TEXTURE2D_DESC desc{};
        desc.Width=tw;desc.Height=th;desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Format=fmt;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|(output?D3D11_BIND_RENDER_TARGET:0);
        ck(d->CreateTexture2D(&desc,nullptr,t.tex.put()),"Frame texture");
        ck(d->CreateShaderResourceView(t.tex.get(),nullptr,t.srv.put()),"Frame SRV");
        if(output)ck(d->CreateRenderTargetView(t.tex.get(),nullptr,t.rtv.put()),"Frame RTV");
        return t;
    }
    void pass(ID3D11PixelShader* ps,ID3D11RenderTargetView* dst,int tw,int th,Uniform& u,
              ID3D11ShaderResourceView* a,ID3D11ShaderResourceView* b,
              ID3D11ShaderResourceView* m=nullptr,ID3D11ShaderResourceView* r=nullptr) {
        ID3D11ShaderResourceView* views[]={a,b,m,r};
        u.phase[2]=float(tw);u.phase[3]=float(th);
        ctx->UpdateSubresource(uniform.get(),0,nullptr,&u,0,0);
        D3D11_VIEWPORT vp{0,0,float(tw),float(th),0,1};ctx->RSSetViewports(1,&vp);
        ctx->OMSetRenderTargets(1,&dst,nullptr);ctx->PSSetShader(ps,nullptr,0);ctx->PSSetShaderResources(0,4,views);
        ctx->Draw(3,0);
        ID3D11ShaderResourceView* clear[4]{};ctx->PSSetShaderResources(0,4,clear);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
    }
    FramePtr copy(){
        Ptr<ID3D11Texture2D> buf;ck(chain->GetBuffer(0,__uuidof(ID3D11Texture2D),buf.ppv()),"Read back buffer");
        D3D11_TEXTURE2D_DESC desc{};buf->GetDesc(&desc);desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;
        desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.MiscFlags=0;
        Ptr<ID3D11Texture2D> staging;ck(d->CreateTexture2D(&desc,nullptr,staging.put()),"Screenshot staging");
        ctx->CopyResource(staging.get(),buf.get());
        auto f=std::make_shared<Frame>();f->width=vw;f->height=vh;f->pixels.resize(size_t(vw)*vh*4);
        D3D11_MAPPED_SUBRESOURCE map{};ck(ctx->Map(staging.get(),0,D3D11_MAP_READ,0,&map),"Screenshot map");
        for(int y=0;y<vh;++y)std::memcpy(f->pixels.data()+size_t(y)*vw*4,(uint8_t*)map.pData+size_t(y)*map.RowPitch,vw*4);
        ctx->Unmap(staging.get(),0);return f;
    }
};
Gpu::Gpu(HWND h):d(std::make_unique<Data>(h)){}
Gpu::~Gpu()=default;
void Gpu::clearHistory(){d->count=0;d->motionReady=false;}
bool Gpu::pair() const{return d->count>1;}
bool Gpu::gpuTiming() const{return d->timingReady;}
bool Gpu::takeFlowGpuMs(double& ms){
    d->pollTiming();
    if(!d->flowSample)return false;
    d->flowSample=false;ms=d->flowGpuMs;return true;
}
void Gpu::upload(const Frame& f){
    auto& g=*d;
    g.pixelAspect=f.pixelAspect;
    if(f.width!=g.w||f.height!=g.h){
        g.w=f.width;g.h=f.height;
        g.frames[0]={};g.frames[1]={};g.inferredFrame={};g.inferredId=0;g.grid1={};g.grid2={};g.generated={};g.residuals={};g.count=0;
    }
    g.index=1-g.index;auto& t=g.frames[g.index];
    if(!t.tex)t=g.texture(g.w,g.h,DXGI_FORMAT_B8G8R8A8_UNORM,false);
    g.ctx->UpdateSubresource(t.tex.get(),0,nullptr,f.pixels.data(),g.w*4,0);
    g.count=std::min(2,g.count+1);g.motionReady=false;
}
Gpu::PresentInfo Gpu::present(const VideoOptions& opt,Crop crop,double fraction,FramePtr* copy,const Frame* inferred,uint64_t inferredId) {
    PresentInfo result{};
    auto& g=*d;if(!g.count)return result;
    RECT rc{};if(!GetClientRect(g.window,&rc)||rc.right<=0||rc.bottom<=0)return result;
    const auto entered=std::chrono::steady_clock::now();
    g.pollTiming();
    auto* timing=g.timingReady&&!g.timings[g.timingHead].pending?&g.timings[g.timingHead]:nullptr;
    if(timing){g.ctx->Begin(timing->disjoint.get());g.ctx->End(timing->begin.get());}
    bool flowFrame=false;
    if(rc.right!=g.vw||rc.bottom!=g.vh){
        g.upscaled={};g.back.reset();ck(g.chain->ResizeBuffers(0,rc.right,rc.bottom,DXGI_FORMAT_UNKNOWN,0),"Resize back buffer");
        Ptr<ID3D11Texture2D> buf;ck(g.chain->GetBuffer(0,__uuidof(ID3D11Texture2D),buf.ppv()),"Get back buffer");
        ck(g.d->CreateRenderTargetView(buf.get(),nullptr,g.back.put()),"Back buffer RTV");
        g.vw=rc.right;g.vh=rc.bottom;
    }
    Uniform u{};
    u.size[0]=1.f/g.w;u.size[1]=1.f/g.h;u.size[2]=float(g.w);u.size[3]=float(g.h);
    u.phase[0]=float(fraction);u.phase[1]=opt.integerScale?1.f:0.f;
    auto a=g.frames[1-g.index].srv.get(),b=g.frames[g.index].srv.get();
    auto input=b;
    if(opt.targetFps&&g.count>1&&fraction<.999){
        if(opt.rife && inferred) {
            if(inferred->width!=g.w || inferred->height!=g.h || inferred->pixels.size()!=size_t(g.w)*g.h*4)
                throw std::runtime_error("Invalid RIFE frame size");
            if(!g.inferredFrame.tex){g.inferredFrame=g.texture(g.w,g.h,DXGI_FORMAT_B8G8R8A8_UNORM,false);g.inferredId=0;}
            // A held RIFE result is re-shown on several ticks: upload it once.
            if(!inferredId || inferredId!=g.inferredId)
                g.ctx->UpdateSubresource(g.inferredFrame.tex.get(),0,nullptr,inferred->pixels.data(),g.w*4,0);
            g.inferredId=inferredId;
            input=g.inferredFrame.srv.get();
        }else if(opt.rife || fraction<=.001)input=a; // RIFE miss: never substitute FlowFuse
        else{
            int cw=(g.w+31)/32,ch=(g.h+31)/32,fw=(g.w+11)/12,fh=(g.h+11)/12;
            if(!g.grid1.tex){g.grid1=g.texture(cw,ch,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
                g.grid2=g.texture(fw,fh,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
                g.generated=g.texture(g.w,g.h,DXGI_FORMAT_B8G8R8A8_UNORM,true);}
            g.shader(g.coarse,"coarsePS");g.shader(g.fine,"finePS");g.shader(g.synth,"synthPS");
            if(!g.motionReady){
                g.pass(g.coarse.get(),g.grid1.rtv.get(),cw,ch,u,a,b);
                g.pass(g.fine.get(),g.grid2.rtv.get(),fw,fh,u,a,b,g.grid1.srv.get());g.motionReady=true;
            }
            g.pass(g.synth.get(),g.generated.rtv.get(),g.w,g.h,u,a,b,g.grid2.srv.get());
            input=g.generated.srv.get();flowFrame=true;
        }
    }
    if(opt.original)crop={};
    u.clip[0]=float(crop.l);u.clip[1]=float(crop.t);u.clip[2]=float(g.w-crop.r-crop.l);u.clip[3]=float(g.h-crop.b-crop.t);
    // Original mode is a diagnostic full-frame view: never let cover discard
    // source pixels. Fit keeps strict aspect ratio and may leave bars.
    const bool cover=opt.cover&&!opt.original;
    auto v=layout(g.vw,g.vh,int(u.clip[2]),int(u.clip[3]),cover,opt.integerScale,g.pixelAspect);
    result.viewWidth=v.w;result.viewHeight=v.h;
    result.native1to1=std::abs(v.w-u.clip[2])<1e-5 && std::abs(v.h-u.clip[3])<1e-5;
    const bool minify=v.w<u.clip[2]-1e-5 || v.h<u.clip[3]-1e-5;
    // Pixel centres must still coincide when the letterbox has an odd total
    // width/height. Give the extra border pixel to the right/bottom side.
    if(result.native1to1 || (opt.integerScale&&!minify)){
        v.x=std::floor(v.x);v.y=std::floor(v.y);
    }
    u.view[0]=float(v.x);u.view[1]=float(v.y);u.view[2]=float(v.w);u.view[3]=float(v.h);
    u.phase[1]=result.native1to1?2.f:minify?3.f:opt.integerScale?1.f:0.f;
    u.controls[0]=opt.brightness;u.controls[1]=opt.contrast;u.controls[2]=opt.gamma;
    // Never apply sharpening on a native or shrinking output lattice.
    const bool useSr=capui::sr::backend(true,opt.sr) && !result.native1to1 && !minify;
    const bool useFsr=useSr && opt.sr==capui::sr::Fsr1;
    const bool useNis=useSr && opt.sr==capui::sr::Nis;
    if(useFsr){
        g.shader(g.easu,"easuPS");g.shader(g.rcas,"rcasPS");
        if(!g.upscaled.tex)g.upscaled=g.texture(g.vw,g.vh,DXGI_FORMAT_R8G8B8A8_UNORM,true);
        g.pass(g.easu.get(),g.upscaled.rtv.get(),g.vw,g.vh,u,nullptr,input);
        g.pass(g.rcas.get(),g.back.get(),g.vw,g.vh,u,nullptr,g.upscaled.srv.get());
        result.srActive=true;
    }else if(useNis){
        // NIS emits only the active picture. Apply fit/cover, letterboxing
        // and colour controls exactly once, in the ordinary display pass.
        const auto n=g.nis.run(g.d.get(),g.ctx.get(),input,g.w,g.h,crop,v.w,v.h);
        u.size[0]=1.f/n.width;u.size[1]=1.f/n.height;
        u.size[2]=u.clip[2]=float(n.width);u.size[3]=u.clip[3]=float(n.height);
        u.clip[0]=u.clip[1]=0;
        // Fractional origins (or >2x enlargement) require normalized
        // sampling even if the rounded texture dimensions equal the view.
        u.phase[1]=opt.integerScale?1.f:0.f;
        g.pass(g.plain.get(),g.back.get(),g.vw,g.vh,u,nullptr,n.srv);
        result.srActive=true;
    }else if(useSr){
        if(!g.residuals.tex)g.residuals=g.texture(g.w,g.h,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        g.shader(g.res,"resPS");g.shader(g.show,"showPS");g.pass(g.res.get(),g.residuals.rtv.get(),g.w,g.h,u,nullptr,input);
        u.controls[3]=opt.sr==1?.68f:1.f;
        result.srActive=true;
    }
    // Compile a separate optional pixel shader: the exact 1:1 passthrough
    // shader has no AA branches or neighbour fetches after optimization.
    result.edgeAAActive=opt.edgeAA && result.native1to1 && !opt.original && !opt.integerScale;
    if(result.edgeAAActive)g.shader(g.aa,"aaPS");
    if(!useFsr&&!useNis)g.pass(useSr?g.show.get():result.edgeAAActive?g.aa.get():g.plain.get(),g.back.get(),g.vw,g.vh,u,nullptr,input,nullptr,useSr?g.residuals.srv.get():nullptr);
    if(timing){
        g.ctx->End(timing->end.get());g.ctx->End(timing->disjoint.get());
        timing->pending=true;timing->flow=flowFrame;g.timingHead=(g.timingHead+1)%g.timings.size();
    }
    if(copy)*copy=g.copy();
    result.submitMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-entered).count();
    ck(g.chain->Present(0,0),"Present");
    return result;
}
}
