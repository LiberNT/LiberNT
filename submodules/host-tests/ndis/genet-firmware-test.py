# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise firmware MAC recovery without replacing ACPI enumeration
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
directory = args.root / "drivers/platform/rpi3winsync/drivers/net/bcm2711/bcmgenet"
source = (directory / "driver.c").read_text()
hal = (args.root / "hal/arch/common/acpi/halpnpdd.c").read_text()
header = (args.root / "sdk/include/ddk/netcx/kmdf/adapter/2.3/netadapter.h").read_text()
functions = []
for name in ("GenetMacAddressValid", "GenetReadMacAddress", "GenetMacInitialize"):
    match = re.search(
        r"^static (?:void|BOOLEAN|NTSTATUS) " + name + r"\(.*?^\}", source, re.M | re.S,
    )
    if match:
        functions.append(match.group())
    elif name == "GenetMacInitialize":
        raise ValueError("Cannot locate " + name)

prepare = re.search(r"^static NTSTATUS GenetPrepareHardware\(.*?^\}", source, re.M | re.S)
if prepare is None:
    raise ValueError("Cannot locate GenetPrepareHardware")
mac = re.search(
    r"    if \(!\(GRD\(adapter, Sys\.RBuf_Flush_Ctrl\).*?(?=\n    DbgPrintEx\()",
    prepare.group(), re.S,
)
policy = re.search(
    r"FdoExtension->AttachedDeviceObject = AttachedDevice;(.*?)\n    if \(!NT_SUCCESS\(Status\)\)",
    hal, re.S,
)
address = re.search(
    r"typedef struct _NET_ADAPTER_LINK_LAYER_ADDRESS\b.*?NET_ADAPTER_LINK_LAYER_ADDRESS;",
    header, re.S,
)
mtu = re.search(r"^#define GENET_MAX_MTU_SIZE .*$", source, re.M)
if not all((mac, policy, address, mtu)):
    raise ValueError("Cannot locate production MAC or enumeration policy")

with tempfile.TemporaryDirectory() as temporary:
    path = Path(temporary)
    (path / "mac-address.inc").write_text(address.group() + "\n")
    (path / "firmware-under-test.inc").write_text(
        mtu.group() + "\n" + "\n".join(functions)
        + "\nstatic NTSTATUS ReadMac(GenetAdapter *adapter) {\n"
        + "NTSTATUS status = STATUS_SUCCESS;\n"
        + "struct { ULONG64 QuadPart; } memoryAddress = {Resource.u.Memory.Start.QuadPart};\n"
        + "(void)memoryAddress;\n"
        + mac.group() + "\nreturn status;\n}\n"
        + "static NTSTATUS Enumerate(void) {\n"
        + "NTSTATUS Status; BOOLEAN FdtAvailable = FALSE; (void)FdtAvailable;\n"
        + policy.group(1) + "\nreturn Status;\n}\n"
    )
    failures = 0
    for sanitized in (False, True):
        binary = path / ("firmware-sanitized" if sanitized else "firmware")
        command = [args.cc, "-std=c11", "-Wall", "-Wextra"]
        if sanitized:
            command += ["-fsanitize=undefined", "-fno-sanitize-recover=undefined"]
        subprocess.run(
            command + ["-I", str(path), "-I", str(directory),
                       str(Path(__file__).with_suffix(".c")), "-o", str(binary)],
            check=True,
        )
        for scenario in ("mac", "enumeration", "program"):
            result = subprocess.run([str(binary), scenario])
            if result.returncode:
                print(f"FAILED: {scenario}, sanitized={sanitized}", flush=True)
                failures += 1
    if failures:
        raise SystemExit(f"{failures} firmware MAC/enumeration regressions failed")
print("Firmware MAC recovery, ACPI/DT enumeration and MAC programming passed")
