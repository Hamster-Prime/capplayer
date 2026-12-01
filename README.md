# CapPlayer · 采集卡播放器

为 **HDMI 源 → USB/PCIe 采集卡 → Windows 屏幕与扬声器** 做的本地播放器。打开就是采集画面，不建场景、不推流、不联网下载组件。

**0.2.0 起，画质与补帧引擎换成 [Veyra](https://github.com/Likely7/Veyra-NRVideo)**（GPL-3.0，提交 `f8e88cd2`，源码随仓库附在 `veyra/`）：视频降噪、AI 降噪、抗锯齿、超分（含 RTX 视频超分）、RTX 视频 HDR、多种补帧、色彩、呈现节奏、声画同步、录制都来自 Veyra；CapPlayer 保留自己的 Win32 窗口、悬浮胶囊栏和按采集卡记忆的配置档。CapPlayer 因此整体以 **GPL-3.0** 发布。**0.2.0 是实验版，尚未在 Windows 实机上验收。**

## 安装

从 [GitHub Releases](https://github.com/Hamster-Prime/capplayer/releases/tag/v0.2.0) 下载 **v0.2.0 预览版**，按显卡选择 `NVIDIA` 或 `AMD-Intel` 的安装程序 / 便携 ZIP。便携版完整解压后运行 `CapPlayer.exe`，不要只复制 EXE。两种包均包含本次界面改版和内置光流；公开发布包不含实验性 AI 降噪组件，详见下文。

- **NVIDIA 显卡**：选 `NVIDIA`，含 DLSS 超分/帧生成、RTX 视频超分与 HDR、NVIDIA VFG，以及跨厂商的 FSR 超分、XeSS。
- **AMD / Intel 显卡**：选 `AMD-Intel`，含 FSR 超分、XeSS；AMD FRC 与 AMD VideoSR 用兼容 AMD 显卡驱动自带的 AMF。
- 同页 `SHA256SUMS-0.2.0` 可校验安装程序、便携 ZIP 和完整源码包。安装程序默认安装到 `%LOCALAPPDATA%\Programs\CapPlayer`，无需管理员权限。
- 需要 **Windows 10/11 x64、DirectX 12 显卡**。关闭占用采集卡的 OBS 等软件。

## 画质与补帧

底部悬浮栏集中放置设备、分辨率、帧率、超分、补帧和 AI 降噪。点击设备 / 分辨率 / 帧率直接展开采集设置；超分、补帧和 AI 降噪左键切换开关、右键展开详细设置。面板贴着底栏显示，跨面板保留未应用的参数，最后点“应用并关闭”一次提交；取消则放弃本次编辑。选择另一设备时先读取其配置档和格式，应用时才切换播放。小窗口的底栏自动排成两行。F2 可打开全部设置。

| 页面 | 内容 |
|---|---|
| 设备与采集 | 采集卡、分辨率 / 帧率 / 像素格式（默认自动选最高清晰度与帧率）、采集音频、传输与色彩范围、配置档、保存目录 |
| 降噪与抗锯齿 | 视频降噪（Magpie / Anime4K 双边均值）、AI 降噪（NR，本地构建预置）、FXAA / SMAA / MLAA / DLAA |
| 超分辨率 | DLSS 超分、RTX 视频超分（标准 / 高码率 / 流媒体，低～超高）、AMD FSR、Intel XeSS、NIS、AMD VideoSR；目标 2K～8K、智能超分、双重超分、RTX 视频 HDR |
| 补帧 | DLSS 帧生成、Intel XeSS、AMD FRC、NVIDIA VFG；倍率 2X～8X（视后端），VFG 质量、光流、内容帧率、自适应倍率、帧节奏修复、HUD 锁定等 |
| 色彩 | 曝光、对比度、高光、阴影、白色、黑色、色温、色调、鲜艳度、饱和度、纹理、清晰度、去朦胧 |
| 声音 | 播放设备、音量、立体声混音、声画同步（自动 / 手动偏移）、采集音频格式（PCM / 位流） |
| 显示与界面 | 显示同步（自动 / 垂直同步 / 撕裂）、输出帧率上限、低延迟队列、可变刷新、HDR 输出、强制 SDR 预览、视频信息常显 |

本机显卡或安装包不支持的选项**显示为灰色并注明原因**，选择时不会生效；切换配置档或换显卡后，不支持的效果自动关闭并提示。

**光流：** 右键底栏「补帧」→「运动与节奏」→「光流」。NVIDIA 光流（NVOF）使用当前 NVIDIA 显卡驱动提供的 `nvofapi64.dll`；AMD FidelityFX 光流已嵌入着色器，可用于支持 Shader Model 6.2 和 Wave Ops 的兼容显卡。两者都不需要安装 SDK 或手动复制 DLL。NVOF 不可用时优先选择 AMD 光流，其次是通用 GPU DIS；已保存且可用的选择保持不变。VFG 和 AMD FRC 自行估算运动；使用 XeSS 时选择光流会启用「XeSS 使用所选光流」，取消勾选可恢复其默认行为。

### AI 降噪运行库

公开 Release 不包含实验性 AI 降噪运行库，相关选项在组件不可用时保持灰色。本地 `-local-` 构建已按显卡包预置三项 AI 降噪所需组件：NVIDIA 包包含社区 SF 与 NVIDIA 原版；AMD 包包含 RX 9000 的 lmxxf 模型、RX 7000 的 RDNA3 worker、ZLUDA、模型与缓存。两份本地便携包位于 `build-msvc/local-installers/`，完整解压后即可使用兼容的选项；不符合显卡条件的选项仍显示灰色。AMD 的系统显卡 / HIP 7 驱动须由 AMD 提供，应用包不复制驱动文件。

组件来自本机已取得的 Veyra 2.2.2 官方便携包，暂存时核对固定上游清单与每个文件的大小、SHA256；安装目录 `runtime/component-manifest.json` 记录来源与实际文件，原许可、实验性限制随包保留。本地安装包文件名含 `-local-`，位于构建目录；社区修改版及模型不适用 CapPlayer 的 GPL，上游的本地授权也不构成公开再分发许可，因此这些构建不会替换公开 `dist/` 发布包。

公开打包模式仍排除实验 NR。DLSS-G 内核补丁、NVIDIA App OTA / 性能模式运行库也不预置。

## 操作

| 操作 | 方法 |
|---|---|
| 唤出控件 | 移到顶部标题区或底部胶囊位置；约 3 秒后收起，编辑浮层期间底栏保持可见 |
| 全屏 | 双击画面、F11；Esc 退出 |
| 设置 | F2 |
| 设备 / 分辨率 / 帧率 | 点击底栏对应入口，在浮层中一并设置格式与采集音频 |
| 超分 / 补帧 / AI 降噪 | 左键开关、右键设置（补帧恢复上次倍率） |
| 截图 / 录制 | P / R 或底栏；首次选择本地目录。录制的是处理后的画面与播放的声音 |
| 静音、音量 | M 或底栏 |

## 构建

需要 MSVC ABI：Visual Studio 2022，或 Linux 上的 clang-cl 交叉工具链（`cmake/clang-cl-msvc.cmake`，配合 xwin 取得的微软 CRT / Windows SDK 与 DXC）。两种光流随源码构建：`veyra/third_party/nvof` 提供 API 5.0 头文件，`veyra/third_party/amd-optical-flow` 提供 FidelityFX 1.1.4 独立光流子集、DXIL 与绑定反射（可选重编步骤见其 README）。其他厂商 SDK 放在不入库的 `third_party_local/`：

| 目录 | 来源 |
|---|---|
| `nvidia/DLSS` | NVIDIA/DLSS v310.9.16 |
| `nvidia/nv-codec-headers-13.0` | FFmpeg/nv-codec-headers n13.0.19.1 |
| `nvidia/cuda-driver/include` | CUDA 12.9 `cuda_cudart` 再分发包（仅头文件，VFG 需要） |
| `amd/FidelityFX-SDK-2.3.0`、`amd/AMF-SDK-1.5.3` | GPUOpen 官方仓库 |
| `intel/xess-3.0.2` | intel/xess v3.0.2 |
| `ort-dml` | NuGet Microsoft.ML.OnnxRuntime.DirectML 1.24.4、Microsoft.AI.DirectML 1.15.4 |
| `ffmpeg/ffmpeg-n8.1.3-…-win64-gpl-shared-8.1` | BtbN FFmpeg-Builds autobuild-2026-11-29-12-41 |
| `veyra-runtime/{nvidia,amd}` | 对应显卡的 Veyra 2.2.2 官方便携版：保留 `release-runtime-manifest.json`、`runtime/`、`runtime_local/`、`licenses/` 和根目录三个 VC++ DLL (`msvcp140.dll`、`vcruntime140.dll`、`vcruntime140_1.dll`) |

```sh
cmake -S . -B build-msvc -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/clang-cl-msvc.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-msvc --target CapPlayer veyra_shaders capplayer_engine_link_probe
python3 packaging/stage_runtime.py --exe build-msvc/CapPlayer.exe --shaders build-msvc/veyra/shaders \
  --ffmpeg third_party_local/ffmpeg/ffmpeg-n8.1.3-1004-g8524289d26-win64-gpl-shared-8.1 \
  --third-party third_party_local --out build-msvc/stage-nvidia-local --gpu nvidia --local-ai-nr
mkdir -p build-msvc/local-installers
makensis -DGPU=nvidia -DDIST="$PWD/build-msvc/local-installers" -DSTAGE="$PWD/build-msvc/stage-nvidia-local" \
  -DFILES="$PWD/build-msvc/files-nvidia-local.nsh" packaging/installer.nsi
```

AMD / Intel 包把 `nvidia` 换成 `amd`。本地 CMake `stage` 目标默认预置 AI 降噪，可用 `-DCAPPLAYER_STAGE_GPU=amd` 切换显卡包；公开打包须关闭 `CAPPLAYER_LOCAL_AI_NR` 或省略脚本的 `--local-ai-nr` 参数，并使用对应的 `files-<gpu>.nsh`。源码布局：`src/` CapPlayer 窗口、配置与功能探测，`veyra/` 引擎（本地改动见 `veyra/CAPPLAYER_CHANGES.md`），`packaging/` 安装与暂存。旧版 D3D11 渲染器（0.1.x）的源码保留在 `src/` 中但已不参与构建，见 0.1.4 提交。
