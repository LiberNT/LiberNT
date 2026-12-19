/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a fence signal sent from several contexts does not hold their later work
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* Only a failing run waits this long; it lets the blocked context finish. */
#define GUARD_MS 2000

enum { GATE, BOTH, LATER, FENCES };

static PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU pfnWaitGpu;
static PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU pfnWaitCpu;
static PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 pfnSignalGpu;
static PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU pfnSignalCpu;

static NTSTATUS QueueSignal(const D3DKMT_HANDLE *Contexts, ULONG Count, D3DKMT_HANDLE Fence, UINT64 Value)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 Signal;

    memset(&Signal, 0, sizeof(Signal));
    Signal.ObjectCount = 1;
    Signal.ObjectHandleArray = &Fence;
    Signal.BroadcastContextCount = Count;
    Signal.BroadcastContextArray = Contexts;
    Signal.MonitoredFenceValueArray = &Value;
    return pfnSignalGpu(&Signal);
}

static NTSTATUS QueueWait(D3DKMT_HANDLE Context, D3DKMT_HANDLE Fence, UINT64 Value)
{
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU Wait;

    memset(&Wait, 0, sizeof(Wait));
    Wait.hContext = Context;
    Wait.ObjectCount = 1;
    Wait.ObjectHandleArray = &Fence;
    Wait.MonitoredFenceValueArray = &Value;
    return pfnWaitGpu(&Wait);
}

static NTSTATUS SetOnFence(D3DKMT_HANDLE Device, D3DKMT_HANDLE Fence, UINT64 Value, HANDLE Event)
{
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU Wait;

    memset(&Wait, 0, sizeof(Wait));
    Wait.hDevice = Device;
    Wait.ObjectCount = 1;
    Wait.ObjectHandleArray = &Fence;
    Wait.FenceValueArray = &Value;
    Wait.hAsyncEvent = Event;
    return pfnWaitCpu(&Wait);
}

static NTSTATUS OpenGate(D3DKMT_HANDLE Device, D3DKMT_HANDLE Fence, UINT64 Value)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU Signal;

    memset(&Signal, 0, sizeof(Signal));
    Signal.hDevice = Device;
    Signal.ObjectCount = 1;
    Signal.ObjectHandleArray = &Fence;
    Signal.FenceValueArray = &Value;
    return pfnSignalCpu(&Signal);
}

/* Contexts[Held] waits for the gate, then both contexts signal, then the other one signals alone. */
static void TestHeld(D3DKMT_HANDLE Device, const D3DKMT_HANDLE *Contexts, ULONG Held, const D3DKMT_HANDLE *Fences,
                     volatile const UINT64 *const *Values, UINT64 Round)
{
    HANDLE Later = CreateEventW(NULL, TRUE, FALSE, NULL), Both = CreateEventW(NULL, TRUE, FALSE, NULL);
    NTSTATUS Status;

    Status = QueueWait(Contexts[Held], Fences[GATE], Round);
    ok(Status == STATUS_SUCCESS, "held context %lu: waiting for the gate: 0x%08lx\n", Held, Status);
    Status = QueueSignal(Contexts, 2, Fences[BOTH], Round);
    ok(Status == STATUS_SUCCESS, "held context %lu: signal from both: 0x%08lx\n", Held, Status);
    Status = QueueSignal(&Contexts[!Held], 1, Fences[LATER], Round);
    ok(Status == STATUS_SUCCESS, "held context %lu: later signal: 0x%08lx\n", Held, Status);
    Status = SetOnFence(Device, Fences[LATER], Round, Later);
    ok(Status == STATUS_SUCCESS, "held context %lu: event for the later signal: 0x%08lx\n", Held, Status);
    Status = SetOnFence(Device, Fences[BOTH], Round, Both);
    ok(Status == STATUS_SUCCESS, "held context %lu: event for the signal from both: 0x%08lx\n", Held, Status);

    ok(WaitForSingleObject(Later, GUARD_MS) == WAIT_OBJECT_0,
       "held context %lu: the signal from both contexts held the later work of the other one\n", Held);
    ok(*Values[BOTH] == Round - 1, "held context %lu: both signalled %I64u before the gate opened\n", Held, *Values[BOTH]);
    ok(WaitForSingleObject(Both, 0) == WAIT_TIMEOUT, "held context %lu: the event is set before the gate opened\n", Held);

    Status = OpenGate(Device, Fences[GATE], Round);
    ok(Status == STATUS_SUCCESS, "held context %lu: opening the gate: 0x%08lx\n", Held, Status);
    ok(WaitForSingleObject(Both, GUARD_MS) == WAIT_OBJECT_0, "held context %lu: no signal from both contexts\n", Held);
    ok(WaitForSingleObject(Later, GUARD_MS) == WAIT_OBJECT_0, "held context %lu: no later signal\n", Held);
    ok(*Values[BOTH] == Round, "held context %lu: both signalled %I64u\n", Held, *Values[BOTH]);
    ok(*Values[LATER] == Round, "held context %lu: the later signal left %I64u\n", Held, *Values[LATER]);
    CloseHandle(Later);
    CloseHandle(Both);
}

/* The later signal of one context reaches the fence first; the held signal of both must not take it back. */
static void TestOvertaken(D3DKMT_HANDLE Device, const D3DKMT_HANDLE *Contexts, const D3DKMT_HANDLE *Fences,
                          volatile const UINT64 *const *Values, UINT64 Round)
{
    HANDLE Passed = CreateEventW(NULL, TRUE, FALSE, NULL);
    NTSTATUS Status;

    Status = QueueWait(Contexts[0], Fences[GATE], Round);
    ok(Status == STATUS_SUCCESS, "overtaken: waiting for the gate: 0x%08lx\n", Status);
    Status = QueueSignal(Contexts, 2, Fences[BOTH], Round);
    ok(Status == STATUS_SUCCESS, "overtaken: signal from both: 0x%08lx\n", Status);
    Status = QueueSignal(&Contexts[1], 1, Fences[BOTH], Round + 1);
    ok(Status == STATUS_SUCCESS, "overtaken: later signal of the same fence: 0x%08lx\n", Status);
    Status = SetOnFence(Device, Fences[BOTH], Round + 1, Passed);
    ok(Status == STATUS_SUCCESS, "overtaken: event: 0x%08lx\n", Status);
    ok(WaitForSingleObject(Passed, GUARD_MS) == WAIT_OBJECT_0, "overtaken: the later signal was held\n");
    ok(*Values[BOTH] == Round + 1, "overtaken: the fence is at %I64u\n", *Values[BOTH]);

    ResetEvent(Passed);
    Status = OpenGate(Device, Fences[GATE], Round);
    ok(Status == STATUS_SUCCESS, "overtaken: opening the gate: 0x%08lx\n", Status);
    Status = QueueSignal(Contexts, 2, Fences[LATER], Round);
    ok(Status == STATUS_SUCCESS, "overtaken: signal behind both: 0x%08lx\n", Status);
    Status = SetOnFence(Device, Fences[LATER], Round, Passed);
    ok(Status == STATUS_SUCCESS, "overtaken: event behind both: 0x%08lx\n", Status);
    ok(WaitForSingleObject(Passed, GUARD_MS) == WAIT_OBJECT_0, "overtaken: the contexts did not go on\n");
    ok(*Values[BOTH] == Round + 1, "overtaken: the held signal left the fence at %I64u\n", *Values[BOTH]);
    CloseHandle(Passed);
}

START_TEST(broadcast_signal)
{
    PFND3DKMT_CREATECONTEXTVIRTUAL pfnCreateContext;
    PFND3DKMT_DESTROYCONTEXT pfnDestroyContext;
    PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2 pfnCreateFence;
    PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT pfnDestroyFence;
    D3DKMT_HANDLE Adapter, Device, Contexts[2] = { 0 }, Fences[FENCES] = { 0 };
    volatile const UINT64 *Values[FENCES] = { NULL };
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    pfnCreateContext = (PFND3DKMT_CREATECONTEXTVIRTUAL)LoadD3DKMTProc("D3DKMTCreateContextVirtual");
    pfnDestroyContext = (PFND3DKMT_DESTROYCONTEXT)LoadD3DKMTProc("D3DKMTDestroyContext");
    pfnCreateFence = (PFND3DKMT_CREATESYNCHRONIZATIONOBJECT2)LoadD3DKMTProc("D3DKMTCreateSynchronizationObject2");
    pfnDestroyFence = (PFND3DKMT_DESTROYSYNCHRONIZATIONOBJECT)LoadD3DKMTProc("D3DKMTDestroySynchronizationObject");
    pfnWaitGpu = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromGpu");
    pfnWaitCpu = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromCpu");
    pfnSignalGpu = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromGpu2");
    pfnSignalCpu = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromCpu");
    ok(pfnCreateContext && pfnDestroyContext && pfnCreateFence && pfnDestroyFence && pfnWaitGpu && pfnWaitCpu &&
       pfnSignalGpu && pfnSignalCpu, "an export is missing\n");
    if (!pfnCreateContext || !pfnDestroyContext || !pfnCreateFence || !pfnDestroyFence || !pfnWaitGpu || !pfnWaitCpu ||
        !pfnSignalGpu || !pfnSignalCpu)
        return;

    Adapter = OpenAdapterFromDisplay1();
    if (!Adapter)
    {
        skip("no display adapter\n");
        return;
    }
    Device = CreateTestDevice(Adapter);
    if (!Device)
    {
        skip("no device\n");
        CloseAdapter(Adapter);
        return;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Contexts) && NT_SUCCESS(Status); Index++)
    {
        D3DKMT_CREATECONTEXTVIRTUAL Create;

        memset(&Create, 0, sizeof(Create));
        Create.hDevice = Device;
        Create.EngineAffinity = 1;
        Create.Flags.NullRendering = 1;
        Status = pfnCreateContext(&Create);
        Contexts[Index] = Create.hContext;
    }
    if (!NT_SUCCESS(Status))
        skip("the adapter has no virtual contexts: 0x%08lx\n", Status);
    for (Index = 0; Index < FENCES && NT_SUCCESS(Status); Index++)
    {
        D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create;

        memset(&Create, 0, sizeof(Create));
        Create.hDevice = Device;
        Create.Info.Type = D3DDDI_MONITORED_FENCE;
        Create.Info.MonitoredFence.EngineAffinity = 1;
        Status = pfnCreateFence(&Create);
        ok(Status == STATUS_SUCCESS, "fence %lu: 0x%08lx\n", Index, Status);
        Fences[Index] = Create.hSyncObject;
        Values[Index] = Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    }
    if (NT_SUCCESS(Status))
    {
        TestHeld(Device, Contexts, 0, Fences, Values, 1);
        TestHeld(Device, Contexts, 1, Fences, Values, 2);
        TestOvertaken(Device, Contexts, Fences, Values, 3);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Contexts); Index++)
    {
        D3DKMT_DESTROYCONTEXT Destroy = { Contexts[Index] };

        if (Contexts[Index]) pfnDestroyContext(&Destroy);
    }
    for (Index = 0; Index < FENCES; Index++)
    {
        D3DKMT_DESTROYSYNCHRONIZATIONOBJECT Destroy = { Fences[Index] };

        if (Fences[Index]) pfnDestroyFence(&Destroy);
    }
    DestroyTestDevice(Device);
    CloseAdapter(Adapter);
}
