"""Offline checks for package selection and damaged runtime rejection."""
import hashlib
import importlib.util
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("stage_runtime", Path(__file__).resolve().parents[1] / "packaging/stage_runtime.py")
stage = importlib.util.module_from_spec(spec)
spec.loader.exec_module(stage)


class StageRuntimeTest(unittest.TestCase):
    def test_gpu_nr_is_local_only(self):
        for gpu, path in [("nvidia", "runtime/experimental/nr-ampere/nvngx_dlssnr.dll"),
                          ("nvidia", "runtime/experimental/nr-original/nvngx_dlssnr.dll"),
                          ("amd", "runtime/amd-nr/assets/small/block31-qkv.f16"),
                          ("amd", "runtime/amd-nr-rdna3/veyra_amd_nr_worker.exe")]:
            entry = {"path": path}
            self.assertTrue(stage.stage_entry(entry, gpu, True))
            self.assertFalse(stage.stage_entry(entry, gpu, False))
            self.assertFalse(stage.stage_entry(entry, "amd" if gpu == "nvidia" else "nvidia", True))
        self.assertFalse(stage.stage_entry({"path": "runtime/experimental/dlssg-kernels/custom.bin"}, "nvidia", True))

    def test_removed_fg_does_not_remove_fsr_sr(self):
        for gpu in ["amd", "nvidia"]:
            for name in ["amd_fidelityfx_upscaler_dx12.dll", "amd_fidelityfx_loader_dx12.dll"]:
                self.assertTrue(stage.stage_entry({"path": "runtime_local/amd/fidelityfx/" + name,
                                                   "classification": "official-amd"}, gpu, True))
            for path in ["runtime_local/amd/fidelityfx/amd_fidelityfx_framegeneration_dx12.dll",
                         "runtime/rife/onnxruntime.dll", "runtime/experimental/anr/anr.dll"]:
                self.assertFalse(stage.stage_entry({"path": path, "classification": "official-runtime"}, gpu, True))

    def test_corrupt_runtime_rejected_even_when_size_matches(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            payload = root / "test.dll"
            payload.write_bytes(b"original")
            entry = {"path": payload.name, "size": 8, "sha256": hashlib.sha256(b"original").hexdigest()}
            stage.verify_runtime(root, entry)
            payload.write_bytes(b"tampered")
            with self.assertRaisesRegex(SystemExit, "SHA256 mismatch"):
                stage.verify_runtime(root, entry)
            payload.unlink()
            with self.assertRaisesRegex(SystemExit, "missing runtime file"):
                stage.verify_runtime(root, entry)


if __name__ == "__main__":
    unittest.main()
