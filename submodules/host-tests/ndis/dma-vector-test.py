# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise the ARM DMA vector callbacks and allocation rollback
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
source = (args.root / "ntos/hal/armcommon/halarm64.c").read_text()
names = (
    "HalpArm64AllocateCommonBufferVector",
    "HalpArm64GetCommonBufferFromVectorByIndex",
    "HalpArm64FreeCommonBufferFromVector",
    "HalpArm64FreeCommonBufferVector",
)
match = re.search(
    r"HalpArm64InitializeDmaOperations\(VOID\)\n\{.*?^\}", source, re.M | re.S,
)
if match is None:
    raise ValueError("Cannot locate DMA operation initialization")
initialization = "static void " + match.group()
assignments = re.findall(r"HalpArm64DmaOperations\.(\w+) = (\w+);", initialization)
fields = dict(assignments)
for name in names:
    fields[name.removeprefix("HalpArm64")] = name
definitions = [
    "#define " + value + " Stub"
    for _, value in assignments if value not in names
]
definitions += ["typedef struct {"]
definitions += ["    unsigned Size;"]
for field in fields:
    definitions.append("    void (*" + field + ")(void);")
definitions += [
    "    void (*CreateCommonBufferFromMdl)(void);",
    "} DMA_OPERATIONS;",
    "static DMA_OPERATIONS HalpArm64DmaOperations;",
    "static long HalpArm64DmaOperationsState;",
]
functions = []
for name in names:
    match = re.search(
        r"^static (?:NTSTATUS|VOID) NTAPI\n" + name + r"\(.*?^\}",
        source, re.M | re.S,
    )
    if match is not None:
        functions.append((match.start(), match.group()))
vector = re.search(
    r"^typedef struct _HAL_ARM64_COMMON_BUFFER_VECTOR\n.*?PHAL_ARM64_COMMON_BUFFER_VECTOR;",
    source, re.M | re.S,
)
memory = re.search(
    r"^static PVOID\nHalpArm64AllocateDmaMemory\(.*?^\}", source, re.M | re.S,
)
if memory is None:
    raise ValueError("Cannot locate DMA address-window allocator")
with tempfile.TemporaryDirectory() as temporary:
    path = Path(temporary)
    test = path / "test.c"
    fixture = Path(__file__).with_name("dma-vector-test.c").read_text()
    test.write_text(
        fixture.split("#define PRODUCTION_UNDER_TEST 1")[0]
        + memory.group() + "\n"
        + (vector.group() if vector else "")
        + "\n" + "\n".join(text for _, text in sorted(functions))
        + "\n" + "\n".join(definitions)
        + "\n" + initialization
        + "\n" + fixture.split("#define PRODUCTION_UNDER_TEST 1")[1]
    )
    binary = path / "test"
    subprocess.run(
        [args.cc, "-std=c11", "-Wno-incompatible-pointer-types", str(test),
         "-o", str(binary)], check=True,
    )
    subprocess.run([str(binary)], check=True)
print("DMA vector initialization, ownership, bounds and rollback checks passed")
