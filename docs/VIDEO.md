# 视频：哪些运算真的在跑

程序内置的两个小模型由本仓库训练，不会下载权重、启动推理服务或联系厂商。**它们是实验性模型，不是 FSR、XeSS、DLSS、RTX Video 或 NVIDIA Optical Flow SDK 的封装。** 目前支持 SDR（RGB32 / BGRA8）与具有 D3D11 feature level 11.0 的 GPU。Windows N 版需要 Media Feature Pack。

## 直通

Media Foundation 异步 Source Reader 选择设备和原生模式，要求 `MF_LOW_LATENCY`，转换到 RGB32。首次按名称优先 HDMI / Capture 一类设备（无法可靠区分所有 USB 摄像头）；有有效配置时优先匹配设备符号链接。优先用 `IMF2DBuffer::Lock2D` 获取顶行和有符号行距，普通缓冲则从媒体类型取默认行距或依位图格式计算。每次抓取一帧，覆盖单槽最新帧，唤醒独立呈现线程，不为显示建立 FIFO。录像收到的是增强和裁切**之前**的帧。

增强均关闭时不估光流、不跑模型、不等待下一帧；将最新 BGRA 上传一次，单 pass 严格等比缩放并 Present 到 flip-discard 交换链（双缓冲，DXGI 帧延迟请求为 1）。有 CPU 拷贝、MF 格式转换和显示合成，并非零拷贝或独占扫描输出。用 `原画` 还原裁边，关闭自动裁边、颜色调整和整数采样可得到纯净的基线。支持共享 API 不等于驱动 AFMF / Smooth Motion 必然启用：程序不拦截、不调用也不探测驱动的生成帧。不要把驱动层与播放器的补帧同时计入 OSD。

## EdgeNet 2×：学习式亮度超分

从一帧的每个 3×3 邻域取亮度，相对中心的差分经 32 个固定 ReLU 隐单元，**训练出的**输出权重预测 2×2 个子像素相对双线性基线的残差。四个残差通道写入半浮点纹理。显示时按实际视窗大小重采样并加回原色；色度仍为普通采样。两个档位分别使用 68%、100% 的同一网络预测量，并不是两套不同的模型。源到 4K 不足或超过 2× 时，缩放后的采样比例相应变化，并非多级模型推理。可能出现过锐、噪声增强；模型不能凭空恢复文字。

## 块匹配光流 + FlowFuse：运动估计与学习式融合

1. 只有开启补帧、最近两帧时间有效且目标节拍高于真实内容变化率时才建立历史。精确重复帧被跳过（先稀疏比较，命中后全帧确认）；压缩噪声造成的近重复不会被跳过。时间戳跳变、场景直方图突变等会丢弃历史。关闭则立即丢弃历史、展示最新真实帧。
2. 1/32 粗网格在前后两个方向扫描 ±16 像素候选，按交叉分布亮度样点的绝对差与小位移惩罚选运动向量。在 1/12 网格上分三步局部细化。每对帧只估一次流。**没有**用游戏深度、引擎运动向量或厂商专用硬件。
3. 每到输出节拍根据输入时间戳计算当前分数相位，两次反向取样（warp）。FlowFuse 是 20 个固定 ReLU 隐单元与学习得出的输出层，用重投影亮度误差、前后流一致性及相位，为两个候选估计逐像素融合权重。它不是端到端神经光流。不同分数时刻会用不同坐标和权重重新合成，不是重复上一帧或仅做线性淡化。高分辨率、大位移、遮挡界面、粒子、无纹理区或反复图案仍可能扭曲/重影。
4. 高分辨率可等待计时器与设备事件驱动调度；错过节拍时跳过而不突发补送。实际流畅度受 GPU、采集节拍、桌面合成和屏幕刷新率限制；目标 Hz 不是性能保证。OSD 显示的是应用提交到 Present 的统计，而非面板实测。没有实际生成过中间帧，不点亮“补帧已运行”。

**时延口径**：补帧要等后一帧，稳定时额外等待约一个真实帧周期（30 fps 约 33.3 ms，60 fps 约 16.7 ms），另加计算与显示时间。OSD 内容龄 = 自本次最新有效帧开始解包到 Present 返回的时间 + `(1−相位) × 两帧间隔`；这是内部参考，并非按键到光子的延迟。音频补偿使用前视等待和相对直通的 CPU 提交/Present 平滑增量进行估计，不能测出显卡排队、驱动/设备固有延迟或屏幕扫描/像素响应；需用闪光/声脉冲校准手动偏移。单帧超分没有强制前视等待，但也不是“无延迟”。截图回读会暂时阻塞呈现；计时增量不使用截图帧。

## 复现与现有证据

| 验证对象 | 实际运行与结果 | 不代表什么 |
|---|---|---|
| 模型训练/复现 | Python 标准库 `python shaders/train.py --check`。独立随机种子留出集，EdgeNet 亮度 MSE / 双线性 = **0.5878**；FlowFuse 加权 MSE / 已对齐候选的线性混合 = **0.6172** | 均为合成数据。后者只测融合器，并不测光流估计器 |
| 图卡重建 | `python tests/sr_reference.py`：原创 432×160 高分辨率测试卡，降到 216×80 再放大。亮度 PSNR：24.457 dB（双线性）、26.523 dB（全残差）。见 [关](synthetic/chart-off.png)、[开](synthetic/chart-edgenet.png)、[目标](synthetic/chart-target.png)、[输入](synthetic/chart-native.png) | CPU 参考实现，**不是** Switch 实拍，也不是实际 GPU 截图 |
| 显示/裁切规则 | `c++ -std=c++17 tests/video_core_test.cpp -o video_core_test && ./video_core_test`，通过。覆盖暗场拒识、四边不对称黑边和近黑噪声、裁边限幅、等比例 cover/整数 fit | 不含设备检测准确率或 UI 交互 |
| 着色器 | `python tests/check_shaders.py`。Linux glslang 编译七个 HLSL 入口；各自生成的 SPIR-V 通过 spirv-val。Windows 同一脚本可用系统 D3DCompiler_47 编译 SM5 | Linux 语法校验不能代替驱动执行 |
| 实际渲染回读 | `tests/video_gpu_test.cpp` 直接调用产品 D3D11 模块，在 Wine 10 / wined3d / Mesa llvmpipe、Xvfb 环境通过。两帧之间已知水平平移 +8 px，3 个输出相位（¼、½、¾，偏移 2/4/6 px）中央区域 MSE 均为 0；相同相位的简单淡化分别为 130.80 / 235.10 / 130.60（8-bit 亮度）。192×108 直通像素一致性和 384×216 超分开关差异通过 | 单一可预测的无噪声平移场景，**不是 Windows 真机**、不测遮挡运动、游戏质量或性能 |

**实际 D3D11 文字图卡对照**：[超分关](synthetic/chart-d3d11-off.png) / [EdgeNet 2× 全残差](synthetic/chart-d3d11-edgenet.png)。向产品渲染器输入同一张 216×80 RGB8 原创图卡，输出均为 432×160；对后缓冲读回的数据作无损 PNG 保存。与 432×160 目标图的亮度 PSNR 分别为 **24.44 dB**、**26.51 dB**。字形边界、细线方向和环状轮廓可逐像素对照；这些是 Wine 软件渲染的合成输入截图，不是 Switch 实拍。

D3D11 集成测试还读回了实际渲染目标的移动纹理样本：[¼](synthetic/d3d11-phase-1.png)、[½](synthetic/d3d11-phase-2.png)、[¾](synthetic/d3d11-phase-3.png)、[超分关](synthetic/d3d11-off.png)、[超分开](synthetic/d3d11-sr.png)。在 x64 Native Tools 命令提示符下可独立运行：

```bat
cl /std:c++17 /EHsc /utf-8 /DUNICODE /D_UNICODE tests\video_gpu_test.cpp src\video_gpu.cpp /Fe:video_gpu_test.exe /link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib
mkdir test-output
python tests\sr_reference.py --ppm test-output\chart.ppm
video_gpu_test.exe test-output test-output\chart.ppm
```

设备/模式热拔插、真机模式兼容、达到目标帧率、游戏中的鬼影、长时间稳定性、直通与竞品的延迟差异和实机音画同步均仍需实际测量。驱动输出异常或不支持 MF RGB32 转换时会报告错误；当前不是 HDR/高色深链路。

## 软件渲染分段计时（实测）

此项只回答“在这个软件渲染环境下，上传一帧、运行实际着色器并取回输出有多贵”。**不是 Windows 真机的端到端延迟、不是 GPU-only 时间，也不能预测任何型号显卡的游戏帧率。**

环境：Debian 13，Intel Celeron J4125（4 核），Wine 10 的 D3D11 / wined3d，Mesa llvmpipe（LLVM 19.1.7，软件光栅），Xvfb。测试程序以 MinGW-w64 x64 `-O2 -static` 构建。预先生成 640×360 的 BGRA 平移纹理；所有模式全屏面同样放大到 1280×720，不裁切、不调色。相邻输入平移 2 像素，采用往返平移避免首尾跳变。无摄像头、无音频、无显示器。

| 单次工作 | P50 (ms) | P95 (ms) | 前视等待（未计入 P50/P95） |
|---|---:|---:|---|
| 直通缩放 | 24.77 | 26.19 | 无 |
| 仅 EdgeNet 2×（全残差） | 52.84 | 65.87 | 无 |
| 仅块匹配光流 + FlowFuse（新帧对的单个 ½ 相位） | 53.88 | 55.44 | 运行时需等后一真实帧；30 / 60 fps 稳态按一个真实帧周期约 33.3 / 16.7 ms |

每种模式各预热 24 次（包括 shader 首次编译），再连续测 120 次，按最近秩公式报告分位数。QPC 起点在实际 `Gpu::upload` 前；终点在 `Gpu::present` 返回后，每次都申请后缓冲同步回读（包括一次 staging 纹理分配、GPU→CPU 复制、Map、向量拷贝和 Present）。下一样本不会利用尚未完成的前一帧。正常播放**不会**每帧做这次回读。补帧组每次均上传新真实帧，使运动缓存失效，计入正反粗/细搜索和一次相位合成；这不是已有向量的后续相位成本。前视单列，表中不加设备传输、采集格式转换、设备队列、显示扫描和屏幕像素响应。

完整的 [360 条原始数据](synthetic/wine-render-640x360.csv) 及 [计时代码](../tests/video_bench.cpp)。本机复测方式（x64 Native Tools 命令行；机器和显示栈不同会产生不同结果）：

```bat
cl /O2 /std:c++17 /EHsc /utf-8 /DUNICODE /D_UNICODE tests\video_bench.cpp src\video_gpu.cpp /Fe:video_bench.exe /link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib
video_bench.exe > bench.csv
```
