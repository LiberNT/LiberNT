# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The display adapter FDO passes a failed device power-down down and reports the failure through PnP
# COPYRIGHT:   Copyright 2026 LiberNT
#
# Microsoft Learn, "IRP_MN_SET_POWER": function and filter drivers above the bus
# driver must not fail a request to set a device power state. A device that
# cannot be prepared for low power is left blocked and reported with
# PNP_DEVICE_FAILED in IRP_MN_QUERY_PNP_DEVICE_STATE after
# IoInvalidateDeviceState; the request still goes to the bus driver.

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
adapter = (args.root / "drivers/directx/dxgkrnl/adapter.c").read_text()
match = re.search(r"\nNTSTATUS\nNTAPI\nDxgkpMiniportPowerDispatch\(", adapter)
power = adapter[match.start() + 1:adapter.index("\n}\n", match.start()) + 3]
start = adapter.index("        case IRP_MN_QUERY_PNP_DEVICE_STATE:\n")
query = adapter[start:adapter.index("        case IRP_MN_STOP_DEVICE:\n", start)]

fixture = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define _In_
#define NTAPI
typedef void VOID, *PVOID;
typedef unsigned char UCHAR, BOOLEAN;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG, NTSTATUS;
typedef uintptr_t ULONG_PTR;
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3, PowerDeviceMaximum } DEVICE_POWER_STATE;
typedef enum { SystemPowerState, DevicePowerState } POWER_STATE_TYPE;
typedef enum { PowerActionNone } POWER_ACTION;
typedef enum { Executive } KWAIT_REASON;
typedef enum { DxgkAdapterStateStopped, DxgkAdapterStateStarted } DXGK_ADAPTER_STATE;
typedef struct { UCHAR MinorFunction; struct { struct { POWER_STATE_TYPE Type; union { DEVICE_POWER_STATE DeviceState; } State; POWER_ACTION ShutdownType; } Power; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; IO_STACK_LOCATION Stack; } IRP, *PIRP;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { int Dummy; } EX_RUNDOWN_REF, KEVENT;
typedef struct { BOOLEAN IsBasicDisplayFallback; } DXGKRNL_MINIPORT_CONTEXT;
typedef struct {
    ULONG Signature;
    DXGK_ADAPTER_STATE State;
    DEVICE_POWER_STATE DevicePowerState;
    PDEVICE_OBJECT LowerDeviceObject, PhysicalDeviceObject;
    DXGKRNL_MINIPORT_CONTEXT *MiniportContext;
    PVOID MiniportDeviceContext, VidSchContext;
    BOOLEAN MiniportDeviceStopped, IsBasicDisplayFallback;
    EX_RUNDOWN_REF RemoveRundownRef;
    KEVENT PresentQueueCallsDrainedEvent;
    volatile LONG RemoveRundownStarted, RundownStarted, KmdCallsBlocked, InterruptCallbacksBlocked, SubmitDmaStopping,
                  MiniportCallbacksValid, PresentQueueActiveCalls, MiniportStartFailed, PnpStartFailed, PowerUpFailed, DeviceFailed,
                  BasicDisplayUiSuppressed, PostDisplayTakeOverDeferred;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xC000000E)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define IRP_MN_SET_POWER 0x02
#define IRP_MN_QUERY_PNP_DEVICE_STATE 0x14
#define PNP_DEVICE_DONT_DISPLAY_IN_UI 0x00000002
#define PNP_DEVICE_FAILED 0x00000004
#define IO_NO_INCREMENT 0
#define KernelMode 0
#define DISPLAY_ADAPTER_HW_ID 0xFFFFFFFF
#define DXGK_CHILD_PDO_SIGNATURE 0x43786744UL
#define DXGKRNL_TRACE(...) ((void)0)
#define DXGKRNL_WARN(...) ((void)0)
#define DXGKRNL_ERR(...) ((void)0)
#define DXGKRNL_ADAPTER_FROM_DEVOBJ(d) ((PDXGKRNL_ADAPTER)(d)->DeviceExtension)
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define InterlockedCompareExchange(p, e, c) __sync_val_compare_and_swap((p), (c), (e))
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)

static int Checks, Failures;
static const char *Case;
#define CHECK(x) do { Checks++; if (!(x)) { \
    Failures++; fprintf(stderr, "%s: line %d: %s\n", Case, __LINE__, #x); \
} } while (0)

static PDEVICE_OBJECT GDxgControlDeviceObject;
static NTSTATUS LowerStatus, KmdStatus, SchedulerStatus, SuspendStatus, DmaIdleStatus, PrepareStatus;
static int Level3Held;
static int Completed, Forwarded, Invalidated;
static NTSTATUS CompletedStatus;
static ULONG_PTR ForwardedInformation;
static PDEVICE_OBJECT InvalidatedDevice;
static BOOLEAN DxgkIsDisplayBridgeDevice(PDEVICE_OBJECT D) { (void)D; return FALSE; }
static NTSTATUS DxgkpChildPowerDispatch(PDEVICE_OBJECT D, PIRP I) { (void)D; (void)I; return STATUS_SUCCESS; }
static BOOLEAN ExAcquireRundownProtection(EX_RUNDOWN_REF *R) { (void)R; return TRUE; }
static VOID ExReleaseRundownProtection(EX_RUNDOWN_REF *R) { (void)R; }
static VOID ObReferenceObject(PVOID O) { (void)O; }
static VOID ObDereferenceObject(PVOID O) { (void)O; }
static VOID DxgkAcquireLevel3Transition(PDXGKRNL_ADAPTER A) { (void)A; Level3Held++; }
static VOID DxgkReleaseLevel3Transition(PDXGKRNL_ADAPTER A) { (void)A; Level3Held--; }
static VOID DxgkPresentBeginStop(PDXGKRNL_ADAPTER A) { (void)A; }
static VOID DxgkPresentResume(PDXGKRNL_ADAPTER A) { (void)A; }
static VOID DxgkPresentCancelAllStopped(PDXGKRNL_ADAPTER A) { (void)A; }
static VOID DxgkpStopTdrWatchdog(PDXGKRNL_ADAPTER A) { (void)A; }
static VOID DxgkpStartTdrWatchdog(PDXGKRNL_ADAPTER A) { (void)A; }
static VOID DxgkWaitForSubmitDmaReservations(PDXGKRNL_ADAPTER A) { (void)A; }
static NTSTATUS KeWaitForSingleObject(PVOID O, int R, int M, BOOLEAN A, PVOID T) { (void)O; (void)R; (void)M; (void)A; (void)T; return STATUS_SUCCESS; }
static NTSTATUS VidSchSuspendScheduler(PDXGKRNL_ADAPTER A) { (void)A; return SuspendStatus; }
static NTSTATUS VidSchResumeScheduler(PDXGKRNL_ADAPTER A) { (void)A; return SchedulerStatus; }
static NTSTATUS DxgkpWaitForTrackedDmaIdle(PDXGKRNL_ADAPTER A, ULONG T) { (void)A; (void)T; return DmaIdleStatus; }
static VOID DxgkBeginKmdExclusive(PDXGKRNL_ADAPTER A) { (void)A; }
static VOID DxgkEndKmdExclusive(PDXGKRNL_ADAPTER A, BOOLEAN Unblock) { A->KmdCallsBlocked = !Unblock; }
static VOID DxgkVidMmQuiesceAdapter(PDXGKRNL_ADAPTER A) { (void)A; }
static VOID DxgkVidMmResumeAdapter(PDXGKRNL_ADAPTER A) { (void)A; }
static NTSTATUS DxgkVidMmPrepareForIdle(PDXGKRNL_ADAPTER A) { (void)A; return PrepareStatus; }
static VOID DxgkBlockInterruptCallbacks(PDXGKRNL_ADAPTER A) { A->InterruptCallbacksBlocked = 1; }
static VOID DxgkUnblockInterruptCallbacks(PDXGKRNL_ADAPTER A) { A->InterruptCallbacksBlocked = 0; }
static NTSTATUS DxgkpCallMiniportSetPowerState(PDXGKRNL_ADAPTER A, ULONG Id, DEVICE_POWER_STATE S, POWER_ACTION T) { (void)A; (void)Id; (void)S; (void)T; return KmdStatus; }
static NTSTATUS DxgkpForwardPowerIrpSynchronously(PDEVICE_OBJECT D, PIRP I) { (void)D; I->IoStatus.Status = LowerStatus; return LowerStatus; }
static VOID PoStartNextPowerIrp(PIRP I) { (void)I; }
static VOID IoSkipCurrentIrpStackLocation(PIRP I) { (void)I; }
static NTSTATUS PoCallDriver(PDEVICE_OBJECT D, PIRP I) { (void)D; (void)I; Forwarded++; return STATUS_SUCCESS; }
static VOID IoCompleteRequest(PIRP I, int B) { (void)B; Completed++; CompletedStatus = I->IoStatus.Status; }
static VOID IoInvalidateDeviceState(PDEVICE_OBJECT D) { Invalidated++; InvalidatedDevice = D; }
static VOID DxgkpCompleteDeferredTakeOver(PDXGKRNL_ADAPTER A) { (void)A; }
static NTSTATUS DxgkpForwardIrp(PDXGKRNL_ADAPTER A, PIRP I) { (void)A; Forwarded++; ForwardedInformation = I->IoStatus.Information; return STATUS_SUCCESS; }
""" + power + r"""
static NTSTATUS QueryPnpState(PDXGKRNL_ADAPTER Adapter, PIRP Irp)
{
    switch (IoGetCurrentIrpStackLocation(Irp)->MinorFunction)
    {
""" + query + r"""
    }
    return STATUS_NOT_SUPPORTED;
}

static DEVICE_OBJECT Pdo, Lower, Fdo;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_ADAPTER Adapter;

enum { FailNone, FailSuspend, FailDmaIdle, FailPrepare, FailGone, FailMiniport, FailBus };

static NTSTATUS PowerDown(int Failure)
{
    IRP Irp;
    memset(&Irp, 0, sizeof(Irp));
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp.Stack.MinorFunction = IRP_MN_SET_POWER;
    Irp.Stack.Parameters.Power.Type = DevicePowerState;
    Irp.Stack.Parameters.Power.State.DeviceState = PowerDeviceD3;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.DevicePowerState = PowerDeviceD0;
    Adapter.KmdCallsBlocked = 0;
    Adapter.InterruptCallbacksBlocked = 0;
    Adapter.SubmitDmaStopping = 0;
    Adapter.MiniportCallbacksValid = Failure == FailGone ? 0 : 1;
    Adapter.PowerUpFailed = Adapter.DeviceFailed = 0;
    SuspendStatus = Failure == FailSuspend ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    DmaIdleStatus = Failure == FailDmaIdle ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    PrepareStatus = Failure == FailPrepare ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    KmdStatus = Failure == FailMiniport ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    LowerStatus = Failure == FailBus ? STATUS_NO_SUCH_DEVICE : STATUS_SUCCESS;
    SchedulerStatus = STATUS_SUCCESS;
    Completed = Forwarded = Invalidated = 0;
    InvalidatedDevice = NULL;
    Level3Held = 0;
    return DxgkpMiniportPowerDispatch(&Fdo, &Irp);
}

static ULONG_PTR QueryState(void)
{
    IRP Irp;
    memset(&Irp, 0, sizeof(Irp));
    Irp.Stack.MinorFunction = IRP_MN_QUERY_PNP_DEVICE_STATE;
    Forwarded = 0;
    ForwardedInformation = 0;
    QueryPnpState(&Adapter, &Irp);
    return Forwarded == 1 ? ForwardedInformation : (ULONG_PTR)-1;
}

static void Failed(int Failure)
{
    PowerDown(Failure);
    CHECK(Forwarded == 1 && Completed == 0);
    CHECK(Invalidated == 1 && InvalidatedDevice == &Pdo && QueryState() == PNP_DEVICE_FAILED);
    CHECK(Adapter.KmdCallsBlocked == 1 && Adapter.InterruptCallbacksBlocked == 1 && Adapter.SubmitDmaStopping == 1 && Level3Held == 0);
}

int main(void)
{
    Fdo.DeviceExtension = &Adapter;
    Adapter.LowerDeviceObject = &Lower;
    Adapter.PhysicalDeviceObject = &Pdo;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Miniport;

    Case = "power-down that works";
    CHECK(PowerDown(FailNone) == STATUS_SUCCESS && Completed == 1 && CompletedStatus == STATUS_SUCCESS && Invalidated == 0 &&
          Adapter.DevicePowerState == PowerDeviceD3 && QueryState() == 0 && Level3Held == 0);

    Case = "power-down that the bus driver fails";
    CHECK(PowerDown(FailBus) == STATUS_NO_SUCH_DEVICE && Completed == 1 && CompletedStatus == STATUS_NO_SUCH_DEVICE && Invalidated == 0 &&
          Adapter.KmdCallsBlocked == 0 && Adapter.SubmitDmaStopping == 0 && Level3Held == 0);

    Case = "power-down whose scheduler cannot be suspended";
    Failed(FailSuspend);
    Case = "power-down whose DMA does not go idle";
    Failed(FailDmaIdle);
    Case = "power-down whose VidMm idle preparation fails";
    Failed(FailPrepare);
    Case = "power-down of an adapter whose miniport is going away";
    Failed(FailGone);
    Case = "power-down whose DxgkDdiSetPowerState fails";
    Failed(FailMiniport);

    printf("dxgkrnl power-down failure: %d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
"""

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "test.c"
    program = Path(directory) / "test"
    source.write_text(fixture)
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wno-unused-function", "-Wno-unused-label", "-Wno-unused-variable", "-o", str(program),
                    str(source)], check=True)
    raise SystemExit(subprocess.run([str(program)]).returncode)
