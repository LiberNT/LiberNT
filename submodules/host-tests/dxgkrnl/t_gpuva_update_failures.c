/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     d3dkmt_apitest gpuva_update never waits for a fence value that nothing will signal, whatever call fails
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include <windef.h>
#include <d3dkmthk.h>
#include <hostrt.h>

#define FAKE_ADAPTER 1
#define FAKE_DEVICE 2
#define FAKE_QUEUE 3
#define FAKE_PAGING_FENCE 4
#define FAKE_CONTEXT 5
#define FAKE_FENCE 6
#define FAKE_FENCES 2
#define PAGE 0x10000ULL
#define PAGES 64

enum { CALL_QUEUE, CALL_CONTEXT, CALL_FENCE, CALL_RESERVE, CALL_FREE, CALL_UPDATE, CALL_SIGNAL, CALL_WAIT, CALL_PAGING_WAIT, CALLS };

static const char *const CallNames[CALLS] = { "paging queue", "context", "fence", "reservation", "free", "update", "signal", "wait", "paging wait" };

typedef struct
{
    UINT Fence;
    UINT64 Value;
    ULONG FirstPage, Pages;
} FAKE_UPDATE;

static BOOLEAN DropFreed;
static UINT FailCall, FailIndex, CallCount[CALLS];
static BOOLEAN Injected;
static UINT Failures, Skips, Unreachable, Reused, BadFrees, Objects;
static UINT64 FenceValues[FAKE_FENCES];
static FAKE_UPDATE Pending[8];
static UINT PendingCount;
static BOOLEAN Reserved[PAGES];

static BOOLEAN
Fails(UINT Call)
{
    if (++CallCount[Call] != FailIndex || Call != FailCall)
        return FALSE;
    Injected = TRUE;
    return TRUE;
}

static BOOLEAN
IsReserved(const FAKE_UPDATE *Update)
{
    ULONG Index;

    for (Index = 0; Index < Update->Pages && Reserved[Update->FirstPage + Index]; Index++)
        ;
    return Index == Update->Pages;
}

/*
 * The updates of a context run in order: one that waits holds up those behind it.
 * With DropFreed, one whose range is gone ends without its signal, like before LiberNT ignored only what was freed.
 */
static VOID
RunUpdates(VOID)
{
    while (PendingCount != 0 && FenceValues[Pending[0].Fence] >= Pending[0].Value)
    {
        if (!DropFreed || IsReserved(&Pending[0]))
            FenceValues[Pending[0].Fence] = Pending[0].Value + 1;
        RtlMoveMemory(&Pending[0], &Pending[1], --PendingCount * sizeof(Pending[0]));
    }
}

static NTSTATUS APIENTRY
FakeCreatePagingQueue(D3DKMT_CREATEPAGINGQUEUE *Queue)
{
    if (Fails(CALL_QUEUE))
        return STATUS_NO_MEMORY;
    Queue->hPagingQueue = FAKE_QUEUE;
    Queue->hSyncObject = FAKE_PAGING_FENCE;
    Objects++;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FakeCreateContext(D3DKMT_CREATECONTEXTVIRTUAL *Context)
{
    if (Fails(CALL_CONTEXT))
        return STATUS_NO_MEMORY;
    Context->hContext = FAKE_CONTEXT;
    Objects++;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FakeCreateFence(D3DKMT_CREATESYNCHRONIZATIONOBJECT2 *Create)
{
    UINT Index = CallCount[CALL_FENCE];

    if (Fails(CALL_FENCE))
        return STATUS_NO_MEMORY;
    HOST_CHECK(Index < FAKE_FENCES);
    Create->hSyncObject = FAKE_FENCE + Index;
    Create->Info.MonitoredFence.FenceValueCPUVirtualAddress = &FenceValues[Index];
    Objects++;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FakeReserve(D3DDDI_RESERVEGPUVIRTUALADDRESS *Reserve)
{
    ULONG Pages = (ULONG)(Reserve->Size / PAGE);
    ULONG First, Index;

    if (Fails(CALL_RESERVE))
        return STATUS_NO_MEMORY;
    for (First = Reserve->BaseAddress ? (ULONG)(Reserve->BaseAddress / PAGE) : 1; First + Pages <= PAGES; First++)
    {
        for (Index = 0; Index < Pages && !Reserved[First + Index]; Index++)
            ;
        if (Index == Pages)
            break;
        if (Reserve->BaseAddress)
            return STATUS_CONFLICTING_ADDRESSES;
    }
    HOST_CHECK(First + Pages <= PAGES);
    for (Index = 0; Index < Pages; Index++)
        Reserved[First + Index] = TRUE;
    Reserve->VirtualAddress = First * PAGE;
    Reserve->PagingFenceValue = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FakeFree(const D3DKMT_FREEGPUVIRTUALADDRESS *Free)
{
    ULONG First = (ULONG)(Free->BaseAddress / PAGE), Pages = (ULONG)(Free->Size / PAGE);
    ULONG Index;

    if (Fails(CALL_FREE))
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < Pages; Index++)
    {
        if (!Reserved[First + Index])
        {
            BadFrees++;
            return STATUS_INVALID_PARAMETER;
        }
    }
    for (Index = 0; Index < Pages; Index++)
        Reserved[First + Index] = FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FakeUpdate(const D3DKMT_UPDATEGPUVIRTUALADDRESS *Update)
{
    FAKE_UPDATE *New = &Pending[PendingCount];

    if (Injected && FailCall != CALL_FREE)
        Reused++;
    if (Fails(CALL_UPDATE))
        return STATUS_INVALID_PARAMETER;
    HOST_CHECK(PendingCount < ARRAYSIZE(Pending) && Update->hContext == FAKE_CONTEXT && Update->NumOperations == 2);
    New->Fence = Update->hFenceObject - FAKE_FENCE;
    New->Value = Update->FenceValue;
    New->FirstPage = (ULONG)(Update->Operations[0].Unmap.BaseAddress / PAGE);
    New->Pages = 2;
    HOST_CHECK(New->Fence < FAKE_FENCES && IsReserved(New));
    PendingCount++;
    RunUpdates();
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FakeSignal(const D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMCPU *Signal)
{
    UINT Fence = Signal->ObjectHandleArray[0] - FAKE_FENCE;

    if (Fails(CALL_SIGNAL))
        return STATUS_INVALID_PARAMETER;
    HOST_CHECK(Fence < FAKE_FENCES);
    FenceValues[Fence] = Signal->FenceValueArray[0];
    RunUpdates();
    return STATUS_SUCCESS;
}

/* Everything that can run has run already, so a value that is not reached here never would be. */
static NTSTATUS APIENTRY
FakeWait(const D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU *Wait)
{
    UINT Fence;

    if (Wait->ObjectHandleArray[0] == FAKE_PAGING_FENCE)
        return Fails(CALL_PAGING_WAIT) ? STATUS_DEVICE_REMOVED : STATUS_SUCCESS;
    Fence = Wait->ObjectHandleArray[0] - FAKE_FENCE;
    HOST_CHECK(Fence < FAKE_FENCES);
    if (FenceValues[Fence] < Wait->FenceValueArray[0])
    {
        Unreachable++;
        return STATUS_TIMEOUT;
    }
    return Fails(CALL_WAIT) ? STATUS_DEVICE_REMOVED : STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FakeDestroyFence(const D3DKMT_DESTROYSYNCHRONIZATIONOBJECT *Destroy)
{
    Objects--;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FakeDestroyContext(const D3DKMT_DESTROYCONTEXT *Destroy)
{
    HOST_CHECK(Destroy->hContext == FAKE_CONTEXT);
    PendingCount = 0;
    Objects--;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FakeDestroyPagingQueue(D3DDDI_DESTROYPAGINGQUEUE *Destroy)
{
    HOST_CHECK(Destroy->hPagingQueue == FAKE_QUEUE);
    Objects--;
    return STATUS_SUCCESS;
}

static PVOID
LoadD3DKMTProc(const char *Name)
{
    static const struct { const char *Name; PVOID Routine; } Routines[] =
    {
        { "D3DKMTCreateContextVirtual", FakeCreateContext },
        { "D3DKMTReserveGpuVirtualAddress", FakeReserve },
        { "D3DKMTFreeGpuVirtualAddress", FakeFree },
        { "D3DKMTUpdateGpuVirtualAddress", FakeUpdate },
        { "D3DKMTWaitForSynchronizationObjectFromCpu", FakeWait },
        { "D3DKMTSignalSynchronizationObjectFromCpu", FakeSignal },
    };
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Routines); Index++)
    {
        if (!strcmp(Name, Routines[Index].Name))
            return Routines[Index].Routine;
    }
    return NULL;
}

static D3DKMT_HANDLE OpenRenderAdapter(VOID) { return FAKE_ADAPTER; }
static VOID CloseAdapter(D3DKMT_HANDLE Adapter) { }
static D3DKMT_HANDLE CreateTestDevice(D3DKMT_HANDLE Adapter) { return FAKE_DEVICE; }
static VOID DestroyTestDevice(D3DKMT_HANDLE Device) { }

#define D3DKMTCreatePagingQueue FakeCreatePagingQueue
#define D3DKMTCreateSynchronizationObject2 FakeCreateFence
#define D3DKMTDestroySynchronizationObject FakeDestroyFence
#define D3DKMTDestroyContext FakeDestroyContext
#define D3DKMTDestroyPagingQueue FakeDestroyPagingQueue
#define ok(Condition, ...) ((Condition) ? (void)0 : (void)Failures++)
#define skip(...) ((void)Skips++)
#define START_TEST(Name) static void Test_##Name(void)
#define _D3DKMT_APITEST_PRECOMP_H_
#include "modules/rostests/apitests/d3dkmt/d3dkmt_gpuva_update.c"

static VOID
Run(BOOLEAN Drop, UINT Call, UINT Index)
{
    DropFreed = Drop;
    FailCall = Call;
    FailIndex = Index;
    Injected = FALSE;
    Failures = Skips = Unreachable = Reused = BadFrees = Objects = PendingCount = 0;
    RtlZeroMemory(CallCount, sizeof(CallCount));
    RtlZeroMemory(FenceValues, sizeof(FenceValues));
    RtlZeroMemory(Reserved, sizeof(Reserved));
    Test_gpuva_update();
}

static UINT
ReservedPages(VOID)
{
    UINT Index, Count = 0;

    for (Index = 0; Index < PAGES; Index++)
        Count += Reserved[Index];
    return Count;
}

int
main(void)
{
    UINT Counts[CALLS];
    UINT Drop, Call, Index;

    for (Drop = FALSE; Drop <= TRUE; Drop++)
    {
        Run((BOOLEAN)Drop, CALLS, 0);
        HOST_CHECK_MSG(Failures == (Drop ? 2 : 0), "without a failed call, drop %u: %u checks failed", Drop, Failures);
        HOST_CHECK(Skips == 0 && Unreachable == 0 && BadFrees == 0 && Objects == 0 && PendingCount == 0 && ReservedPages() == 0);
        RtlCopyMemory(Counts, CallCount, sizeof(Counts));
        for (Call = 0; Call < CALLS; Call++)
        {
            HOST_CHECK(Counts[Call] != 0);
            for (Index = 1; Index <= Counts[Call]; Index++)
            {
                Run((BOOLEAN)Drop, Call, Index);
                HOST_CHECK(Injected);
                HOST_CHECK_MSG(Unreachable == 0, "%s %u failed, drop %u: %u waits that never end", CallNames[Call], Index, Drop, Unreachable);
                HOST_CHECK_MSG(Reused == 0, "%s %u failed, drop %u: %u updates were queued after it", CallNames[Call], Index, Drop, Reused);
                HOST_CHECK_MSG(Failures + Skips != 0, "%s %u failed, drop %u: not reported", CallNames[Call], Index, Drop);
                HOST_CHECK_MSG(BadFrees == 0, "%s %u failed, drop %u: %u ranges freed that were not reserved", CallNames[Call], Index, Drop, BadFrees);
                HOST_CHECK_MSG(Objects == 0 && PendingCount == 0, "%s %u failed, drop %u: %u objects and %u updates left", CallNames[Call], Index, Drop, Objects, PendingCount);
                HOST_CHECK_MSG(Call == CALL_FREE || ReservedPages() == 0, "%s %u failed, drop %u: %u pages left reserved", CallNames[Call], Index, Drop, ReservedPages());
            }
        }
    }
    return HOST_CHECK_DONE();
}
