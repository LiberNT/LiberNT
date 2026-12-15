# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Check the AR928X and RT2800 USB receive filter, replay counters, key installation and transmit protection
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
parser.add_argument("--driver", choices=("ar928x", "rt2800usb"), default="ar928x")
args = parser.parse_args()

driver = args.root / "drivers/network/dd" / args.driver
rsna = args.root / "sdk/lib/drivers/rsna_supplicant"


def rename(text):
    text = re.sub(r"\bRt([A-Z])", r"Athn\1", text)
    text = re.sub(r"\bPRT_", "PATHN_", text)
    return re.sub(r"\bRT_", "ATHN_", text)


if args.driver == "ar928x":
    header = (driver / "ar928x.h").read_text()
    miniport = (driver / "ar928x.c").read_text()
    pci = (driver / "pci.c").read_text()
    receive_end = "static\nVOID\nNTAPI\nAthnMiniportSendNetBufferLists("
    transmit_names = ("AthnTxDescriptorAddress", "AthnSubmitTx", "AthnSendNetBuffer")
    defines = []
else:
    header = rename((driver / "rt2800usb.h").read_text())
    miniport = rename((driver / "usb.c").read_text())
    pci = miniport
    receive_end = "static\nNTSTATUS\nNTAPI\nAthnReceiveComplete("
    transmit_names = ("AthnSubmitTx", "AthnSendNetBuffer")
    defines = ["-DDRIVER_RT2800USB"]
    association = re.search(r"Adapter->SoftwareCrypto = ((?!FALSE;|TRUE;)[^;]+);", rename((driver / "mlme.c").read_text()))
    if not association:
        raise ValueError("Cannot locate the association crypto choice")
oid = rename((driver / "oid.c").read_text())


def block(source, first, last, what):
    start = source.find(first)
    end = source.find(last, start)
    if start < 0 or end < 0:
        raise ValueError("Cannot locate " + what)
    return source[start:end]


def function(source, name):
    match = re.search(r"^(?:static\n)?\w+\n" + name + r"\(.*?^\}\n", source, re.M | re.S)
    return match.group() if match else None


constants = "\n".join(
    line for line in header.splitlines()
    if re.match(r"#define (DOT11_|ATHN_)\w+\s+[\w']+\s*$", line)
)
fields = block(header, "    BOOLEAN PairwiseKeyInstalled;", "\n\n", "adapter key state")
for declaration in ("BOOLEAN ExcludeUnencrypted;", "ULONG PrivacyExemptionCount;"):
    if declaration.split()[1] not in fields:
        fields += "\n    " + declaration
crypto = block(miniport, "ULONG\nAthnFrameHeaderLength(", receive_end, "software CCMP")
keys = block(oid, "static\nULONG\nAthnCipherFromAlgorithm(",
             "static\nVOID\nAthnQueueCommand(", "key installation")
transmit = "".join(
    function(pci, name) or ""
    for name in transmit_names
)
if "AthnSubmitTx" not in transmit:
    raise ValueError("Cannot locate AthnSubmitTx")

fallbacks = []
for name in ("AthnSetExcludeUnencrypted", "AthnSetPrivacyExemptionList"):
    if name + "(" not in keys:
        fallbacks.append(
            "static NDIS_STATUS " + name + "(PATHN_ADAPTER Adapter, PVOID Buffer, ULONG Length)\n"
            "{ (void)Adapter; (void)Buffer; (void)Length; return NDIS_STATUS_NOT_SUPPORTED; }\n"
        )

fixture = Path(__file__).with_name("ar928x-crypto-test.c").read_text()
prelude, tests = fixture.split("#define PRODUCTION_UNDER_TEST 1")

with tempfile.TemporaryDirectory() as temporary:
    path = Path(temporary)
    test = path / "test.c"
    prelude = prelude.replace("    ADAPTER_KEY_STATE\n", fields + "\n")
    if args.driver == "rt2800usb":
        prelude = prelude.replace("LINK_STATE_TYPE\n", block(header, "typedef enum _RT_LINK_STATE", "\n\n", "link state") + "\n")
    else:
        prelude = prelude.replace("LINK_STATE_TYPE\n", "")
    choice = ""
    if args.driver == "rt2800usb":
        choice = ("static BOOLEAN AthnAssociationSoftwareCrypto(PATHN_ADAPTER Adapter)\n{\n    return "
                  + association.group(1) + ";\n}\n")
    test.write_text(
        constants + "\n" + prelude + "\n" + choice
        + crypto + "\n" + keys + "\n" + "".join(fallbacks) + "\n" + transmit + "\n" + tests
    )
    binary = path / "test"
    subprocess.run(
        [args.cc, "-std=gnu11", "-D_RSNA_HOST_TEST", *defines, "-Wno-multichar", "-Wno-unused-function",
         "-I", str(rsna), str(test),
         str(rsna / "rsna_ccmp.c"), str(rsna / "rsna_aes.c"), str(rsna / "rsna_cmac.c"),
         "-o", str(binary)], check=True,
    )
    subprocess.run([str(binary)], check=True)
print(args.driver + " receive filter, replay, key and transmit checks passed")
