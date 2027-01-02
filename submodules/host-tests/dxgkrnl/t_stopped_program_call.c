/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program stopped in the middle of a display driver call never blocks the monitors' power-down
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "adapter_power.h"

#define CHILD_UID 7
#define PATIENCE 8

static PCSTR Case;
static LONG RegionDepth, ProgramDepth;
static BOOLEAN InMonitorPower, ProgramStopped, ProgramInCall, GaveUp;
static VOID (*FinishCall)(VOID);
static ULONG Delays, MonitorCalls;
static DEVICE_OBJECT ChildPdo;
static DXGK_CHILD_PDO_EXTENSION Child;

VOID NTAPI KeEnterCriticalRegion(VOID) { RegionDepth++; }

VOID NTAPI KeLeaveCriticalRegion(VOID)
{
    HOST_CHECK_MSG(RegionDepth > 0, "%s: a critical region is left that was not entered", Case);
    RegionDepth--;
}

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return RegionDepth != 0 || KeGetCurrentIrql() >= APC_LEVEL; }

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT DeviceObject, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(DeviceObject == &ChildPdo && Type == DevicePowerState);
    return State;
}

/* A kernel mutex keeps normal kernel APCs off its owner */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    PKMUTEX Mutex = Object;

    HOST_CHECK_MSG(Mutex->Header.Type == MutantObject, "%s: a wait on %p, which is no mutex", Case, Object);
    HOST_CHECK_MSG(Object == &Adapter->KmdExclusiveMutex || Mutex->Header.SignalState > 0, "%s: a wait on a mutex the program holds", Case);
    if (Mutex->Header.SignalState-- == 1)
        KeEnterCriticalRegion();
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK_MSG(Mutex->Header.SignalState < 1, "%s: a free mutex is released", Case);
    if (++Mutex->Header.SignalState == 1)
        KeLeaveCriticalRegion();
    return 0;
}

/* A suspension takes a thread at once, or when its critical region ends */
static VOID StopProgram(VOID)
{
    ProgramStopped = RegionDepth == 0;
    ProgramDepth = RegionDepth;
    RegionDepth = 0;
}

static VOID RunProgram(VOID)
{
    LONG PowerDepth = RegionDepth;

    RegionDepth = ProgramDepth;
    ProgramInCall = FALSE;
    FinishCall();
    HOST_CHECK_MSG(RegionDepth == 0, "%s: the program ends its call in %d critical regions", Case, (int)RegionDepth);
    RegionDepth = PowerDepth;
}

/* Each wait of the monitor power-down gives the program the processor, unless it is stopped */
NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(InMonitorPower);
    Delays++;
    if (ProgramInCall && (!ProgramStopped || Delays >= PATIENCE))
    {
        GaveUp = ProgramStopped;
        RunProgram();
    }
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY SetMonitorPower(const HANDLE Context, ULONG DeviceUid, DEVICE_POWER_STATE State, POWER_ACTION Action)
{
    HOST_CHECK_MSG(DeviceUid == CHILD_UID && State == PowerDeviceD3, "%s: monitor %u to D%d", Case, (unsigned)DeviceUid,
                   State - PowerDeviceD0);
    HOST_CHECK_MSG(!ProgramInCall, "%s: the monitor goes off during a driver call", Case);
    MonitorCalls++;
    return STATUS_SUCCESS;
}

static VOID MonitorOff(VOID)
{
    InMonitorPower = TRUE;
    DxgkpChildApplyDevicePower(&ChildPdo, &Child, PowerDeviceD3, PowerActionShutdownReset);
    InMonitorPower = FALSE;
}

static VOID Begin(PCSTR Name)
{
    Case = Name;
    Start();
    Miniport.InitData.s.DxgkDdiSetPowerState = SetMonitorPower;
    Adapter->MiniportCallbacksValid = 1;
    Adapter->MiniportDeviceContext = &Miniport;
    memset(&Child, 0, sizeof(Child));
    Child.ParentAdapter = Adapter;
    Child.Descriptor.ChildUid = CHILD_UID;
    Child.DevicePowerState = PowerDeviceD0;
    RegionDepth = ProgramDepth = 0;
    Delays = MonitorCalls = 0;
    ProgramStopped = ProgramInCall = GaveUp = FALSE;
}

static VOID CheckMonitorOff(ULONG ExpectedDelays)
{
    MonitorOff();
    HOST_CHECK_MSG(!GaveUp, "%s: the monitor waits for a program that never runs again", Case);
    HOST_CHECK_MSG(Delays == ExpectedDelays, "%s: %u waits", Case, (unsigned)Delays);
    HOST_CHECK_MSG(MonitorCalls == 1 && Child.DevicePowerState == PowerDeviceD3, "%s: the monitor stays on", Case);
    HOST_CHECK_MSG(Adapter->KmdActiveCalls == 0, "%s: %d driver calls left", Case, (int)Adapter->KmdActiveCalls);
    HOST_CHECK_MSG(Open() && !Adapter->KmdMonitorPowerWindow, "%s: the adapter stays closed", Case);
    HOST_CHECK_MSG(RegionDepth == 0, "%s: %d critical regions left", Case, (int)RegionDepth);
}

static VOID FinishKmdCall(VOID) { DxgkReleaseKmdCall(Adapter); }
static VOID FinishMiniportCallback(VOID) { DxgkReleaseMiniportCallback(Adapter); }

static VOID TestStopped(PCSTR Name, BOOLEAN (*Acquire)(PDXGKRNL_ADAPTER), VOID (*Finish)(VOID))
{
    Begin(Name);
    HOST_CHECK(Acquire(Adapter));
    ProgramInCall = TRUE;
    FinishCall = Finish;
    StopProgram();
    CheckMonitorOff(1);
}

static VOID TestRefused(PCSTR Name, BOOLEAN (*Acquire)(PDXGKRNL_ADAPTER))
{
    Begin(Name);
    Adapter->KmdCallsBlocked = 1;
    HOST_CHECK_MSG(!Acquire(Adapter), "%s: a closed adapter takes a call", Case);
    HOST_CHECK_MSG(RegionDepth == 0, "%s: a refused call leaves %d critical regions", Case, (int)RegionDepth);
    HOST_CHECK_MSG(Adapter->KmdActiveCalls == 0, "%s: a refused call counts", Case);
    Adapter->KmdCallsBlocked = 0;
    HOST_CHECK(!Acquire(NULL) && RegionDepth == 0);
}

/* A reserved call is counted here and finished by a worker, which takes it over with its own critical region */
static VOID TestHandedOver(PCSTR Name, BOOLEAN CallbacksValid)
{
    Begin(Name);
    HOST_CHECK(DxgkReserveKmdCall(Adapter) && Adapter->KmdActiveCalls == 1);
    HOST_CHECK_MSG(RegionDepth == 0, "%s: the reservation keeps %d critical regions", Case, (int)RegionDepth);
    Adapter->MiniportCallbacksValid = CallbacksValid;
    HOST_CHECK(DxgkAcquireMiniportCallbackFromReservedKmdCall(Adapter) == CallbacksValid);
    if (CallbacksValid)
    {
        HOST_CHECK_MSG(RegionDepth == 2, "%s: the worker is in %d critical regions", Case, (int)RegionDepth);
        DxgkReleaseMiniportCallback(Adapter);
    }
    Adapter->MiniportCallbacksValid = 1;
    CheckMonitorOff(0);

    HOST_CHECK(DxgkReserveKmdCall(Adapter));
    DxgkReleaseReservedKmdCall(Adapter);
    HOST_CHECK(Adapter->KmdActiveCalls == 0 && RegionDepth == 0);
}

/* A DPC takes calls too, on whatever thread it interrupted */
static VOID TestAtDispatch(PCSTR Name, BOOLEAN (*Acquire)(PDXGKRNL_ADAPTER))
{
    KIRQL OldIrql;

    Begin(Name);
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    HOST_CHECK(Acquire(Adapter));
    HOST_CHECK_MSG(RegionDepth == 0, "%s: a critical region is entered at DISPATCH_LEVEL", Case);
    DxgkReleaseKmdCall(Adapter);
    KeLowerIrql(OldIrql);
    HOST_CHECK(Adapter->KmdActiveCalls == 0 && RegionDepth == 0);
}

int main(void)
{
    PsInitialSystemProcess = PsGetCurrentProcess();

    Begin("no program calls the driver");
    CheckMonitorOff(0);

    TestStopped("a program stopped in a driver call", DxgkAcquireKmdCall, FinishKmdCall);
    TestStopped("a program stopped while it submits work", DxgkAcquireKmdCallForDispatch, FinishKmdCall);
    TestStopped("a program stopped in a teardown call", DxgkAcquireMiniportCallback, FinishMiniportCallback);

    TestRefused("driver call on a closed adapter", DxgkAcquireKmdCall);
    TestRefused("work submission on a closed adapter", DxgkAcquireKmdCallForDispatch);
    TestRefused("teardown call on a closed adapter", DxgkAcquireMiniportCallback);

    TestHandedOver("work handed to a worker", TRUE);
    TestHandedOver("work handed to a worker that finds the driver gone", FALSE);

    TestAtDispatch("driver call in a DPC", DxgkAcquireKmdCall);
    TestAtDispatch("work submission in a DPC", DxgkAcquireKmdCallForDispatch);
    return HOST_CHECK_DONE();
}
