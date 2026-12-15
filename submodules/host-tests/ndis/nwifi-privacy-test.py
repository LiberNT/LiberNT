# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Check that NWIFI programs ExcludeUnencrypted on connect and passes the GTK receive sequence counter down
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()

nwifi = args.root / "drivers/network/nwifi"
msm = (nwifi / "msm.c").read_text()
supplicant = (nwifi / "supplicant.c").read_text()


def function(source, name):
    match = re.search(r"^(?:static\n)?NDIS_STATUS\n" + name + r"\(.*?^\}\n", source, re.M | re.S)
    if match is None:
        raise ValueError("Cannot locate " + name)
    return match.group()


install = function(supplicant, "NwifiInstallGroupKey")
signature = install[:install.index("\n{")]
if "Rsc" in signature:
    call = "#define INSTALL_GROUP_KEY(a, b, c, d, e, f) NwifiInstallGroupKey(a, b, c, d, e, f)\n"
else:
    call = "#define INSTALL_GROUP_KEY(a, b, c, d, e, f) NwifiInstallGroupKey(a, b, c, d, e)\n"

fixture = Path(__file__).with_name("nwifi-privacy-test.c").read_text()
prelude, tests = fixture.split("#define PRODUCTION_UNDER_TEST 1")

with tempfile.TemporaryDirectory() as temporary:
    path = Path(temporary)
    test = path / "test.c"
    test.write_text(
        prelude + "\n"
        + function(supplicant, "NwifiEncodeCipherKey") + "\n" + install + "\n"
        + function(msm, "NwifiMsmConnect") + "\n" + call + tests
    )
    binary = path / "test"
    subprocess.run([args.cc, "-std=gnu11", "-Wno-unused-function", str(test), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("NWIFI ExcludeUnencrypted and group key RSC checks passed")
