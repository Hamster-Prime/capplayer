#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace capplayer {
struct AudioEndpoint {
    std::wstring id, name, containerId;
};
struct AudioRoute {
    std::wstring inputId, outputId; // No implicit microphone. Empty output = default console output.
    bool exclusive = false; // Exclusive render only. Capture uses the endpoint mix format.
};
struct AudioSettings {
    float volume = 0.45f;
    bool mute = false, leveling = false, night = false;
    int manualDelayMs = 0;
    // Additional measured/estimated video processing delay, not total display latency.
    double videoDelayMs = 0;
};
struct AudioStatus {
    bool running = false, exclusive = false;
    int delayMs = 0; // Requested extra monitor hold, not an end-to-end measurement.
    std::wstring message;
    uint64_t underruns = 0;
    unsigned sampleRate = 0; // Capture / recording sample rate.
};
// Interleaved, downmixed stereo PCM16 BEFORE monitor gain, mute, night mode, and delay.
// Called on the WASAPI event thread; copy into a bounded queue, do not block.
// Time is the packet start in system QPC converted to 100 ns units (not stream-relative).
using RawAudioCallback = std::function<void(const int16_t*, size_t, unsigned, int64_t)>;

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;
    static std::vector<AudioEndpoint> inputs();
    static std::vector<AudioEndpoint> outputs();
    // Match an MF video symbolic link to the capture endpoint of the same
    // physical USB device. Empty result means "ask the user", not default mic.
    static std::wstring matchInput(const std::wstring& videoSymbolicLink,
                                   const std::wstring& videoName,
                                   const std::vector<AudioEndpoint>& available);
    void start(AudioRoute, RawAudioCallback = {});
    void stop();
    void configure(AudioSettings);
    AudioStatus status() const;
private:
    struct Impl;
    std::unique_ptr<Impl> p;
};
}
