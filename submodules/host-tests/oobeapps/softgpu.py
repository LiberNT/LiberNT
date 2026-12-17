# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check offline BasicRender staging and first-boot component selection
# COPYRIGHT:   Copyright 2026 LiberNT

import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path

source, build = map(Path, sys.argv[1:])
sys.path.insert(0, str(source / "sdk/tools"))
from validate_softgpu import validate


class BasicRender(unittest.TestCase):
    def test_image(self):
        files = dict(line.split("=", 1) for line in (build / "boot/preinstall.cmake.lst").read_text().splitlines()
                     if line.startswith("reactos/system32/") and "=" in line)
        core = files.get("reactos/system32/mesa_swcore.dll")
        if not core:
            self.skipTest("No shared-core payload selected")
        root = Path(core).parent
        for name in ("softgpud3d.dll", "softgpud3d12.dll", "mesa_llvmpipe.dll", "vulkan_lvp.dll", "lvp_icd.json"):
            self.assertEqual(Path(files["reactos/system32/" + name]), root / name)
        installed = Path(files["reactos/system32/oobe/oobeapps.inf"]).read_text()
        self.assertNotRegex(installed, r"(?i)llvmpipe|softwaregraphics|softgpud3d")
        expected = []
        graphics = False
        for line in (source / "base/setup/libernt/oobeapps.inf").read_text().splitlines():
            if line.startswith("["):
                graphics = line.startswith("[LLVMpipe.")
            if not graphics and not line.startswith("LLVMpipe."):
                expected.append(line)
        self.assertEqual(installed.splitlines(), expected)
        registry = (build / "drivers/directx/softgpu_root_reg.inf").read_text()
        self.assertEqual(registry.count('"OpenGLDriverName",0x00000000,"mesa_llvmpipe.dll"'), 3)

    def test_bad_prefab(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            files = {}
            manifest = {"layout": "swcore-v1", "arch": "amd64", "files": files}
            names = ("system32/mesa_swcore.dll", "system32/softgpud3d.dll", "system32/softgpud3d12.dll",
                     "system32/vulkan_lvp.dll", "system32/mesa_llvmpipe.dll", "system32/lvp_icd.json",
                     "licenses/LLVM-LICENSE.TXT", "licenses/Mesa-LICENSE.rst", "licenses/DirectX-Headers-LICENSE.txt")
            for name in names:
                (root / name).parent.mkdir(exist_ok=True)
                (root / name).write_bytes(b"fixture")
                files[name] = hashlib.sha256(b"fixture").hexdigest()
            (root / "payload.json").write_text(json.dumps(manifest))
            with self.assertRaisesRegex(ValueError, "expected a swcore-v1 prefab"):
                validate(root, "arm64")
            (root / "system32/lvp_icd.json").write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "hash mismatch"):
                validate(root, "amd64")
            (root / "system32/mesa_swcore.dll").unlink()
            with self.assertRaisesRegex(ValueError, "file set"):
                validate(root, "amd64")


if __name__ == "__main__":
    unittest.main(argv=sys.argv[:1])
