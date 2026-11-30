# CapPlayer 0.2 引擎说明与验收

## 结构

- `src/main.cpp`：应用层。后台线程枚举采集卡（DirectShow / WASAPI）与格式，选择格式与音频，用 `CaptureCardSource::makeCapturePath` 生成连接，交给 Veyra `EngineController::open` 打开；设置经 `PlayerUiFacade::applySettings` 生效，0.5 秒轮询一次快照更新状态与视频信息。
- `src/ui.cpp`：Win32 窗口、悬浮胶囊栏、视频信息与 7 页设置。不可用的后端以灰色列出并注明原因（端口自 Veyra `Hardware.cpp` 的 `src/capabilities.cpp`）。
- `src/config.cpp`：按采集卡与配置档记忆。连接、音量、显示等小项在 `HKCU\Software\CapPlayer\v2`；完整的 Veyra `EnhancementSettings` 用 Veyra 自带的版本化预设格式存在 `%LOCALAPPDATA%\CapPlayer\profiles`。0.1.x 的配置不迁移。
- `veyra/`：Veyra 引擎源码（GPL-3.0，提交 `f8e88cd2`），只去掉 Qt/QML 界面、PS5 / Moonlight / Xbox 串流、工具与测试。本地改动逐条列在 `veyra/CAPPLAYER_CHANGES.md`。

## 与 Veyra 的差异

- 不含 Veyra 的节点编辑、多层 NR 列表、导出队列、字幕翻译、虚拟摄像头界面与串流来源；引擎代码保留，界面未接入。
- NVIDIA 光流（NVOF）需要 Optical Flow SDK 5.x 头文件，本版以“不可用”桩函数构建，光流使用 GPU DIS。AMD FidelityFX 光流需要 FidelityFX SDK 1.x 静态库，本版同样未接入。
- 非官方运行库与 ANR 不随安装包附带，也不在线下载；用户自行放入后可选（见 README）。
- RIFE 需要 Veyra 格式的 FP16 模型（由 Veyra `tools/rife_models/make_rife_models.py` 从 Practical-RIFE 权重转换），安装包未附带。

## 实机验收（尚未完成）

本版在 Linux 上用 clang-cl 交叉编译并链接通过，**尚未在 Windows 上运行**。建议按顺序验证：

1. 启动与采集：自动识别采集卡与格式、画面与声音正常、拔插采集卡后自动重连；设置中手动选择分辨率 / 帧率 / 像素格式与采集音频后重新连接。
2. 每项效果单独开启：视频降噪、AI 降噪（放入运行库后）、FXAA / SMAA / MLAA / DLAA、各超分算法、RTX 视频 HDR、各补帧后端与倍率；确认不可用项为灰色且原因正确。
3. 截图、录制（含声音）、全屏切换、调整窗口大小、多显示器移动。
4. 配置档：切换 / 新建档后设置独立保存，重启后恢复。
5. 显示同步、输出帧率上限与低延迟队列的实际帧节奏；补帧开启后的声画同步。
