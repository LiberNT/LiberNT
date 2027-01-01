/*
 * PROJECT:     LiberNT D3DKMT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A context without GPU virtual addresses takes signals and waits while its first wait is still closed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define HELD_CALLS 1000

static PFND3DKMT_CREATEDEVICE pfnCreateDevice;
static PFND3DKMT_DESTROYDEVICE pfnDestroyDevice;
static PFND3DKMT_CREATECONTEXT pfnCreateContext;
static PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pfnCreateSync;
static PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU pfnWaitFromGpu;
static PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU pfnSignalFromGpu;
static PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU pfnSignalFromCpu;
static PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU pfnWaitFromCpu;

static NTSTATUS CreateFenceObject(D3DKMT_HANDLE hDevice, D3DKMT_HANDLE *Fence, volatile UINT64 **Value)
{
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create;
    NTSTATUS Status;

    memset(&Create, 0, sizeof(Create));
    Create.hDevice = hDevice;
    Create.Info.Type = D3DDDI_MONITORED_FENCE;
    Status = pfnCreateSync(&Create);
    *Fence = Create.hSyncObject;
    *Value = Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    return Status;
}

static NTSTATUS QueueWait(D3DKMT_HANDLE hContext, D3DKMT_HANDLE Fence, UINT64 Value)
{
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU Wait;

    memset(&Wait, 0, sizeof(Wait));
    Wait.hContext = hContext;
    Wait.ObjectCount = 1;
    Wait.ObjectHandleArray = &Fence;
    Wait.MonitoredFenceValueArray = &Value;
    return pfnWaitFromGpu(&Wait);
}

static NTSTATUS QueueSignal(D3DKMT_HANDLE hContext, D3DKMT_HANDLE Fence, UINT64 Value)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU Signal;

    memset(&Signal, 0, sizeof(Signal));
    Signal.hContext = hContext;
    Signal.ObjectCount = 1;
    Signal.ObjectHandleArray = &Fence;
    Signal.MonitoredFenceValueArray = &Value;
    return pfnSignalFromGpu(&Signal);
}

static void Test_HeldContext(D3DKMT_HANDLE hAdapter, BOOL Signals)
{
    const char *Name = Signals ? "signals" : "waits";
    D3DKMT_CREATEDEVICE CreateDevice;
    D3DKMT_DESTROYDEVICE DestroyDevice;
    D3DKMT_CREATECONTEXT CreateContext;
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU Open;
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU Finish;
    D3DKMT_HANDLE Gate, Count, Done;
    volatile UINT64 *GateValue, *CountValue, *DoneValue;
    UINT64 One = 1;
    UINT Taken = 0;
    NTSTATUS Status, Last;

    memset(&CreateDevice, 0, sizeof(CreateDevice));
    CreateDevice.hAdapter = hAdapter;
    Status = pfnCreateDevice(&CreateDevice);
    ok_succeeded(Status, "CreateDevice returned 0x%08lX\n", (long)Status);
    if (!NT_SUCCESS(Status))
        return;
    memset(&CreateContext, 0, sizeof(CreateContext));
    CreateContext.hDevice = CreateDevice.hDevice;
    CreateContext.ClientHint = D3DKMT_CLIENTHINT_DX9;
    Status = pfnCreateContext(&CreateContext);
    if (!NT_SUCCESS(Status))
    {
        skip("CreateContext refused 0x%08lX\n", (long)Status);
        goto Cleanup;
    }
    Status = CreateFenceObject(CreateDevice.hDevice, &Gate, &GateValue);
    ok_succeeded(Status, "the gate returned 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
        Status = CreateFenceObject(CreateDevice.hDevice, &Count, &CountValue);
    ok_succeeded(Status, "the counter returned 0x%08lX\n", (long)Status);
    if (NT_SUCCESS(Status))
        Status = CreateFenceObject(CreateDevice.hDevice, &Done, &DoneValue);
    ok_succeeded(Status, "the last fence returned 0x%08lX\n", (long)Status);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = QueueWait(CreateContext.hContext, Gate, 1);
    ok_succeeded(Status, "%s: the first wait returned 0x%08lX\n", Name, (long)Status);
    while (NT_SUCCESS(Status) && Taken < HELD_CALLS)
    {
        Status = Signals ? QueueSignal(CreateContext.hContext, Count, Taken + 1)
                         : QueueWait(CreateContext.hContext, Gate, 1);
        if (NT_SUCCESS(Status))
            ++Taken;
    }
    ok(Taken == HELD_CALLS, "%s: the context took %u of %u, then 0x%08lX\n", Name, Taken, HELD_CALLS, (long)Status);
    Last = QueueSignal(CreateContext.hContext, Done, 1);
    ok_succeeded(Last, "%s: the last signal returned 0x%08lX\n", Name, (long)Last);
    ok(*CountValue == 0, "%s: a signal passed the closed wait\n", Name);
    ok(*DoneValue == 0, "%s: the last signal passed the closed wait\n", Name);

    memset(&Open, 0, sizeof(Open));
    Open.hDevice = CreateDevice.hDevice;
    Open.ObjectCount = 1;
    Open.ObjectHandleArray = &Gate;
    Open.FenceValueArray = &One;
    Status = pfnSignalFromCpu(&Open);
    ok_succeeded(Status, "%s: opening the wait returned 0x%08lX\n", Name, (long)Status);
    if (NT_SUCCESS(Last))
    {
        memset(&Finish, 0, sizeof(Finish));
        Finish.hDevice = CreateDevice.hDevice;
        Finish.ObjectCount = 1;
        Finish.ObjectHandleArray = &Done;
        Finish.FenceValueArray = &One;
        Status = pfnWaitFromCpu(&Finish);
        ok_succeeded(Status, "%s: waiting for the context returned 0x%08lX\n", Name, (long)Status);
        ok(*DoneValue == 1, "%s: the last signal wrote %I64u\n", Name, *DoneValue);
        ok(*CountValue == (Signals ? HELD_CALLS : 0), "%s: the counter is %I64u\n", Name, *CountValue);
    }
    else
    {
        skip("%s: the context refused the last signal\n", Name);
    }

Cleanup:
    memset(&DestroyDevice, 0, sizeof(DestroyDevice));
    DestroyDevice.hDevice = CreateDevice.hDevice;
    Status = pfnDestroyDevice(&DestroyDevice);
    ok_succeeded(Status, "DestroyDevice returned 0x%08lX\n", (long)Status);
}

START_TEST(heldcontext)
{
    D3DKMT_HANDLE hAdapter;

    pfnCreateDevice = (PFND3DKMT_CREATEDEVICE)LoadD3DKMTProc("D3DKMTCreateDevice");
    pfnDestroyDevice = (PFND3DKMT_DESTROYDEVICE)LoadD3DKMTProc("D3DKMTDestroyDevice");
    pfnCreateContext = (PFND3DKMT_CREATECONTEXT)LoadD3DKMTProc("D3DKMTCreateContext");
    pfnCreateSync = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    pfnWaitFromGpu = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromGpu");
    pfnSignalFromGpu = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromGpu");
    pfnSignalFromCpu = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromCpu");
    pfnWaitFromCpu = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromCpu");
    if (!pfnCreateDevice || !pfnDestroyDevice || !pfnCreateContext || !pfnCreateSync || !pfnWaitFromGpu ||
        !pfnSignalFromGpu || !pfnSignalFromCpu || !pfnWaitFromCpu)
    {
        skip("a D3DKMT entry point is missing\n");
        return;
    }
    hAdapter = OpenAdapterFromDisplay1();
    if (!hAdapter)
    {
        skip("No adapter on \\\\.\\DISPLAY1\n");
        return;
    }
    Test_HeldContext(hAdapter, TRUE);
    Test_HeldContext(hAdapter, FALSE);
    CloseAdapter(hAdapter);
}
