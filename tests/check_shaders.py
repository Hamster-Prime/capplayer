"""On Windows check the actual D3DCompiler_47 entry points, without a GPU.
On Linux run the independent glslang HLSL frontend and SPIR-V validator.
"""
import ctypes
import os
from pathlib import Path
import subprocess
import tempfile

shader_dir=Path(__file__).resolve().parents[1]/'shaders'
source='\n'.join(line for name in ['weights.inl','display.inl','video.inl']
                 for line in (shader_dir/name).read_text().splitlines()
                 if not line.startswith(('R"model(','R"shader(',')model"',')shader"')))
def inline(name):
    return '\n'.join(line for line in (shader_dir/name).read_text().splitlines()
                    if not line.startswith(('R"shader(',')shader"')))

fsr_source='\n'.join([inline('display.inl'), '#define CAPPLAYER_FSR_NO_PQ 1\n#define A_GPU 1\n#define A_HLSL 1\n#define FSR_EASU_F 1\n#define FSR_RCAS_F 1',
                      (shader_dir/'amd/ffx_a.h').read_text(), (shader_dir/'amd/ffx_fsr1.h').read_text(), inline('fsr.inl')])
def shader_for(entry): return fsr_source if entry in ('easuPS','rcasPS') else source
entries=['easuPS','rcasPS','vs','plainPS','aaPS','showPS','coarsePS','finePS','synthPS','resPS']


def windows():
    compile=ctypes.WinDLL('d3dcompiler_47').D3DCompile
    void=ctypes.c_void_p
    pp=ctypes.POINTER(void)
    compile.argtypes=[void,ctypes.c_size_t,ctypes.c_char_p,void,void,
                      ctypes.c_char_p,ctypes.c_char_p,ctypes.c_uint,
                      ctypes.c_uint,pp,pp]
    compile.restype=ctypes.c_long
    def method(blob,index,result):
        table=ctypes.cast(blob,ctypes.POINTER(pp)).contents
        return ctypes.WINFUNCTYPE(result,void)(table[index])(blob)
    for entry in entries:
        src=shader_for(entry).encode()
        code,err=void(),void()
        profile=b'vs_5_0' if entry=='vs' else b'ps_5_0'
        hr=compile(src,len(src),None,None,None,entry.encode(),profile,
                   (1<<11)|(1<<15),0,ctypes.byref(code),ctypes.byref(err))
        detail=''
        if err:
            detail=ctypes.string_at(method(err,3,void)).decode(errors='replace')
            method(err,2,ctypes.c_uint)
        if code: method(code,2,ctypes.c_uint)
        if hr<0: raise RuntimeError(f'{entry} {hr:#x}: {detail}')
        print(f'{entry}: OK')


if os.name=='nt':
    windows()
else:
    with tempfile.TemporaryDirectory() as tmp:
        src=Path(tmp)/'video.hlsl'
        spv=Path(tmp)/'out.spv'
        for entry in entries:
            src.write_text(shader_for(entry))
            subprocess.run(['glslangValidator','-D','-V','-S','vert' if entry=='vs' else 'frag',
                            '-e',entry,'-o',spv,src],check=True)
            subprocess.run(['spirv-val',spv],check=True)
            print(f'{entry}: OK')
