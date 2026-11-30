# CapPlayer · 采集卡播放器

为 **HDMI 源 → USB/PCIe 采集卡 → Windows 屏幕与扬声器** 做的本地播放器。打开就是采集画面，不建场景，不推流。原生 C++17 / Win32，无浏览器内核、后台服务、插件市场或联网下载模型。**0.1.4 是可安装的实验版，还没有通过 Switch 真机延迟与稳定性验收。**

## 安装和开始

- **要用 RIFE 神经补帧**：选 [RIFE 离线完整版](dist/CapPlayer-0.1.4-x64-rife-setup.exe)，已配套 RIFE 4.26 模型和 Windows x64 运行库。**只用直通、空间超分或 FlowFuse**：选 [轻量版](dist/CapPlayer-0.1.4-x64-setup.exe)，不含这四个文件。两版均可离线安装，均不默认开启增强。
- 安装到当前用户的 `%LOCALAPPDATA%\Programs\CapPlayer`，从开始菜单启动。无需管理员权限。安装程序未做 Authenticode 签名；另见 [0.1.4 源码包](dist/CapPlayer-0.1.4-source.zip) 和 [SHA256SUMS](dist/SHA256SUMS)。
- 需要 Windows 10/11 x64、D3D11 feature level 11.0 显卡、能通过 Media Foundation 打开的采集设备。Windows N 需先启用 Media Feature Pack；截图和录像使用系统 WIC / H.264 / AAC 组件。
- 接入 HDMI 和采集卡，关闭占用设备的 OBS 等软件，允许桌面应用访问摄像头及麦克风。首次优先识别采集卡；以后按设备符号链接恢复输入模式和源档。若设备名称不足以自动识别，按 **F2 → 设备与配置**。
- 若无声，打开 **声音与同步**：程序优先匹配同一物理设备容器，其次匹配唯一的设备名称，不会盲用系统默认麦克风。根据需要选择采集音频端点和扬声器；独占请求失败会明确回退共享。初次音量 45%，逐档记忆。
- **超分 / 补帧在新档案里都关闭。** 已显式开启并保存的档案下次会恢复。快节奏操作建议先用直通。启用补帧增加约一个真实帧周期的前视等待，还有计算、显示开销。

## 操作

| 操作 | 方法 |
|---|---|
| 唤出窗口控件 | 移到顶部标题区或底部胶囊位置才显示；停在控件上不会收起。离开窗口立即隐藏，回到画面约 3 秒后收起，单独在画面中移动不会唤出。按住画面中央或标题可拖动；移动和缩放期间不显示控件 |
| 全屏 / 返回 | 双击画面、F11；Esc 退全屏 |
| 设备 / 设置 | F2。设备下拉可手选，刷新可重试连接 |
| 超分 | 底栏开关，F2 选算法。实际放大时可用 FSR 1（EASU + RCAS）；NVIDIA 上还可用 NIS（NVIDIA Image Scaling）和学习式 EdgeNet。AMD / Intel 的放大列表只给 FSR。不提供 DLSS（旧档案中的 DLSS 实验项读取为超分关闭）。NIS 和 FSR 1 都是空间算法，不是 DLSS 或 AI |
| 补帧 | F2 选择内置「块匹配光流 + FlowFuse」或可选「RIFE 4.26 · 本地 DirectML」，再开底栏补帧。目标 60 / 120 / 144 / 240 Hz 不是实测速率，且自动限制在显示器刷新率以内；信号帧率已不低于该速率时显示「无需补帧」。完整版已含模型与三个 DLL；轻量版可后装。要求 D3D12 / DirectML，详见 [离线配置](docs/RIFE.md)。RIFE 缺组件或推理跟不上时，自动改用 FlowFuse 并在提示与视频信息中注明，不会冒充 RIFE。显卡合成一帧超过一个真实帧周期时暂停补帧，底栏按钮变为「重试」，点一次即可再开 |
| 视频信息常显 | F2 → 设备与配置 →「常显视频信息（不展开工具栏）」；默认关闭，按设备档记忆 |
| 原始裁切 / 恢复裁切 | O。可调整四边像素、色彩和整数缩放 |
| 静音、音量 | M 或底栏音量控件 |
| 截图 / 开始、停止录制 | P / R 或底栏。首次选本地目录，之后时间戳命名；设置中可更换目录 |
| 手动切换 HDMI 源档 | 设置中填写档名并点“切换 / 新建档”，如 Switch、电视盒子。Windows 无法总是区分同一卡背后的 HDMI 源 |

默认完整显示画面，允许留边。手动勾选“等比铺满”后，屏幕与信号比例不同时会裁掉超出窗口的内容。**保留所有内容、无边、比例不变**仅在两者比例相同时能同时成立。自动去黑边只接受稳定的对称黑边；单侧变黑不应缩放画面，无法可靠识别的边可手动微调。按 **O** 切换到原画，对比裁边前后。

若采集卡与屏幕都是 1920×1080，可用 **F11 全屏 + O 切到原画** 检查细字或像素格（色彩还原默认、补帧关闭）。移至顶部或底部热点查看视频信息：应显示 **1920×1080 → 1920×1080 (1:1)**；此时逐像素显示，不做重采样或超分。若驱动报告扫描方式，输入旁会注明“逐行”或“隔行”：在 **F2 → 设备与配置** 中确认选用 1080p 逐行，而非 1080i 隔行。自动模式在相近帧率和分辨率时优先逐行和较高色度采样；输入原生格式显示在视频信息中。窗口缩小时使用面积采样。若要缓和输入已有的锯齿，取消原画及整数缩放，在 F2 → 视频中启用「平滑斜边」；只对 1:1 图像生效，默认关闭。这是局部抗锯齿，不是超分。游戏内部渲染分辨率低于 HDMI 输出，或采集卡送出的画面已经有阶梯时，1:1 会保留这些阶梯，并不能还原不存在的细节。

**截图**是经过显示处理的 PNG（不含菜单/OSD）。**录制**取裁边、调色、超分、补帧前的采集帧和监听调音前的立体声，首选 H.264/AAC MP4；系统编码格式不可用时，提示并改用 MJPEG/PCM AVI（单文件 1800 MiB 上限）。两者都不是 HDMI 码流无损复制。CapPlayer 不上传截图、不发送遥测、不检查更新；选用 RIFE 时关闭 ORT 遥测，微软组件的许可与隐私条款见 [RIFE 说明](docs/RIFE.md)。配置只在当前用户 `HKCU\Software\CapPlayer`。卸载用 Windows“已安装的应用”，不会删除游玩片段。

## 构建

**Windows**：Visual Studio 2022（C++ 桌面工作负载与 Windows 10/11 SDK）、CMake ≥ 3.20。在 x64 开发者命令提示符中：

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
build\Release\CapPlayer.exe
```

打包需 **NSIS 3.11**（含 amd64 Unicode stub）。轻量版和完整版使用同一播放器。轻量版所需的源码、内置权重、着色器及 notices 均在仓库内：

```bat
mkdir dist
makensis /DAPP_EXE="%CD%\build\Release\CapPlayer.exe" /DDIST="%CD%\dist" packaging\installer.nsi
```

构建 RIFE 完整版还需要两个原始 NuGet 包和指定的 ONNX 模型（[版本与来源](docs/RIFE.md)）。准备好本地文件，在同一命令提示符执行；暂存目录需为新路径：

```bat
py -3 tools\stage_rife.py --ort D:\RIFE\Microsoft.ML.OnnxRuntime.DirectML.1.24.4.nupkg --directml D:\RIFE\Microsoft.AI.DirectML.1.15.4.nupkg --model D:\RIFE\rife_v2\rife_v4.26.onnx --stage build\rife-stage
makensis /DAPP_EXE="%CD%\build\Release\CapPlayer.exe" /DDIST="%CD%\dist" /DRIFE_STAGE="%CD%\build\rife-stage" packaging\installer.nsi
```

**本次交付使用的交叉构建**：Debian 13，MinGW-w64 GCC 14 POSIX x64、Ninja、CMake 和 NSIS 3.11：

```sh
cmake -S . -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-x64.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-win
mkdir -p dist && makensis -V2 packaging/installer.nsi
# 仅构建完整版时需要下三项本地文件；请替换 /path/to 路径。
python3 tools/stage_rife.py --ort /path/to/ort.1.24.4.nupkg --directml /path/to/directml.1.15.4.nupkg --model /path/to/rife_v2/rife_v4.26.onnx --stage build-win/rife-stage
makensis -V2 -DRIFE_STAGE="$PWD/build-win/rife-stage" packaging/installer.nsi
python3 tools/source_bundle.py
(cd dist && sha256sum CapPlayer-0.1.4-source.zip CapPlayer-0.1.4-x64-setup.exe CapPlayer-0.1.4-x64-rife-setup.exe > SHA256SUMS && sha256sum -c SHA256SUMS)
```

**验证**：Linux 下 `cmake -S . -B build-linux && cmake --build build-linux && ctest --test-dir build-linux --output-on-failure` 检查音频 DSP、画面几何、补帧节拍、RIFE 异步调度和 RIFE 并行 CPU 暂存。Windows 另有配置档、WIC、UI、端点和启动退出测试；在交互式桌面用 `video_gpu_test.exe` 测真实 D3D11 着色器，用 `ui_export_smoke.exe --mp4` 测系统编码器。详见 [超分 / 补帧来源核查](docs/VENDORS.md)、[交付报告](docs/DELIVERY.md)、[视频算法、指标与图片](docs/VIDEO.md)、[真机验收步骤](docs/ACCEPTANCE.md)。

源码布局：`src/video*.cpp` 采集与图形，`shaders/` 模型与复现，`src/audio*` 监听/DSP，`src/ui.*` 中文交互，`src/export.*` 导出，`src/config.*` 与 `src/main.cpp` 设备生命周期、配置和同步，`tests/` 离线测试。默认直通不加载 RIFE；FSR 1、NIS、可选推理接口及预编译工具链相关许可见 [notices](notices/README.txt)。
