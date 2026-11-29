#pragma once
#include "video.h"
#include <cstddef>
#include <memory>
#include <string>

namespace capplayer {
// Caller starts Media Foundation before constructing/using Recorder.
// start/stop/destruction are UI-thread operations. The two input callbacks
// never wait for encoding or disk I/O. stop() joins and finalizes the file.
class Recorder {
public:
    Recorder();
    ~Recorder();
    Recorder(const Recorder&) = delete;
    void start(const std::wstring& path,int width,int height,double fps,unsigned audioRate);
    void stop();
    void video(cap::FramePtr frame);
    void audio(const int16_t* stereo,size_t frames,unsigned rate,int64_t qpc100ns);
    bool active() const;
    std::wstring takeNotice();
private:
    struct Impl;
    std::unique_ptr<Impl> p;
};
// Lossless rendered screenshot, no UI. Returns an error message or empty.
std::wstring savePng(const std::wstring& path,cap::FramePtr frame);
}
