# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check RX fragment validation and MDL return ownership
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--cc", required=True)
    args = parser.parse_args()
    source = (args.root / "drivers/network/netadaptercx/netcx/translator/nxrxxlat.cpp").read_text()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        rx = source.index("NxRxXlat::ValidateFragmentAndInitializeMdl(")
        start = source.index("        const bool subrangeIsValid =", rx)
        end = source.index("\n    }\n#if !NETCX_REDIRECTOR", start)
        (work / "receive.inc").write_text(source[start:end])
        release = source.index("NxRxXlat::EcReturnDriverAllocatedBuffers(")
        start = source.index("        netMemoryReturnContextOut->Handle =", release)
        end = source.index("        MmPrepareMdlForReuse(", start)
        (work / "return.inc").write_text(source[start:end])
        exe = work / "test"
        fixture = Path(__file__).with_suffix(".cpp")
        subprocess.run([args.cc, "-std=c++17", "-Wall", "-Werror", "-I", str(work),
                        str(fixture), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
