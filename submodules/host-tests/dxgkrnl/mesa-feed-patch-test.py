# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Check reproducible and non-destructive Mesa feed patch application
# COPYRIGHT:   Copyright 2026 LiberNT contributors
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", required=True, type=Path)
parser.add_argument("--cmake", required=True)
parser.add_argument("--git", required=True)
args = parser.parse_args()
patch = args.root / "submodules/mesa-pi4.patch"
paths = [
    line.removeprefix("+++ b/")
    for line in patch.read_text().splitlines()
    if line.startswith("+++ b/")
]
original = {
    name: (args.root / "submodules/mesa" / name).read_bytes() for name in paths
}

with tempfile.TemporaryDirectory(prefix="mesa-feed-patch-") as temp:
    root = Path(temp)
    feed = root / "submodules/mesa"
    feed.mkdir(parents=True)
    for name, contents in original.items():
        target = feed / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(contents)
    (feed / "CMakeLists.txt").write_text('set(MESA_LIBERNT_SOURCE_DIR "")\n')
    subprocess.run([args.git, "init", "-q", str(feed)], check=True)
    subprocess.run(
        [args.git, "apply", "--reverse", str(patch)], cwd=feed, check=True
    )
    command = [
        args.cmake,
        f"-DREACTOS_SOURCE_DIR={root}",
        "-P",
        str(args.root / "submodules/mesa-cmake.cmake"),
    ]
    subprocess.run(command, check=True)
    assert all((feed / name).read_bytes() == data for name, data in original.items())
    subprocess.run(command, check=True)
    assert all((feed / name).read_bytes() == data for name, data in original.items())

    winsys = feed / "src/gallium/winsys/v3d/d3dkmt/v3d_d3dkmt_winsys.c"
    source = winsys.read_text()
    guard = "if (scanout && !(device->info->caps & RPI5VC4_CAP_LINEAR_SCANOUT))"
    assert guard in source
    winsys.write_text(source.replace(guard, "if (scanout)", 1))
    changed = {name: (feed / name).read_bytes() for name in paths}
    result = subprocess.run(command, capture_output=True, text=True)
    assert result.returncode != 0 and "Failed to apply" in result.stderr, result
    assert all((feed / name).read_bytes() == data for name, data in changed.items())

print("PASS: clean Mesa patch, repeated configuration and conflicting edits")
