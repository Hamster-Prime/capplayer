// Optional integration test: requires a D3D11 device and an interactive desktop.
#include "../src/video_gpu.h"
#include "../src/sr_modes.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
namespace {
constexpr int w=192,h=108,shift=8;
cap::Frame pattern(int offset){
    cap::Frame f;f.width=w;f.height=h;f.pixels.resize(4*w*h);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        int u=x-offset;auto i=4*(x+w*y);
        double a=.43*std::sin(.23*u+.137*y),b=.46*std::sin(.101*u-.211*y);
        int c=int(127+125*(a+b));
        f.pixels[i]=f.pixels[i+1]=f.pixels[i+2]=(uint8_t)c;f.pixels[i+3]=255;
    }
    return f;
}
// A full-frame, one-pixel-period colour chart.  Every channel has a
// different diagonal/interleaved sequence so a dropped row, channel swap or
// accidental linear filtering is visible in the readback rather than being
// hidden by a black/white checkerboard's equal averages.
cap::Frame highFrequency1920(){
    constexpr int W=1920,H=1080;
    cap::Frame f;f.width=W;f.height=H;f.pixels.resize(4ull*W*H);
    for(int y=0;y<H;++y)for(int x=0;x<W;++x){
        const int i=4*(x+W*y), parity=(x+y)&1, diagonal=(x+3*y)&3;
        // Offsets per 256-pixel tile also distinguish distant rows/columns.
        f.pixels[i+0]=uint8_t((17*x+29*y+parity*101+13+(x>>8))&255); // B
        f.pixels[i+1]=uint8_t((53*x+11*y+parity*73+37+(y>>8))&255); // G
        f.pixels[i+2]=uint8_t((3*x+97*y+(diagonal==0?131:7)+19)&255); // R
        f.pixels[i+3]=255;
    }
    return f;
}
void ppm(const std::filesystem::path& dir,const std::string& stem,const cap::Frame& f){
    if(dir.empty())return;
    std::ofstream out(dir/(stem+".ppm"),std::ios::binary);
    if(!out)throw std::runtime_error("output path not writable");
    out<<"P6\n"<<f.width<<" "<<f.height<<"\n255\n";
    for(size_t i=0;i<f.pixels.size();i+=4){
        char rgb[]={(char)f.pixels[i+2],(char)f.pixels[i+1],(char)f.pixels[i]};
        out.write(rgb,3);
    }
}
double mse(const cap::Frame& a,const cap::Frame& b){
    if(a.width!=b.width||a.height!=b.height)throw std::runtime_error("unexpected frame size");
    double sum=0;int n=0;
    for(int y=16;y<a.height-16;++y)for(int x=32;x<a.width-32;++x){
        int i=4*(x+a.width*y);double d=int(a.pixels[i])-int(b.pixels[i]);sum+=d*d;++n;
    }
    return sum/n;
}
}
int main(int argc,char** argv){
    HWND window=CreateWindowExW(0,L"STATIC",L"D3D11 integration test",WS_POPUP,
                                0,0,w,h,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window)return 2;
    ShowWindow(window,SW_SHOWNA);int result=0;
    try{
        std::filesystem::path dir=argc>1?argv[1]:"";
        cap::detail::Gpu gpu(window);cap::VideoOptions o;cap::FramePtr out;
        auto a=pattern(0),b=pattern(shift);
        gpu.upload(a);gpu.present(o,{},1,&out);
        if(!out||mse(*out,a)>1)throw std::runtime_error("direct path mismatch");
        // Native output must be a true texel-for-pixel copy.  Include hard
        // one-pixel transitions (where linear filtering would visibly blur)
        // rather than relying only on the smooth synthetic pattern above.
        cap::Frame edges;edges.width=w;edges.height=h;edges.pixels.resize(4*w*h);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            auto i=4*(x+w*y); auto v=uint8_t(((x^y)&1)?255:0);
            edges.pixels[i]=edges.pixels[i+1]=edges.pixels[i+2]=v;edges.pixels[i+3]=255;
        }
        gpu.upload(edges);o={};o.sr=2;
        auto shown=gpu.present(o,{},1,&out);
        if(!out||out->pixels!=edges.pixels||!shown.native1to1||shown.srActive)
            throw std::runtime_error("native 1:1 texel mismatch");
        {
            // Known half-plane x-y>0.5. Full-area pixel coverage on the
            // two steps is 1/8 and 7/8; compare the production GPU readback,
            // not an implementation of the shader in the test.
            auto diag=edges;
            for(int dir:{-1,1}){
                auto offset=[&](int x,int y){return (dir>0?x:w-1-x)-y-20;};
                for(int y=0;y<h;++y)for(int x=0;x<w;++x)for(int ch=0;ch<3;++ch)
                    diag.pixels[4*(x+y*w)+ch]=offset(x,y)>0?255:0;
                gpu.upload(diag);o={};o.edgeAA=true;
                shown=gpu.present(o,{},1,&out);
                if(!shown.native1to1||!shown.edgeAAActive||shown.srActive)
                    throw std::runtime_error("native diagonal AA not applied");
                for(int y=1;y<h-1;++y)for(int x=1;x<w-1;++x){
                    int d=offset(x,y),expected=d==0?32:d==1?223:d<0?0:255;
                    if(std::abs(int(out->pixels[4*(x+y*w)])-expected)>1)
                        throw std::runtime_error("diagonal coverage mismatch");
                }
                o.original=true;shown=gpu.present(o,{},1,&out);
                if(shown.edgeAAActive||out->pixels!=diag.pixels)throw std::runtime_error("AA leaked into original mode");
                o.original=false;o.integerScale=true;shown=gpu.present(o,{},1,&out);
                if(shown.edgeAAActive||out->pixels!=diag.pixels)throw std::runtime_error("AA leaked into pixel-art mode");
            }
            // Preserve thin horizontal/vertical strokes and their corners.
            for(int y=0;y<h;++y)for(int x=0;x<w;++x)for(int ch=0;ch<3;++ch)
                diag.pixels[4*(x+y*w)+ch]=((x>=28&&x<=87&&(y==26||y==64))||
                                      (y>=26&&y<=64&&(x==28||x==87)))?255:0;
            gpu.upload(diag);o={};o.edgeAA=true;gpu.present(o,{},1,&out);
            if(out->pixels!=diag.pixels)throw std::runtime_error("AA blurred thin UI edges");
            gpu.upload(edges);gpu.present(o,{},1,&out);
            if(out->pixels!=edges.pixels)throw std::runtime_error("AA blurred checkerboard");
            o={};std::puts("native diagonal AA: analytic coverage and bypass / hard-edge guards pass");
        }
        // An odd letterbox difference must not introduce a half-pixel shift.
        // Even if the saved profile requested cover and a crop, original view
        // exposes the whole input in an integer-aligned viewport.
        SetWindowPos(window,nullptr,0,0,w+9,h,SWP_NOMOVE|SWP_NOZORDER);
        o.original=o.cover=true;
        shown=gpu.present(o,{2,3,2,3},1,&out);
        if(!out||!shown.native1to1||shown.srActive||shown.viewWidth!=w||shown.viewHeight!=h)
            throw std::runtime_error("original view used cover/crop");
        for(int y=0;y<h;++y)for(int x=0;x<w+9;++x){
            auto want=x>=4&&x<w+4?edges.pixels[4*(x-4+y*w)]:0;
            if(out->pixels[4*(x+y*(w+9))]!=want)throw std::runtime_error("unaligned native viewport");
        }
        std::puts("native/original: exact checkerboard and odd letterbox pass");
        {
            auto hd=highFrequency1920();
            if(!SetWindowPos(window,nullptr,0,0,hd.width,hd.height,SWP_NOMOVE|SWP_NOZORDER))
                throw std::runtime_error("failed to resize 1080p test window");
            gpu.upload(hd);o={};
            shown=gpu.present(o,{},1,&out);
            if(!out||out->width!=hd.width||out->height!=hd.height||
               out->pixels.size()!=hd.pixels.size()||shown.viewWidth!=hd.width||
               shown.viewHeight!=hd.height||!shown.native1to1||shown.srActive)
                throw std::runtime_error("1920x1080 1:1 readback size/mode mismatch");
            for(size_t i=0;i<hd.pixels.size();++i){
                if(out->pixels[i]==hd.pixels[i])continue;
                std::fprintf(stderr,"native mismatch at (%d,%d), %c: %d instead of %d\n",
                    int(i/4%hd.width),int(i/4/hd.width),"BGRA"[i%4],out->pixels[i],hd.pixels[i]);
                throw std::runtime_error("1920x1080 full-frame colour mismatch");
            }
            std::puts("1920x1080 full-frame colour: all 2,073,600 BGRA pixels match exactly");
        }
        SetWindowPos(window,nullptr,0,0,w,h,SWP_NOMOVE|SWP_NOZORDER);
        o={};gpu.upload(a);
        gpu.upload(b);o.targetFps=120;
        {
            // Treat external inference as a third display input, never a real
            // endpoint. A missed RIFE tick cannot silently trigger FlowFuse.
            auto fixture=pattern(19);o.rife=true;
            gpu.present(o,{},.25,&out,&fixture);
            if(out->pixels!=fixture.pixels)throw std::runtime_error("RIFE output not selected");
            gpu.present(o,{},.5,&out);
            if(out->pixels!=a.pixels)throw std::runtime_error("RIFE miss changed older endpoint");
            gpu.present(o,{},1,&out);
            if(out->pixels!=b.pixels)throw std::runtime_error("RIFE corrupted latest real frame");
            o.rife=false;
        }
        for(int i:{1,2,3}){
            double t=.25*i;auto gt=pattern(shift*i/4);auto fade=a;
            for(size_t j=0;j<fade.pixels.size();++j)fade.pixels[j]=(uint8_t)std::lround((1-t)*a.pixels[j]+t*b.pixels[j]);
            gpu.present(o,{},t,&out);
            double actual=mse(*out,gt),baseline=mse(fade,gt);
            std::printf("phase %.2f: interpolation MSE %.4f, crossfade %.4f\n",t,actual,baseline);
            ppm(dir,"phase-"+std::to_string(i),*out);
            if(actual>=baseline)throw std::runtime_error("motion-warp did not improve known translation");
        }
        {
            // Constant Rec.709 luma (to within one 8-bit code after rounding);
            // only the colour edges carry the translation. The B channel is
            // the signal in this chart, which is what mse() compares.
            auto chroma=[](int offset){
                auto f=pattern(offset);
                for(size_t j=0;j<f.pixels.size();j+=4){
                    f.pixels[j+1]=uint8_t(std::lround(144-.0722/.7152*f.pixels[j]));
                    f.pixels[j+2]=95;
                }
                return f;
            };
            auto p=chroma(0),q=chroma(shift);
            gpu.clearHistory();gpu.upload(p);gpu.upload(q);
            for(int i:{1,2,3}){
                double t=.25*i;auto truth=chroma(shift*i/4),fade=p;
                for(size_t j=0;j<fade.pixels.size();j+=4)
                    fade.pixels[j]=uint8_t(std::lround((1-t)*p.pixels[j]+t*q.pixels[j]));
                gpu.present(o,{},t,&out);
                double actual=mse(*out,truth),baseline=mse(fade,truth);
                std::printf("isoluminant translation %.2f: B-channel MSE %.4f vs crossfade %.4f\n",t,actual,baseline);
                if(actual>=.75*baseline)throw std::runtime_error("chroma motion unresolved");
            }
        }
        // A fixed overlay over the translating texture must remain fixed:
        // a block motion vector inferred from the background cannot drag
        // static HUD pixels away/back over each pair. Exercise THREE pairs.
        auto overlaid=[](int offset){
            auto f=pattern(offset);
            for(int y=44;y<58;++y)for(int x=65;x<116;++x){
                int i=4*(y*w+x),v=(x%5<2||y%4<2)?225:22;
                f.pixels[i]=f.pixels[i+1]=f.pixels[i+2]=(uint8_t)v;
            }
            return f;
        };
        gpu.clearHistory();
        gpu.upload(overlaid(0));
        for(int k=1;k<=3;++k){
            auto next=overlaid(k*shift);gpu.upload(next);
            for(double t:{.25,.5,.75}){
                gpu.present(o,{},t,&out);
                for(int y=45;y<55;++y)for(int x=67;x<113;++x){
                    auto i=4*(w*y+x);
                    if(std::abs(int(out->pixels[i])-int(next.pixels[i]))>1)
                        throw std::runtime_error("stationary overlay displaced during interpolation");
                }
            }
        }
        std::puts("stationary HUD over moving background: pass");
        gpu.upload(b); // restore the image used by the SR reference below
        o.targetFps=0;
        SetWindowPos(window,nullptr,0,0,w*2,h*2,SWP_NOMOVE|SWP_NOZORDER);
        gpu.present(o,{},1,&out);auto off=out;ppm(dir,"off",*out);
        o.sr=2;gpu.present(o,{},1,&out);ppm(dir,"sr",*out);
        if(mse(*out,*off)<.01)throw std::runtime_error("SR has no effect");
        // AMD's two-pass path is independently selectable, is neither the
        // unenhanced bilinear view nor EdgeNet, and clamps both pass borders.
        auto edgeNet=out;
        o.sr=3;shown=gpu.present(o,{},1,&out);
        if(!shown.srActive || mse(*off,*out)<.1 || mse(*edgeNet,*out)<.1)
            throw std::runtime_error("FSR no effect / wrong algorithm");
        // Third spatial scaler uses the embedded NVIDIA NVScaler compute
        // kernel. Distinguish it from passthrough, FSR and EdgeNet.
        const auto fsr=out;
        o.sr=capui::sr::Nis;shown=gpu.present(o,{},1,&out);
        if(!shown.srActive || mse(*off,*out)<.1 || mse(*edgeNet,*out)<.1 || mse(*fsr,*out)<.1)
            throw std::runtime_error("NIS no effect / wrong algorithm");
        auto card=b;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            bool keep=x>=8&&x<w-8&&y>=6&&y<h-6;
            for(int c=0;c<3;++c)card.pixels[4*(x+y*w)+c]=keep?81+c*23:250;
        }
        gpu.upload(card);
        for (auto scaler : {capui::sr::Fsr1, capui::sr::Nis}) {
            // This viewport is >2x after cropping. In the NIS path it
            // exercises the capped intermediate, crop copy and final fit.
            SetWindowPos(window,nullptr,0,0,w*2+3,h*2+1,SWP_NOMOVE|SWP_NOZORDER);
            o.sr=scaler;
            shown=gpu.present(o,{8,6,8,6},1,&out);
            if(!shown.srActive)throw std::runtime_error("crop SR bypassed");
            auto v=cap::detail::layout(out->width,out->height,w-16,h-12,false,false,1);
            for(int y=0;y<out->height;++y)for(int x=0;x<out->width;++x){
                bool inside=x+.5>=v.x&&x+.5<v.x+v.w&&y+.5>=v.y&&y+.5<v.y+v.h;
                for(int c=0;c<3;++c)if(std::abs(int(out->pixels[4*(x+y*out->width)+c])-(inside?81+c*23:0))>1)
                    throw std::runtime_error("SR crop/letterbox borders leaked");
            }
            SetWindowPos(window,nullptr,0,0,w,h,SWP_NOMOVE|SWP_NOZORDER);
            shown=gpu.present(o,{},1,&out);
            if(shown.srActive||out->pixels!=card.pixels)throw std::runtime_error("SR 1:1 bypass failed");
        }
        std::puts("FSR1 and NIS: distinct readbacks, crop/letterbox guards and native bypass pass");
        // Non-integral shrink: compare every output pixel with the analytic
        // area of the input checkerboard it covers, not just the mean (which
        // is also ~128 for a badly aliased alternating black/white output).
        const int dw=80,dh=45;
        SetWindowPos(window,nullptr,0,0,dw,dh,SWP_NOMOVE|SWP_NOZORDER);
        o.sr=2;o.integerScale=true;gpu.upload(edges);
        shown=gpu.present(o,{},1,&out);
        if(!out||out->width!=dw||out->height!=dh||shown.native1to1||shown.srActive)
            throw std::runtime_error("downscale running super resolution or wrong viewport");
        int worst=0;
        for(int y=0;y<dh;++y)for(int x=0;x<dw;++x){
            double x0=double(x*w)/dw,x1=double((x+1)*w)/dw;
            double y0=double(y*h)/dh,y1=double((y+1)*h)/dh,sum=0.;
            for(int j=int(y0);j<std::ceil(y1);++j)for(int i=int(x0);i<std::ceil(x1);++i)
                if((i^j)&1)sum+=255.*(std::min(x1,i+1.)-std::max(x0,double(i)))*
                                     (std::min(y1,j+1.)-std::max(y0,double(j)));
            int expected=int(std::lround(sum/((x1-x0)*(y1-y0))));
            worst=std::max(worst,std::abs(int(out->pixels[4*(x+y*dw)])-expected));
        }
        std::printf("fractional checkerboard reduction: max absolute error = %d / 255\n",worst);
        if(worst>1)throw std::runtime_error("downscale disagrees with area reference");
        o.integerScale=false;
        if(argc>2) {
            // Optional UI chart from tests/sr_reference.py --ppm INPUT.ppm
            std::ifstream in(argv[2],std::ios::binary);
            std::string magic;int maxValue=0;cap::Frame chart;
            in>>magic>>chart.width>>chart.height>>maxValue;
            int eol=in.get(); if(eol=='\r')eol=in.get();
            if(!in||magic!="P6"||maxValue!=255||eol!='\n'||chart.width<=0||chart.width>4096||
               chart.height<=0||chart.height>4096)throw std::runtime_error("expected binary PPM RGB8");
            chart.pixels.resize(4ull*chart.width*chart.height);
            for(size_t i=0;i<chart.pixels.size();i+=4){
                unsigned char rgb[3];in.read(reinterpret_cast<char*>(rgb),3);
                if(!in)throw std::runtime_error("incomplete PPM");
                chart.pixels[i]=rgb[2];chart.pixels[i+1]=rgb[1];chart.pixels[i+2]=rgb[0];chart.pixels[i+3]=255;
            }
            SetWindowPos(window,nullptr,0,0,chart.width*2,chart.height*2,SWP_NOMOVE|SWP_NOZORDER);
            gpu.upload(chart);o.sr=0;gpu.present(o,{},1,&out);ppm(dir,"chart-d3d11-off",*out);
            o.sr=2;gpu.present(o,{},1,&out);ppm(dir,"chart-d3d11-edgenet",*out);
            o.sr=3;gpu.present(o,{},1,&out);ppm(dir,"chart-d3d11-fsr1",*out);
            o.sr=capui::sr::Nis;gpu.present(o,{},1,&out);ppm(dir,"chart-d3d11-nis",*out);
        }
        std::puts("D3D11 synthetic input/readback: pass");
    }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());result=1;}
    DestroyWindow(window);return result;
}
