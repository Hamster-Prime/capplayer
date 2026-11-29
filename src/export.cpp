#include "export.h"
#include "video_win.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include <mfreadwrite.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <exception>
#include <string_view>
#include <limits>
#include <mutex>
#include <thread>

namespace capplayer {
namespace {
using cap::detail::Ptr;
using Time=LONGLONG;
constexpr Time second=10000000;
struct Failure {std::wstring text;};
struct CodecUnavailable : Failure {};
void verify(HRESULT hr,const wchar_t* context) {
    if(SUCCEEDED(hr))return;
    wchar_t hex[20]{};std::swprintf(hex,20,L"0x%08X",(unsigned)hr);
    throw Failure{std::wstring(context)+L"（"+hex+L"）"};
}
// Only a codec/transform negotiation failure may select the AVI alternative.
// Filesystem, allocation, stream-writing and unsupported source geometry errors never do.
void verifyCodec(HRESULT hr,const wchar_t* context){
    if(SUCCEEDED(hr))return;
    if(hr!=E_NOTIMPL && hr!=MF_E_TOPO_CODEC_NOT_FOUND && hr!=REGDB_E_CLASSNOTREG &&
       hr!=MF_E_INVALIDMEDIATYPE && hr!=MF_E_TOPO_CANNOT_CONNECT && hr!=MF_E_TOPO_CANNOT_FIND_DECRYPTOR)
        verify(hr,context);
    try{verify(hr,context);}catch(const Failure& f){throw CodecUnavailable{f};}
}
struct Apartment {
    HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    Apartment(){if(hr!=RPC_E_CHANGED_MODE)verify(hr,L"COM 初始化失败");}
    ~Apartment(){if(SUCCEEDED(hr))CoUninitialize();}
};
bool valid(const cap::Frame& f){
    return f.width>0&&f.height>0&&f.width<=16384&&f.height<=16384&&
           f.pixels.size()==size_t(f.width)*f.height*4;
}
Time clock100ns(){
    static const auto freq=[] {LARGE_INTEGER v{};QueryPerformanceFrequency(&v);return v.QuadPart;}();
    LARGE_INTEGER v{};QueryPerformanceCounter(&v);
    return (v.QuadPart/freq)*second+(v.QuadPart%freq)*second/freq;
}
void requireNew(const std::wstring& path){
    if(path.empty())throw Failure{L"未选择输出路径。"};
    if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)
        throw Failure{L"目标文件已存在，请使用新文件名。"};
}
// MoveFile refuses to replace a destination that appeared during encoding.
void publish(const std::wstring& tmp,const std::wstring& path){
    if(!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH))
        throw Failure{L"文件已封装，但不能移动到目标路径。临时文件："+tmp};
}
void u32(IMFAttributes* a,REFGUID guid,UINT32 v){
    verify(a->SetUINT32(guid,v),L"编码参数不可用");
}
void guid(IMFAttributes* a,REFGUID k,REFGUID v){
    verify(a->SetGUID(k,v),L"无法设置媒体类型");
}
Ptr<IMFMediaType> type(REFGUID major,REFGUID sub){
    Ptr<IMFMediaType> t;verify(MFCreateMediaType(t.put()),L"无法建立媒体类型");
    guid(t.get(),MF_MT_MAJOR_TYPE,major);guid(t.get(),MF_MT_SUBTYPE,sub);return t;
}
void geometry(IMFMediaType* t,int w,int h,double fps){
    verify(MFSetAttributeSize(t,MF_MT_FRAME_SIZE,w,h),L"分辨率无效");
    verify(MFSetAttributeRatio(t,MF_MT_FRAME_RATE,(UINT32)std::lround(fps*1000),1000),L"帧率无效");
    verify(MFSetAttributeRatio(t,MF_MT_PIXEL_ASPECT_RATIO,1,1),L"像素比例无效");
    u32(t,MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive);
    u32(t,MF_MT_YUV_MATRIX,MFVideoTransferMatrix_BT709);
    u32(t,MF_MT_VIDEO_NOMINAL_RANGE,MFNominalRange_16_235);
}
struct Session {
    Ptr<IMFByteStream> stream;
    Ptr<IMFSinkWriter> writer;
    DWORD videoStream=0,audioStream=0;
    void open(const std::wstring& path,int w,int h,double fps,unsigned rate,bool& owned){
        verify(MFCreateFile(MF_ACCESSMODE_WRITE,MF_OPENMODE_FAIL_IF_EXIST,MF_FILEFLAGS_NONE,
                            path.c_str(),stream.put()),L"不能创建 .partial 文件（目录不可写或临时文件已存在）");
        owned=true;
        Ptr<IMFAttributes> attrs;verify(MFCreateAttributes(attrs.put(),3),L"无法创建封装器");
        guid(attrs.get(),MF_TRANSCODE_CONTAINERTYPE,MFTranscodeContainerType_MPEG4);
        u32(attrs.get(),MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS,TRUE);
        verify(MFCreateSinkWriterFromURL(nullptr,stream.get(),attrs.get(),writer.put()),L"MP4 封装器不可用");
        auto v=type(MFMediaType_Video,MFVideoFormat_H264);geometry(v.get(),w,h,fps);
        u32(v.get(),MF_MT_AVG_BITRATE,(UINT32)std::clamp(w*double(h)*fps*.13,2500000.,60000000.));
        verifyCodec(writer->AddStream(v.get(),&videoStream),L"H.264 输出流不受支持");
        auto raw=type(MFMediaType_Video,MFVideoFormat_NV12);geometry(raw.get(),w,h,fps);
        u32(raw.get(),MF_MT_DEFAULT_STRIDE,w);u32(raw.get(),MF_MT_FIXED_SIZE_SAMPLES,TRUE);
        u32(raw.get(),MF_MT_SAMPLE_SIZE,(UINT32)(size_t(w)*h*3/2));
        Ptr<IMFMediaType> pcm;
        if(rate){
            auto a=type(MFMediaType_Audio,MFAudioFormat_AAC);
            u32(a.get(),MF_MT_AUDIO_SAMPLES_PER_SECOND,rate);u32(a.get(),MF_MT_AUDIO_NUM_CHANNELS,2);
            u32(a.get(),MF_MT_AUDIO_BITS_PER_SAMPLE,16);u32(a.get(),MF_MT_AUDIO_AVG_BYTES_PER_SECOND,20000);
            verifyCodec(writer->AddStream(a.get(),&audioStream),L"AAC 输出流不可用");
            pcm=type(MFMediaType_Audio,MFAudioFormat_PCM);
            u32(pcm.get(),MF_MT_AUDIO_NUM_CHANNELS,2);u32(pcm.get(),MF_MT_AUDIO_SAMPLES_PER_SECOND,rate);
            u32(pcm.get(),MF_MT_AUDIO_BITS_PER_SAMPLE,16);u32(pcm.get(),MF_MT_AUDIO_BLOCK_ALIGNMENT,4);
            u32(pcm.get(),MF_MT_AUDIO_AVG_BYTES_PER_SECOND,4*rate);
        }
        // Negotiate all output streams before binding any input transform.
        verifyCodec(writer->SetInputMediaType(videoStream,raw.get(),nullptr),L"无法启动 H.264 编码器（请检查 Media Feature Pack 或采集规格）");
        if(pcm)verifyCodec(writer->SetInputMediaType(audioStream,pcm.get(),nullptr),L"无法启动 AAC 编码器");
        verify(writer->BeginWriting(),L"无法开始录制");
    }
    template<class Fill>void sample(DWORD track,DWORD bytes,Time at,Time duration,Fill fill){
        Ptr<IMFMediaBuffer> buf;verify(MFCreateMemoryBuffer(bytes,buf.put()),L"录制缓冲区不足");
        BYTE* ptr=nullptr;verify(buf->Lock(&ptr,nullptr,nullptr),L"无法写入编码缓冲区");
        fill(ptr);verify(buf->Unlock(),L"无法提交编码缓冲区");
        verify(buf->SetCurrentLength(bytes),L"无法提交编码数据");
        Ptr<IMFSample> sm;verify(MFCreateSample(sm.put()),L"无法创建编码样本");
        verify(sm->AddBuffer(buf.get()),L"无法提交媒体样本");
        verify(sm->SetSampleTime(at),L"媒体时钟错误");
        verify(sm->SetSampleDuration(duration),L"媒体时长错误");
        verify(writer->WriteSample(track,sm.get()),L"编码中断（磁盘或编解码器错误）");
    }
};
// SDR BGRA -> NV12, BT.709 limited range. Chroma is averaged over a 2x2 block.
void toNV12(const cap::Frame& f,BYTE* dst){
    int w=f.width,h=f.height;auto uv=dst+size_t(w)*h;
    for(int y=0;y<h;y+=2)for(int x=0;x<w;x+=2){
        int rsum=0,gsum=0,bsum=0;
        for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx){
            size_t i=size_t(y+dy)*w+x+dx;
            int b=f.pixels[4*i],g=f.pixels[4*i+1],r=f.pixels[4*i+2];
            dst[i]=(BYTE)(16+((47*r+157*g+16*b+128)>>8));rsum+=r;gsum+=g;bsum+=b;
        }
        uv[(y/2)*w+x]=(BYTE)std::clamp(128+(-26*rsum-87*gsum+113*bsum+512)/1024,16,240);
        uv[(y/2)*w+x+1]=(BYTE)std::clamp(128+(112*rsum-102*gsum-10*bsum+512)/1024,16,240);
    }
}
struct Packet{
    cap::FramePtr frame;
    std::vector<int16_t> pcm;
    Time time=0;
    unsigned rate=0;
    size_t size()const{return frame?frame->pixels.size():pcm.size()*sizeof(int16_t);}
};

#include "avi_writer.inc"

}

struct Recorder::Impl {
    std::atomic<bool> accepting{false};
    std::atomic<unsigned> lost{0};
    std::atomic<unsigned> recordingRate{0};
    std::mutex lock,noticeLock;
    std::condition_variable ready;
    std::thread worker;
    std::deque<Packet> queue;
    size_t held=0;
    std::wstring notice;
    void message(std::wstring s){std::lock_guard<std::mutex> g(noticeLock);notice=std::move(s);}
    void submit(Packet packet){
        size_t bytes=packet.size();
        std::unique_lock<std::mutex> g(lock,std::try_to_lock);
        if(!g||queue.size()>=256||held+bytes>128u*1024u*1024u){++lost;return;}
        if(!accepting.load())return;
        try{queue.push_back(std::move(packet));held+=bytes;}catch(const std::bad_alloc&){++lost;return;}
        g.unlock();ready.notify_one();
    }
    void encode(std::wstring path,int w,int h,double fps,unsigned rate,Time start){
        std::wstring tmp=path+L".partial",result;
        bool owned=false,begun=false,saved=false;
        try{
            Apartment com;
            requireNew(path);
            if(w<2||h<2||(w&1)||(h&1)||w>8192||h>8192||!std::isfinite(fps)||fps<1||fps>240)
                throw Failure{L"H.264 录制需要有效帧率与偶数宽高（最大 8192）。"};
            if(rate && rate!=44100 && rate!=48000)throw Failure{L"AAC 录制仅支持 44.1 或 48 kHz 音频；可先关闭采集音频。"};
            Session s;AviWriter avi;bool fallback=false;
            try{s.open(tmp,w,h,fps,rate,owned);}
            catch(const CodecUnavailable& codec){
                s.writer.reset();s.stream.reset();
                if(owned && !DeleteFileW(tmp.c_str()))throw Failure{L"无法清理未初始化的 MP4 临时文件。"};
                owned=false;
                auto split=path.find_last_of(L"\\/");
                auto dot=path.find_last_of(L'.');
                if(dot!=std::wstring::npos&&(split==std::wstring::npos||dot>split))path.resize(dot);
                path+=L".avi";tmp=path+L".partial";requireNew(path);avi.open(tmp,w,h,fps,rate,owned);
                fallback=true;message(codec.text+L"。改用 AVI（MJPEG"+(rate?L" + PCM":L"")+L"），单文件上限 1800 MiB。");
            }
            begun=true;
            Time frameTime=(Time)std::llround(second/fps),previousVideo=-1,audioEnd=0;
            std::wstring interrupted;
            for(;;){
                Packet pk;
                {
                    std::unique_lock<std::mutex> g(lock);
                    ready.wait(g,[&]{return !accepting.load()||!queue.empty();});
                    if(queue.empty())break;
                    held-=queue.front().size();pk=std::move(queue.front());queue.pop_front();
                }
                if(pk.frame){
                    const auto& f=*pk.frame;
                    if(!valid(f)||f.width!=w||f.height!=h){
                        interrupted=L"源分辨率改变，已停止录制";break;
                    }
                    Time at=std::max(previousVideo+1,pk.time-start);
                    if(fallback){
                        try{avi.video(f,at);}catch(const AviWriter::Limit&){interrupted=L"达到 AVI 大小 / 时间间隔上限";break;}
                    }else s.sample(s.videoStream,(DWORD)(size_t(w)*h*3/2),at,frameTime,[&](BYTE* p){toNV12(f,p);});
                    previousVideo=at;
                }else if(rate&&!pk.pcm.empty()){
                    if(pk.rate!=rate){interrupted=L"音频采样率改变，已停止录制";break;}
                    auto duration=(Time)(pk.pcm.size()/2)*second/rate;
                    auto at=std::max(audioEnd,pk.time-start);
                    if(fallback){
                        try{avi.audio(pk,pk.time-start);}catch(const AviWriter::Limit&){interrupted=L"达到 AVI 大小 / 时间间隔上限";break;}
                    }else s.sample(s.audioStream,(DWORD)pk.size(),at,duration,[&](BYTE* p){std::memcpy(p,pk.pcm.data(),pk.size());});
                    audioEnd=at+duration;
                }
            }
            accepting.store(false);
            if(fallback)avi.close();else {
                verify(s.writer->Finalize(),L"录制文件未能封装");s.writer.reset();s.stream.reset();
            }
            if(previousVideo<0){begun=false;throw Failure{L"未录到有效视频帧。"};}
            publish(tmp,path);saved=true;result=(interrupted.empty()?L"录制已保存：":interrupted+L"，片段已保存：")+path;
            if(fallback)result+=rate?L"（AVI / MJPEG + PCM）":L"（AVI / MJPEG）";
        }catch(const Failure& f){result=f.text;}catch(const std::exception&){result=L"录制资源不足或编码器异常。";}
        accepting.store(false);
        {std::lock_guard<std::mutex> g(lock);queue.clear();held=0;}
        if(owned&&!saved&&!begun)DeleteFileW(tmp.c_str());
        else if(owned&&!saved)result+=L"；已保留临时文件："+tmp;
        unsigned dropped=lost.load();
        if(dropped)result+=L"；负载过高，跳过 "+std::to_wstring(dropped)+L" 个音视频包";
        message(std::move(result));
    }
};
Recorder::Recorder():p(new Impl){}
Recorder::~Recorder(){stop();}
bool Recorder::active()const{return p->accepting.load();}
void Recorder::start(const std::wstring& path,int w,int h,double fps,unsigned rate){
    stop();
    p->lost.store(0);p->recordingRate.store(rate);p->accepting.store(true);
    try{p->worker=std::thread(&Impl::encode,p.get(),path,w,h,fps,rate,clock100ns());}
    catch(...){p->accepting.store(false);p->message(L"无法启动录制线程。");}
}
void Recorder::stop(){
    // Synchronize the stop predicate with condvar.wait to avoid a lost wakeup.
    {std::lock_guard<std::mutex> g(p->lock);p->accepting.store(false);}
    p->ready.notify_one();if(p->worker.joinable())p->worker.join();
}
void Recorder::video(cap::FramePtr frame){
    if(!frame||!p->accepting.load())return;
    Packet v;v.frame=std::move(frame);v.time=clock100ns();p->submit(std::move(v));
}
void Recorder::audio(const int16_t* data,size_t frames,unsigned rate,int64_t at){
    if(!p->accepting.load()||!p->recordingRate.load()||!data||!frames||frames>192000)return;
    Packet a;a.time=at>0?at:clock100ns();a.rate=rate;
    try{a.pcm.assign(data,data+frames*2);}catch(const std::bad_alloc&){++p->lost;return;}
    p->submit(std::move(a));
}
std::wstring Recorder::takeNotice(){
    std::lock_guard<std::mutex> g(p->noticeLock);std::wstring out;out.swap(p->notice);return out;
}

std::wstring savePng(const std::wstring& path,cap::FramePtr frame){
    try{
        Apartment com;requireNew(path);
        if(!frame||!valid(*frame))throw Failure{L"没有可供截图的渲染帧。"};
        Ptr<IWICImagingFactory> factory;
        verify(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
                   IID_IWICImagingFactory,factory.ppv()),L"WIC 不可用");
        Ptr<IStream> memory;
        verify(CreateStreamOnHGlobal(nullptr,TRUE,memory.put()),L"截图内存不足");
        Ptr<IWICBitmapEncoder> encoder;
        verify(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,encoder.put()),L"PNG 编码器不可用");
        verify(encoder->Initialize(memory.get(),WICBitmapEncoderNoCache),L"无法初始化 PNG");
        Ptr<IWICBitmapFrameEncode> image;Ptr<IPropertyBag2> props;
        verify(encoder->CreateNewFrame(image.put(),props.put()),L"无法建立 PNG 图像");
        verify(image->Initialize(props.get()),L"无法初始化截图");
        UINT w=(UINT)frame->width,h=(UINT)frame->height;
        verify(image->SetSize(w,h),L"无效的截图尺寸");
        auto fmt=GUID_WICPixelFormat24bppBGR;
        verify(image->SetPixelFormat(&fmt),L"PNG 像素格式不受支持");
        if(fmt!=GUID_WICPixelFormat24bppBGR)throw Failure{L"PNG 编码器不支持 24 位 BGR 格式。"};
        std::vector<BYTE> row(size_t(w)*3);
        for(UINT y=0;y<h;++y){
            auto bgra=frame->pixels.data()+size_t(y)*w*4;
            for(UINT x=0;x<w;++x)std::memcpy(row.data()+3*x,bgra+4*x,3);
            verify(image->WritePixels(1,w*3,w*3,row.data()),L"PNG 像素写入失败");
        }
        verify(image->Commit(),L"截图帧封装失败");verify(encoder->Commit(),L"PNG 封装失败");
        image.reset();encoder.reset();
        STATSTG info{};verify(memory->Stat(&info,STATFLAG_NONAME),L"无法读取 PNG");
        LARGE_INTEGER zero{};verify(memory->Seek(zero,STREAM_SEEK_SET,nullptr),L"无法读取 PNG");
        const auto tmp=path+L".partial";
        HANDLE file=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)throw Failure{L"不能创建截图临时文件（目录不可写或 .partial 文件已存在）。"};
        std::array<BYTE,32768> chunk{};
        ULONGLONG remaining=info.cbSize.QuadPart;bool ok=remaining>0;
        while(ok&&remaining){
            ULONG n=(ULONG)std::min<ULONGLONG>(remaining,chunk.size()),got=0;DWORD put=0;
            ok=SUCCEEDED(memory->Read(chunk.data(),n,&got))&&got==n&&WriteFile(file,chunk.data(),n,&put,nullptr)&&put==n;
            remaining-=n;
        }
        if(ok)ok=FlushFileBuffers(file)!=FALSE;
        CloseHandle(file);
        if(!ok){DeleteFileW(tmp.c_str());throw Failure{L"无法将截图写入磁盘。"};}
        publish(tmp,path);return {};
    }catch(const Failure& f){return f.text;}catch(const std::exception&){return L"截图资源不足。";}
}
}
