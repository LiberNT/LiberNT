# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The SD port FDO does not fail a device power-up and reports a failed restore through PnP
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Microsoft Learn, "IRP_MN_SET_POWER": function and filter drivers above the bus
# driver must not fail a request to set a device power state. A device that
# cannot work after power-up is reported with PNP_DEVICE_FAILED in
# IRP_MN_QUERY_PNP_DEVICE_STATE after IoInvalidateDeviceState.

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def function(source: str, name: str) -> str:
    match = re.search(r"\nNTSTATUS\nNTAPI\n" + name + r"\(", source)
    return source[match.start() + 1:source.index("\n}\n", match.start()) + 3]


parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
sdport = (args.root / "drivers/storage/port/sdport/sdport.c").read_text()

fixture = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define _In_
#define NTAPI
typedef void VOID, *PVOID;
typedef unsigned char UCHAR, BOOLEAN;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef int32_t NTSTATUS;
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;
typedef enum { SystemPowerState, DevicePowerState } POWER_STATE_TYPE;
typedef struct { UCHAR MinorFunction; struct { struct { POWER_STATE_TYPE Type; union { DEVICE_POWER_STATE DeviceState; } State; } Power; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; IO_STACK_LOCATION Stack; } IRP, *PIRP;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { int Held; } IO_REMOVE_LOCK;
typedef enum { SdPortDeviceStateNotStarted, SdPortDeviceStateStarted, SdPortDeviceStateStopPending, SdPortDeviceStateStopped } SDPORT_DEVICE_STATE;
typedef struct { NTSTATUS (*SaveContext)(PVOID); NTSTATUS (*RestoreContext)(PVOID); } SDPORT_INITIALIZATION_DATA;
typedef struct { PDEVICE_OBJECT DeviceObject, PhysicalDeviceObject, LowerDevice; SDPORT_DEVICE_STATE DeviceState; IO_REMOVE_LOCK RemoveLock;
                 BOOLEAN PowerUpFailed; SDPORT_INITIALIZATION_DATA MiniportInitData; PVOID MiniportPrivateExtension; } SDPORT_FDO_EXTENSION, *PSDPORT_FDO_EXTENSION;
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xC000000E)
#define IRP_MN_START_DEVICE 0x00
#define IRP_MN_QUERY_REMOVE_DEVICE 0x01
#define IRP_MN_REMOVE_DEVICE 0x02
#define IRP_MN_CANCEL_REMOVE_DEVICE 0x03
#define IRP_MN_STOP_DEVICE 0x04
#define IRP_MN_QUERY_STOP_DEVICE 0x05
#define IRP_MN_CANCEL_STOP_DEVICE 0x06
#define IRP_MN_QUERY_PNP_DEVICE_STATE 0x14
#define IRP_MN_SURPRISE_REMOVAL 0x17
#define IRP_MN_SET_POWER 0x02
#define PNP_DEVICE_FAILED 0x00000004
#define IO_NO_INCREMENT 0
#define DPRINT1(...) ((void)0)
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoAcquireRemoveLock(l, t) ((l)->Held++, STATUS_SUCCESS)
#define IoReleaseRemoveLock(l, t) ((l)->Held--)

static int Checks, Failures;
static const char *Case;
#define CHECK(x) do { Checks++; if (!(x)) { \
    Failures++; fprintf(stderr, "%s: line %d: %s\n", Case, __LINE__, #x); \
} } while (0)

static NTSTATUS LowerStatus, RestoreStatus;
static int Completed, Forwarded, Restores, Invalidated;
static NTSTATUS CompletedStatus;
static ULONG_PTR ForwardedInformation;
static PDEVICE_OBJECT InvalidatedDevice;
static NTSTATUS SdPortForwardPowerIrpSynchronous(PSDPORT_FDO_EXTENSION Extension, PIRP Irp) { (void)Extension; Irp->IoStatus.Status = LowerStatus; return LowerStatus; }
static NTSTATUS RestoreContext(PVOID Context) { (void)Context; Restores++; return RestoreStatus; }
static VOID PoStartNextPowerIrp(PIRP Irp) { (void)Irp; }
static VOID IoCompleteRequest(PIRP Irp, int Boost) { (void)Boost; Completed++; CompletedStatus = Irp->IoStatus.Status; }
static VOID IoSkipCurrentIrpStackLocation(PIRP Irp) { (void)Irp; }
static NTSTATUS IoCallDriver(PDEVICE_OBJECT Device, PIRP Irp) { (void)Device; Forwarded++; ForwardedInformation = Irp->IoStatus.Information; return STATUS_SUCCESS; }
#define PoCallDriver IoCallDriver
static VOID IoInvalidateDeviceState(PDEVICE_OBJECT Device) { Invalidated++; InvalidatedDevice = Device; }
static NTSTATUS SdPortPnpStartDevice(PSDPORT_FDO_EXTENSION E, PIRP I) { (void)E; (void)I; return STATUS_SUCCESS; }
static NTSTATUS SdPortPnpQueryRemove(PSDPORT_FDO_EXTENSION E, PIRP I) { (void)E; (void)I; return STATUS_SUCCESS; }
static NTSTATUS SdPortPnpCancelRemove(PSDPORT_FDO_EXTENSION E, PIRP I) { (void)E; (void)I; return STATUS_SUCCESS; }
static NTSTATUS SdPortPnpSurpriseRemoval(PSDPORT_FDO_EXTENSION E, PIRP I) { (void)E; (void)I; return STATUS_SUCCESS; }
static NTSTATUS SdPortPnpRemoveDevice(PSDPORT_FDO_EXTENSION E, PIRP I) { (void)E; (void)I; return STATUS_SUCCESS; }
static VOID SdPortCleanupDevice(PSDPORT_FDO_EXTENSION E) { (void)E; }
""" + function(sdport, "SdPortDispatchPnp") + function(sdport, "SdPortDispatchPower") + r"""
static DEVICE_OBJECT Pdo, Lower, Fdo;
static SDPORT_FDO_EXTENSION Extension;

static NTSTATUS PowerUp(NTSTATUS Lower, NTSTATUS Restore)
{
    IRP Irp;
    memset(&Irp, 0, sizeof(Irp));
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp.Stack.MinorFunction = IRP_MN_SET_POWER;
    Irp.Stack.Parameters.Power.Type = DevicePowerState;
    Irp.Stack.Parameters.Power.State.DeviceState = PowerDeviceD0;
    LowerStatus = Lower;
    RestoreStatus = Restore;
    Completed = Forwarded = Restores = Invalidated = 0;
    InvalidatedDevice = NULL;
    return SdPortDispatchPower(&Fdo, &Irp);
}

static ULONG_PTR QueryState(void)
{
    IRP Irp;
    memset(&Irp, 0, sizeof(Irp));
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp.Stack.MinorFunction = IRP_MN_QUERY_PNP_DEVICE_STATE;
    Forwarded = 0;
    ForwardedInformation = 0;
    SdPortDispatchPnp(&Fdo, &Irp);
    return Forwarded == 1 ? ForwardedInformation : (ULONG_PTR)-1;
}

int main(void)
{
    Fdo.DeviceExtension = &Extension;
    Extension.DeviceObject = &Fdo;
    Extension.PhysicalDeviceObject = &Pdo;
    Extension.LowerDevice = &Lower;
    Extension.MiniportInitData.RestoreContext = RestoreContext;

    Case = "power-up whose context is restored";
    CHECK(PowerUp(STATUS_SUCCESS, STATUS_SUCCESS) == STATUS_SUCCESS && Completed == 1 && CompletedStatus == STATUS_SUCCESS && Invalidated == 0);
    CHECK(QueryState() == 0);

    Case = "power-up that the bus driver fails";
    CHECK(PowerUp(STATUS_NO_SUCH_DEVICE, STATUS_SUCCESS) == STATUS_NO_SUCH_DEVICE && Restores == 0 && CompletedStatus == STATUS_NO_SUCH_DEVICE);

    Case = "power-up whose context cannot be restored";
    CHECK(PowerUp(STATUS_SUCCESS, STATUS_UNSUCCESSFUL) == STATUS_SUCCESS);
    CHECK(Completed == 1 && CompletedStatus == STATUS_SUCCESS && Restores == 1);
    CHECK(Invalidated == 1 && InvalidatedDevice == &Pdo);
    CHECK(QueryState() == PNP_DEVICE_FAILED);
    CHECK(Extension.RemoveLock.Held == 0);

    printf("sdport d0 failure: %d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
"""

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "test.c"
    program = Path(directory) / "test"
    source.write_text(fixture)
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wno-unused-function", "-Wno-unused-value", "-o", str(program), str(source)],
                   check=True)
    raise SystemExit(subprocess.run([str(program)]).returncode)
