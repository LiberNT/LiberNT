/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a GPU virtual address update finishes when its range was freed while it waited
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define RANGE_SIZE 0x20000

enum { WAITING, FOLLOWING, FENCES };
enum { KEPT, FREED, PARTLY_FREED, REPLACED, CASES };

struct RANGE
{
    D3DGPU_VIRTUAL_ADDRESS Address;
    UINT64 Size;
};

static const char *const CaseNames[CASES] = { "kept", "freed", "partly freed", "replaced" };

static PFND3DKMT_RESERVEGPUVIRTUALADDRESS pfnReserve;
static PFND3DKMT_FREEGPUVIRTUALADDRESS pfnFree;
static PFND3DKMT_UPDATEGPUVIRTUALADDRESS pfnUpdate;
static PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU pfnWait;
static PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU pfnSignal;

static NTSTATUS WaitValue(D3DKMT_HANDLE Device, D3DKMT_HANDLE Fence, UINT64 Value)
{
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU Wait;

    memset(&Wait, 0, sizeof(Wait));
    Wait.hDevice = Device;
    Wait.ObjectCount = 1;
    Wait.ObjectHandleArray = &Fence;
    Wait.FenceValueArray = &Value;
    return pfnWait(&Wait);
}

static NTSTATUS SignalValue(D3DKMT_HANDLE Device, D3DKMT_HANDLE Fence, UINT64 Value)
{
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU Signal;

    memset(&Signal, 0, sizeof(Signal));
    Signal.hDevice = Device;
    Signal.ObjectCount = 1;
    Signal.ObjectHandleArray = &Fence;
    Signal.FenceValueArray = &Value;
    return pfnSignal(&Signal);
}

/* Address is also set when the range is reserved but waiting for the paging queue failed. */
static NTSTATUS ReserveRange(D3DKMT_HANDLE Device, const D3DKMT_CREATEPAGINGQUEUE *Queue, D3DGPU_VIRTUAL_ADDRESS Base, D3DGPU_VIRTUAL_ADDRESS *Address)
{
    D3DDDI_RESERVEGPUVIRTUALADDRESS Reserve;
    NTSTATUS Status;

    memset(&Reserve, 0, sizeof(Reserve));
    Reserve.hPagingQueue = Queue->hPagingQueue;
    Reserve.BaseAddress = Base;
    Reserve.Size = RANGE_SIZE;
    Status = pfnReserve(&Reserve);
    *Address = NT_SUCCESS(Status) ? Reserve.VirtualAddress : 0;
    if (NT_SUCCESS(Status) && Reserve.PagingFenceValue)
        Status = WaitValue(Device, Queue->hSyncObject, Reserve.PagingFenceValue);
    return Status;
}

static NTSTATUS FreeRange(D3DKMT_HANDLE Adapter, D3DGPU_VIRTUAL_ADDRESS Address, UINT64 Size)
{
    D3DKMT_FREEGPUVIRTUALADDRESS Free;

    memset(&Free, 0, sizeof(Free));
    Free.hAdapter = Adapter;
    Free.BaseAddress = Address;
    Free.Size = Size;
    return pfnFree(&Free);
}

/* Runs once the fence is at Value and leaves it at Value + 1. */
static NTSTATUS QueueUnmap(D3DKMT_HANDLE Device, D3DKMT_HANDLE Context, D3DKMT_HANDLE Fence, UINT64 Value, D3DGPU_VIRTUAL_ADDRESS Address)
{
    D3DDDI_UPDATEGPUVIRTUALADDRESS_OPERATION Operations[2];
    D3DKMT_UPDATEGPUVIRTUALADDRESS Update;
    UINT Index;

    memset(Operations, 0, sizeof(Operations));
    for (Index = 0; Index < ARRAYSIZE(Operations); Index++)
    {
        Operations[Index].OperationType = D3DDDI_UPDATEGPUVIRTUALADDRESS_UNMAP;
        Operations[Index].Unmap.BaseAddress = Address + Index * (RANGE_SIZE / 2);
        Operations[Index].Unmap.SizeInBytes = RANGE_SIZE / 2;
        Operations[Index].Unmap.Protection.NoAccess = 1;
    }
    memset(&Update, 0, sizeof(Update));
    Update.hDevice = Device;
    Update.hContext = Context;
    Update.hFenceObject = Fence;
    Update.NumOperations = ARRAYSIZE(Operations);
    Update.Operations = Operations;
    Update.FenceValue = Value;
    return pfnUpdate(&Update);
}

/* Returns TRUE when both fences are at Value + 1, so that the next case can use them. Left is what the caller has to free. */
static BOOL TestCase(UINT Case, D3DKMT_HANDLE Adapter, D3DKMT_HANDLE Device, D3DKMT_HANDLE Context, const D3DKMT_CREATEPAGINGQUEUE *Queue,
                     const D3DKMT_HANDLE *Fences, volatile const UINT64 *const *Values, D3DGPU_VIRTUAL_ADDRESS Following, struct RANGE *Left)
{
    UINT64 Value = Case * 2 + 1;
    D3DGPU_VIRTUAL_ADDRESS Address, Replacement = 0;
    BOOL Reusable = TRUE;
    NTSTATUS Status;

    Status = ReserveRange(Device, Queue, 0, &Address);
    ok(NT_SUCCESS(Status) && Address != 0, "%s: reservation: 0x%08lx\n", CaseNames[Case], Status);
    Left->Address = Address;
    Left->Size = Address ? RANGE_SIZE : 0;
    if (!NT_SUCCESS(Status) || !Address)
        return FALSE;
    Status = QueueUnmap(Device, Context, Fences[WAITING], Value, Address);
    ok(Status == STATUS_SUCCESS, "%s: waiting update: 0x%08lx\n", CaseNames[Case], Status);
    if (Status != STATUS_SUCCESS)
        return FALSE;
    Status = QueueUnmap(Device, Context, Fences[FOLLOWING], Value, Following);
    ok(Status == STATUS_SUCCESS, "%s: following update: 0x%08lx\n", CaseNames[Case], Status);
    if (Status != STATUS_SUCCESS)
        return FALSE;
    ok(*Values[WAITING] == Value - 1, "%s: the fence is at %I64u before its value is reached\n", CaseNames[Case], *Values[WAITING]);

    if (Case != KEPT)
    {
        UINT64 Size = Case == PARTLY_FREED ? RANGE_SIZE / 2 : RANGE_SIZE;

        Status = FreeRange(Adapter, Address, Size);
        ok(Status == STATUS_SUCCESS, "%s: freeing the range: 0x%08lx\n", CaseNames[Case], Status);
        if (Status == STATUS_SUCCESS)
        {
            Left->Address += Size;
            Left->Size -= Size;
        }
    }
    if (Case == REPLACED && !Left->Size)
    {
        Status = ReserveRange(Device, Queue, Address, &Replacement);
        ok(NT_SUCCESS(Status) && Replacement == Address, "%s: new reservation: 0x%08lx at %#I64x, freed %#I64x\n", CaseNames[Case], Status, Replacement, Address);
        Left->Address = Replacement;
        Left->Size = Replacement ? RANGE_SIZE : 0;
        Reusable = NT_SUCCESS(Status);
    }

    Status = SignalValue(Device, Fences[FOLLOWING], Value);
    ok(Status == STATUS_SUCCESS, "%s: signal for the following update: 0x%08lx\n", CaseNames[Case], Status);
    if (Status != STATUS_SUCCESS)
        return FALSE;
    Status = SignalValue(Device, Fences[WAITING], Value);
    ok(Status == STATUS_SUCCESS, "%s: signal for the waiting update: 0x%08lx\n", CaseNames[Case], Status);
    if (Status != STATUS_SUCCESS)
        return FALSE;
    /* Updates of one context run in order, so the first one is over when the second one signals. */
    Status = WaitValue(Device, Fences[FOLLOWING], Value + 1);
    ok(Status == STATUS_SUCCESS, "%s: waiting for the following update: 0x%08lx\n", CaseNames[Case], Status);
    if (Status != STATUS_SUCCESS)
        return FALSE;
    ok(*Values[WAITING] == Value + 1, "%s: the finished update left its fence at %I64u, expected %I64u\n", CaseNames[Case], *Values[WAITING], Value + 1);

    if (*Values[WAITING] != Value + 1)
    {
        Status = SignalValue(Device, Fences[WAITING], Value + 1);
        ok(Status == STATUS_SUCCESS, "%s: signal in place of the update: 0x%08lx\n", CaseNames[Case], Status);
        if (Status != STATUS_SUCCESS)
            return FALSE;
    }
    if (Left->Size)
    {
        Status = FreeRange(Adapter, Left->Address, Left->Size);
        ok(Status == STATUS_SUCCESS, "%s: freeing what is left: 0x%08lx\n", CaseNames[Case], Status);
        Left->Size = 0;
    }
    return Reusable;
}

START_TEST(gpuva_update)
{
    PFND3DKMT_CREATECONTEXTVIRTUAL pfnCreateContext = (PFND3DKMT_CREATECONTEXTVIRTUAL)LoadD3DKMTProc("D3DKMTCreateContextVirtual");
    D3DKMT_HANDLE Adapter, Device, Fences[FENCES] = { 0 };
    volatile const UINT64 *Values[FENCES] = { NULL };
    D3DGPU_VIRTUAL_ADDRESS Following = 0;
    struct RANGE Left = { 0 };
    D3DKMT_CREATEPAGINGQUEUE Queue;
    D3DKMT_CREATECONTEXTVIRTUAL Context;
    NTSTATUS Status;
    UINT Index;

    pfnReserve = (PFND3DKMT_RESERVEGPUVIRTUALADDRESS)LoadD3DKMTProc("D3DKMTReserveGpuVirtualAddress");
    pfnFree = (PFND3DKMT_FREEGPUVIRTUALADDRESS)LoadD3DKMTProc("D3DKMTFreeGpuVirtualAddress");
    pfnUpdate = (PFND3DKMT_UPDATEGPUVIRTUALADDRESS)LoadD3DKMTProc("D3DKMTUpdateGpuVirtualAddress");
    pfnWait = (PFND3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTWaitForSynchronizationObjectFromCpu");
    pfnSignal = (PFND3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU)LoadD3DKMTProc("D3DKMTSignalSynchronizationObjectFromCpu");
    ok(pfnCreateContext && pfnReserve && pfnFree && pfnUpdate && pfnWait && pfnSignal, "an export is missing\n");
    if (!pfnCreateContext || !pfnReserve || !pfnFree || !pfnUpdate || !pfnWait || !pfnSignal)
        return;

    Adapter = OpenRenderAdapter();
    if (!Adapter)
    {
        skip("no render adapter\n");
        return;
    }
    Device = CreateTestDevice(Adapter);
    if (!Device)
    {
        skip("no device\n");
        CloseAdapter(Adapter);
        return;
    }
    memset(&Queue, 0, sizeof(Queue));
    Queue.hDevice = Device;
    Queue.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    Status = D3DKMTCreatePagingQueue(&Queue);
    ok(NT_SUCCESS(Status), "paging queue: 0x%08lx\n", Status);
    memset(&Context, 0, sizeof(Context));
    Context.hDevice = Device;
    Context.EngineAffinity = 1;
    Context.Flags.NullRendering = 1;
    if (NT_SUCCESS(Status))
    {
        Status = pfnCreateContext(&Context);
        if (!NT_SUCCESS(Status))
            skip("the adapter has no virtual contexts: 0x%08lx\n", Status);
    }
    for (Index = 0; Index < FENCES && NT_SUCCESS(Status); Index++)
    {
        D3DKMT_CREATESYNCHRONIZATIONOBJECT2 Create;

        memset(&Create, 0, sizeof(Create));
        Create.hDevice = Device;
        Create.Info.Type = D3DDDI_MONITORED_FENCE;
        Create.Info.MonitoredFence.EngineAffinity = 1;
        Status = D3DKMTCreateSynchronizationObject2(&Create);
        ok(Status == STATUS_SUCCESS, "fence %u: 0x%08lx\n", Index, Status);
        Fences[Index] = Create.hSyncObject;
        Values[Index] = Create.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    }
    if (NT_SUCCESS(Status))
    {
        Status = ReserveRange(Device, &Queue, 0, &Following);
        if (NT_SUCCESS(Status))
        {
            for (Index = 0; Index < CASES; Index++)
            {
                if (!TestCase(Index, Adapter, Device, Context.hContext, &Queue, Fences, Values, Following, &Left))
                    break;
            }
        }
        else if (Following)
            ok(FALSE, "waiting for the following range: 0x%08lx\n", Status);
        else
            skip("the adapter has no GPU virtual address space: 0x%08lx\n", Status);
    }

    /* A case that failed can leave updates waiting. They end with their context and their fences, before their ranges are freed. */
    if (Context.hContext)
    {
        D3DKMT_DESTROYCONTEXT Destroy = { Context.hContext };

        D3DKMTDestroyContext(&Destroy);
    }
    for (Index = 0; Index < FENCES; Index++)
    {
        D3DKMT_DESTROYSYNCHRONIZATIONOBJECT Destroy = { Fences[Index] };

        if (Fences[Index]) D3DKMTDestroySynchronizationObject(&Destroy);
    }
    if (Left.Size)
    {
        Status = FreeRange(Adapter, Left.Address, Left.Size);
        ok(Status == STATUS_SUCCESS, "freeing the range of the failed case: 0x%08lx\n", Status);
    }
    if (Following)
    {
        Status = FreeRange(Adapter, Following, RANGE_SIZE);
        ok(Status == STATUS_SUCCESS, "freeing the following range: 0x%08lx\n", Status);
    }
    if (Queue.hPagingQueue)
    {
        D3DDDI_DESTROYPAGINGQUEUE Destroy = { Queue.hPagingQueue };

        D3DKMTDestroyPagingQueue(&Destroy);
    }
    DestroyTestDevice(Device);
    CloseAdapter(Adapter);
}
