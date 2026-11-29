// Optional integration test: requires a D3D11 device and an interactive desktop.
#include "../src/video_gpu.h"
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
        gpu.upload(b);o.targetFps=120;
        for(int i:{1,2,3}){
            double t=.25*i;auto gt=pattern(shift*i/4);auto fade=a;
            for(size_t j=0;j<fade.pixels.size();++j)fade.pixels[j]=(uint8_t)std::lround((1-t)*a.pixels[j]+t*b.pixels[j]);
            gpu.present(o,{},t,&out);
            double actual=mse(*out,gt),baseline=mse(fade,gt);
            std::printf("phase %.2f: interpolation MSE %.4f, crossfade %.4f\n",t,actual,baseline);
            ppm(dir,"phase-"+std::to_string(i),*out);
            if(actual>=baseline)throw std::runtime_error("motion-warp did not improve known translation");
        }
        o.targetFps=0;
        SetWindowPos(window,nullptr,0,0,w*2,h*2,SWP_NOMOVE|SWP_NOZORDER);
        gpu.present(o,{},1,&out);auto off=out;ppm(dir,"off",*out);
        o.sr=2;gpu.present(o,{},1,&out);ppm(dir,"sr",*out);
        if(mse(*out,*off)<.01)throw std::runtime_error("SR has no effect");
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
        }
        std::puts("D3D11 synthetic input/readback: pass");
    }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());result=1;}
    DestroyWindow(window);return result;
}
