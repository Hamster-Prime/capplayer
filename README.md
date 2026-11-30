# CapPlayer · 采集卡播放器

为 **HDMI 源 → USB/PCIe 采集卡 → Windows 屏幕与扬声器** 做的本地播放器。打开就是采集画面，不建场景、不推流、不联网下载组件。

**0.2.0 起，画质与补帧引擎换成 [Veyra](https://github.com/Likely7/Veyra-NRVideo)**（GPL-3.0，提交 `f8e88cd2`，源码随仓库附在 `veyra/`）：视频降噪、AI 降噪、抗锯齿、超分（含 RTX 视频超分）、RTX 视频 HDR、多种补帧、色彩、呈现节奏、声画同步、录制都来自 Veyra；CapPlayer 保留自己的 Win32 窗口、悬浮胶囊栏和按采集卡记忆的配置档。CapPlayer 因此整体以 **GPL-3.0** 发布。**0.2.0 是实验版，尚未在 Windows 实机上验收。**

## 安装

- **NVIDIA 显卡**：`CapPlayer-0.2.0-NVIDIA-x64-setup.exe`，含 DLSS 超分/帧生成、RTX 视频超分与 HDR、NVIDIA VFG 运行库，以及跨厂商的 FSR、XeSS。
- **AMD / Intel 显卡**：`CapPlayer-0.2.0-AMD-Intel-x64-setup.exe`，含 FSR 3.1 / FSR 4 帧生成与超分、XeSS；AMD FRC 与 AMD VideoSR 用显卡驱动自带的 AMF。
- 安装到 `%LOCALAPPDATA%\Programs\CapPlayer`，无需管理员权限，可离线安装；安装程序未签名。另见源码包与 `SHA256SUMS-0.2.0`。
- 需要 **Windows 10/11 x64、DirectX 12 显卡**。关闭占用采集卡的 OBS 等软件。

## 画质与补帧（设置 → F2）

| 页面 | 内容 |
|---|---|
| 设备与采集 | 采集卡、分辨率 / 帧率 / 像素格式（默认自动选最高清晰度与帧率）、采集音频、传输与色彩范围、配置档、保存目录 |
| 降噪与抗锯齿 | 视频降噪（Magpie / Anime4K 双边均值）、AI 降噪（NR，运行库需自行放入）、FXAA / SMAA / MLAA / DLAA |
| 超分辨率 | DLSS 超分、RTX 视频超分（标准 / 高码率 / 流媒体，低～超高）、AMD FSR、Intel XeSS、NIS、AMD VideoSR；目标 2K～8K、智能超分、双重超分、RTX 视频 HDR |
| 补帧 | ANR FG、DLSS 帧生成、Intel XeSS、FSR 3.1、FSR 4 ML、AMD FRC、RIFE、NVIDIA VFG；倍率 2X～8X（视后端），VFG 质量、光流、内容帧率、自适应倍率、帧节奏修复、HUD 锁定等 |
| 色彩 | 曝光、对比度、高光、阴影、白色、黑色、色温、色调、鲜艳度、饱和度、纹理、清晰度、去朦胧 |
| 声音 | 播放设备、音量、立体声混音、声画同步（自动 / 手动偏移）、采集音频格式（PCM / 位流） |
| 显示与界面 | 显示同步（自动 / 垂直同步 / 撕裂）、输出帧率上限、低延迟队列、可变刷新、HDR 输出、强制 SDR 预览、视频信息常显 |

本机显卡或安装包不支持的选项**显示为灰色并注明原因**，选择时不会生效；切换配置档或换显卡后，不支持的效果自动关闭并提示。

### 非官方组件（默认不附带）

以下组件只在用户**自行放入文件**后可用，CapPlayer 不附带、不下载，风险由用户自担：社区修改版 NVIDIA NR（`runtime/experimental/nr-ampere`、`nr-original`）、DLSS-G 内核补丁 / 性能模式 / 310.7 回退、AMD NR（`runtime/amd-nr*`）、ANR 帧生成。目录结构与 Veyra 2.2.2 便携版的 `runtime/` 相同，可从其官方 Release 复制。RIFE 需要 `runtime/rife` 中的 ONNX Runtime、DirectML 与 Veyra 格式的 `rife_v4.26_fp16.onnx`、`rife_v4.22_lite_fp16.onnx`。NVIDIA 光流（NVOF）需构建时提供 Optical Flow SDK 5.x，本版未包含，补帧改用 GPU DIS 光流。

## 操作

| 操作 | 方法 |
|---|---|
| 唤出控件 | 移到顶部标题区或底部胶囊位置；离开窗口立即隐藏，约 3 秒后收起 |
| 全屏 | 双击画面、F11；Esc 退出 |
| 设置 | F2 |
| 超分 / 补帧 | 底栏开关（补帧恢复上次的倍率） |
| 截图 / 录制 | P / R 或底栏；首次选择本地目录。录制的是处理后的画面与播放的声音 |
| 静音、音量 | M 或底栏 |

## 构建

需要 MSVC ABI：Visual Studio 2022，或 Linux 上的 clang-cl 交叉工具链（`cmake/clang-cl-msvc.cmake`，配合 xwin 取得的微软 CRT / Windows SDK 与 DXC）。厂商 SDK 放在不入库的 `third_party_local/`：

| 目录 | 来源 |
|---|---|
| `nvidia/DLSS` | NVIDIA/DLSS v310.9.16 |
| `nvidia/nv-codec-headers-13.0` | FFmpeg/nv-codec-headers n13.0.19.1 |
| `nvidia/cuda-driver/include` | CUDA 12.9 `cuda_cudart` 再分发包（仅头文件，VFG 需要） |
| `amd/FidelityFX-SDK-2.3.0`、`amd/AMF-SDK-1.5.3` | GPUOpen 官方仓库 |
| `intel/xess-3.0.2` | intel/xess v3.0.2 |
| `ort-dml` | NuGet Microsoft.ML.OnnxRuntime.DirectML 1.24.4、Microsoft.AI.DirectML 1.15.4 |
| `ffmpeg/ffmpeg-n8.1.3-…-win64-gpl-shared-8.1` | BtbN FFmpeg-Builds autobuild-2026-11-29-12-41 |
| `veyra-runtime/{nvidia,amd}` | Veyra 2.2.2 官方便携版中的 `runtime/`、`runtime_local/`、`licenses/` |

```sh
cmake -S . -B build-msvc -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/clang-cl-msvc.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-msvc --target CapPlayer veyra_shaders capplayer_engine_link_probe
python3 packaging/stage_runtime.py --exe build-msvc/CapPlayer.exe --shaders build-msvc/veyra/shaders \
  --ffmpeg third_party_local/ffmpeg/<ffmpeg dir> --third-party third_party_local --out build-msvc/stage-nvidia --gpu nvidia
makensis -DGPU=nvidia -DSTAGE=build-msvc/stage-nvidia -DFILES=build-msvc/files-nvidia.nsh packaging/installer.nsi
```

AMD / Intel 包把 `nvidia` 换成 `amd`。源码布局：`src/` CapPlayer 窗口、配置与功能探测，`veyra/` 引擎（本地改动见 `veyra/CAPPLAYER_CHANGES.md`），`packaging/` 安装与暂存。旧版 D3D11 渲染器（0.1.x）的源码保留在 `src/` 中但已不参与构建，见 0.1.4 提交。
