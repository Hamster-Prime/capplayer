# NVIDIA Optical Flow API 5.0 headers

Only the unchanged `nvOpticalFlowCommon.h` and `nvOpticalFlowD3D12.h` API
headers are included. Each header explicitly grants the MIT license for that
header; its original copyright and notice are retained. No NVIDIA SDK samples,
SDK binaries, driver DLLs or model files are included.

Public source mirror: https://github.com/mbucchia/Optical-Flow-SDK
Commit: `54e68293b4898a530bc07e4d7df71efbc5d30f9b`
Paths: `NvOFInterface/nvOpticalFlowCommon.h`, `NvOFInterface/nvOpticalFlowD3D12.h`

SHA256:

- Common: `cdbdbf0797fc02d2de1051520d4164bb1e36b7722009f46cb16216675319436a`
- D3D12: `f12bbc6c54278cb5d3ae81723ca0363644f672fc3e72b635a709470ffdd6886f`

The player dynamically loads `nvofapi64.dll` from Windows System32; this is
provided by the user's NVIDIA graphics driver. A separate Optical Flow SDK
installation is unnecessary to use the player.

The menu probes the selected D3D12 adapter via the driver API once and caches
the result; Refresh Devices explicitly reprobes it. Availability is not based
on an RTX marketing-name match. The client requests API 5.0 even if the driver
supports a later version.
