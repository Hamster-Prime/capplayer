"""Install the pinned RIFE components from local files only (Python 3)."""
import argparse
import hashlib
from pathlib import Path
import sys
from zipfile import BadZipFile, ZipFile


# Only read these x64 members. No extractall(), execution, network or DLL search.
ORT = [
    ("runtimes/win-x64/native/onnxruntime.dll", 17328152,
     "e7eedec6a6f26dc39dc948276a75ef6d2bee3fff944d874ceed0bbd3b97bff40"),
    ("runtimes/win-x64/native/onnxruntime_providers_shared.dll", 22040,
     "265c8daf29637cb259cac8be9f08f2cd45f3883f0f0e4949cbfddd5b4cbec3b6"),
]
DML = [
    ("bin/x64-win/DirectML.dll", 18527776,
     "9c9e6d822561c6c41b90e6994b3e8857cf1d66dbfb1e0c4c799c7c89b4e92da1"),
]
MODEL = ("rife_v4.26.onnx", 22748049,
         "af25762dfec02a4bbb949decea63988b01fa56c46c0ff9dc66ac8e2f12cbb661")


def verified(stream, name, size, digest):
    data = stream.read(size + 1)
    if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"{name}: 文件不匹配（大小或 SHA-256 错误）")
    return data


def unpack(package, specs):
    with ZipFile(package) as archive:
        for name, size, digest in specs:
            info = archive.getinfo(name)
            if info.file_size != size:
                raise ValueError(f"{name}: 包内文件大小不匹配")
            with archive.open(info) as stream:
                yield Path(name).name, verified(stream, name, size, digest)


def install(args):
    exe = args.exe.resolve(strict=True)
    if not exe.is_file() or exe.name.casefold() != "capplayer.exe":
        raise ValueError("--exe 必须指向已有的 CapPlayer.exe")
    runtime = exe.parent / "runtime"
    dest = runtime / "rife"
    if runtime.resolve() != runtime or dest.exists() or dest.is_symlink():
        raise ValueError(f"目录已存在或有路径重定向，拒绝写入：{dest}")

    # Fixed, bounded payload (~56 MiB); a bad input leaves no partial install.
    files = list(unpack(args.ort, ORT))
    files.extend(unpack(args.directml, DML))
    with args.model.open("rb") as stream:
        files.append((MODEL[0], verified(stream, *MODEL)))

    runtime.mkdir(exist_ok=True)
    dest.mkdir()  # Exclusive even if a second installer raced the check above.
    created = []
    try:
        for name, data in files:
            path = dest / name
            with path.open("xb") as output:
                created.append(path)
                output.write(data)
    except BaseException:
        for path in reversed(created):
            path.unlink()
        dest.rmdir()
        raise
    return dest


def main():
    p = argparse.ArgumentParser(description="离线校验并安装 CapPlayer 的 RIFE 4.26 组件；不下载、不覆盖现有目录。")
    p.add_argument("--exe", required=True, type=Path, help="已有 CapPlayer.exe 的路径")
    p.add_argument("--ort", required=True, type=Path, help="本地 Microsoft.ML.OnnxRuntime.DirectML 1.24.4 NuGet 包")
    p.add_argument("--directml", required=True, type=Path, help="本地 Microsoft.AI.DirectML 1.15.4 NuGet 包")
    p.add_argument("--model", required=True, type=Path, help="从归档提取的 rife_v2/rife_v4.26.onnx")
    args = p.parse_args()
    try:
        dest = install(args)
    except (OSError, KeyError, ValueError, BadZipFile, RuntimeError) as error:
        print(f"安装失败：{error}", file=sys.stderr)
        return 1
    print(f"已校验并安装到 {dest}。请在播放器设置中选择 RIFE 4.26。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
