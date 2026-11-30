// Links the whole vendored engine into one executable: catches unresolved
// symbols and import-library gaps without capture hardware or a GPU.
#include "veyra/engine/EngineController.h"
#include "veyra/source/CaptureCardSource.h"
#include <cstdio>
int wmain(){
    auto video=veyra::source::CaptureCardSource::deviceDetails(false);
    std::printf("capture devices: %zu\n",video.size());
    veyra::engine::EngineController engine;
    auto s=engine.snapshot();
    std::printf("engine idle=%d status-chars=%zu\n",int(engine.idle()),s.status.size());
    return 0;
}
