# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise FastFAT geometry and flush decisions with controlled I/O results
# COPYRIGHT:   Copyright 2026 LiberNT contributors
from pathlib import Path
import re
import sys


def definition(source, name):
    match = re.search(r"^(?:NTSTATUS|VOID|BOOLEAN)\n(?:NTAPI\n)?" + name +
                      r"\s*\([^;{}]*?\)\s*(?:/\*.*?\*/\s*)?\{.*?^\}\n", source, re.M | re.S)
    if not match:
        raise ValueError(f"missing definition of {name}")
    return match.group()


def generate(driver, suite):
    def read(name):
        return (driver / name).read_text()
    if suite == "cache":
        return definition((driver.parents[2] / "ntos/cc/api/ccmap.c").read_text(), "CcIsThereDirtyData")
    if suite == "deferred":
        return definition(read("verfysup.c"), "FatDeferredCleanVolume")
    if suite == "flush":
        flush = read("flush.c")
        return definition(flush, "FatFlushCompletionRoutine") + definition(flush, "FatCommonFlushBuffers")
    return definition(read("fsctrl.c"), "FatFlushAndCleanVolume") + definition(read("pnp.c"), "FatPnpQueryRemove")


if __name__ == "__main__":
    driver, suite, output = sys.argv[1:]
    Path(output).write_text(generate(Path(driver), suite))
