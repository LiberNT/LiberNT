/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests what D3DKMTMarkDeviceAsError does to a device and its monitored fences
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static PFND3DKMT_MARKDEVICEASERROR MarkDeviceAsError;
static PFND3DKMT_GETDEVICESTATE GetDeviceState;

static D3DKMT_HANDLE OpenDisplay(void)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {0};

    lstrcpyW(Open.DeviceName, L"\\\\.\\DISPLAY1");
    return NT_SUCCESS(D3DKMTOpenAdapterFromGdiDisplayName(&Open)) ? Open.hAdapter : 0;
}

static D3DKMT_HANDLE CreateDevice(D3DKMT_HANDLE Adapter)
{
    D3DKMT_CREATEDEVICE Create = {0};

    Create.hAdapter = Adapter;
    return NT_SUCCESS(D3DKMTCreateDevice(&Create)) ? Create.hDevice : 0;
}

static void DestroyDevice(D3DKMT_HANDLE Device)
{
    D3DKMT_DESTROYDEVICE Destroy = { Device };
    const NTSTATUS Status = D3DKMTDestroyDevice(&Destroy);

    ok(Status == STATUS_SUCCESS, "D3DKMTDestroyDevice: %#lx\n", Status);
}

static NTSTATUS Mark(D3DKMT_HANDLE Device, ULONG Reason)
{
    D3DKMT_MARKDEVICEASERROR Error;

    Error.hDevice = Device;
    Error.Reason = (D3DKMT_DEVICE_ERROR_REASON)Reason;
    return MarkDeviceAsError(&Error);
}

static ULONG ExecutionState(D3DKMT_HANDLE Device)
{
    D3DKMT_GETDEVICESTATE State = {0};
    NTSTATUS Status;

    State.hDevice = Device;
    State.StateType = D3DKMT_DEVICESTATE_EXECUTION;
    Status = GetDeviceState(&State);
    ok(Status == STATUS_SUCCESS, "D3DKMTGetDeviceState: %#lx\n", Status);
    return State.ExecutionState;
}

static NTSTATUS CreateFence(D3DKMT_HANDLE Device, D3DKMT_CREATESYNCHRONIZATIONOBJECT2 *Create)
{
    memset(Create, 0, sizeof(*Create));
    Create->hDevice = Device;
    Create->Info.Type = D3DDDI_MONITORED_FENCE;
    Create->Info.MonitoredFence.InitialFenceValue = 5;
    return D3DKMTCreateSynchronizationObject2(Create);
}

static void DestroyFence(D3DKMT_HANDLE Fence)
{
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT Destroy = { Fence };

    ok(D3DKMTDestroySynchronizationObject(&Destroy) == STATUS_SUCCESS, "destroying the fence failed\n");
}

static NTSTATUS WaitFence(D3DKMT_HANDLE Device, D3DKMT_HANDLE Fence, UINT64 Value, HANDLE Event)
{
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU Wait = {0};

    Wait.hDevice = Device;
    Wait.ObjectCount = 1;
    Wait.ObjectHandleArray = &Fence;
    Wait.FenceValueArray = &Value;
    Wait.hAsyncEvent = Event;
    return D3DKMTWaitForSynchronizationObjectFromCpu(&Wait);
}

static NTSTATUS SignalFence(D3DKMT_HANDLE Device, D3DKMT_HANDLE Fence, UINT64 Value, BOOL Rewind)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU Signal = {0};

    Signal.hDevice = Device;
    Signal.ObjectCount = 1;
    Signal.ObjectHandleArray = &Fence;
    Signal.FenceValueArray = &Value;
    Signal.Flags.AllowFenceRewind = Rewind != FALSE;
    return D3DKMTSignalSynchronizationObjectFromCpu(&Signal);
}

typedef struct _MARK_FIXTURE
{
    D3DKMT_HANDLE Device;
    D3DKMT_HANDLE Other;
    D3DKMT_HANDLE OtherContext;
    D3DKMT_HANDLE Fence;
    D3DKMT_HANDLE OtherFence;
    volatile const UINT64 *Value;
    volatile const UINT64 *OtherValue;
    HANDLE Event;
} MARK_FIXTURE;

static BOOL SetUp(D3DKMT_HANDLE Adapter, MARK_FIXTURE *Fixture)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create;
    NTSTATUS Status;

    memset(Fixture, 0, sizeof(*Fixture));
    Fixture->Device = CreateDevice(Adapter);
    Fixture->Other = CreateDevice(Adapter);
    Fixture->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Fixture->Device && Fixture->Other, "D3DKMTCreateDevice failed\n");
    ok(Fixture->Event != NULL, "CreateEventW failed %lu\n", GetLastError());
    if (!Fixture->Device || !Fixture->Other || !Fixture->Event)
        return FALSE;
    Status = CreateFence(Fixture->Device, &Create);
    ok(Status == STATUS_SUCCESS, "fence: %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Fixture->Fence = Create.hSyncObject;
    Fixture->Value = Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    Status = CreateFence(Fixture->Other, &Create);
    ok(Status == STATUS_SUCCESS, "fence of the other device: %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Fixture->OtherFence = Create.hSyncObject;
    Fixture->OtherValue = Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    ok(Fixture->Value && Fixture->OtherValue, "a fence is not mapped\n");
    return Fixture->Value && Fixture->OtherValue;
}

static void TearDown(const MARK_FIXTURE *Fixture)
{
    if (Fixture->OtherContext)
    {
        D3DKMT_DESTROYCONTEXT Destroy = { Fixture->OtherContext };

        ok(D3DKMTDestroyContext(&Destroy) == STATUS_SUCCESS, "destroying the context failed\n");
    }
    if (Fixture->Fence)
        DestroyFence(Fixture->Fence);
    if (Fixture->OtherFence)
        DestroyFence(Fixture->OtherFence);
    if (Fixture->Device)
        DestroyDevice(Fixture->Device);
    if (Fixture->Other)
        DestroyDevice(Fixture->Other);
    if (Fixture->Event)
        CloseHandle(Fixture->Event);
}

static BOOL Ended(HANDLE Event)
{
    return WaitForSingleObject(Event, 0) == WAIT_OBJECT_0;
}

/* The fences of a failed device go on working: only those it had are moved to the maximum value */
static void CheckLateFence(const MARK_FIXTURE *Fixture, ULONG Reason)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create;
    volatile const UINT64 *Value;
    NTSTATUS Status;

    Status = SignalFence(Fixture->Device, Fixture->Fence, 9, FALSE);
    ok(Status == STATUS_SUCCESS, "%#lx: signal of a fence of the marked device: %#lx\n", Reason, Status);
    ok(*Fixture->Value == ~0ull, "%#lx: the signalled fence has %#I64x\n", Reason, *Fixture->Value);
    Status = SignalFence(Fixture->Device, Fixture->Fence, 3, FALSE);
    ok(Status == STATUS_SUCCESS, "%#lx: signal of a fence of the marked device below its last value: %#lx\n", Reason, Status);
    ok(*Fixture->Value == ~0ull, "%#lx: the fence signalled below its last value has %#I64x\n", Reason, *Fixture->Value);
    Status = SignalFence(Fixture->Device, Fixture->Fence, 9, TRUE);
    ok(Status == STATUS_SUCCESS, "%#lx: rewinding a fence of the marked device: %#lx\n", Reason, Status);
    ok(*Fixture->Value == ~0ull, "%#lx: the rewound fence has %#I64x\n", Reason, *Fixture->Value);
    Status = SignalFence(Fixture->Other, Fixture->OtherFence, ~0ull, FALSE);
    ok(Status == STATUS_SUCCESS, "%#lx: signal of the maximum value: %#lx\n", Reason, Status);
    Status = SignalFence(Fixture->Other, Fixture->OtherFence, 9, FALSE);
    ok(Status == STATUS_INVALID_PARAMETER, "%#lx: signal after the maximum value: %#lx\n", Reason, Status);
    ok(*Fixture->OtherValue == ~0ull, "%#lx: the fence signalled after its maximum value has %#I64x\n", Reason, *Fixture->OtherValue);
    Status = CreateFence(Fixture->Device, &Create);
    ok(Status == STATUS_SUCCESS, "%#lx: a fence on the marked device: %#lx\n", Reason, Status);
    if (!NT_SUCCESS(Status))
        return;
    Value = Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    ok(*Value == 5, "%#lx: a late fence has %#I64x\n", Reason, *Value);
    ResetEvent(Fixture->Event);
    Status = WaitFence(Fixture->Device, Create.hSyncObject, 5, Fixture->Event);
    ok(Status == STATUS_SUCCESS, "%#lx: a reached wait of a late fence: %#lx\n", Reason, Status);
    ok(Ended(Fixture->Event), "%#lx: a reached wait of a late fence did not end\n", Reason);
    ResetEvent(Fixture->Event);
    Status = WaitFence(Fixture->Device, Create.hSyncObject, 9, Fixture->Event);
    ok(Status == STATUS_SUCCESS, "%#lx: wait of a late fence: %#lx\n", Reason, Status);
    ok(!Ended(Fixture->Event), "%#lx: the wait of a late fence ended early\n", Reason);
    Status = SignalFence(Fixture->Device, Create.hSyncObject, 9, FALSE);
    ok(Status == STATUS_SUCCESS, "%#lx: signal of a late fence: %#lx\n", Reason, Status);
    ok(*Value == 9, "%#lx: a late fence has %#I64x after its signal\n", Reason, *Value);
    ok(Ended(Fixture->Event), "%#lx: the signal did not end the wait of a late fence\n", Reason);
    Status = SignalFence(Fixture->Device, Create.hSyncObject, 7, FALSE);
    ok(Status == STATUS_INVALID_PARAMETER, "%#lx: signal of a late fence backwards: %#lx\n", Reason, Status);
    ok(*Value == 9, "%#lx: a late fence has %#I64x after a signal backwards\n", Reason, *Value);
    Status = SignalFence(Fixture->Device, Create.hSyncObject, 7, TRUE);
    ok(Status == STATUS_SUCCESS, "%#lx: rewinding a late fence: %#lx\n", Reason, Status);
    ok(*Value == 7, "%#lx: the rewound late fence has %#I64x\n", Reason, *Value);
    DestroyFence(Create.hSyncObject);
}

/* A fence may opt out of the maximum value */
static void CheckKeptFence(D3DKMT_HANDLE Adapter, ULONG Reason)
{
    const D3DKMT_HANDLE Device = CreateDevice(Adapter);
    const HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create = {0};
    volatile const UINT64 *Value;
    NTSTATUS Status;

    ok(Device && Event, "no device or event\n");
    Create.hDevice = Device;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Create.Info.Flags.NoSignalMaxValueOnTdr = 1;
    Create.Info.MonitoredFence.InitialFenceValue = 5;
    Status = D3DKMTCreateSynchronizationObject2(&Create);
    ok(Status == STATUS_SUCCESS, "%#lx: a fence that keeps its value: %#lx\n", Reason, Status);
    if (NT_SUCCESS(Status))
    {
        Value = Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
        Status = WaitFence(Device, Create.hSyncObject, 9, Event);
        ok(Status == STATUS_SUCCESS, "%#lx: wait: %#lx\n", Reason, Status);
        Status = Mark(Device, Reason);
        ok(Status == STATUS_SUCCESS, "%#lx: mark: %#lx\n", Reason, Status);
        ok(*Value == 5, "%#lx: the kept fence has %#I64x\n", Reason, *Value);
        ok(!Ended(Event), "%#lx: the failure ended the wait of a kept fence\n", Reason);
        Status = SignalFence(Device, Create.hSyncObject, 9, FALSE);
        ok(Status == STATUS_SUCCESS, "%#lx: signal of a kept fence: %#lx\n", Reason, Status);
        ok(*Value == 9, "%#lx: the kept fence has %#I64x after its signal\n", Reason, *Value);
        ok(Ended(Event), "%#lx: the signal did not end the wait of a kept fence\n", Reason);
        DestroyFence(Create.hSyncObject);
    }
    DestroyDevice(Device);
    CloseHandle(Event);
}

static void CheckReason(MARK_FIXTURE *Fixture, ULONG Reason, ULONG Expected)
{
    D3DKMT_CREATECONTEXT Context = {0};
    NTSTATUS Status;
    ULONG State;

    State = ExecutionState(Fixture->Device);
    ok(State == D3DKMT_DEVICEEXECUTION_ACTIVE, "a new device is not active\n");
    Status = WaitFence(Fixture->Device, Fixture->Fence, 9, Fixture->Event);
    ok(Status == STATUS_SUCCESS, "wait: %#lx\n", Status);
    ok(WaitForSingleObject(Fixture->Event, 0) == WAIT_TIMEOUT, "the wait ended early\n");

    Status = Mark(Fixture->Device, Reason);
    ok(Status == STATUS_SUCCESS, "%#lx: mark: %#lx\n", Reason, Status);
    State = ExecutionState(Fixture->Device);
    ok(State == Expected, "%#lx: state %lu, expected %lu\n", Reason, State, Expected);
    ok(*Fixture->Value == ~0ull, "%#lx: the fence has %#I64x\n", Reason, *Fixture->Value);
    ok(WaitForSingleObject(Fixture->Event, 0) == WAIT_OBJECT_0, "%#lx: the pending wait was not released\n", Reason);
    State = ExecutionState(Fixture->Other);
    ok(State == D3DKMT_DEVICEEXECUTION_ACTIVE, "%#lx: the other device is in state %lu\n", Reason, State);
    ok(*Fixture->OtherValue == 5, "%#lx: the fence of the other device changed\n", Reason);

    Status = Mark(Fixture->Device, Reason ^ 6);
    ok(Status == STATUS_SUCCESS, "%#lx: second mark: %#lx\n", Reason, Status);
    State = ExecutionState(Fixture->Device);
    ok(State == Expected, "%#lx: state %lu after a second mark\n", Reason, State);
    ResetEvent(Fixture->Event);
    Status = WaitFence(Fixture->Device, Fixture->Fence, 9, Fixture->Event);
    ok(Status == STATUS_SUCCESS, "%#lx: later wait: %#lx\n", Reason, Status);
    ok(WaitForSingleObject(Fixture->Event, 0) == WAIT_OBJECT_0, "%#lx: a later wait was not released\n", Reason);
    CheckLateFence(Fixture, Reason);
    Context.hDevice = Fixture->Device;
    Status = D3DKMTCreateContext(&Context);
    ok(!NT_SUCCESS(Status), "%#lx: a context on the marked device: %#lx\n", Reason, Status);
    Context.hDevice = Fixture->Other;
    Context.hContext = 0;
    Status = D3DKMTCreateContext(&Context);
    ok(Status == STATUS_SUCCESS, "%#lx: a context on the other device: %#lx\n", Reason, Status);
    if (NT_SUCCESS(Status))
        Fixture->OtherContext = Context.hContext;
}

static void TestReason(D3DKMT_HANDLE Adapter, ULONG Reason, ULONG Expected)
{
    MARK_FIXTURE Fixture;

    if (SetUp(Adapter, &Fixture))
        CheckReason(&Fixture, Reason, Expected);
    TearDown(&Fixture);
    CheckKeptFence(Adapter, Reason);
}

START_TEST(device_error)
{
    const D3DKMT_HANDLE Adapter = OpenDisplay();
    const D3DKMT_HANDLE Device = Adapter ? CreateDevice(Adapter) : 0;
    D3DKMT_CLOSEADAPTER Close = { Adapter };

    MarkDeviceAsError = (PFND3DKMT_MARKDEVICEASERROR)D3dkmtResolve("D3DKMTMarkDeviceAsError");
    GetDeviceState = (PFND3DKMT_GETDEVICESTATE)D3dkmtResolve("D3DKMTGetDeviceState");
    if (Device)
    {
        ok(Mark(0, D3DKMT_DEVICE_ERROR_REASON_GENERIC) == STATUS_INVALID_PARAMETER, "no device accepted\n");
        ok(Mark(Adapter, D3DKMT_DEVICE_ERROR_REASON_GENERIC) == STATUS_INVALID_PARAMETER, "an adapter accepted\n");
        DestroyDevice(Device);
        TestReason(Adapter, D3DKMT_DEVICE_ERROR_REASON_GENERIC, D3DKMT_DEVICEEXECUTION_RESET);
        TestReason(Adapter, (ULONG)D3DKMT_DEVICE_ERROR_REASON_DRIVER_ERROR, D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT);
    }
    else
    {
        skip("no device\n");
    }
    if (Adapter)
        ok(D3DKMTCloseAdapter(&Close) == STATUS_SUCCESS, "closing the adapter failed\n");
}
