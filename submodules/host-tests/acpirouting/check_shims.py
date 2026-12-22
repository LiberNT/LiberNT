# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Verify the built PE bus drivers and their NTOS dispatch targets
# COPYRIGHT:   Copyright 2026 LiberNT

import re
import subprocess
import sys
from pathlib import Path


def dump(path, objdump):
    return subprocess.check_output([objdump, "-p", path], text=True)


def check(condition, message):
    if not condition:
        raise SystemExit(message)


def verify(build, objdump="llvm-objdump", ninja="ninja"):
    kernel = dump(build / "ntos/ntoskrnl.exe", objdump)
    for bus in ("Pci", "Acpi"):
        name = bus.lower()
        image = dump(build / f"drivers/bus/{name}/{name}.sys", objdump)
        check(re.search(r"AddressOfEntryPoint\s+0*[1-9a-f]", image), f"{name} has no PE entry point")
        imports, _, exports = image.partition("Export Table:")
        dlls = re.findall(r"DLL Name: (\S+)", imports)
        symbols = re.findall(r"^\s*\d+\s+(\w+)\s*$", imports, re.M)
        entry = f"Lnt{bus}DriverEntry"
        check(dlls == ["ntoskrnl.exe"] and symbols == [entry], f"{name} imports {dlls} {symbols}")
        check(re.search(rf"\b{entry}$", kernel, re.M), f"missing kernel export {entry}")
        handlers = ["DeRegisterOpRegionHandler", "RegisterOpRegionHandler"] if name == "acpi" else []
        rows = [line.split() for line in exports.splitlines() if re.match(r"^\s*\d+\s", line)]
        check(len(rows) == len(handlers), f"{name} unexpected exports {rows}")
        for ordinal, handler in enumerate(handlers, 1):
            target = f"LntAcpi{handler}"
            check(rows[ordinal - 1] == [str(ordinal), handler, "(forwarded", "to", f"ntoskrnl.{target})"],
                  f"{handler} forwarder or ordinal mismatch")
            check(re.search(rf"\b{target}$", kernel, re.M), f"missing kernel export {target}")
        print(f"{name}.sys forwards to {entry}, {len(handlers)} forwarded exports")

    # A weak inline definition links under Clang but conflicts with the
    # kernel export under MSVC. Undefined references are valid on other ports.
    objects = build / "ntos/CMakeFiles/ntoskrnl.dir/bus"
    for source in ("acpi", "bus", "eval", "pci"):
        obj = objects / f"{source}.c.obj"
        symbols = subprocess.check_output([objdump, "-t", obj], text=True)
        for line in symbols.splitlines():
            if re.search(r"\(sec\s+[1-9]\d*\)", line):
                check(not re.search(r"\s(?:\.weak\.)?KeGetCurrentThread(?:\.default\.\S+)?$", line),
                      f"{obj.name} defines the kernel export KeGetCurrentThread")

    inputs = subprocess.check_output([ninja, "-C", build, "-t", "inputs", "ntoskrnl", "acpi", "pci"],
                                     text=True).replace("\\", "/").splitlines()
    sources = [path for path in inputs if path.endswith(".c")]
    check(any(path.endswith("/ntos/bus/aml.c") for path in sources), "missing NTOS AML implementation")
    for path in sources:
        check("/acpica/" not in path, f"unexpected ACPICA input {path}")
        if re.search(r"/drivers/bus/(acpi|pci)/", path):
            check(path.endswith("/entry.c"), f"unexpected shim source {path}")
    print("NTOS AML linked, no legacy PCI, ACPI or ACPICA C input")


if __name__ == "__main__":
    verify(Path(sys.argv[1]), *sys.argv[2:])
