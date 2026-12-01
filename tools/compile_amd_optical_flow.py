"""Compile one FidelityFX 1.1.4 optical-flow shader variant with AMD's tool.

The generated headers contain DXIL and binding reflection. They are linked
into the application, so the installed player needs neither an SDK nor DXC.
"""
import argparse
import os
from pathlib import Path
import subprocess


def main():
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--compiler-dir", type=Path,
                        help="SDK 1.1.4 binary_store directory; source can be the vendored subset")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--shader", required=True)
    parser.add_argument("--variant", choices=["default", "wave64", "16bit", "wave64_16bit"], required=True)
    parser.add_argument("--wine")
    args = parser.parse_args()
    sdk, output = args.sdk.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if os.name != "nt" and not args.wine:
        parser.error("cross compilation requires --wine with the Wine executable")

    def tool_path(path):
        return "Z:" + str(path).replace("/", "\\") if args.wine else str(path)

    wave64, half = "wave64" in args.variant, "16bit" in args.variant
    name = args.shader + ("" if args.variant == "default" else "_" + args.variant)
    compiler = (args.compiler_dir.resolve() if args.compiler_dir else sdk / "tools/binary_store") / "FidelityFX_SC.exe"
    command = ([args.wine] if args.wine else []) + [str(compiler),
        "-reflection", "-deps=gcc", "-num-threads=2", "-DFFX_GPU=1", "-DFFX_HLSL=1",
        "-E", "CS", "-Wno-for-redefinition", "-Wno-ambig-lit-shift",
        "-DFFX_OPTICALFLOW_OPTION_HDR_COLOR_INPUT={0,1}", "-name=" + name,
        "-DFFX_HALF=" + str(int(half)), "-DFFX_HLSL_SM=" + ("66" if wave64 else "62"),
        "-T", "cs_6_6" if wave64 else "cs_6_2"]
    if wave64:
        command += ["-DFFX_PREFER_WAVE64=[WaveSize(64)]"]
    if half:
        command += ["-enable-16bit-types"]
    command += ["-I", tool_path(sdk / "include/FidelityFX/gpu"),
        "-I", tool_path(sdk / "include/FidelityFX/gpu/opticalflow"),
        "-output=" + tool_path(output),
        tool_path(sdk / "src/backends/dx12/shaders/opticalflow" / (args.shader + ".hlsl"))]
    env = os.environ.copy()
    if args.wine:
        env.setdefault("WINEPREFIX", str(output.parent / "wine-optical-flow"))
        env.setdefault("WINEDEBUG", "-all")
    subprocess.run(command, env=env, check=True)
    if not (output / (name + "_permutations.h")).is_file():
        raise RuntimeError("AMD shader compiler did not generate " + name)


if __name__ == "__main__":
    main()
