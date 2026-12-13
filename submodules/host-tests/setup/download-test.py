# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise production Setup BITS failure propagation and cleanup
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
import configparser
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
modes = parser.add_mutually_exclusive_group()
modes.add_argument("--install", action="store_true")
modes.add_argument("--presence", action="store_true")
args = parser.parse_args()
source = (args.root / "base/setup/libernt/apps.c").read_text()
functions = []
if args.presence:
    names = ("IsOobeAppPresent",)
elif args.install:
    names = ("IsInstallSuccess", "OobeResultText", "OobeAppTrusted", "DownloadOobeApp", "InstallDownloadedOobeApp")
else:
    names = ("GetJobError", "DownloadFile")
for name in names:
    match = re.search(r"^(?:static )?(?:HRESULT|BOOL|VOID|DWORD)\n" + name + r"\(.*?^\}", source, re.M | re.S)
    if match is None:
        raise ValueError("Cannot locate " + name)
    functions.append(match.group())
with tempfile.TemporaryDirectory() as temporary:
    directory = Path(temporary)
    (directory / "download-under-test.inc").write_text("\n".join(functions) + "\n")
    if args.presence:
        catalog = configparser.RawConfigParser(allow_no_value=True)
        catalog.read(args.root / "base/setup/libernt/oobeapps.inf")
        entries = []
        for arch in ("arm64", "x64", "x86"):
            runtime = catalog.get("VCRedist." + arch, "DetectVCRuntime", fallback="")
            if runtime not in ("", arch):
                raise ValueError("Invalid runtime detector for " + arch)
            entries.append(f'{{L"VCRedist.{arch}", L"{runtime}"}},')
        (directory / "presence-catalog.inc").write_text("\n".join(entries) + "\n")
    test = "presence-test" if args.presence else "install-test" if args.install else "download-test"
    binary = directory / test
    subprocess.run(
        [args.cc, "-std=c11", "-Wall", "-Wextra", "-I", str(directory),
         str(Path(__file__).with_name(test + ".c")), "-o", str(binary)],
        check=True,
    )
    subprocess.run([str(binary)], check=True)
