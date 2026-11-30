"""Stage a CapPlayer 0.2 install tree and the NSIS file list for one GPU package.

Only official, vendor-signed or open-source runtimes are staged. Community or
modified runtimes (unsigned NR builds, DLSS-G kernel patches, NVIDIA App OTA
copies, AMD NR via ZLUDA, ANR) are never copied: users who want them place the
files themselves (see README, "非官方组件"). Source of the vendor runtimes is the
official Veyra 2.2.2 portable release (third_party_local/veyra-runtime/<gpu>),
selected by the classification in its release-runtime-manifest.json.
"""
import argparse, json, shutil, sys, uuid
from pathlib import Path

NGX_PROJECT_ID = "2a226b35-618c-464d-9a12-a2c326300db8"  # CapPlayer's own NGX custom-engine id
FFMPEG_DLLS = ["avcodec-62.dll", "avformat-62.dll", "avutil-60.dll", "swresample-6.dll", "swscale-9.dll"]
# From the Veyra package root: Microsoft VC++ runtime (app-local redistribution) for vendor DLLs.
VC_RUNTIME = ["msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll"]
LICENSES = ["AMD-FIDELITYFX-LICENSE.txt", "AMD_FIDELITYFX_LICENSE.txt", "INTEL_XESS_LICENSE.txt", "INTEL_THIRD_PARTY_PROGRAMS.txt",
            "NVIDIA_RTX_SDK_LICENSE.txt", "NVIDIA_RTX_VIDEO_SDK_LICENSE.pdf", "NVIDIA_NIS_MIT.txt", "MEDIAPIPE-APACHE-2.0-LICENSE.txt",
            "YUNET-MIT-LICENSE.txt", "SoundTouch-LGPL-2.1.txt", "HDE_LICENSE.txt", "WIN32_CAPTURE_SAMPLE_MIT.txt",
            "gpu-dis", "nvidia-vfg", "magewell", "capture"]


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
    ap.add_argument("--repo", default=str(Path(__file__).resolve().parents[1]))
    a = ap.parse_args()
    out, tp, repo = Path(a.out).resolve(), Path(a.third_party).resolve(), Path(a.repo).resolve()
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

    runtime = tp / "veyra-runtime" / a.gpu
    manifest = json.loads((runtime / "release-runtime-manifest.json").read_text(encoding="utf-8-sig"))
    skipped = []
    for entry in manifest["files"]:
        if a.gpu == "amd" and entry["path"].startswith(("runtime/experimental/", "runtime/nvidia-vfg/")):
            continue
        if not official(entry):
            skipped.append(entry["path"])
            continue
        src = runtime / entry["path"]
        if not src.is_file():
            sys.exit(f"missing runtime file {src}")
        copy(src, out / entry["path"], files, entry["path"])
    if a.gpu == "nvidia":
        cfg = out / "runtime/config/ngx-local.json"
        cfg.parent.mkdir(parents=True, exist_ok=True)
        cfg.write_text(json.dumps({"engineType": "custom", "engineVersion": "CapPlayer-0.2.0",
                                   "ngxProjectId": NGX_PROJECT_ID}, indent=2), encoding="utf-8")
        files.append("runtime\\config\\ngx-local.json")
    for dll in VC_RUNTIME:
        src = tp / "veyra-release" / dll
        if src.is_file():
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
                      ("notices/README.txt", "NOTICES.txt")]:
        copy(repo / name, out / rel, files, rel)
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
    lines = [f"!macro CapFiles_{a.gpu}"]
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
    (out.parent / f"files-{a.gpu}.nsh").write_text("\n".join(lines) + "\n", encoding="utf-8")
    size = sum((out / f.replace("\\", "/")).stat().st_size for f in files)
    print(f"staged {len(files)} files, {size / 1e6:.0f} MB -> {out}; skipped {len(skipped)} unofficial runtime files")


if __name__ == "__main__":
    main()
