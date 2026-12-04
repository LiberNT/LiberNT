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


def macro(source, name):
    return re.search(r"^#define " + name + r"\(.*?(?<!\\)$", source, re.M | re.S)[0]


def assignment(source, field):
    return re.search(r"^\s*" + re.escape(field) + r"\s*=.*?;", source, re.M | re.S)[0]


def generate(driver, suite):
    def read(name):
        return (driver / name).read_text()
    if suite == "cache":
        return definition((driver.parents[2] / "ntos/cc/api/ccmap.c").read_text(), "CcIsThereDirtyData")
    if suite == "deferred":
        return definition(read("verfysup.c"), "FatDeferredCleanVolume")
    if suite == "geometry":
        header = read("fat.h")
        macros = ["IsBpbFat32", "FatNumberOfClusters", "FatIndexBitSize"]
        setup = read("allocsup.c").split("\nFatSetupAllocationSupport (", 1)[1]
        geometry = re.search(r"^    (?:ULONG|ULONGLONG) ClustersDescribableByFat;", setup, re.M)[0]
        geometry += assignment(setup, "Vcb->AllocationSupport.NumberOfClusters")
        geometry += assignment(setup, "Vcb->AllocationSupport.FatIndexBitSize")
        geometry += assignment(setup, "ClustersDescribableByFat")
        geometry += re.search(r"    if \(Vcb->AllocationSupport.NumberOfClusters > ClustersDescribableByFat\).*?\n    \}", setup, re.S)[0]
        parts = [macro(header, name) for name in macros]
        parts += ["static ULONG clusters(PVCB Vcb) {", geometry,
                  "return Vcb->AllocationSupport.NumberOfClusters; }"]
        for operation in ("read", "write"):
            parts += [f"static LBO {operation}_size(PVCB Vcb) {{ LBO VolumeSize;",
                      assignment(read(operation + ".c"), "VolumeSize"), "return VolumeSize; }"]
        write = read("write.c")
        condition = re.search(r"if \((WriteToEof \|\| StartingLbo >= VolumeSize)\) \{\s*FatCompleteRequest\( IrpContext, Irp, STATUS_SUCCESS \);", write)[1]
        parts += ["static int completes_without_write(PVCB Vcb, LBO StartingLbo) {",
                  "int WriteToEof = 0; LBO VolumeSize = write_size(Vcb);",
                  "return " + condition + "; }"]
        return "\n".join(parts)
    if suite == "flush":
        flush = read("flush.c")
        return definition(flush, "FatFlushCompletionRoutine") + definition(flush, "FatCommonFlushBuffers")
    return definition(read("fsctrl.c"), "FatFlushAndCleanVolume") + definition(read("pnp.c"), "FatPnpQueryRemove")


if __name__ == "__main__":
    driver, suite, output = sys.argv[1:]
    Path(output).write_text(generate(Path(driver), suite))
