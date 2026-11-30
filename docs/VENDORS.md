> **注意：本文描述 0.1.x 的 D3D11 渲染器（EdgeNet / FlowFuse / 内置 RIFE）。0.2.0 起画质与补帧改用 Veyra 引擎，见 [ENGINE.md](ENGINE.md)。**

# 采集画面可以用哪种 DLSS / FSR？

**本版选择：空间放大用 FSR 1、NIS，学习式增强可选 EdgeNet；插帧可选 FlowFuse 或本地 RIFE 4.26。它们都不是 DLSS 5。** 2026-11-30 核查了 NVIDIA/AMD 的公开文档、SDK 头文件，并用 GitHub [仓库搜索](https://github.com/search?q=DLSS5+in%3Aname%2Cdescription&type=repositories) 找到下面几个近期的图片/视频项目。核查的是接口、项目声明与许可证，不把上游展示当作 CapPlayer 实测。

## 这两个项目中哪些技术可用于采集？

| 核查的快照 | 上游做法 | CapPlayer 取舍 |
|---|---|---|
| [Veyra-NRVideo v2.2.2 整合说明](https://github.com/Likely7/Veyra-NRVideo/blob/v2.2.2/docs/INTEGRATION_2.2.2.md)（[Git 树 5248182](https://api.github.com/repos/Likely7/Veyra-NRVideo/git/trees/52481824847b6ad20c9872af1fa3575ff8b74141)），[RIFE 接口说明](https://github.com/Likely7/Veyra-NRVideo/blob/v2.2.2/docs/RIFE_DIRECTML.md) | 将 NR、空间超分、帧生成分开，先显示原画，NIS 可独立放大；RIFE 通过 ORT DirectML 在 D3D12 图中用按相位运行的模型生成中间帧。 | 采用独立 NIS 阶段和可选异步 RIFE；不引入整套播放器、驱动钩子、在线更新、NR 运行库或上游转换的 FP16 模型。 |
| [PushFPS / PushFlow @ 4d88fbf](https://github.com/DosukaSOL/PushFPS/blob/4d88fbfb418ea2bf514198d769f625f95d5e424c/docs/PUSHFLOW.md)（[源码许可](https://github.com/DosukaSOL/PushFPS/blob/4d88fbfb418ea2bf514198d769f625f95d5e424c/LICENSE)） | 输入两张真实画面和相位；多个档位使用 RIFE + DirectML，可在较小尺寸估计运动，再通过 warp grid 与 mask 从原尺寸恢复细节。 | 自行实现与 D3D11 主链路相容的单任务槽调度及切镜保护；不复用它的可执行程序或复制其代码。当前为 RIFE 4.26 FP32 直接输出，并非 PushFlow 的质量档、GPU 零拷贝或低分辨率光流重建。 |

特别核对了 Veyra 的 [第三方组件声明](https://github.com/Likely7/Veyra-NRVideo/blob/v2.2.2/THIRD_PARTY_NOTICES.md)：其中明确把社区修改的、未签名的 NR DLL 与源码分开。PushFPS 则在 [NOTICE](https://github.com/DosukaSOL/PushFPS/blob/4d88fbfb418ea2bf514198d769f625f95d5e424c/NOTICE.md) 中说明派生自 Veyra。我们参考两者的处理顺序和节拍，不加载这些 NR 组件，也不把其源码许可当作 NVIDIA 模型授权。

**NVIDIA Image Scaling (NIS)**：从 [NVIDIA 官方 SDK v1.0.3 固定提交](https://github.com/NVIDIAGameWorks/NVIDIAImageScaling/tree/35e13ba316c98eeecf16f37eae70ce88019911f6)取着色器、配置和滤波系数；[MIT 声明](../notices/NVIDIA-NIS.txt)随包。本项目在 NVIDIA 菜单提供此项，使用 D3D11 Compute Shader 做空间放大与锐化，不需要 NGX、深度、运动矢量或网络下载。SDK 本身并非只支持 NVIDIA。

**RIFE**：见[精确模型、文件来源和安装方法](RIFE.md)。本项目随源码提供微软 ONNX Runtime C 接口头及[许可](../notices/ONNX-Runtime.txt)，轻量安装器/源码包不含相关 DLL 或模型。RIFE 完整安装器另附固定权重与微软 DLL，原包许可及第三方声明随附；这不构成对其他厂商库或模型的授权。两版均不自动下载权重。两个参考项目有独立的超分/插帧路径；有 NIS/RIFE 的示例不能证明其中集成了可在任意显卡合规分发的 NVIDIA DLSS 5。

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

**决策与复审条件：** 不使用 DLSS：原先 NVIDIA 上的 DLSS 5 实验项从未运行，已从设置中移除，旧档案读取为超分关闭；不下载或附带未获授权的模型/修改版运行库。若获得适用于普通视频的公开接口、明确的使用与再分发条件，再按实际适配器能力探测进行离线 PoC，以同一采集卡对照开启/关闭的帧间隔、A/V 对齐和端到端延迟，作为默认关闭的可选项。本次 DLSS 5 延迟为 **N/A（未运行）**，不是 0 ms。
