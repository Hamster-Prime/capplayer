// Implementation detail included in export.cpp's anonymous namespace.
// AVI 1.0, MJPEG (independent JPEG images) + optional PCM16 stereo.
// Integer ticks for both streams, bounded index and no silent overwrites.
class AviWriter {
    struct Entry {DWORD id, flags, offset, size;};
    struct Chunk {DWORD sizeOffset;};
    HANDLE file=INVALID_HANDLE_VALUE;
    Ptr<IWICImagingFactory> factory;
    std::vector<Entry> index;
    DWORD position=0,videoFrames=0,audioFrames=0,allFramesPos=0,videoLenPos=0,audioLenPos=0;
    DWORD w=0,h=0,rate=0,fr=0,moviOffset=0;
    Chunk root{},movi{};
    std::vector<BYTE> previousJpeg;
    static constexpr DWORD maxSize=1800u*1024*1024;
    static DWORD four(const char* s){
        return DWORD((uint8_t)s[0])|(DWORD((uint8_t)s[1])<<8)|(DWORD((uint8_t)s[2])<<16)|(DWORD((uint8_t)s[3])<<24);
    }
    void put(const void* b,DWORD bytes){
        DWORD n=0;if(!WriteFile(file,b,bytes,&n,nullptr)||n!=bytes)throw Failure{L"AVI 写入失败（空间或磁盘错误）。"};
        position+=bytes;
    }
    void word(WORD n){put(&n,2);}void dword(DWORD n){put(&n,4);}
    void set(DWORD p,DWORD value){
        LARGE_INTEGER at{};at.QuadPart=p;
        if(!SetFilePointerEx(file,at,nullptr,FILE_BEGIN))throw Failure{L"无法回写 AVI 索引。"};
        DWORD bytes=0;bool good=WriteFile(file,&value,4,&bytes,nullptr)&&bytes==4;
        at.QuadPart=position;
        if(!SetFilePointerEx(file,at,nullptr,FILE_BEGIN)||!good)throw Failure{L"无法更新 AVI 长度。"};
    }
    Chunk begin(const char* tag){dword(four(tag));auto p=position;dword(0);return {p};}
    Chunk list(const char* tag,const char* type){auto c=begin(tag);dword(four(type));return c;}
    void end(Chunk c){
        auto n=position-c.sizeOffset-4;set(c.sizeOffset,n);
        if(n&1){BYTE zero=0;put(&zero,1);}
    }
    void streamHeader(bool audio){
        auto c=begin("strh");dword(four(audio?"auds":"vids"));dword(audio?0:four("MJPG"));
        dword(0);word(0);word(0);dword(0);dword(audio?1:1000);dword(audio?rate:fr);dword(0);
        (audio?audioLenPos:videoLenPos)=position;dword(0);dword(0);dword(0xffffffff);
        dword(audio?4:0);word(0);word(0);word((WORD)(audio?0:w));word((WORD)(audio?0:h));end(c);
    }
    void data(const char* id,bool key,const void* ptr,DWORD len){
        if(uint64_t(position)+8+len+1+(index.size()+1)*16+8>maxSize||index.size()>=4000000)
            throw Limit{};
        DWORD offset=position-moviOffset,tag=four(id);
        index.push_back({tag,key?0x10u:0u,offset,len});
        dword(tag);dword(len);put(ptr,len);if(len&1){BYTE b=0;put(&b,1);}
    }
    std::vector<BYTE> compress(const cap::Frame& f){
        // One ordinary JPEG (JFIF) per AVI frame. WIC ships with Windows.
        Ptr<IStream> mem;verify(CreateStreamOnHGlobal(nullptr,TRUE,mem.put()),L"JPEG 内存不足");
        Ptr<IWICBitmapEncoder> enc;verify(factory->CreateEncoder(GUID_ContainerFormatJpeg,nullptr,enc.put()),L"WIC JPEG 编码器不可用");
        verify(enc->Initialize(mem.get(),WICBitmapEncoderNoCache),L"JPEG 初始化失败");
        Ptr<IWICBitmapFrameEncode> im;Ptr<IPropertyBag2> pr;verify(enc->CreateNewFrame(im.put(),pr.put()),L"无法建立 JPEG 图像");
        verify(im->Initialize(pr.get()),L"无法初始化 JPEG 帧");verify(im->SetSize(w,h),L"JPEG 尺寸无效");
        GUID fmt=GUID_WICPixelFormat24bppBGR;verify(im->SetPixelFormat(&fmt),L"JPEG 格式不可用");
        if(fmt!=GUID_WICPixelFormat24bppBGR)throw Failure{L"WIC JPEG 不支持 BGR24。"};
        // Batch rows into stripes to bound scratch memory and reduce COM calls.
        constexpr UINT rows=32;std::vector<BYTE> stripe(size_t(w)*3*rows);
        for(UINT y=0;y<h;y+=rows){
            UINT count=std::min<UINT>(rows,h-y);auto src=f.pixels.data()+size_t(y)*w*4;
            for(size_t i=0;i<size_t(count)*w;++i)std::memcpy(&stripe[i*3],&src[i*4],3);
            verify(im->WritePixels(count,w*3,count*w*3,stripe.data()),L"JPEG 编码失败");
        }
        verify(im->Commit(),L"JPEG 编码失败");verify(enc->Commit(),L"JPEG 封装失败");im.reset();enc.reset();
        STATSTG st{};verify(mem->Stat(&st,STATFLAG_NONAME),L"JPEG 长度无效");
        if(st.cbSize.QuadPart==0||st.cbSize.QuadPart>=128ull*1024*1024)throw Failure{L"JPEG 超出单帧上限。"};
        LARGE_INTEGER zero{};verify(mem->Seek(zero,STREAM_SEEK_SET,nullptr),L"JPEG 回读失败");
        std::vector<BYTE> jpeg(size_t(st.cbSize.QuadPart));ULONG got=0;
        verify(mem->Read(jpeg.data(),(ULONG)jpeg.size(),&got),L"JPEG 回读失败");
        if(got!=jpeg.size())throw Failure{L"JPEG 数据不完整。"};
        return jpeg;
    }
    void writeJpeg(){data("00dc",true,previousJpeg.data(),(DWORD)previousJpeg.size());++videoFrames;}
    void writePcm(const int16_t* pcm,DWORD samples){data("01wb",true,pcm,samples*4);audioFrames+=samples;}
public:
    struct Limit {};
    ~AviWriter(){if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
    DWORD count()const{return videoFrames;}
    void open(const std::wstring& tmp,int width,int height,double fps,unsigned audioRate,bool& owned){
        verify(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
               IID_IWICImagingFactory,factory.ppv()),L"WIC JPEG 不可用");
        w=width;h=height;rate=audioRate;fr=(DWORD)std::lround(fps*1000);
        file=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE)throw Failure{L"AVI 临时文件无法创建（目录不可写或文件已存在）。"};
        owned=true;
        root=list("RIFF","AVI ");auto hdrl=list("LIST","hdrl"),avih=begin("avih");
        dword((DWORD)std::lround(1e6/fps));dword(0);dword(0);dword(0x10);allFramesPos=position;
        dword(0);dword(0);dword(rate?2:1);dword(0);dword(w);dword(h);for(int k=0;k<4;++k)dword(0);end(avih);
        auto vs=list("LIST","strl");streamHeader(false);auto vf=begin("strf");
        dword(40);dword(w);dword(h);word(1);word(24);dword(four("MJPG"));dword(w*h*3);for(int k=0;k<4;++k)dword(0);end(vf);end(vs);
        if(rate){
            auto as=list("LIST","strl");streamHeader(true);auto af=begin("strf");
            word(1);word(2);dword(rate);dword(rate*4);word(4);word(16);end(af);end(as);
        }
        end(hdrl);movi=list("LIST","movi");moviOffset=position-4;
    }
    void video(const cap::Frame& f,Time elapsed){
        // AVI is constant frame rate. Hold the last genuine image across gaps,
        // rather than bringing following frames (or dialogue) forward in time.
        uint64_t desired=(uint64_t)std::llround(std::max<Time>(elapsed,0)*double(fr)/(1000.*second));
        if(desired<videoFrames)return;
        if(desired-videoFrames>(uint64_t)std::max<DWORD>(1,fr/1000)*10)throw Limit{};
        if(!previousJpeg.empty())while(videoFrames<desired)writeJpeg();
        previousJpeg=compress(f);
        while(videoFrames<=desired)writeJpeg();
    }
    void audio(const Packet& p,Time elapsed){
        if(!rate)return;
        uint64_t desired=(uint64_t)std::llround(std::max<Time>(0,elapsed)*double(rate)/second);
        uint64_t gap=desired>audioFrames?desired-audioFrames:0;
        if(gap>rate*10ULL)throw Limit{};
        std::array<int16_t,4096> silence{};
        while(gap){DWORD fill=(DWORD)std::min<uint64_t>(gap,2048);writePcm(silence.data(),fill);gap-=fill;}
        size_t n=p.pcm.size()/2;
        // Skip overlaps from initial packets preceding recorder start.
        uint64_t consumed=elapsed<0?(uint64_t)std::llround(-double(elapsed)*rate/second):0;
        consumed+=audioFrames>desired?audioFrames-desired:0;
        if(consumed<n)writePcm(p.pcm.data()+2*consumed,(DWORD)(n-consumed));
    }
    void close(){
        end(movi);auto idx=begin("idx1");
        if(!index.empty())put(index.data(),(DWORD)(index.size()*sizeof(Entry)));
        end(idx);end(root);set(allFramesPos,videoFrames);set(videoLenPos,videoFrames);
        if(rate)set(audioLenPos,audioFrames);
        if(!FlushFileBuffers(file))throw Failure{L"AVI 刷盘失败。"};
        CloseHandle(file);file=INVALID_HANDLE_VALUE;
    }
};
