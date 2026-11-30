> **注意：本文描述 0.1.x 的 D3D11 渲染器（EdgeNet / FlowFuse / 内置 RIFE）。0.2.0 起画质与补帧改用 Veyra 引擎，见 [ENGINE.md](ENGINE.md)。**

# RIFE 4.26 可选离线补帧（Windows x64）

RIFE 根据两张真实采集画面和目标时间相位推理出一张中间帧，不需要游戏运动矢量，也不改变采集信号。默认关闭。**RIFE 离线完整版**把固定版本的模型、ONNX Runtime、DirectML 随播放器安装到 `runtime/rife-bundled`。无需下载、导入模型或安装 Python；选这个安装包并不会开启补帧。**轻量版**不附带这些文件；只用直通、空间超分或 FlowFuse 时不必安装它们。

若已有手动配置的 `runtime/rife`，程序优先使用**整个手动目录**；仅当该路径不存在时才用 `runtime/rife-bundled`。两处不会混用，手动目录损坏也不会悄悄改用另一份文件。想切回内置版本，请先退出程序，将手动目录另存到其他位置。卸载不删除用户创建的 `runtime/rife`；轻量版覆盖安装和卸载会移除安装器自带的 RIFE 文件。

## 轻量版：可选的手动安装

在可信的联网机器上取以下固定版本，核对后可离线复制到播放机。先退出 CapPlayer。不要下载别人打包的“补帧 DLL 合集”，不要把文件放到 System32 或加到 PATH。

|来源|从包内提取|
|---|---|
|微软 NuGet [Microsoft.ML.OnnxRuntime.DirectML 1.24.4](https://www.nuget.org/packages/Microsoft.ML.OnnxRuntime.DirectML/1.24.4)（不是 CPU 包或 ARM64 包；.nupkg 可按 ZIP 打开）| `runtimes/win-x64/native/onnxruntime.dll`、`runtimes/win-x64/native/onnxruntime_providers_shared.dll` |
|微软 NuGet [Microsoft.AI.DirectML 1.15.4](https://www.nuget.org/packages/Microsoft.AI.DirectML/1.15.4)（上项的 native 依赖）| `bin/x64-win/DirectML.dll` |
|[vs-mlrt external-models / rife_v4.26.7z](https://github.com/AmusementClub/vs-mlrt/releases/download/external-models/rife_v4.26.7z)|只取 **`rife_v2/rife_v4.26.onnx`**。同归档另一个 `rife/` 子目录里有同名但接口不同的模型，不可替换。|

核对 NuGet 包签名（例如 `dotnet nuget verify --all <包路径>`）；检查微软 DLL 的数字签名。以下 SHA-256 是开发时对所取固定文件的**本地实测指纹**，不是上游签名。PowerShell：`Get-FileHash -Algorithm SHA256 <路径>`。

|文件|字节|SHA-256|
|---|---:|---|
|rife_v4.26.7z|19591599|`dfdabd84a2a3db773f87604b8cc255e94a6a72f13550d910ccd3b4ee2606cd4f`|
|onnxruntime.dll|17328152|`e7eedec6a6f26dc39dc948276a75ef6d2bee3fff944d874ceed0bbd3b97bff40`|
|onnxruntime_providers_shared.dll|22040|`265c8daf29637cb259cac8be9f08f2cd45f3883f0f0e4949cbfddd5b4cbec3b6`|
|DirectML.dll|18527776|`9c9e6d822561c6c41b90e6994b3e8857cf1d66dbfb1e0c4c799c7c89b4e92da1`|
|rife_v2/rife_v4.26.onnx|22748049|`af25762dfec02a4bbb949decea63988b01fa56c46c0ff9dc66ac8e2f12cbb661`|

如果已装 Python 3，可在 **CapPlayer 安装目录**打开 PowerShell，让随附脚本从本地文件导入。假设以上两个原始 NuGet 包和已解包的模型在 `D:\RIFE`：

```powershell
py -3 .\tools\install_rife.py --exe .\CapPlayer.exe --ort D:\RIFE\Microsoft.ML.OnnxRuntime.DirectML.1.24.4.nupkg --directml D:\RIFE\Microsoft.AI.DirectML.1.15.4.nupkg --model D:\RIFE\rife_v2\rife_v4.26.onnx
```

脚本先校验三个 x64 DLL 和模型的固定 SHA-256，再创建 `runtime/rife`。文件不匹配或目标目录已存在就拒绝导入，不下载、不覆盖。不使用 Python 时可按以下目录手动放置。卸载基础播放器不会删除用户自行安装的运行库。

最终目录如下（不用保留归档中的父目录）：

```text
CapPlayer.exe
runtime/rife/
    DirectML.dll
    onnxruntime.dll
    onnxruntime_providers_shared.dll
    rife_v4.26.onnx
```

需要 **Windows x64、可用的 D3D12/DirectML 显卡及驱动**。微软 ORT DLL 还依赖 VC++ 运行库；若系统缺失，从[微软](https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist)安装受支持的 x64 Visual C++ Redistributable。不要逐个从第三方网站下载缺失的系统 DLL。不要在其他人可写的公共目录安装这些本机代码文件。模型来自 [Practical-RIFE](https://github.com/hzwer/Practical-RIFE)，上游 README 说明模型权重亦为 MIT；ONNX Runtime 头文件[许可](../notices/ONNX-Runtime.txt)随源码保留；若自行再分发这些可选文件，请保留相应上游许可与 notice，包括 DirectML 包自身的许可。

完整版制作时校验三个 DLL 与模型的 SHA-256。无论用哪种目录，**每次新建推理会话还会核对模型长度与 SHA-256**；不是任意改名成 `rife_v4.26.onnx` 的文件都能运行。播放器不在每次推理时重算 DLL 哈希。微软 NuGet 包中的许可、第三方声明等随完整版放在 `runtime/rife-bundled/notices`；DirectML 适用微软自身条款而非 MIT。应用不实现网络请求，显式禁用 ORT 遥测；微软 DirectML 许可第 2、6 条涉及数据和更新，不能将本应用离线设计视为独立审计过的系统/驱动隐私保证。

在补帧中选“RIFE 4.26 · 本地 DirectML”，选择高于信号帧率的目标帧率。加载失败时看状态提示；缺文件先检查**程序所在目录**而不是工作目录，看到模型张量名/维度错误先核对上述 SHA-256。关闭再启用或更改补帧目标可重试；不会按采集帧反复重试。组件错误或连续 5 个帧对都没能及时送出推理结果时，自动改用 FlowFuse 继续补帧，并在提示和视频信息中注明「RIFE 不可用 / 跟不上，已接替」；关闭再开启补帧可重新尝试 RIFE。偶尔错过时限时，只显示当前帧对内已完成且不过早的结果或真实帧。不会把 FlowFuse 画面标成 RIFE。

## 实现边界与复验

- 使用原始 vs-mlrt **FP32、单输入**图（opset 16）：`input [1,7,H,W]` 的七个平面依次为前帧 RGB、后帧 RGB、常数相位 t (0<t<1)；RGB 归一化到 [0,1]。H/W 复制边缘填充到 64 的倍数。`output` 虽在 ONNX 中标成动态维度，运行时必须是 **FP32 [1,3,H,W]**；转回 BGRA 后裁掉填充。**不接受 Veyra 的三输入 FP16 转换版，也不接受同名 v1 导出。**
- ORT 在专用线程上使用 DirectML provider（适配器 0）和 sequential 模式，关闭 memory pattern 与 ORT telemetry。不尝试建立第二个纯 CPU 会话；具体算子如何分派取决于微软运行时。CapPlayer 使用 CPU 输入/输出暂存，不是 Veyra 的 D3D12 零拷贝实现，不能直接引用它的帧率或延迟。
- 一张中间帧调用一次模型。在两个真实端点间插帧，约增加一个源帧周期的前视；排队、显卡推理、CPU↔GPU 拷贝都占时间。输入经填充后限 **2,359,296 像素**，单边最多 4096；支持 1920×1080（填充为 1920×1088），**不支持 4K 输入**。目标 120/240 Hz 不是达到该生成速率的保证。切镜、遮挡、字幕/HUD 可能产生伪影。
### 开发者如何复验

构建 Windows x64 的 `rife_backend_test`，运行以下用例：

| 命令 | 验证内容 |
|---|---|
| `rife_backend_test.exe --missing` | 在测试 EXE 旁没有 `runtime/rife` 或 `runtime/rife-bundled` 时，应明确报缺模型。 |
| `rife_backend_test.exe --corrupt` | 临时创建一个长度正确但内容错误的模型；应拒绝并报告 SHA-256 不匹配。 |
| `rife_backend_test.exe --check-weights "D:\RIFE\rife_v2\rife_v4.26.onnx"` | 读取指定模型路径并核对固定指纹；不加载推理会话。 |
| `rife_backend_test.exe --model` | 将全部四个文件按上文布局放在测试 EXE 旁，在有 DirectML 的 Windows 实机实际运行模型，验证填充/裁回、RGB 顺序、不同时相的平移图样、时间戳和取消；缺组件或显卡不受支持算失败。 |

前三项已在 Wine 中通过；这不等于 Windows 实卡上已跑通 DirectML。最后一项即使通过，也不足以证明 1080p 实时性能、游戏画质或采集到屏幕的端到端延迟。
