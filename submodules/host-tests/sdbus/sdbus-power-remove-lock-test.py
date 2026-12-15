# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The SD bus FDO holds its remove lock while it passes a power IRP down
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import subprocess
import tempfile


parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
power = (args.root / "drivers/bus/sd/power.c").read_text()
start = power.index("static NTSTATUS\nSdBusForwardFdoPowerIrp(")
routine = power[start:power.index("\n}\n", start) + 3]

fixture = r"""
#include <stdint.h>
#include <stdio.h>

#define _In_
#define _Inout_
typedef void VOID, *PVOID;
typedef int32_t NTSTATUS;
typedef struct { int Dummy; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { int Started, Skipped; } IRP, *PIRP;
typedef struct { int Held; } IO_REMOVE_LOCK;
typedef struct { PDEVICE_OBJECT LowerDevice; IO_REMOVE_LOCK RemoveLock; } FDO_EXTENSION, *PFDO_EXTENSION;
#define STATUS_PENDING ((NTSTATUS)0x103)

static int Checks, Failures;
static const char *Case;
#define CHECK(x) do { Checks++; if (!(x)) { \
    Failures++; fprintf(stderr, "%s: line %d: %s\n", Case, __LINE__, #x); \
} } while (0)

static PFDO_EXTENSION Fdo;
static int HeldWhilePassedDown, PassedDown;
static VOID PoStartNextPowerIrp(PIRP Irp) { Irp->Started++; }
static VOID IoSkipCurrentIrpStackLocation(PIRP Irp) { Irp->Skipped++; }
static VOID IoReleaseRemoveLock(IO_REMOVE_LOCK *Lock, PVOID Tag) { (void)Tag; Lock->Held--; }
static NTSTATUS PoCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    (void)Irp;
    PassedDown = Device == Fdo->LowerDevice;
    HeldWhilePassedDown = Fdo->RemoveLock.Held;
    return STATUS_PENDING;
}
""" + routine + r"""
int main(void)
{
    DEVICE_OBJECT Lower;
    FDO_EXTENSION Extension = { &Lower, { 1 } };
    IRP Irp = { 0, 0 };

    Case = "power IRP passed to the lower device";
    Fdo = &Extension;
    CHECK(SdBusForwardFdoPowerIrp(&Extension, &Irp) == STATUS_PENDING);
    CHECK(PassedDown && Irp.Started == 1 && Irp.Skipped == 1);
    CHECK(HeldWhilePassedDown == 1);
    CHECK(Extension.RemoveLock.Held == 0);

    printf("sdbus power remove lock: %d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
"""

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "test.c"
    program = Path(directory) / "test"
    source.write_text(fixture)
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wno-unused-function", "-o", str(program), str(source)], check=True)
    raise SystemExit(subprocess.run([str(program)]).returncode)
