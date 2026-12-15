# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check cached ACL and upcall buffer limits and ownership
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
    source = (args.root / "drivers/filesystems/nfs/nfs41_driver.c").read_text()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        query = source.index("NTSTATUS nfs41_QuerySecurityInformation(")
        start = source.index("    if (nfs41_fobx->acl && nfs41_fobx->acl_len)", query)
        end = source.index("out:\n#ifdef ENABLE_TIMINGS", start)
        (work / "query.inc").write_text(source[start:end])
        exe = work / "test"
        fixture = Path(__file__).with_suffix(".c")
        subprocess.run([args.cc, "-std=c11", "-Wall", "-Werror", "-I", str(work),
                        str(fixture), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
