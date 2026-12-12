# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Check that the Pi 4 package registers the same user-mode driver stack as the Pi 5 package
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
args = parser.parse_args()


def values(path, prefix):
    found = {}
    for line in path.read_text().splitlines():
        line = line.split(";", 1)[0].strip()
        if not line.startswith(prefix):
            continue
        fields = [f.strip().strip('"') for f in line.split(",")]
        name = fields[2]
        if name in ("UserModeDriverName", "UserModeDriverNameWow", "OpenGLDriverName"):
            assert name not in found, f"{path.name}: {name} set twice"
            found[name] = [f for f in fields[4:] if f]
    return found


pi4 = values(args.root / "drivers/directx/rpi4v3d/rpi4v3d.inf", "HKR,")
pi5 = values(args.root / "drivers/directx/rpi5vc4/rpi5vc4_reg.inf", 'HKLM,"SYSTEM\\CurrentControlSet\\Services\\rpi5vc4"')
pi5["OpenGLDriverName"] = ["mesa_gallium.dll" if v == "@RPI5VC4_OPENGL_ICD@" else v for v in pi5["OpenGLDriverName"]]
for name in ("UserModeDriverName", "UserModeDriverNameWow", "OpenGLDriverName"):
    assert name in pi4, f"rpi4v3d.inf does not register {name}"
    assert pi4[name] == pi5[name], f"{name}: Pi 4 {pi4[name]} != Pi 5 {pi5[name]}"
assert len(pi4["UserModeDriverName"]) == 3
print("v3d42 package: pass")
