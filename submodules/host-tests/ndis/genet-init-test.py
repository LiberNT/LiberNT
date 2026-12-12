# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise GENET power and receive-queue allocation failure paths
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
registers = (directory / "registers.h").read_text()
functions = []
for name in (
    "GenetInterruptSetCommon", "GenetTxInterruptSet", "GenetRxInterruptSet",
    "GenetReturnRxBuffer", "GenetTxQueueSetNotificationEnabled",
    "GenetRxQueueSetNotificationEnabled", "GenetTxQueueCancel",
    "GenetTxQueueStop", "GenetRxQueueStop", "GenetInterruptDpc",
    "GenetRxQueueCleanup", "GenetD0Entry", "GenetCreateRxQueue",
):
    match = re.search(
        r"^static (?:void|NTSTATUS) " + name + r"\(.*?^\}", source, re.M | re.S,
    )
    if match is None:
        raise ValueError("Cannot locate " + name)
    functions.append(match.group())
definitions = []
for text, name in (
    (registers, "BG_NUM_BDS"), (source, "GENET_RX_BUFFER_SIZE"),
    *((registers, name) for name in (
        "BG_INTR_TXDMA_DONE", "BG_INTR_RXDMA_DONE", "BG_DEFAULT_RING",
        "BG_DMA_RING_BUF_EN_SHIFT", "BG_DMA_EN", "BG_UMAC_CMD_TX_EN",
    )),
):
    match = re.search(r"^#define " + name + r"[ \t]+[^\n]+", text, re.M)
    if match is None:
        raise ValueError("Cannot locate " + name)
    definitions.append(match.group())
match = re.search(r"^#define GENET_RING_DMA_EN [^\n]*\n[^\n]+", source, re.M)
if match is None:
    raise ValueError("Cannot locate GENET_RING_DMA_EN")
definitions.append(match.group())
with tempfile.TemporaryDirectory() as temporary:
    path = Path(temporary)
    (path / "genet-under-test.inc").write_text("\n".join(functions) + "\n")
    (path / "genet-constants.inc").write_text("\n".join(definitions) + "\n")
    match = re.search(
        r"^static void GenetSetOneMacAddressFilter\(.*?^\}", source, re.M | re.S,
    )
    if match is None:
        raise ValueError("Cannot locate GenetSetOneMacAddressFilter")
    (path / "genet-filter-under-test.inc").write_text(match.group() + "\n")
    binary = path / "genet-init-test"
    subprocess.run(
        [args.cc, "-std=c11", "-Wall", "-Wextra",
         "-fsanitize=undefined", "-fno-sanitize-recover=undefined",
         "-I", str(path), "-I", str(directory),
         str(Path(__file__).with_name("genet-init-test.c")), "-o", str(binary)],
        check=True,
    )
    scenarios = [("phy failure", -1, 0), ("phy success", -2, 0)]
    scenarios += [
        ("notification disable without a blocking flush", -3, 0),
        ("cancel with stalled hardware", -4, 0),
        ("transmit stop with a queued DPC", -5, 0),
        ("receive stop with a queued DPC", -6, 0),
        ("broadcast and high-bit MAC filters", -7, 0),
    ]
    scenarios += [("metadata allocation", index, 0) for index in (1, 2, 3)]
    buffers = int(re.search(r"\d+$", definitions[0]).group()) * 2 + 3
    scenarios += [("packet allocation", 0, index)
                  for index in (1, 2, buffers - 1, buffers)]
    scenarios += [("successful allocation and repeated cleanup", 0, 0)]
    failures = 0
    for name, metadata, packet in scenarios:
        result = subprocess.run([str(binary), str(metadata), str(packet)])
        if result.returncode:
            print(f"FAILED: {name} ({metadata}, {packet}), exit {result.returncode}")
            failures += 1
    if failures:
        raise SystemExit(f"{failures} GENET initialization scenarios failed")
print(f"{len(scenarios)} GENET initialization, MAC filter, cancellation and cleanup scenarios passed")
