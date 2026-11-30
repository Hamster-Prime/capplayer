// CapPlayer: built instead of NvOfSession.cpp when the NVIDIA Optical Flow SDK
// 5.x (developer download) is not staged. Every session reports unavailable,
// so the graph uses its AMD / GPU-DIS optical-flow providers instead.
#include "veyra/ngx/NvOfSession.h"

namespace veyra::ngx {
NvOfSession::~NvOfSession() { shutdown(); }

bool NvOfSession::initialize(ID3D12Device*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*,
                             ID3D12Resource*, const Desc&, Status& status) {
    status = Status::LoadLibraryFailure; // SDK not included in this build
    return false;
}
bool NvOfSession::execute(uint64_t, Status& status) {
    status = Status::DeviceFailure;
    return false;
}
bool NvOfSession::unregisterAll(Status& status) {
    status = Status::Ok;
    return true;
}
void NvOfSession::shutdown() { initialized_ = false; }
} // namespace veyra::ngx
