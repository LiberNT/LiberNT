#!/usr/bin/env python3
# PROJECT:     LiberNT image tools
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the native BasicRender prefab before staging its DLLs
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

from arm64x_link import hybrid_image_error


DRIVERS = {"mesa_swcore.dll", "softgpud3d.dll", "softgpud3d12.dll",
           "mesa_llvmpipe.dll", "vulkan_lvp.dll"}
MACHINES = {"amd64": (0x8664, 0x20B), "arm": (0x1C4, 0x10B), "arm64": (0xAA64, 0x20B),
            "i386": (0x14C, 0x10B), "riscv64": (0x5064, 0x20B)}


def validate(root, arch, require_arm64x=False):
    manifest = json.loads((root / "payload.json").read_bytes())
    if manifest["layout"] != "swcore-v1" or manifest["arch"] != arch:
        raise ValueError(f"expected a swcore-v1 prefab for {arch}")
    files = manifest["files"]
    expected = {"system32/" + name for name in DRIVERS | {"lvp_icd.json"}}
    if {name for name in files if not name.startswith("licenses/")} != expected:
        raise ValueError("incomplete or unexpected BasicRender driver set")
    if not {"licenses/LLVM-LICENSE.TXT", "licenses/Mesa-LICENSE.rst",
            "licenses/DirectX-Headers-LICENSE.txt"}.issubset(files):
        raise ValueError("missing BasicRender licenses")
    actual = {p.relative_to(root).as_posix() for folder in ("system32", "licenses")
              for p in (root / folder).rglob("*") if p.is_file()}
    if actual != set(files):
        raise ValueError("file set does not match payload.json")
    for name in sorted(actual):
        data = (root / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != files[name]:
            raise ValueError(f"hash mismatch: {name}")
        if name.endswith(".dll"):
            offset, = struct.unpack_from("<I", data, 0x3c)
            signature, machine, flags, magic = struct.unpack_from("<4sH16xHH", data, offset)
            if (data[:2] != b"MZ" or signature != b"PE\0\0" or not flags & 0x2000
                    or (machine, magic) != MACHINES[arch]):
                raise ValueError(f"not a {arch} DLL: {name}")
            if require_arm64x:
                error = hybrid_image_error(root / name)
                if error:
                    raise ValueError(f"expected an ARM64X DLL: {name}: {error}")
    icd = json.loads((root / "system32/lvp_icd.json").read_bytes())
    if icd["ICD"]["library_path"] != "vulkan_lvp.dll":
        raise ValueError("unexpected Lavapipe ICD path")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    parser.add_argument("arch", choices=MACHINES)
    parser.add_argument("--require-arm64x", action="store_true")
    args = parser.parse_args()
    try:
        validate(args.root, args.arch, args.require_arm64x)
    except (ValueError, KeyError, OSError, TypeError, struct.error) as exc:
        sys.exit(f"Invalid BasicRender prefab: {exc}")
