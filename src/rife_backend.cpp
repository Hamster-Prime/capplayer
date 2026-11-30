// CapPlayer adapter for the unmodified vs-mlrt rife_v2 / Practical-RIFE model.
// Local trusted components only. No binary or model download and no game hooks.
#include <cstring>
#include "rife_backend.h"
#include "rife_input.h"
#include "rife_model.h"
#include "parallel_rows.h"
#include "rife_ort/onnxruntime_c_api.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace cap::detail {
namespace {
using Path = std::filesystem::path;
Path runtimeDir() {
    std::wstring image(32768, L'\0');
    DWORD len = GetModuleFileNameW(nullptr, image.data(), static_cast<DWORD>(image.size()));
    if (!len || len >= image.size()) throw std::runtime_error("RIFE: executable path unavailable");
    image.resize(len);
    auto parent=Path(image).parent_path() / L"runtime";
    auto manual=parent / L"rife", bundled=parent / L"rife-bundled";
    // Never mix components from two distributions, even if a manual
    // installation is incomplete. Its error must remain diagnosable.
    return !std::filesystem::exists(manual) && std::filesystem::is_directory(bundled) ? bundled : manual;
}
struct Library {
    HMODULE module{};
    ~Library() { if (module) FreeLibrary(module); }
    void open(const Path& file, const char* label) {
        module = LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) throw std::runtime_error(std::string("RIFE: missing or incompatible ") + label +
            " in selected runtime folder (Windows error " + std::to_string(GetLastError()) + ")");
    }
};
struct OrtCheck {
    const OrtApi* api{};
    void operator()(OrtStatus* err) const {
        if (!err) return;
        const auto code = api->GetErrorCode(err);
        std::string text = api->GetErrorMessage(err);
        api->ReleaseStatus(err);
        throw std::runtime_error("RIFE/ORT " + std::to_string(code) + ": " + text);
    }
};
template<class T> struct Handle {
    T* p{};
    void(ORT_API_CALL *release)(T*){};
    explicit Handle(decltype(release) fn):release(fn){}
    ~Handle() { if (p) release(p); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
// Validate the untouched v2 graph. Its declared output dimensions are ALL
// symbolic, so the actual shape must be checked / constrained at Run as well.
void checkModel(const OrtApi& api, OrtSession* session) {
    OrtCheck ck{&api};
    OrtAllocator* allocator{};
    ck(api.GetAllocatorWithDefaultOptions(&allocator));
    for(int output=0;output<=1;++output) {
        size_t count{};
        ck((output?api.SessionGetOutputCount:api.SessionGetInputCount)(session,&count));
        if(count!=1) throw std::runtime_error("RIFE: expected single-input single-output rife_v2 graph");
        char* name{};
        ck((output?api.SessionGetOutputName:api.SessionGetInputName)(session,0,allocator,&name));
        bool correct = std::strcmp(name,output?"output":"input")==0;
        allocator->Free(allocator,name);
        if(!correct) throw std::runtime_error("RIFE: incompatible model tensor name");
        Handle<OrtTypeInfo> type(api.ReleaseTypeInfo);
        ck((output?api.SessionGetOutputTypeInfo:api.SessionGetInputTypeInfo)(session,0,&type.p));
        const OrtTensorTypeAndShapeInfo* tensor{};
        ck(api.CastTypeInfoToTensorInfo(type.p,&tensor));
        if(!tensor) throw std::runtime_error("RIFE: expected tensor");
        ONNXTensorElementDataType dtype{}; size_t rank{};
        ck(api.GetTensorElementType(tensor,&dtype)); ck(api.GetDimensionsCount(tensor,&rank));
        if(dtype!=ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || rank!=4)
            throw std::runtime_error("RIFE: expected rank-four FP32 tensors");
        std::array<int64_t,4> dims{};
        ck(api.GetDimensions(tensor,dims.data(),dims.size()));
        if((dims[0]!=-1 && dims[0]!=1) || (output?(dims[1]!=-1 && dims[1]!=3):dims[1]!=7)
                || dims[2]!=-1 || dims[3]!=-1)
            throw std::runtime_error("RIFE: wrong tensor dimensions; use rife_v2/rife_v4.26.onnx");
    }
}
}

struct RifeBackend::Impl {
    Library dml,ort;
    const OrtApi* api{};
    OrtEnv* env{};
    OrtSession* session{};
    OrtMemoryInfo* memory{};
    OrtRunOptions* run{};
    std::atomic<bool> stopped{false};
    RifeInput<Frame> input;
    ~Impl() {
        if(!api) return;
        if(run) api->ReleaseRunOptions(run);
        if(memory) api->ReleaseMemoryInfo(memory);
        if(session) api->ReleaseSession(session);
        if(env) api->ReleaseEnv(env);
    }
    void initialize() {
        auto dir = runtimeDir();
        auto model = dir / L"rife_v4.26.onnx";
        auto modelBytes=readRifeModel(model);
        dml.open(dir / L"DirectML.dll","DirectML.dll");
        ort.open(dir / L"onnxruntime.dll","onnxruntime.dll");
        auto get = reinterpret_cast<decltype(&OrtGetApiBase)>(GetProcAddress(ort.module,"OrtGetApiBase"));
        using AppendDml = OrtStatus*(ORT_API_CALL*)(OrtSessionOptions*,int);
        auto append = reinterpret_cast<AppendDml>(GetProcAddress(ort.module,"OrtSessionOptionsAppendExecutionProvider_DML"));
        const OrtApiBase* base = get ? get() : nullptr;
        if(!base || !(api=base->GetApi(ORT_API_VERSION)) || !append)
            throw std::runtime_error("RIFE: ONNX Runtime 1.24.x DirectML x64 is required");
        OrtCheck ck{api};
        ck(api->CreateEnv(ORT_LOGGING_LEVEL_WARNING,"CapPlayer.RIFE",&env));
        ck(api->DisableTelemetryEvents(env));
        Handle<OrtSessionOptions> opt(api->ReleaseSessionOptions);
        ck(api->CreateSessionOptions(&opt.p));
        ck(api->SetSessionExecutionMode(opt.p,ORT_SEQUENTIAL));
        ck(api->DisableMemPattern(opt.p)); // required by DirectML
        ck(api->SetSessionGraphOptimizationLevel(opt.p,ORT_ENABLE_EXTENDED));
        ck(append(opt.p,0)); // request DML explicitly: never retry with a CPU-only session
        ck(api->CreateSessionFromArray(env,modelBytes.data(),modelBytes.size(),opt.p,&session));
        checkModel(*api,session);
        ck(api->CreateCpuMemoryInfo(OrtArenaAllocator,OrtMemTypeDefault,&memory));
        ck(api->CreateRunOptions(&run));
    }
    FramePtr process(const FramePtr& a,const FramePtr& b,double t) {
        auto checkCancel=[&]{
            if(stopped.load(std::memory_order_relaxed)) throw std::runtime_error("RIFE: cancelled");
        };
        input.prepare(a,b,t,checkCancel);
        const int w=a->width,h=a->height,pw=input.width(),ph=input.height();
        const size_t plane=size_t(pw)*ph,bytes=a->pixels.size();
        Handle<OrtValue> in(api->ReleaseValue),out(api->ReleaseValue);
        OrtCheck ck{api};
        int64_t dims[]{1,7,ph,pw};
        ck(api->CreateTensorWithDataAsOrtValue(memory,input.data(),input.size()*sizeof(float),dims,4,
            ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,&in.p));
        const char* inputs[]{"input"},*outputs[]{"output"};
        const OrtValue* values[]{in.p};
        checkCancel();
        // Request default CPU output from Run. ORT allocates; Handle releases
        // even when shape/placement checking or later frame packing fails.
        ck(api->Run(session,run,inputs,values,1,outputs,1,&out.p));
        checkCancel();
        Handle<OrtTensorTypeAndShapeInfo> info(api->ReleaseTensorTypeAndShapeInfo);
        if(!out.p) throw std::runtime_error("RIFE: empty model output");
        ck(api->GetTensorTypeAndShape(out.p,&info.p));
        size_t rank{}; ONNXTensorElementDataType dtype{};
        ck(api->GetDimensionsCount(info.p,&rank));
        ck(api->GetTensorElementType(info.p,&dtype));
        std::array<int64_t,4> shape{};
        if(rank!=4 || dtype!=ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT)
            throw std::runtime_error("RIFE: expected FP32 output of rank four");
        ck(api->GetDimensions(info.p,shape.data(),shape.size()));
        if(shape!=std::array<int64_t,4>{1,3,ph,pw})
            throw std::runtime_error("RIFE: expected a full padded RGB output");
        const OrtMemoryInfo* placement{};
        ck(api->GetTensorMemoryInfo(out.p,&placement));
        OrtMemoryInfoDeviceType device{};
        api->MemoryInfoGetDeviceType(placement,&device);
        if(device!=OrtMemoryInfoDeviceType_CPU)
            throw std::runtime_error("RIFE: expected host-readable output tensor");
        void* data{}; ck(api->GetTensorMutableData(out.p,&data));
        if(!data) throw std::runtime_error("RIFE: model returned no pixel data");
        const auto* output=static_cast<const float*>(data);
        auto f=std::make_shared<Frame>(); f->width=w;f->height=h;f->pixelAspect=b->pixelAspect;
        f->timestamp=static_cast<int64_t>(((1.-t)*double(a->timestamp)+t*double(b->timestamp)));
        f->pixels.resize(bytes);
        uint8_t* pixels=f->pixels.data();
        parallelRows(h,[&](int y0,int y1){
            for(int y=y0;y<y1;++y) {
                checkCancel();
                for(int x=0;x<w;++x){
                    size_t i=size_t(y)*pw+x,j=4*(size_t(y)*w+x);
                    for(int c=0;c<3;++c) {
                        float v=output[(2-c)*plane+i];
                        if(!std::isfinite(v)) throw std::runtime_error("RIFE: non-finite model output");
                        pixels[j+c]=static_cast<uint8_t>(std::clamp(v,0.f,1.f)*255.f+.5f);
                    }
                    pixels[j+3]=255;
                }
            }
        });
        return f;
    }
};
RifeBackend::RifeBackend():impl(std::make_unique<Impl>()) {impl->initialize();}
RifeBackend::~RifeBackend()=default;
FramePtr RifeBackend::interpolate(const FramePtr& a,const FramePtr& b,double t){return impl->process(a,b,t);}
bool RifeBackend::available() const noexcept{return impl && !impl->stopped.load(std::memory_order_relaxed);}
void RifeBackend::cancel() noexcept {
    if(!impl->stopped.exchange(true,std::memory_order_relaxed)) {
        if(auto status=impl->api->RunOptionsSetTerminate(impl->run)) impl->api->ReleaseStatus(status);
    }
}
}
