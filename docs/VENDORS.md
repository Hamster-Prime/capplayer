# 采集画面可以用哪种 DLSS / FSR？

**本版选择：FSR 1 用于空间放大；不分发 DLSS 5，不把光流补帧称为 FSR FG 或 DLSS-G。** 2026-11-30 核查了 NVIDIA/AMD 的公开文档、SDK 头文件，并用 GitHub [仓库搜索](https://github.com/search?q=DLSS5+in%3Aname%2Cdescription&type=repositories) 找到下面几个近期的图片/视频项目。核查的是接口、项目声明与许可证，没有下载或执行第三方运行库；不把上游展示当作 CapPlayer 实测。

## 用户看到的演示是真的吗？

**确实有在普通图片、视频甚至特定非 NVIDIA 显卡上尝试神经渲染的项目。** “能处理某种视频素材”“能在任意 GPU 上运行”“允许随本播放器分发”“能跟上实时采集且延迟可接受”是四件不同的事。

| 公开项目 | 实际路线（据上游说明） | 为什么没有直接接入 |
|---|---|---|
| [2600th/dlss5-video-player v0.30.0](https://github.com/2600th/dlss5-video-player/tree/dlss5-video-player-v0.30.0) | RTX + D3D12，对文件渐进式渲染，然后播放/逐帧比较，不是测量 HDMI 的低延迟回路。 | [第三方声明](https://github.com/2600th/dlss5-video-player/blob/dlss5-video-player-v0.30.0/THIRD_PARTY.md)明确区分 MIT 播放器源码、官方签名的 SR/FG 组件和**被社区修改的、未签名的**神经渲染 DLL。源码的 MIT 许可不覆盖后者。 |
| [Blueforcer/ComfyUI-DLSS5-Enhancer](https://github.com/Blueforcer/ComfyUI-DLSS5-Enhancer#how-it-works) | 图片/视频节点将帧和 OpenCV 估计的运动矢量传给 D3D12 worker，通过社区组件调用 NGX；不是仅靠 Python 模拟 DLSS 外观。 | [许可证](https://github.com/Blueforcer/ComfyUI-DLSS5-Enhancer/blob/main/LICENSE)明确只覆盖节点源码，不覆盖 NVIDIA/ReShade/RenoDX 等二进制。上游要求特定 RTX 和独立运行环境，不能推出任意显卡兼容。 |
| [Merserk/dlss5-visual-enhancer](https://github.com/Merserk/dlss5-visual-enhancer) | 面向媒体文件，神经渲染、视频超分、帧插值是不同的处理阶段。 | [许可证](https://github.com/Merserk/dlss5-visual-enhancer/blob/main/LICENSE)自述为 source-available 专有许可，未经书面许可不能重新打包或分发；开源网站托管不等于开源 SDK。 |
| [lmxxf/dlss5-on-amd-9070xt-porting](https://github.com/lmxxf/dlss5-on-amd-9070xt-porting) | 作者报告在 RX 9070 XT 实现 HIP 推理；包括用 Magpie 捕捉窗口的路线，不只是替换游戏设置。 | 目标为特定 **RDNA 4** 架构，且依赖 NVIDIA 权重。仓库自有实现的 [MIT 许可](https://github.com/lmxxf/dlss5-on-amd-9070xt-porting/blob/main/LICENSE)不是原始模型权重的授权。不能由此推断可在 Intel、旧 AMD 或任意 RTX 上部署。 |
| [OptiScaler](https://github.com/optiscaler/OptiScaler/blob/5685a918a1e404d4146d9492725db5500050af57/README.md#how-it-works) | 拦截已有时域超分输入的游戏，将游戏选择的 *Input*（如 DLSS）转给不同的 *Output*（如 FSR/XeSS）。 | 输入菜单叫“DLSS”不等于算的是 DLSS；也不是普通视频的 DLSS 5 推理 SDK。 |

## 公开接口与播放器的输入

- **DLSS 5 神经渲染**主要改变材质和光照，并不是“DLSS 5 超分 + 补帧”二合一按钮。[NVIDIA 官方说明](https://www.nvidia.com/en-us/geforce/news/dlss5-breakthrough-in-visual-fidelity-for-games/)描述逐帧输入为游戏颜色和运动矢量，由 Streamline 对接；“分析一帧”不等于无需运动矢量。上述社区项目可以用估算信息尝试，但不是经厂商验证的 HDMI 集成。
- **官方 SDK 核查**：[NVIDIA/DLSS v310.9.16](https://github.com/NVIDIA/DLSS/releases/tag/v310.9.16) 的[公开 NGX 头文件](https://github.com/NVIDIA/DLSS/blob/v310.9.16/include/nvsdk_ngx_defs.h)列有 SuperSampling、FrameGeneration、RayReconstruction 等；社区节点所述编号 18 在此头文件中为 `Reserved18`，不能视为厂商承诺稳定或授权分发的接口。[Streamline SR](https://github.com/NVIDIAGameWorks/Streamline/blob/main/docs/ProgrammingGuideDLSS.md) 与 [FG 指南](https://github.com/NVIDIAGameWorks/Streamline/blob/main/docs/ProgrammingGuideDLSS_G.md)要求各自的引擎资源。RTX Video Super Resolution 则是另一套面向视频的技术，不能称为 DLSS 5。
- **AMD FSR 1**：[参考源码](https://github.com/GPUOpen-Effects/FidelityFX-FSR/blob/a21ffb8f6c13233ba336352bdff293894c706575/ffx-fsr/ffx_fsr1.h)明确是单图空间算法；EASU 是边缘自适应放大、RCAS 是锐化，许可允许保留版权声明后使用和分发。它不需要深度或运动矢量，适合 D3D11 采集纹理，也**不是 AI、不是抗锯齿重建、更不是帧生成**。
- **AMD FSR 帧生成**：[AMD 官方 SDK 的 FG PrepareV2 接口](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/blob/7539ae8b6568ad29ed78a753404351daf3b5cca7/Kits/FidelityFX/framegeneration/include/ffx_framegeneration.h)声明当帧 `depth`、`motionVectors`、相机参数等，不等于只传两个 RGB 缓冲。另做图像光流/深度估计或移植子算法是可研究的工程路线，不是本版实际执行的后端。**FlowFuse** 仍单独标注，不叫 FSR FG。

**FSR 源码与修改：** [随包许可](../notices/AMD-FSR.txt)给出所用 GPUOpen 版本。两个头文件嵌入程序，不在运行时下载；仅在 `ffx_a.h` 未被 FSR 使用的 HDR/PQ 工具函数外加了条件编译保护，以兼容 Wine 的 D3DCompiler。执行 EASU/RCAS 的 `ffx_fsr1.h` 未改动。

**决策与复审条件：** NVIDIA 上可选择 DLSS 5 实验项以查看/记忆实验状态，不点亮表示实际运行的超分指示，也不在后台换用其他增强，不下载或附带未获授权的模型/修改版运行库。若获得适用于普通视频的公开接口、明确的使用与再分发条件，再按实际适配器能力探测进行离线 PoC，以同一采集卡对照开启/关闭的帧间隔、A/V 对齐和端到端延迟，作为默认关闭的可选项。本次 DLSS 5 延迟为 **N/A（未运行）**，不是 0 ms。
