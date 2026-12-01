# CapPlayer 0.2 引擎说明与验收

## 结构

- `src/main.cpp`：应用层。后台线程枚举采集卡（DirectShow / WASAPI）与格式，选择格式与音频，用 `CaptureCardSource::makeCapturePath` 生成连接，交给 Veyra `EngineController::open` 打开；设置经 `PlayerUiFacade::applySettings` 生效，0.5 秒轮询一次快照更新状态与视频信息。
- `src/ui.cpp`：Win32 窗口、悬浮胶囊栏、视频信息与 7 页设置。不可用的后端以灰色列出并注明原因（端口自 Veyra `Hardware.cpp` 的 `src/capabilities.cpp`）。
- `src/config.cpp`：按采集卡与配置档记忆。连接、音量、显示等小项在 `HKCU\Software\CapPlayer\v2`；完整的 Veyra `EnhancementSettings` 用 Veyra 自带的版本化预设格式存在 `%LOCALAPPDATA%\CapPlayer\profiles`。0.1.x 的配置不迁移。
- `veyra/`：Veyra 引擎源码（GPL-3.0，提交 `f8e88cd2`），只去掉 Qt/QML 界面、PS5 / Moonlight / Xbox 串流、工具与测试。本地改动逐条列在 `veyra/CAPPLAYER_CHANGES.md`。

## 与 Veyra 的差异

- 不含 Veyra 的节点编辑、多层 NR 列表、导出队列、字幕翻译、虚拟摄像头界面与串流来源；引擎代码保留，界面未接入。
- NVIDIA 光流（NVOF）使用随源码提供的 5.0 API 头文件和动态会话，运行时从 NVIDIA 驱动加载 `nvofapi64.dll`；没有支持 Optical Flow 5 的驱动会自动回退。AMD FidelityFX 光流 1.1.4 的光学流子集、DX12 后端、DXIL 与绑定反射已静态链接，用户不需要另放 SDK。两种后端都从补帧页的“运动与节奏 → 光流”选择。
- 本地构建按显卡预置三项 AI 降噪组件及其完整模型 / worker / 缓存，无需手动复制。所有组件核对 Veyra 2.2.2 上游清单与文件 SHA256；来源及许可随包。AMD 仍需系统显卡 / HIP 7 驱动。实验 NR 组件不进入公开发布包，详见 README。
- 已移除 ANR、FSR 帧生成、RIFE 的界面入口与运行库暂存，FSR 超分保留。

## 实机验收（尚未完成）

本版已在 Linux 上用 clang-cl 交叉编译并链接通过，并用 Wine 对真实 Win32 窗口做了无硬件冒烟测试（底栏右键设置、跨页一次应用、取消设备预览、F2 与 DPI）。这些检查**不代替原生 Windows、显卡和采集卡的实机验证**。建议按顺序验证：

1. 启动与采集：自动识别采集卡与格式、画面与声音正常、拔插采集卡后自动重连；设置中手动选择分辨率 / 帧率 / 像素格式与采集音频后重新连接。
2. 每项效果单独开启：视频降噪、AI 降噪（本地构建已预置运行库）、FXAA / SMAA / MLAA / DLAA、各超分算法、RTX 视频 HDR、各补帧后端与倍率；确认不可用项为灰色且原因正确。
3. 截图、录制（含声音）、全屏切换、调整窗口大小、多显示器移动。
4. 配置档：切换 / 新建档后设置独立保存，重启后恢复。
5. 显示同步、输出帧率上限与低延迟队列的实际帧节奏；补帧开启后的声画同步。
