"""Stage a CapPlayer 0.2 install tree and the NSIS file list for one GPU package.

Local builds include the three AI-denoise choices from the Veyra 2.2.2 release
(third_party_local/veyra-runtime/<gpu>), together with the official vendor
runtimes. NR includes experimental/community components with their original
notices; the upstream package is not a general redistribution grant. Release
builds omit them unless --local-ai-nr is selected. Other modified runtimes (DLSS-G
kernel patches, NVIDIA App OTA copies, ANR) remain excluded. Every selected file
is checked against the publisher's release-runtime-manifest.json before copying.
"""
import argparse, hashlib, json, shutil, sys
from pathlib import Path

NGX_PROJECT_ID = "2a226b35-618c-464d-9a12-a2c326300db8"  # CapPlayer's own NGX custom-engine id
FFMPEG_DLLS = ["avcodec-62.dll", "avformat-62.dll", "avutil-60.dll", "swresample-6.dll", "swscale-9.dll"]
# From the Veyra package root: Microsoft VC++ runtime (app-local redistribution) for vendor DLLs.
VC_RUNTIME = ["msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll"]
LICENSES = ["AMD-FIDELITYFX-LICENSE.txt", "AMD_FIDELITYFX_LICENSE.txt", "INTEL_XESS_LICENSE.txt", "INTEL_THIRD_PARTY_PROGRAMS.txt",
            "NVIDIA_RTX_SDK_LICENSE.txt", "NVIDIA_RTX_VIDEO_SDK_LICENSE.pdf", "NVIDIA_NIS_MIT.txt", "MEDIAPIPE-APACHE-2.0-LICENSE.txt",
            "YUNET-MIT-LICENSE.txt", "SoundTouch-LGPL-2.1.txt", "HDE_LICENSE.txt", "WIN32_CAPTURE_SAMPLE_MIT.txt",
            "NVIDIA-DLSS-SDK-310.9.16-LICENSE.txt", "gpu-dis", "nvidia-vfg", "rdna3-nvapi", "magewell", "capture"]
# Pin the complete upstream manifest, not just the two host DLLs: the two AMD
# providers also need hundreds of model assets, kernels and a worker/cache.
MANIFEST_SHA256 = {
    "nvidia": "f3a85e24cbbe770bd6ba3fdbac26c62c86223baceedf6a0f0520d767ed71a641",
    "amd": "2a65bd9a286afd83107c0ba1498cc328db488dfc2b06b161ebf3ec0f904cd6dc",
}
NVIDIA_NR_PATHS = {"runtime/experimental/nr-ampere/nvngx_dlssnr.dll",
                   "runtime/experimental/nr-original/nvngx_dlssnr.dll"}


def ai_denoise(path: str, gpu: str) -> bool:
    if gpu == "nvidia":
        return path in NVIDIA_NR_PATHS
    return path.startswith(("runtime/amd-nr/", "runtime/amd-nr-rdna3/"))


def verify_runtime(runtime: Path, entry: dict):
    src = runtime / entry["path"]
    if not src.is_file():
        sys.exit(f"missing runtime file {src}")
    h = hashlib.sha256()
    with src.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    if src.stat().st_size != entry["size"] or h.hexdigest() != entry["sha256"].lower():
        sys.exit(f"runtime size/SHA256 mismatch: {src}")


def official(entry: dict) -> bool:
    path = entry["path"]
    cls = entry.get("classification", "") or ""
    if path.startswith("runtime/nvidia-vfg/"):
        return entry.get("authenticode") == "Valid"  # unmodified NVIDIA Video Effects runtime
    if path.startswith(("runtime/models/", "runtime/magewell/")):
        return True
    if path.startswith("runtime/experimental/"):
        # Top-level official DLLs only; the sub-folders hold community or fallback builds.
        return cls.startswith("official-") and "/" not in path[len("runtime/experimental/"):]
    return cls.startswith("official-")


def stage_entry(entry: dict, gpu: str, local_ai_nr: bool) -> bool:
    path = entry["path"]
    if path.endswith("/amd_fidelityfx_framegeneration_dx12.dll") or path.startswith(("runtime/rife/", "runtime/experimental/anr/")):
        return False
    if path.startswith(("runtime/amd-nr/", "runtime/amd-nr-rdna3/")) or path in NVIDIA_NR_PATHS:
        return local_ai_nr and ai_denoise(path, gpu)
    if gpu == "amd" and path.startswith(("runtime/experimental/", "runtime/nvidia-vfg/")):
        return False
    return official(entry)


def copy(src: Path, dst: Path, files: list, rel: str):
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
    files.append(rel.replace("/", "\\"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", required=True)
    ap.add_argument("--shaders", required=True)
    ap.add_argument("--ffmpeg", required=True)
    ap.add_argument("--third-party", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--gpu", choices=["nvidia", "amd"], default="nvidia")
    ap.add_argument("--local-ai-nr", action="store_true",
                    help="include the GPU-specific experimental NR components for local use (not for publication)")
    ap.add_argument("--repo", default=str(Path(__file__).resolve().parents[1]))
    a = ap.parse_args()
    out, tp, repo = Path(a.out).resolve(), Path(a.third_party).resolve(), Path(a.repo).resolve()
    runtime = tp / "veyra-runtime" / a.gpu
    payload = (runtime / "release-runtime-manifest.json").read_bytes()
    if hashlib.sha256(payload).hexdigest() != MANIFEST_SHA256[a.gpu]:
        sys.exit(f"unexpected {a.gpu} release-runtime-manifest.json; expected Veyra 2.2.2 portable")
    manifest = json.loads(payload.decode("utf-8-sig"))
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    files: list = []
    copy(Path(a.exe), out / "CapPlayer.exe", files, "CapPlayer.exe")
    for shader in sorted(Path(a.shaders).rglob("*.dxil")):
        rel = "shaders/" + shader.relative_to(a.shaders).as_posix()
        copy(shader, out / rel, files, rel)
    for dll in FFMPEG_DLLS:
        copy(Path(a.ffmpeg) / "bin" / dll, out / dll, files, dll)
    copy(Path(a.ffmpeg) / "LICENSE.txt", out / "licenses/FFMPEG-LICENSE.txt", files, "licenses/FFMPEG-LICENSE.txt")

    selected = [entry for entry in manifest["files"] if stage_entry(entry, a.gpu, a.local_ai_nr)]
    for entry in selected:
        verify_runtime(runtime, entry)
        copy(runtime / entry["path"], out / entry["path"], files, entry["path"])
    audit = out / "runtime/component-manifest.json"
    audit.parent.mkdir(parents=True, exist_ok=True)
    audit.write_text(json.dumps({"source": manifest.get("releaseUrl"), "package": manifest.get("package"),
                                "gpu": a.gpu, "localAiNr": a.local_ai_nr, "files": selected}, ensure_ascii=False, indent=2), encoding="utf-8")
    files.append("runtime\\component-manifest.json")
    if a.gpu == "nvidia":
        cfg = out / "runtime/config/ngx-local.json"
        cfg.parent.mkdir(parents=True, exist_ok=True)
        cfg.write_text(json.dumps({"engineType": "custom", "engineVersion": "CapPlayer-0.2.0",
                                   "ngxProjectId": NGX_PROJECT_ID}, indent=2), encoding="utf-8")
        files.append("runtime\\config\\ngx-local.json")
    for dll in VC_RUNTIME:
        # Full portable extraction, or the shared root files kept separately by
        # CapPlayer's build recipe. Vendor hosts need the x64 VC++ DLLs offline.
        src = runtime / dll
        if not src.is_file():
            src = tp / "veyra-release" / dll
        if not src.is_file():
            sys.exit(f"missing app-local VC++ runtime: extract {dll} from the Veyra portable package")
        copy(src, out / dll, files, dll)
    for item in LICENSES:
        src = runtime / "licenses" / item
        if src.is_dir():
            for f in sorted(src.rglob("*")):
                if f.is_file():
                    rel = "licenses/" + f.relative_to(runtime / "licenses").as_posix()
                    copy(f, out / rel, files, rel)
        elif src.is_file():
            copy(src, out / ("licenses/" + item), files, "licenses/" + item)
    for name, rel in [("LICENSE", "LICENSE.txt"), ("veyra/THIRD_PARTY_NOTICES.md", "licenses/VEYRA-THIRD_PARTY_NOTICES.md"),
                      ("veyra/third_party/nvof/LICENSE.txt", "licenses/NVIDIA-OPTICAL-FLOW-MIT.txt"),
                      ("veyra/third_party/nvof/README.md", "licenses/NVIDIA-OPTICAL-FLOW-README.md"),
                      ("veyra/third_party/amd-optical-flow/LICENSE.txt", "licenses/AMD-OPTICAL-FLOW-MIT.txt"),
                      ("veyra/third_party/amd-optical-flow/MICROSOFT-MIT.txt", "licenses/AMD-OPTICAL-FLOW-MICROSOFT-MIT.txt"),
                      ("veyra/third_party/amd-optical-flow/include/FidelityFX/host/backends/dx12/license.txt", "licenses/D3DX12-MIT.txt"),
                      ("veyra/third_party/amd-optical-flow/README.md", "licenses/AMD-OPTICAL-FLOW-README.md"),
                      ("veyra/third_party/amd-optical-flow/manifest.json", "licenses/AMD-OPTICAL-FLOW-MANIFEST.json"),
                      ("notices/README.txt", "NOTICES.txt")]:
        copy(repo / name, out / rel, files, rel)
    if a.local_ai_nr:
        copy(repo / "notices/AI-NR-LOCAL.txt", out / "licenses/AI-NR-LOCAL.txt", files, "licenses/AI-NR-LOCAL.txt")
    (out / "runtime_local").mkdir(exist_ok=True)

    # NSIS include: explicit install/uninstall lists (never File /r or RMDir /r on user data).
    # Macro names carry the package so one installer can also remove the other package's files.
    bs = "\\"
    dirs = set()
    for f in files:
        parent = Path(f.replace(bs, "/")).parent
        while str(parent) not in (".", ""):
            dirs.add(str(parent).replace("/", bs))
            parent = parent.parent
    lines = ["!define CAPPLAYER_LOCAL_AI_NR"] if a.local_ai_nr else []
    lines.append(f"!macro CapFiles_{a.gpu}")
    for f in files:
        parent = str(Path(f.replace(bs, "/")).parent).replace("/", bs)
        target = "$INSTDIR" if parent == "." else "$INSTDIR" + bs + parent
        lines.append(f'  SetOutPath "{target}"')
        lines.append(f'  File "{(out / f.replace(bs, "/")).as_posix()}"')
    lines.append("!macroend")
    lines.append(f"!macro CapRemoveFiles_{a.gpu}")
    for f in files:
        lines.append(f'  Delete "$INSTDIR{bs}{f}"')
    for d in sorted(dirs, key=lambda d: d.count(bs), reverse=True):
        lines.append(f'  RMDir "$INSTDIR{bs}{d}"')
    lines.append("!macroend")
    # Package-neutral names used by installer.nsi.
    lines += ["!macro CapFiles", f"  !insertmacro CapFiles_{a.gpu}", "!macroend",
              "!macro CapRemoveFiles", f"  !insertmacro CapRemoveFiles_{a.gpu}", "!macroend"]
    suffix = "-local" if a.local_ai_nr else ""
    (out.parent / f"files-{a.gpu}{suffix}.nsh").write_text("\n".join(lines) + "\n", encoding="utf-8")
    size = sum((out / f.replace("\\", "/")).stat().st_size for f in files)
    print(f"staged {len(files)} files, {size / 1e6:.0f} MB -> {out}; skipped {len(manifest['files']) - len(selected)} excluded runtime files")


if __name__ == "__main__":
    main()
