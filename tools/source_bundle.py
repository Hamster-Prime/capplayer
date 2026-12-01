"""Bundle the reproducible source tree, not git metadata, build output or local credentials."""
from pathlib import Path
from zipfile import ZipFile,ZIP_DEFLATED
root=Path(__file__).resolve().parents[1]
dst=root/'dist';dst.mkdir(exist_ok=True)
include=['src','veyra','shaders','docs','tests','notices','packaging','cmake','tools','.github/workflows','CMakeLists.txt','README.md','LICENSE','.gitignore','.gitattributes']
with ZipFile(dst/'CapPlayer-0.2.0-source.zip','w',compression=ZIP_DEFLATED) as z:
    for part in include:
        path=root/part
        for file in sorted(path.rglob('*') if path.is_dir() else [path]):
            if file.is_file() and '__pycache__' not in file.parts:z.write(file,'CapPlayer/'+file.relative_to(root).as_posix())
