"""Offline build step for the CapPlayer *player* installer, not a runtime redistributable."""
import argparse
import hashlib
from pathlib import Path
import sys
from zipfile import BadZipFile, ZipFile

from install_rife import DML, MODEL, ORT, unpack, verified


# Verify the entire original NuGet, not just the DLLs: the exact upstream
# licenses and notices accompany the app. Read all members from that same file.
PACKAGES = (
    ("ort", "57e9f11b73437bef7a309496135d4c1f96b1a8e9ddba60013fa27bfc1d788681", ORT, {
        "LICENSE": "ORT-LICENSE.txt",
        "Privacy.md": "ORT-Privacy.md",
        "ThirdPartyNotices.txt": "ORT-ThirdPartyNotices.txt",
    }),
    ("directml", "4e7cb7ddce8cf837a7a75dc029209b520ca0101470fcdf275c1f49736a3615b9", DML, {
        "LICENSE.txt": "DirectML-LICENSE.txt",
        "LICENSE-CODE.txt": "DirectML-LICENSE-CODE.txt",
        "ThirdPartyNotices.txt": "DirectML-ThirdPartyNotices.txt",
    }),
)


def read_package(path, expected, binaries, notices):
    with path.open("rb") as package:
        digest = hashlib.sha256()
        for block in iter(lambda: package.read(1 << 20), b""):
            digest.update(block)
        if digest.hexdigest() != expected:
            raise ValueError(f"{path}: wrong NuGet package SHA-256")
        package.seek(0)
        files = list(unpack(package, binaries))
        package.seek(0)
        with ZipFile(package) as archive:
            files.extend((Path("notices") / target, archive.read(source))
                         for source, target in notices.items())
    return files


def stage(args):
    dest = args.stage.absolute()
    if dest.resolve() != dest or dest.exists():
        raise ValueError(f"{dest}: use a new staging directory, without symlinks")
    files = []
    for key, expected, binaries, notices in PACKAGES:
        files.extend(read_package(getattr(args, key), expected, binaries, notices))
    with args.model.open("rb") as stream:
        files.append((MODEL[0], verified(stream, *MODEL)))

    # Never overwrite previous builds; incomplete input creates no stage.
    dest.mkdir(parents=True)
    created = []
    try:
        (dest / "notices").mkdir()
        for name, data in files:
            path = dest / name
            with path.open("xb") as stream:
                created.append(path)
                stream.write(data)
    except BaseException:
        for path in reversed(created):
            path.unlink()
        (dest / "notices").rmdir()
        dest.rmdir()
        raise
    return dest


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--ort", required=True, type=Path, help="Microsoft.ML.OnnxRuntime.DirectML 1.24.4 NuGet")
    p.add_argument("--directml", required=True, type=Path, help="Microsoft.AI.DirectML 1.15.4 NuGet")
    p.add_argument("--model", required=True, type=Path, help="vs-mlrt rife_v2/rife_v4.26.onnx")
    p.add_argument("--stage", required=True, type=Path, help="new local build directory")
    try:
        print(stage(p.parse_args()))
    except (ValueError, OSError, KeyError, BadZipFile) as e:
        sys.exit(str(e))
