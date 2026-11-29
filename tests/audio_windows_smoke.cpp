#include "../src/audio.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <atomic>

using namespace capplayer;
static void expect(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
int main(int argc,char** argv){
    try{
        auto inputs=AudioEngine::inputs(),outputs=AudioEngine::outputs();
        std::cout<<"WASAPI endpoints: "<<inputs.size()<<" input, "<<outputs.size()<<" output\n";
        std::vector<AudioEndpoint> fake{{L"one",L"Digital Audio Interface (HD60 X)",{}},
                                        {L"mic",L"Built-in Microphone",{}}};
        expect(AudioEngine::matchInput(L"",L"HD60 X",fake)==L"one","unique device name");
        expect(AudioEngine::matchInput(L"",L"USB Video",fake).empty(),"unmatched USB camera opened microphone");
        fake.push_back({L"other",L"HD60 X",{}});
        expect(AudioEngine::matchInput(L"",L"HD60 X",fake).empty(),"ambiguous endpoints not rejected");
        AudioEngine engine;
        for(auto id:{L"",L"missing_capture_endpoint"}){
            engine.start({id,L"",true});
            AudioStatus s;
            for(int i=0;i<250;++i){
                s=engine.status();
                if(!s.message.empty() && s.message!=L"正在打开音频端点")break;
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            expect(!s.running && !s.message.empty() && s.message!=L"正在打开音频端点",
                   "unavailable endpoint not reported");
            engine.stop();expect(engine.status().message.empty(),"stale endpoint state after stop");
        }
        std::cout<<"PASS: no-guess matching, missing endpoint errors, worker stop/restart\n";
        // Opt-in only: this mode is intended for an isolated Wine ALSA null
        // sandbox with exactly one synthetic input and one synthetic output.
        if(argc==2 && std::string(argv[1])=="--synthetic-endpoints"){
            expect(inputs.size()==1 && outputs.size()==1,"requires isolated synthetic endpoints");
            for(bool requestExclusive:{false,true}){
                std::atomic<uint64_t> frames{0};
                AudioSettings s;s.videoDelayMs=37;s.volume=0;engine.configure(s);
                engine.start({inputs[0].id,outputs[0].id,requestExclusive},
                    [&](const int16_t* pcm,size_t n,unsigned rate,int64_t stamp){
                        if(pcm && n && rate && stamp>0)frames.fetch_add(n,std::memory_order_relaxed);
                    });
                AudioStatus status;
                for(int i=0;i<250;++i){
                    status=engine.status();
                    if(status.running && status.delayMs==37 && frames.load()>=2048)break;
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
                std::cout<<"request exclusive="<<requestExclusive<<", active="<<status.exclusive
                         <<", rate="<<status.sampleRate<<", frames="<<frames<<", hold="<<status.delayMs<<"\n";
                expect(status.running && status.delayMs==37 && frames.load()>=2048,"event playback or raw PCM callback failed");
                s.videoDelayMs=0;engine.configure(s);
                for(int i=0;i<100 && engine.status().delayMs!=0;++i)
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                expect(engine.status().delayMs==0,"monitor delay did not return to bypass");
                engine.stop();
            }
            std::cout<<"PASS: synthetic event capture, PCM callback, monitor playback/hold, bypass, release\n";
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
