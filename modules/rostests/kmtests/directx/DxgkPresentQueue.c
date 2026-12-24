/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     dxgkrnl stable circular present-queue removal tests
 */

#include <kmt_test.h>
#include "present_contract_core.h"
#include "present_dma_core.h"
#include "present_queue_core.h"

#define DXGK_PRESENT_QUEUE_TEST_CAPACITY 5

typedef struct _DXGK_PRESENT_QUEUE_TEST_ENTRY
{
    ULONG Id;
    PVOID Device;
    PVOID Context;
} DXGK_PRESENT_QUEUE_TEST_ENTRY, *PDXGK_PRESENT_QUEUE_TEST_ENTRY;

typedef struct _DXGK_PRESENT_QUEUE_TEST_QUEUE
{
    KSPIN_LOCK Lock;
    DXGK_PRESENT_QUEUE_TEST_ENTRY Entries[DXGK_PRESENT_QUEUE_TEST_CAPACITY];
    ULONG Head;
    ULONG Tail;
    ULONG Count;
    KIRQL BaseIrql;
    volatile LONG MatchOutsideLock;
    volatile LONG ReleaseInsideLock;
    ULONG ReleasedIds[DXGK_PRESENT_QUEUE_TEST_CAPACITY];
    ULONG ReleaseCount;
} DXGK_PRESENT_QUEUE_TEST_QUEUE, *PDXGK_PRESENT_QUEUE_TEST_QUEUE;

typedef struct _DXGK_PRESENT_QUEUE_TEST_MATCH
{
    PDXGK_PRESENT_QUEUE_TEST_QUEUE Queue;
    PVOID Device;
    PVOID Context;
} DXGK_PRESENT_QUEUE_TEST_MATCH, *PDXGK_PRESENT_QUEUE_TEST_MATCH;

/* Stall the first consumer after dequeue. A second consumer must not reach
 * dequeue/submission until the first has completed, even though QueueLock
 * is no longer held. Both callers use the production execution helper. */
typedef struct _DXGK_PRESENT_EXECUTION_TEST
{
    KMUTEX Mutex;
    KEVENT FirstDequeued;
    KEVENT ReleaseFirst;
    KEVENT SecondAttempting;
    KEVENT SecondDequeued;
    volatile LONG Head;
    volatile LONG Submitted;
    LONG Order[2];
    NTSTATUS Status[2];
} DXGK_PRESENT_EXECUTION_TEST;

static NTSTATUS
DxgkPresentQueueTestWait(PKEVENT Event, ULONG Milliseconds)
{
    LARGE_INTEGER Timeout;
    Timeout.QuadPart = -(LONGLONG)Milliseconds * 10000;
    return KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, &Timeout);
}

static NTSTATUS NTAPI
DxgkPresentQueueTestExecute(PVOID Context)
{
    DXGK_PRESENT_EXECUTION_TEST *Test = Context;
    LONG Id = InterlockedIncrement(&Test->Head);
    LONG Slot;

    ok_eq_uint(KeGetCurrentIrql(), PASSIVE_LEVEL);
    if (Id == 1)
    {
        KeSetEvent(&Test->FirstDequeued, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(&Test->ReleaseFirst, Executive, KernelMode, FALSE, NULL);
    }
    else
    {
        KeSetEvent(&Test->SecondDequeued, IO_NO_INCREMENT, FALSE);
    }
    Slot = InterlockedIncrement(&Test->Submitted) - 1;
    if (Slot < RTL_NUMBER_OF(Test->Order))
        Test->Order[Slot] = Id;
    /* A failed present must also release execution ownership. */
    return Id == 1 ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static VOID NTAPI
DxgkPresentQueueTestFirstConsumer(PVOID Context)
{
    DXGK_PRESENT_EXECUTION_TEST *Test = Context;
    Test->Status[0] = DxgkPresentQueueCoreProcess(&Test->Mutex,
                                                DxgkPresentQueueTestExecute,
                                                Test);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID NTAPI
DxgkPresentQueueTestSecondConsumer(PVOID Context)
{
    DXGK_PRESENT_EXECUTION_TEST *Test = Context;
    KeSetEvent(&Test->SecondAttempting, IO_NO_INCREMENT, FALSE);
    Test->Status[1] = DxgkPresentQueueCoreProcess(&Test->Mutex,
                                                DxgkPresentQueueTestExecute,
                                                Test);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID
DxgkPresentQueueTestExecutionOrder(VOID)
{
    DXGK_PRESENT_EXECUTION_TEST Test;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE First = NULL, Second = NULL;
    NTSTATUS Status;

    RtlZeroMemory(&Test, sizeof(Test));
    KeInitializeMutex(&Test.Mutex, 0);
    KeInitializeEvent(&Test.FirstDequeued, NotificationEvent, FALSE);
    KeInitializeEvent(&Test.ReleaseFirst, NotificationEvent, FALSE);
    KeInitializeEvent(&Test.SecondAttempting, NotificationEvent, FALSE);
    KeInitializeEvent(&Test.SecondDequeued, NotificationEvent, FALSE);
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&First, THREAD_ALL_ACCESS, &Attributes,
                                  NULL, NULL, DxgkPresentQueueTestFirstConsumer, &Test);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = DxgkPresentQueueTestWait(&Test.FirstDequeued, 10000);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Status != STATUS_SUCCESS)
        goto Cleanup;
    Status = PsCreateSystemThread(&Second, THREAD_ALL_ACCESS, &Attributes,
                                  NULL, NULL, DxgkPresentQueueTestSecondConsumer, &Test);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = DxgkPresentQueueTestWait(&Test.SecondAttempting, 10000);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkPresentQueueTestWait(&Test.SecondDequeued, 100);
    ok_eq_hex(Status, STATUS_TIMEOUT);
    ok_eq_long(Test.Head, 1);
    ok_eq_long(Test.Submitted, 0);

Cleanup:
    KeSetEvent(&Test.ReleaseFirst, IO_NO_INCREMENT, FALSE);
    /* Join before releasing the stack state, including failed setup paths. */
    ZwWaitForSingleObject(First, FALSE, NULL);
    ZwClose(First);
    if (Second != NULL)
    {
        ZwWaitForSingleObject(Second, FALSE, NULL);
        ZwClose(Second);
        ok_eq_long(Test.Order[0], 1);
        ok_eq_long(Test.Order[1], 2);
        ok_eq_long(Test.Submitted, 2);
        ok_eq_hex(Test.Status[0], STATUS_UNSUCCESSFUL);
        ok_eq_hex(Test.Status[1], STATUS_SUCCESS);
    }
}

#if (REACTOS_WDDM_TARGET_LEVEL >= 1200)
static VOID
DxgkPresentQueueTestRefreshTargets(VOID)
{
    ok_bool_true(DxgkPresentCoreRefreshTargetReached(17, 17),
                 "equal refresh target is reached");
    ok_bool_true(DxgkPresentCoreRefreshTargetReached(18, 17),
                 "past refresh target is reached");
    ok_bool_false(DxgkPresentCoreRefreshTargetReached(16, 17),
                  "future refresh target remains pending");

    ok_bool_true(DxgkPresentCoreRefreshTargetReached(0, MAXULONG),
                 "serial comparison crosses wrap for the preceding target");
    ok_bool_false(DxgkPresentCoreRefreshTargetReached(MAXULONG, 0),
                  "serial comparison keeps the post-wrap target pending");
    ok_bool_true(DxgkPresentCoreRefreshTargetReached(1, MAXULONG),
                 "serial comparison remains reached after wrap");

    ok_bool_false(
        DxgkPresentCoreRefreshTargetShouldSignalImmediately(0, 0),
        "zero target waits for the next vblank at startup");
    ok_bool_false(
        DxgkPresentCoreRefreshTargetShouldSignalImmediately(42, 0),
        "zero target always waits for the next vblank");
    ok_bool_true(
        DxgkPresentCoreRefreshTargetShouldSignalImmediately(42, 41),
        "passed nonzero target signals immediately");
    ok_bool_true(
        DxgkPresentCoreRefreshTargetShouldSignalImmediately(42, 42),
        "equal nonzero target signals immediately");
    ok_bool_false(
        DxgkPresentCoreRefreshTargetShouldSignalImmediately(42, 43),
        "future nonzero target remains pending");
}
#endif

static VOID
DxgkPresentQueueTestDmaGeometry(VOID)
{
    DXGK_PRESENT_DMA_GEOMETRY Geometry;
    UCHAR GuardedPrivateData[66];
    UCHAR GuardedAllocationList[26];
    SIZE_T AllocationListBytes;
    NTSTATUS Status;
    ULONG Index;

    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, 8192, 0, 64, 256, 256, 64, &Geometry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Geometry.DmaBufferSize, 8192);
    ok_eq_ulong(Geometry.DmaBufferPrivateDataSize, 64);
    ok_eq_ulong(Geometry.AllocationListSize, 256);
    ok_eq_ulong(Geometry.PatchLocationListSize, 64);
    ok_bool_true(Geometry.Declared, "context geometry remains declared");

    RtlFillMemory(GuardedPrivateData, sizeof(GuardedPrivateData), 0xa5);
    Status = DxgkPresentDmaCoreInitializePrivateData(
                 &GuardedPrivateData[1], 64);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(GuardedPrivateData[0], 0xa5);
    ok_eq_ulong(GuardedPrivateData[65], 0xa5);
    for (Index = 1; Index <= 64; ++Index)
        ok_eq_ulong(GuardedPrivateData[Index], 0);

    Status = DxgkPresentDmaCoreAllocationListBytes(
                 DXGK_PRESENT_DMA_MIN_ALLOCATIONS, 8, &AllocationListBytes);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_size(AllocationListBytes, 24);
    RtlFillMemory(GuardedAllocationList, sizeof(GuardedAllocationList), 0x5a);
    Status = DxgkPresentDmaCoreInitializeAllocationList(
                 &GuardedAllocationList[1], AllocationListBytes);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(GuardedAllocationList[0], 0x5a);
    ok_eq_ulong(GuardedAllocationList[25], 0x5a);
    for (Index = 1; Index <= 24; ++Index)
        ok_eq_ulong(GuardedAllocationList[Index], 0);

    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, 8192, 0, 0, 3, 2, 64, &Geometry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Geometry.DmaBufferPrivateDataSize, 0);
    Status = DxgkPresentDmaCoreInitializePrivateData(NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = DxgkPresentDmaCoreInitializePrivateData(
                 &GuardedPrivateData[1], 0);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    Status = DxgkPresentDmaCoreSelectGeometry(
                 FALSE, 0, 0, 0, 0, 0, 64, &Geometry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Geometry.DmaBufferSize, DXGK_PRESENT_DMA_COMPAT_BYTES);
    ok_eq_ulong(Geometry.DmaBufferPrivateDataSize, 0);
    ok_bool_false(Geometry.Declared, "missing legacy pInfo uses compatibility geometry");

    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, 0, 0, 0, 3, 2, 64, &Geometry);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, DXGK_PRESENT_DMA_MAX_BYTES + 1, 0, 0, 3, 2,
                 64, &Geometry);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, 8192, 0, DXGK_PRESENT_DMA_MAX_PRIVATE_BYTES + 1,
                 3, 2, 64, &Geometry);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, 8192, 1, 0, 3, 2, 64, &Geometry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Geometry.DmaBufferSegmentSet, 1);
    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, 65536, 2, 4096, 256, 682, 64, &Geometry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Geometry.DmaBufferSegmentSet, 2);
    ok_eq_ulong(Geometry.DmaBufferSize, 65536);
    ok_eq_ulong(Geometry.DmaBufferPrivateDataSize, 4096);
    ok_eq_ulong(Geometry.AllocationListSize, 256);
    ok_eq_ulong(Geometry.PatchLocationListSize, 64);
    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, 8192, 0, 0,
                 DXGK_PRESENT_DMA_MAX_ALLOCATIONS + 1, 2, 64, &Geometry);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, 12288, 0, 4512, 0, 0, 64, &Geometry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Geometry.AllocationListSize, DXGK_PRESENT_DMA_MIN_ALLOCATIONS);
    ok_eq_ulong(Geometry.DmaBufferPrivateDataSize, 4512);
    ok_eq_ulong(Geometry.PatchLocationListSize, 64);
    Status = DxgkPresentDmaCoreSelectGeometry(
                 TRUE, 8192, 0, 0, 1, 2, 64, &Geometry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Geometry.AllocationListSize, DXGK_PRESENT_DMA_MIN_ALLOCATIONS);
    Status = DxgkPresentDmaCoreAllocationListBytes(
                 DXGK_PRESENT_DMA_MIN_ALLOCATIONS,
                 (SIZE_T)MAXULONG_PTR,
                 &AllocationListBytes);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
}

static VOID
DxgkPresentQueueTestBindingCreatesOpen(VOID)
{
    ok_bool_true(DxgkPresentCoreBindingCreatesOpen(FALSE, TRUE), "the CDD device creates the open of a surface the graphics kernel made without a device");
    ok_bool_false(DxgkPresentCoreBindingCreatesOpen(TRUE, TRUE), "a surface with a creating device is only opened by the CDD device");
    ok_bool_false(DxgkPresentCoreBindingCreatesOpen(FALSE, FALSE), "another device only opens a surface the graphics kernel made");
    ok_bool_false(DxgkPresentCoreBindingCreatesOpen(TRUE, FALSE), "another device only opens a surface with a creating device");
}

static VOID
DxgkPresentQueueTestPostComposition(VOID)
{
    RECT SrcRect, DstRect;

    ok_bool_true(DxgkPresentCorePostCompositionRects(1920, 1080, &SrcRect, &DstRect), "a committed mode is described");
    ok_eq_long(SrcRect.left, 0L);
    ok_eq_long(SrcRect.top, 0L);
    ok_eq_long(SrcRect.right, 1920L);
    ok_eq_long(SrcRect.bottom, 1080L);
    ok_eq_long(DstRect.left, 0L);
    ok_eq_long(DstRect.top, 0L);
    ok_eq_long(DstRect.right, 1920L);
    ok_eq_long(DstRect.bottom, 1080L);
    ok_bool_false(DxgkPresentCorePostCompositionRects(0, 1080, &SrcRect, &DstRect), "no width, no post-composition");
    ok_bool_false(DxgkPresentCorePostCompositionRects(1920, 0, &SrcRect, &DstRect), "no height, no post-composition");
    ok_bool_false(DxgkPresentCorePostCompositionRects(0x80000000UL, 1080, &SrcRect, &DstRect), "a width beyond a RECT is refused");
}

static VOID
DxgkPresentQueueTestContract(VOID)
{
    static const RECT SourceSubRects[] =
    {
        { 10, 20, 35, 45 },
        { 60, 70, 110, 120 }
    };
    RECT SourceRect = { 10, 20, 110, 120 };
    RECT DestinationRect = { 200, 300, 400, 500 };
    RECT DestinationSubRects[RTL_NUMBER_OF(SourceSubRects)];
    RECT FractionalSourceRect = { 0, 0, 3, 3 };
    RECT FractionalDestinationRect = { 0, 0, 10, 10 };
    RECT FractionalSubRect = { 0, 0, 1, 1 };
    RECT InvalidSubRect = { 9, 20, 35, 45 };
    DXGK_PRESENT_SCANOUT_RETIRE_POLICY RetirePolicy;
    UINT OverlayHandle;
    NTSTATUS Status;

    RtlZeroMemory(DestinationSubRects, sizeof(DestinationSubRects));
    Status = DxgkPresentCoreMapSourceSubRects(
                 &SourceRect,
                 &DestinationRect,
                 SourceSubRects,
                 RTL_NUMBER_OF(SourceSubRects),
                 DestinationSubRects,
                 RTL_NUMBER_OF(DestinationSubRects));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_long(DestinationSubRects[0].left, 200);
    ok_eq_long(DestinationSubRects[0].top, 300);
    ok_eq_long(DestinationSubRects[0].right, 250);
    ok_eq_long(DestinationSubRects[0].bottom, 350);
    ok_eq_long(DestinationSubRects[1].left, 300);
    ok_eq_long(DestinationSubRects[1].top, 400);
    ok_eq_long(DestinationSubRects[1].right, 400);
    ok_eq_long(DestinationSubRects[1].bottom, 500);

    Status = DxgkPresentCoreMapSourceSubRects(
                 &FractionalSourceRect,
                 &FractionalDestinationRect,
                 &FractionalSubRect,
                 1,
                 DestinationSubRects,
                 RTL_NUMBER_OF(DestinationSubRects));
    ok_eq_hex(Status, STATUS_NOT_SUPPORTED);

    Status = DxgkPresentCoreMapSourceSubRects(
                 &SourceRect,
                 &DestinationRect,
                 &InvalidSubRect,
                 1,
                 DestinationSubRects,
                 RTL_NUMBER_OF(DestinationSubRects));
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);

    Status = DxgkPresentCoreMapSourceSubRects(
                 &SourceRect,
                 &DestinationRect,
                 SourceSubRects,
                 RTL_NUMBER_OF(SourceSubRects),
                 DestinationSubRects,
                 1);
    ok_eq_hex(Status, STATUS_NOT_SUPPORTED);

    DestinationSubRects[0] = DestinationRect;
    Status = DxgkPresentCoreCopyDestinationSubRects(
                 &DestinationRect,
                 DestinationSubRects,
                 1,
                 DestinationSubRects,
                 1);
    ok_eq_hex(Status, STATUS_SUCCESS);

    ok_bool_true(DxgkPresentCoreIsFullDestinationRegion(
                     &DestinationRect,
                     NULL,
                     0),
                 "implicit full destination");
    ok_bool_true(DxgkPresentCoreIsFullDestinationRegion(
                     &DestinationRect,
                     DestinationSubRects,
                     1),
                 "single explicit full destination");
    DestinationSubRects[0].right--;
    ok_bool_false(DxgkPresentCoreIsFullDestinationRegion(
                      &DestinationRect,
                      DestinationSubRects,
                      1),
                  "partial destination is not widened");

    OverlayHandle = 0x12345678;
    Status = DxgkPresentCoreCompleteUnsupportedOverlayCreate(
                 STATUS_SUCCESS,
                 &OverlayHandle);
    ok_eq_hex(Status, STATUS_NOT_SUPPORTED);
    ok_eq_ulong(OverlayHandle, 0);
    OverlayHandle = 0x12345678;
    Status = DxgkPresentCoreCompleteUnsupportedOverlayCreate(
                 STATUS_INVALID_HANDLE,
                 &OverlayHandle);
    ok_eq_hex(Status, STATUS_INVALID_HANDLE);
    ok_eq_ulong(OverlayHandle, 0);

    ok_bool_false(DxgkPresentCoreMpoV1Supported(
                      1300, TRUE, TRUE, FALSE, FALSE),
                  "internal miniport MPO is not a KMT MPO path");
    ok_bool_false(DxgkPresentCoreMpoV1Supported(
                      1200, TRUE, TRUE, TRUE, TRUE),
                  "MPO v1 query is unavailable below WDDM 1.3");
    ok_bool_true(DxgkPresentCoreMpoV1Supported(
                     1300, TRUE, TRUE, TRUE, TRUE),
                 "complete WDDM 1.3 MPO path");

    Status = DxgkPresentCoreEvaluateScanoutRetirement(
                 TRUE, FALSE, TRUE, FALSE, FALSE, &RetirePolicy);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_bool_false(RetirePolicy.RefreshSharedPrimary,
                  "flip does not refresh a destination");
    ok_bool_true(RetirePolicy.ProgramSource,
                 "flip programs its source after retirement");
    ok_bool_true(RetirePolicy.HoldSharedSurfaceRundown,
                 "flip keeps the VidPN generation stable");

    Status = DxgkPresentCoreEvaluateScanoutRetirement(
                 FALSE, TRUE, TRUE, TRUE, TRUE, &RetirePolicy);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_bool_true(RetirePolicy.RefreshSharedPrimary,
                 "blit or fill refreshes a shared-primary destination");
    ok_bool_false(RetirePolicy.ProgramSource,
                  "destination write does not flip its source");
    ok_bool_true(RetirePolicy.HoldSharedSurfaceRundown,
                 "shared-primary refresh keeps its generation stable");

    Status = DxgkPresentCoreEvaluateScanoutRetirement(
                 FALSE, TRUE, TRUE, TRUE, FALSE, &RetirePolicy);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_bool_false(RetirePolicy.RefreshSharedPrimary,
                  "ordinary destination needs no scanout refresh");
    ok_bool_false(RetirePolicy.ProgramSource,
                  "ordinary destination needs no source flip");
    ok_bool_false(RetirePolicy.HoldSharedSurfaceRundown,
                  "ordinary destination holds no shared-surface rundown");

    ok_bool_false(DxgkPresentCoreFlipImmediateMmIo(FALSE, 0x1200),
                  "a WDDM 1.2 miniport without the cap flips immediately in its DMA buffer");
    ok_bool_false(DxgkPresentCoreFlipImmediateMmIo(FALSE, 0x2300),
                  "a WDDM 2.3 miniport without the cap flips immediately in its DMA buffer");
    ok_bool_true(DxgkPresentCoreFlipImmediateMmIo(FALSE, 0x2400),
                 "a WDDM 2.4 miniport flips immediately through its source address");
    ok_bool_true(DxgkPresentCoreFlipImmediateMmIo(FALSE, 0x3200),
                 "a later miniport flips immediately through its source address");
    ok_bool_true(DxgkPresentCoreFlipImmediateMmIo(TRUE, 0x1200),
                 "a reported cap is kept below WDDM 2.4");
    ok_bool_true(DxgkPresentCoreFlipImmediateMmIo(TRUE, 0x3200),
                 "a reported cap is kept above WDDM 2.4");

    ok_bool_true(DxgkPresentCoreRetiredFlipProgramsSource(TRUE, FALSE, 0x1200),
                 "a retired flip of an MMIO vsync-flip miniport programs its source");
    ok_bool_true(DxgkPresentCoreRetiredFlipProgramsSource(FALSE, TRUE, 0x1200),
                 "a retired flip of an MMIO immediate-flip miniport programs its source");
    ok_bool_false(DxgkPresentCoreRetiredFlipProgramsSource(FALSE, FALSE, 0x1200),
                  "a WDDM 1.2 miniport without MMIO flips flipped in its DMA buffer");
    ok_bool_false(DxgkPresentCoreRetiredFlipProgramsSource(FALSE, FALSE, 0x1300),
                  "a WDDM 1.3 miniport without MMIO flips flipped in its DMA buffer");
    ok_bool_false(DxgkPresentCoreRetiredFlipProgramsSource(FALSE, FALSE, 0),
                  "a miniport that reports no WDDM version flipped in its DMA buffer");
    ok_bool_true(DxgkPresentCoreRetiredFlipProgramsSource(FALSE, FALSE, 0x2000),
                 "a WDDM 2 miniport without MMIO flips is still flipped at retirement");

    Status = DxgkPresentCoreEvaluateScanoutRetirement(
                 TRUE, FALSE, FALSE, FALSE, FALSE, &RetirePolicy);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Status = DxgkPresentCoreEvaluateScanoutRetirement(
                 TRUE, FALSE, TRUE, TRUE, FALSE, &RetirePolicy);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
}

static BOOLEAN NTAPI DxgkPresentQueueTestMatch(_In_ const VOID *OpaqueEntry, _In_opt_ PVOID OpaqueContext)
{
    const DXGK_PRESENT_QUEUE_TEST_ENTRY *Entry = OpaqueEntry;
    PDXGK_PRESENT_QUEUE_TEST_MATCH Match = OpaqueContext;

    if (KeGetCurrentIrql() != DISPATCH_LEVEL)
        InterlockedIncrement(&Match->Queue->MatchOutsideLock);
    return !((Match->Device != NULL && Entry->Device != Match->Device) || (Match->Context != NULL && Entry->Context != Match->Context));
}

static DXGK_PRESENT_QUEUE_TEST_ENTRY DxgkPresentQueueTestEntry(_In_ ULONG Id, _In_ PVOID Device, _In_ PVOID Context)
{
    DXGK_PRESENT_QUEUE_TEST_ENTRY Entry;

    RtlZeroMemory(&Entry, sizeof(Entry));
    Entry.Id = Id;
    Entry.Device = Device;
    Entry.Context = Context;
    return Entry;
}

static VOID DxgkPresentQueueTestInitialize(_Out_ PDXGK_PRESENT_QUEUE_TEST_QUEUE Queue)
{
    RtlZeroMemory(Queue, sizeof(*Queue));
    KeInitializeSpinLock(&Queue->Lock);
    Queue->BaseIrql = KeGetCurrentIrql();
}

static VOID DxgkPresentQueueTestEnqueue(_Inout_ PDXGK_PRESENT_QUEUE_TEST_QUEUE Queue, _In_ const DXGK_PRESENT_QUEUE_TEST_ENTRY *Entry)
{
    Queue->Entries[Queue->Tail] = *Entry;
    Queue->Tail = (Queue->Tail + 1) % DXGK_PRESENT_QUEUE_TEST_CAPACITY;
    Queue->Count++;
}

static DXGK_PRESENT_QUEUE_TEST_ENTRY DxgkPresentQueueTestPopFront(_Inout_ PDXGK_PRESENT_QUEUE_TEST_QUEUE Queue)
{
    DXGK_PRESENT_QUEUE_TEST_ENTRY Entry = Queue->Entries[Queue->Head];

    RtlZeroMemory(&Queue->Entries[Queue->Head], sizeof(Queue->Entries[Queue->Head]));
    Queue->Head = (Queue->Head + 1) % DXGK_PRESENT_QUEUE_TEST_CAPACITY;
    Queue->Count--;
    return Entry;
}

static VOID DxgkPresentQueueTestRelease(_Inout_ PDXGK_PRESENT_QUEUE_TEST_QUEUE Queue, _In_ const DXGK_PRESENT_QUEUE_TEST_ENTRY *Entry)
{
    if (KeGetCurrentIrql() != Queue->BaseIrql)
        InterlockedIncrement(&Queue->ReleaseInsideLock);
    Queue->ReleasedIds[Queue->ReleaseCount] = Entry->Id;
    Queue->ReleaseCount++;
}

static BOOLEAN DxgkPresentQueueTestRemove(_Inout_ PDXGK_PRESENT_QUEUE_TEST_QUEUE Queue, _In_opt_ PVOID Device, _In_opt_ PVOID Context)
{
    DXGK_PRESENT_QUEUE_TEST_ENTRY RemovedEntry;
    DXGK_PRESENT_QUEUE_TEST_MATCH Match;
    BOOLEAN Removed;

    RtlZeroMemory(&RemovedEntry, sizeof(RemovedEntry));
    Match.Queue = Queue;
    Match.Device = Device;
    Match.Context = Context;
    Removed = DxgkPresentQueueCoreRemove(&Queue->Lock, Queue->Entries, sizeof(Queue->Entries[0]), DXGK_PRESENT_QUEUE_TEST_CAPACITY, &Queue->Head, &Queue->Tail, &Queue->Count, DxgkPresentQueueTestMatch, &Match, &RemovedEntry);
    if (Removed)
        DxgkPresentQueueTestRelease(Queue, &RemovedEntry);
    return Removed;
}

static ULONG DxgkPresentQueueTestLogicalId(_In_ const DXGK_PRESENT_QUEUE_TEST_QUEUE *Queue, _In_ ULONG Offset)
{
    return Queue->Entries[(Queue->Head + Offset) % DXGK_PRESENT_QUEUE_TEST_CAPACITY].Id;
}

static VOID DxgkPresentQueueTestLimits(VOID)
{
    DXGK_PRESENT_LIMIT_CORE State;

    DxgkPresentLimitCoreInitialize(&State, 3);
    ok_eq_ulong(DxgkPresentLimitCoreGetLimit(&State), 3);
    ok_eq_ulong(DxgkPresentLimitCoreGetReserved(&State), 0);
    ok_eq_long(KeReadStateEvent(&State.AvailableEvent), 1);
    ok_bool_false(DxgkPresentLimitCoreIsReached(&State), "empty default limit is not reached");
    ok_bool_true(DxgkPresentLimitCoreTryReserve(&State), "first reservation succeeds");
    ok_bool_true(DxgkPresentLimitCoreTryReserve(&State), "second reservation succeeds");
    ok_bool_true(DxgkPresentLimitCoreTryReserve(&State), "third reservation succeeds");
    ok_bool_true(DxgkPresentLimitCoreIsReached(&State), "third reservation reaches default limit");
    ok_bool_false(DxgkPresentLimitCoreTryReserve(&State), "fourth reservation is rejected");
    ok_eq_long(KeReadStateEvent(&State.AvailableEvent), 0);
    ok_eq_ulong(DxgkPresentLimitCoreGetReserved(&State), 3);
    { NTSTATUS Observed = DxgkPresentLimitCoreSet(&State, 2, 3, 16); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_eq_ulong(DxgkPresentLimitCoreGetLimit(&State), 2);
    ok_bool_true(DxgkPresentLimitCoreIsReached(&State), "lowering below current reservations remains reached");
    DxgkPresentLimitCoreRelease(&State);
    ok_bool_true(DxgkPresentLimitCoreIsReached(&State), "count equal to lowered limit remains reached");
    ok_eq_long(KeReadStateEvent(&State.AvailableEvent), 0);
    DxgkPresentLimitCoreRelease(&State);
    ok_bool_false(DxgkPresentLimitCoreIsReached(&State), "release below limit reopens admission");
    ok_eq_long(KeReadStateEvent(&State.AvailableEvent), 1);
    ok_bool_true(DxgkPresentLimitCoreTryReserve(&State), "admission resumes below the lowered limit");
    ok_eq_long(KeReadStateEvent(&State.AvailableEvent), 0);
    { NTSTATUS Observed = DxgkPresentLimitCoreSet(&State, 0, 3, 16); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_eq_long(KeReadStateEvent(&State.AvailableEvent), 1);
    ok_eq_ulong(DxgkPresentLimitCoreGetLimit(&State), 3);
    { NTSTATUS Observed = DxgkPresentLimitCoreSet(&State, 17, 3, 16); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_eq_ulong(DxgkPresentLimitCoreGetLimit(&State), 17);
    { NTSTATUS Observed = DxgkPresentLimitCoreSet(&State, 0, 3, 16); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_eq_ulong(DxgkPresentLimitCoreGetLimit(&State), 3);
    DxgkPresentLimitCoreRelease(&State);
    DxgkPresentLimitCoreRelease(&State);
    ok_eq_ulong(DxgkPresentLimitCoreGetReserved(&State), 0);
}

static VOID DxgkPresentQueueTestLimitPerSource(VOID)
{
    PDXGK_DEVICE_PRESENT_LIMIT Limit;
    PDXGK_PRESENT_LIMIT_CORE First, Second;

    Limit = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Limit), 'LPxD');
    if (skip(Limit != NULL, "No memory for the limit\n"))
        return;
    DxgkDevicePresentLimitInitialize(Limit, 3);
    ok_eq_hex(DxgkDevicePresentLimitSet(Limit, 1, 3, 16), STATUS_SUCCESS);
    First = DxgkDevicePresentLimitForSource(Limit, 0);
    Second = DxgkDevicePresentLimitForSource(Limit, 1);
    ok_eq_ulong(DxgkPresentLimitCoreGetLimit(First), 1);
    ok_eq_ulong(DxgkPresentLimitCoreGetLimit(Second), 1);
    ok_bool_true(DxgkPresentLimitCoreTryReserve(First), "source 0 queues its frame");
    ok_bool_true(DxgkPresentLimitCoreIsReached(First), "source 0 is at the limit");
    ok_bool_false(DxgkPresentLimitCoreIsReached(Second), "source 1 is not at the limit");
    ok_eq_long(KeReadStateEvent(&Second->AvailableEvent), 1);
    ok_bool_true(DxgkPresentLimitCoreTryReserve(Second), "source 1 queues its frame while source 0 waits");
    ok_bool_false(DxgkPresentLimitCoreTryReserve(First), "source 0 cannot queue a second frame");
    ok_bool_false(DxgkPresentLimitCoreTryReserve(Second), "source 1 cannot queue a second frame");
    if (DxgkPresentLimitCoreGetReserved(Second) != 0)
        DxgkPresentLimitCoreRelease(Second);
    ok_bool_true(DxgkPresentLimitCoreIsReached(First), "a frame shown on source 1 leaves source 0 at the limit");
    ok_bool_false(DxgkPresentLimitCoreIsReached(Second), "a frame shown on source 1 frees source 1");
    ok_eq_long(KeReadStateEvent(&First->AvailableEvent), 0);
    ok_eq_long(KeReadStateEvent(&Second->AvailableEvent), 1);
    if (DxgkPresentLimitCoreGetReserved(First) != 0)
        DxgkPresentLimitCoreRelease(First);
    ok_bool_true(DxgkDevicePresentLimitForSource(Limit, MAXULONG) == DxgkDevicePresentLimitForSource(Limit, DXGK_PRESENT_LIMIT_SOURCES - 1),
                 "a source past the table shares the last entry");
    ExFreePoolWithTag(Limit, 'LPxD');
}

static VOID
DxgkPresentQueueTestCheckBltRects(
    _In_ ULONG SourceWidth,
    _In_ ULONG SourceHeight,
    _In_ ULONG ClientWidth,
    _In_ ULONG ClientHeight,
    _In_opt_ const RECT *SrcRect,
    _In_opt_ const RECT *DstRect,
    _In_ BOOLEAN Expected,
    _In_ const RECT *ExpectedSource,
    _In_ const RECT *ExpectedDestination)
{
    RECT Source = {0}, Destination = {0};
    BOOLEAN Result;

    Result = DxgkPresentCoreComputeBltRects(SourceWidth, SourceHeight, ClientWidth, ClientHeight,
                                            SrcRect, DstRect, &Source, &Destination);
    ok_eq_bool(Result, Expected);
    if (!Result || !Expected)
        return;
    ok(RtlEqualMemory(&Source, ExpectedSource, sizeof(Source)),
       "Source (%ld,%ld,%ld,%ld), expected (%ld,%ld,%ld,%ld)\n", Source.left, Source.top, Source.right,
       Source.bottom, ExpectedSource->left, ExpectedSource->top, ExpectedSource->right, ExpectedSource->bottom);
    ok(RtlEqualMemory(&Destination, ExpectedDestination, sizeof(Destination)),
       "Destination (%ld,%ld,%ld,%ld), expected (%ld,%ld,%ld,%ld)\n", Destination.left, Destination.top,
       Destination.right, Destination.bottom, ExpectedDestination->left, ExpectedDestination->top,
       ExpectedDestination->right, ExpectedDestination->bottom);
}

static VOID
DxgkPresentQueueTestBltRects(VOID)
{
    static const RECT Full = {0, 0, 1024, 768};
    static const RECT Client = {0, 0, 800, 600};
    static const RECT ClientSource = {0, 0, 800, 600};
    static const RECT WideSource = {0, 0, 200, 100};
    static const RECT SmallSurface = {0, 0, 100, 100};
    static const RECT HalfWide = {0, 0, 200, 100};
    static const RECT OffClient = {800, 0, 900, 10};
    static const RECT OffSurface = {200, 0, 300, 10};
    static const RECT BothSource = {0, 0, 100, 100};
    static const RECT BothDestination = {0, 0, 200, 200};
    static const RECT BothClipped = {0, 0, 150, 150};
    static const RECT BothBack = {0, 0, 75, 75};

    DxgkPresentQueueTestCheckBltRects(1024, 768, 800, 600, NULL, NULL, TRUE, &Full, &Client);
    DxgkPresentQueueTestCheckBltRects(1024, 768, 800, 600, &ClientSource, NULL, TRUE, &ClientSource, &Client);
    DxgkPresentQueueTestCheckBltRects(100, 100, 400, 100, &WideSource, NULL, TRUE, &SmallSurface, &HalfWide);
    DxgkPresentQueueTestCheckBltRects(1024, 768, 800, 600, NULL, &Full, TRUE, &ClientSource, &Client);
    DxgkPresentQueueTestCheckBltRects(1024, 768, 800, 600, NULL, &OffClient, FALSE, NULL, NULL);
    DxgkPresentQueueTestCheckBltRects(100, 100, 100, 100, &OffSurface, NULL, FALSE, NULL, NULL);
    DxgkPresentQueueTestCheckBltRects(100, 100, 150, 150, &BothSource, &BothDestination, TRUE, &BothBack, &BothClipped);
    DxgkPresentQueueTestCheckBltRects(0, 768, 800, 600, NULL, NULL, FALSE, NULL, NULL);
    DxgkPresentQueueTestCheckBltRects(1024, 768, 0, 600, NULL, NULL, FALSE, NULL, NULL);
}

static VOID
TestVBlankWaitResult(VOID)
{
    ok_eq_ulonglong(DXGK_VBLANK_WAIT_TIMEOUT_100NS, 800000ULL);
    ok_eq_hex(DxgkPresentVBlankWaitResult(TRUE), STATUS_SUCCESS);
    ok_eq_hex(DxgkPresentVBlankWaitResult(FALSE), STATUS_TIMEOUT);
    ok_eq_hex(DxgkPresentVBlankSourceStatus(TRUE, TRUE, TRUE), STATUS_SUCCESS);
    ok_eq_hex(DxgkPresentVBlankSourceStatus(TRUE, TRUE, FALSE), STATUS_SUCCESS);
    ok_eq_hex(DxgkPresentVBlankSourceStatus(TRUE, FALSE, TRUE), STATUS_GRAPHICS_PRESENT_OCCLUDED);
    ok_eq_hex(DxgkPresentVBlankSourceStatus(TRUE, FALSE, FALSE), STATUS_GRAPHICS_PRESENT_OCCLUDED);
    ok_eq_hex(DxgkPresentVBlankSourceStatus(FALSE, TRUE, TRUE), STATUS_SUCCESS);
    ok_eq_hex(DxgkPresentVBlankSourceStatus(FALSE, FALSE, FALSE), STATUS_GRAPHICS_PRESENT_OCCLUDED);
    ok_eq_bool(DxgkPresentVBlankSourceSynthesized(TRUE, TRUE, TRUE), FALSE);
    ok_eq_bool(DxgkPresentVBlankSourceSynthesized(TRUE, TRUE, FALSE), TRUE);
    ok_eq_bool(DxgkPresentVBlankSourceSynthesized(FALSE, TRUE, TRUE), TRUE);
    ok_eq_bool(DxgkPresentVBlankSourceSynthesized(FALSE, TRUE, FALSE), TRUE);
    ok_eq_bool(DxgkPresentVBlankSourceSynthesized(TRUE, FALSE, FALSE), FALSE);
    ok_eq_bool(DxgkPresentVBlankSourceSynthesized(FALSE, FALSE, TRUE), FALSE);
    ok_eq_ulonglong(DxgkPresentVBlankSynthesizedPeriod(60000, 1000), 166666ULL);
    ok_eq_ulonglong(DxgkPresentVBlankSynthesizedPeriod(60, 1), 166666ULL);
    ok_eq_ulonglong(DxgkPresentVBlankSynthesizedPeriod(144, 1), 69444ULL);
    ok_eq_ulonglong(DxgkPresentVBlankSynthesizedPeriod(0, 1), 166666ULL);
    ok_eq_ulonglong(DxgkPresentVBlankSynthesizedPeriod(60, 0), 166666ULL);
    ok_eq_ulonglong(DxgkPresentVBlankSynthesizedPeriod(1, 1), DXGK_VBLANK_WAIT_TIMEOUT_100NS);
}

/* A synchronized frame shown through another adapter waits for its v-blank in the queue, not in the presenter. */
static VOID
TestCrossAdapterPresent(VOID)
{
    DXGK_PRESENT_LIMIT_CORE Limit;
    ULONG Interval;

    ok_eq_ulong(DxgkPresentCrossAdapterAction(0, TRUE), DxgkCrossPresentCopy);
    ok_eq_ulong(DxgkPresentCrossAdapterAction(0, FALSE), DxgkCrossPresentCopy);
    for (Interval = 1; Interval <= 4; ++Interval)
    {
        ok_eq_ulong(DxgkPresentCrossAdapterAction(Interval, TRUE), DxgkCrossPresentQueue);
        ok_eq_ulong(DxgkPresentCrossAdapterAction(Interval, FALSE), DxgkCrossPresentCopyThenWait);
        ok_eq_bool(DxgkPresentIntervalElapsed(100 + Interval - 1, 100, Interval), FALSE);
        ok_eq_bool(DxgkPresentIntervalElapsed(100 + Interval, 100, Interval), TRUE);
        ok_eq_bool(DxgkPresentIntervalElapsed(1000, 100, Interval), TRUE);
    }
    ok_eq_bool(DxgkPresentIntervalElapsed(100, 100, 0), TRUE);

    /* The second frame is admitted only once the first one left the queue */
    DxgkPresentLimitCoreInitialize(&Limit, DXGK_CROSS_PRESENT_QUEUE_LIMIT);
    ok_eq_bool(DxgkPresentLimitCoreTryReserve(&Limit), TRUE);
    ok_eq_bool(DxgkPresentLimitCoreTryReserve(&Limit), FALSE);
    ok_eq_long(KeReadStateEvent(&Limit.AvailableEvent), 0L);
    DxgkPresentLimitCoreRelease(&Limit);
    ok(KeReadStateEvent(&Limit.AvailableEvent) != 0, "the presenter is not woken\n");
    ok_eq_bool(DxgkPresentLimitCoreTryReserve(&Limit), TRUE);
    DxgkPresentLimitCoreRelease(&Limit);
}

static VOID
TestAdapterStartDeferral(VOID)
{
    ok_eq_ulong(DXGK_START_CORE_SERVICE_DEMAND_START, 3UL);
    ok_eq_bool(DxgkStartCoreDefersToSession(FALSE, 3, FALSE), TRUE);
    ok_eq_bool(DxgkStartCoreDefersToSession(FALSE, 4, FALSE), TRUE);
    ok_eq_bool(DxgkStartCoreDefersToSession(FALSE, 3, TRUE), FALSE);
    ok_eq_bool(DxgkStartCoreDefersToSession(TRUE, 3, FALSE), FALSE);
    ok_eq_bool(DxgkStartCoreDefersToSession(FALSE, 0, FALSE), FALSE);
    ok_eq_bool(DxgkStartCoreDefersToSession(FALSE, 1, FALSE), FALSE);
    ok_eq_bool(DxgkStartCoreDefersToSession(FALSE, 2, FALSE), FALSE);
}

static VOID
TestSeededPathCount(VOID)
{
    ok_eq_ulong(DxgkVidPnCoreSeededPathCount(TRUE, 1, 1), 1UL);
    ok_eq_ulong(DxgkVidPnCoreSeededPathCount(TRUE, 8, 8), 1UL);
    ok_eq_ulong(DxgkVidPnCoreSeededPathCount(TRUE, 2, 8), 1UL);
    ok_eq_ulong(DxgkVidPnCoreSeededPathCount(FALSE, 1, 1), 0UL);
    ok_eq_ulong(DxgkVidPnCoreSeededPathCount(FALSE, 8, 8), 0UL);
    ok_eq_ulong(DxgkVidPnCoreSeededPathCount(TRUE, 0, 8), 0UL);
    ok_eq_ulong(DxgkVidPnCoreSeededPathCount(TRUE, 8, 0), 0UL);
}

static VOID
TestDisplayOnlyDesktopMode(VOID)
{
    ok_eq_bool(DxgkVidPnCoreDisplayOnlyTakesLargestSource(0), TRUE);
    ok_eq_bool(DxgkVidPnCoreDisplayOnlyTakesLargestSource(1), TRUE);
    ok_eq_bool(DxgkVidPnCoreDisplayOnlyTakesLargestSource(2), FALSE);
    ok_eq_bool(DxgkVidPnCoreDisplayOnlyTakesLargestSource(28), FALSE);
}

static VOID
TestPresentSource(VOID)
{
    ok_eq_ulong(DxgkPresentCoreResolveSource(TRUE, FALSE, 0, TRUE, 1), 1UL);
    ok_eq_ulong(DxgkPresentCoreResolveSource(TRUE, FALSE, 0, TRUE, 15), 15UL);
    ok_eq_ulong(DxgkPresentCoreResolveSource(TRUE, FALSE, 3, TRUE, 1), 1UL);
    ok_eq_ulong(DxgkPresentCoreResolveSource(TRUE, FALSE, 1, TRUE, 0), 0UL);
    ok_eq_ulong(DxgkPresentCoreResolveSource(TRUE, FALSE, 1, FALSE, MAXULONG), 0UL);
    ok_eq_ulong(DxgkPresentCoreResolveSource(TRUE, TRUE, 2, TRUE, 1), 2UL);
    ok_eq_ulong(DxgkPresentCoreResolveSource(FALSE, FALSE, 1, TRUE, 1), 0UL);
    ok_eq_ulong(DxgkPresentCoreResolveSource(FALSE, TRUE, 1, TRUE, 0), 1UL);
}

static VOID
TestFlipSourceMode(VOID)
{
    ok_bool_true(DxgkPresentCoreFlipTakesSourceMode(TRUE, FALSE, FALSE, TRUE), "a primary is shown at the mode of its source");
    ok_bool_true(DxgkPresentCoreFlipTakesSourceMode(TRUE, FALSE, TRUE, FALSE), "a compositor frame is shown at the mode of its output");
    ok_bool_false(DxgkPresentCoreFlipTakesSourceMode(TRUE, FALSE, FALSE, FALSE), "the source may belong to another adapter");
    ok_bool_false(DxgkPresentCoreFlipTakesSourceMode(TRUE, TRUE, FALSE, TRUE), "the desktop source keeps the committed size");
    ok_bool_false(DxgkPresentCoreFlipTakesSourceMode(FALSE, FALSE, FALSE, TRUE), "a blt is not scanned out");
}

static VOID
TestScanoutSize(VOID)
{
    static const RECT GivenSrc = { 10, 20, 650, 500 };
    static const RECT GivenDst = { 0, 0, 1280, 960 };
    RECT SrcRect;
    RECT DstRect;
    ULONG Width;
    ULONG Height;

    ok_eq_hex(DxgkPresentCoreScanoutSize(TRUE, FALSE, 3840, 2160, FALSE, 0, 0, &Width, &Height), STATUS_SUCCESS);
    ok_eq_ulong(Width, 3840UL);
    ok_eq_ulong(Height, 2160UL);

    ok_eq_hex(DxgkPresentCoreScanoutSize(FALSE, FALSE, 3840, 2160, TRUE, 1920, 1080, &Width, &Height), STATUS_SUCCESS);
    ok_eq_ulong(Width, 1920UL);
    ok_eq_ulong(Height, 1080UL);
    DxgkPresentCoreDefaultRect(FALSE, &GivenSrc, Width, Height, &SrcRect);
    DxgkPresentCoreDefaultRect(FALSE, &GivenDst, Width, Height, &DstRect);
    ok_eq_long(SrcRect.left, 0L);
    ok_eq_long(SrcRect.top, 0L);
    ok_eq_long(SrcRect.right, 1920L);
    ok_eq_long(SrcRect.bottom, 1080L);
    ok_bool_true(DxgkPresentCoreRectEqual(&SrcRect, &DstRect), "a flip without rectangles covers the mode of its source");
    ok_bool_true(DxgkPresentCorePostCompositionRects(Width, Height, &SrcRect, &DstRect), "the post-composition takes the same mode");
    ok_eq_long(DstRect.right, 1920L);
    ok_eq_long(DstRect.bottom, 1080L);

    DxgkPresentCoreDefaultRect(TRUE, &GivenSrc, Width, Height, &SrcRect);
    DxgkPresentCoreDefaultRect(TRUE, &GivenDst, Width, Height, &DstRect);
    ok_bool_true(DxgkPresentCoreRectEqual(&SrcRect, &GivenSrc), "a given source rectangle is kept");
    ok_bool_true(DxgkPresentCoreRectEqual(&DstRect, &GivenDst), "a given destination rectangle is kept");

    ok_eq_hex(DxgkPresentCoreScanoutSize(FALSE, TRUE, 3840, 2160, TRUE, 2560, 1440, &Width, &Height), STATUS_SUCCESS);
    ok_eq_ulong(Width, 2560UL);
    ok_eq_ulong(Height, 1440UL);

    ok_eq_hex(DxgkPresentCoreScanoutSize(FALSE, FALSE, 3840, 2160, FALSE, 0, 0, &Width, &Height), STATUS_GRAPHICS_PRESENT_OCCLUDED);
    ok_eq_ulong(Width, 0UL);
    ok_eq_ulong(Height, 0UL);
    ok_eq_hex(DxgkPresentCoreScanoutSize(FALSE, FALSE, 3840, 2160, TRUE, 1920, 0, &Width, &Height), STATUS_GRAPHICS_PRESENT_OCCLUDED);
    ok_eq_ulong(Width, 0UL);
    ok_eq_ulong(Height, 0UL);
    ok_eq_hex(DxgkPresentCoreScanoutSize(FALSE, TRUE, 3840, 2160, FALSE, 0, 0, &Width, &Height), STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE);
    ok_eq_ulong(Width, 0UL);
    ok_eq_ulong(Height, 0UL);
}

static VOID
TestSourceFormatRank(VOID)
{
    ok_eq_ulong(DXGK_VIDPN_CORE_FORMAT_A8R8G8B8, 21UL);
    ok_eq_ulong(DXGK_VIDPN_CORE_FORMAT_X8R8G8B8, 22UL);
    ok_eq_ulong(DxgkVidPnCoreSourceFormatRank(21), 0UL);
    ok_eq_ulong(DxgkVidPnCoreSourceFormatRank(22), 1UL);
    ok_eq_ulong(DxgkVidPnCoreSourceFormatRank(32), 2UL);
    ok_eq_ulong(DxgkVidPnCoreSourceFormatRank(23), 2UL);
    ok_eq_ulong(DxgkVidPnCoreSourceFormatRank(0), 2UL);
}

static
VOID
DxgkPresentQueueTestContextless(VOID)
{
    ok_bool_true(DxgkPresentCoreContextless(TRUE, FALSE), "a contextless miniport flips without a context");
    ok_bool_false(DxgkPresentCoreContextless(TRUE, TRUE), "a blt keeps the context whose DMA buffer it writes");
    ok_bool_false(DxgkPresentCoreContextless(FALSE, FALSE), "a miniport without the cap flips through its context");
    ok_bool_false(DxgkPresentCoreContextless(FALSE, TRUE), "a miniport without the cap blts through its context");
}

static VOID
TestGdiCommandDdi(VOID)
{
    static const struct
    {
        BOOLEAN VirtualAddressing;
        BOOLEAN HasRenderKm;
        BOOLEAN HasRenderGdi;
        DXGK_PRESENT_GDI_COMMAND_DDI Expected;
    } Cases[] =
    {
        { FALSE, FALSE, FALSE, DxgkPresentGdiCommandDdiNone },
        { FALSE, TRUE, FALSE, DxgkPresentGdiCommandDdiRenderKm },
        { FALSE, FALSE, TRUE, DxgkPresentGdiCommandDdiNone },
        { FALSE, TRUE, TRUE, DxgkPresentGdiCommandDdiRenderKm },
        { TRUE, FALSE, FALSE, DxgkPresentGdiCommandDdiNone },
        { TRUE, TRUE, FALSE, DxgkPresentGdiCommandDdiNone },
        { TRUE, FALSE, TRUE, DxgkPresentGdiCommandDdiRenderGdi },
        { TRUE, TRUE, TRUE, DxgkPresentGdiCommandDdiRenderGdi },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); ++Index)
    {
        DXGK_PRESENT_GDI_COMMAND_DDI Observed = DxgkPresentCoreGdiCommandDdi(Cases[Index].VirtualAddressing,
                                                                             Cases[Index].HasRenderKm,
                                                                             Cases[Index].HasRenderGdi);
        ok_eq_int(Observed, Cases[Index].Expected);
    }
}

static VOID
TestClipToScreen(VOID)
{
    static const RECT Screen = { 0, 0, 1000, 800 };
    static const struct
    {
        RECT Source, Destination;
        RECT Rects[2];
        ULONG RectCount;
        BOOLEAN Shown;
        RECT ClippedSource, ClippedDestination;
        RECT ClippedRects[2];
        ULONG ClippedCount;
    } Cases[] =
    {
        { { MINLONG, MINLONG, MAXLONG, MAXLONG }, { MINLONG, MINLONG, MAXLONG, MAXLONG },
          { { MINLONG, MINLONG, MAXLONG, MAXLONG } }, 1,
          TRUE, { 0, 0, 1000, 800 }, { 0, 0, 1000, 800 }, { { 0, 0, 1000, 800 } }, 1 },
        { { MINLONG, MINLONG, MAXLONG, MAXLONG }, { MINLONG, MINLONG, MAXLONG - 1, MAXLONG - 1 },
          { { MINLONG, MINLONG, MAXLONG, MAXLONG } }, 1,
          TRUE, { 0, 0, 1001, 801 }, { 0, 0, 1000, 800 }, { { 0, 0, 1000, 800 } }, 1 },
        { { 0, 0, 200, 100 }, { 100, 50, 300, 150 }, { { 100, 50, 300, 120 }, { 100, 120, 250, 150 } }, 2,
          TRUE, { 0, 0, 200, 100 }, { 100, 50, 300, 150 }, { { 100, 50, 300, 120 }, { 100, 120, 250, 150 } }, 2 },
        { { 0, 0, 200, 100 }, { -50, -20, 150, 80 }, { { 0, 0, 150, 80 } }, 1,
          TRUE, { 50, 20, 200, 100 }, { 0, 0, 150, 80 }, { { 0, 0, 150, 80 } }, 1 },
        { { 10, 10, 210, 110 }, { 900, 750, 1100, 850 }, { { 900, 750, 1000, 800 } }, 1,
          TRUE, { 10, 10, 110, 60 }, { 900, 750, 1000, 800 }, { { 900, 750, 1000, 800 } }, 1 },
        { { 0, 0, 100, 100 }, { -100, 0, 100, 200 }, { { 0, 0, 100, 200 } }, 1,
          TRUE, { 50, 0, 100, 100 }, { 0, 0, 100, 200 }, { { 0, 0, 100, 200 } }, 1 },
        { { 0, 0, 100, 100 }, { 0, 0, 100, 100 }, { { 200, 200, 300, 300 }, { 50, 50, 150, 150 } }, 2,
          TRUE, { 0, 0, 100, 100 }, { 0, 0, 100, 100 }, { { 50, 50, 100, 100 } }, 1 },
        { { 0, 0, 100, 100 }, { 0, 0, 100, 100 }, { { 0 } }, 0, FALSE },
        { { 0, 0, 100, 100 }, { 1000, 0, 1100, 100 }, { { 1000, 0, 1100, 100 } }, 1, FALSE },
        { { 0, 0, 0, 100 }, { 0, 0, 100, 100 }, { { 0, 0, 100, 100 } }, 1, FALSE },
        { { 0, 0, 100, 100 }, { 100, 100, 0, 0 }, { { 0, 0, 100, 100 } }, 1, FALSE },
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); ++Index)
    {
        RECT Source = Cases[Index].Source, Destination = Cases[Index].Destination;
        RECT Rects[2] = { Cases[Index].Rects[0], Cases[Index].Rects[1] };
        ULONG RectCount = Cases[Index].RectCount;

        ok(DxgkPresentCoreClipToScreen(&Source, &Destination, &Screen, Rects, &RectCount) == Cases[Index].Shown,
           "case %lu\n", Index);
        if (!Cases[Index].Shown)
            continue;
        ok(DxgkPresentCoreRectEqual(&Source, &Cases[Index].ClippedSource), "case %lu source (%ld,%ld)-(%ld,%ld)\n",
           Index, Source.left, Source.top, Source.right, Source.bottom);
        ok(DxgkPresentCoreRectEqual(&Destination, &Cases[Index].ClippedDestination), "case %lu destination (%ld,%ld)-(%ld,%ld)\n",
           Index, Destination.left, Destination.top, Destination.right, Destination.bottom);
        ok_eq_ulong(RectCount, Cases[Index].ClippedCount);
        ok(RtlEqualMemory(Rects, Cases[Index].ClippedRects, Cases[Index].ClippedCount * sizeof(Rects[0])),
           "case %lu rectangles\n", Index);
    }
}

static
VOID
TestFlipWaitStatus(VOID)
{
    /* A flip that the miniport has not seen yet is dropped with its presenter */
    ok_eq_hex(DxgkFlipCoreWaitStatus(FALSE, FALSE, FALSE), STATUS_SUCCESS);
    ok_eq_hex(DxgkFlipCoreWaitStatus(FALSE, FALSE, TRUE), STATUS_DEVICE_REMOVED);
    ok_eq_hex(DxgkFlipCoreWaitStatus(FALSE, TRUE, FALSE), STATUS_DEVICE_REMOVED);

    /* One that it was given reaches the screen, and only the end of the adapter stops the wait */
    ok_eq_hex(DxgkFlipCoreWaitStatus(TRUE, FALSE, FALSE), STATUS_SUCCESS);
    ok_eq_hex(DxgkFlipCoreWaitStatus(TRUE, FALSE, TRUE), STATUS_SUCCESS);
    ok_eq_hex(DxgkFlipCoreWaitStatus(TRUE, TRUE, FALSE), STATUS_DEVICE_REMOVED);
    ok_eq_hex(DxgkFlipCoreWaitStatus(TRUE, TRUE, TRUE), STATUS_DEVICE_REMOVED);
}

/* A flip that fails closes the queue of its source. A mode set starts the source
 * again, so it opens the queue; the failure of an older mode never outlives it. */
static VOID TestFaultEndsWithModeSet(VOID)
{
    DXGK_FLIP_FAULT_CORE Fault;

    RtlZeroMemory(&Fault, sizeof(Fault));
    ok_bool_false(DxgkFlipCoreFaultSuperseded(&Fault, 0), "an open queue has nothing to end");
    ok_bool_false(DxgkFlipCoreFaultSuperseded(&Fault, 1), "a mode set leaves an open queue alone");

    DxgkFlipCoreRecordFault(&Fault, STATUS_IO_TIMEOUT, 3);
    ok_eq_hex(Fault.Status, STATUS_IO_TIMEOUT);
    ok_bool_false(DxgkFlipCoreFaultSuperseded(&Fault, 3), "the mode of the failed flip stays closed");
    ok_bool_true(DxgkFlipCoreFaultSuperseded(&Fault, 4), "the next mode set ends the fault");
    ok_bool_true(DxgkFlipCoreFaultSuperseded(&Fault, 7), "so do several");

    /* The flip was armed under mode set 4 and timed out after mode set 5. */
    RtlZeroMemory(&Fault, sizeof(Fault));
    DxgkFlipCoreRecordFault(&Fault, STATUS_IO_TIMEOUT, 4);
    ok_bool_true(DxgkFlipCoreFaultSuperseded(&Fault, 5), "a mode set during the wait counts");

    /* The first flip of the new mode fails too: closed again until another mode set. */
    RtlZeroMemory(&Fault, sizeof(Fault));
    DxgkFlipCoreRecordFault(&Fault, STATUS_UNSUCCESSFUL, 5);
    ok_bool_false(DxgkFlipCoreFaultSuperseded(&Fault, 5), "a failure in the new mode closes the queue again");
    ok_bool_true(DxgkFlipCoreFaultSuperseded(&Fault, 6), "until the next mode set");
}

static VOID
TestFlipToOtherAdapter(VOID)
{
    ok_bool_true(DxgkPresentCoreFlipMayTargetOtherAdapter(TRUE, FALSE, TRUE), "a compositor output flip may belong to another adapter");
    ok_bool_false(DxgkPresentCoreFlipMayTargetOtherAdapter(TRUE, TRUE, TRUE), "a flip to a destination allocation stays on this adapter");
    ok_bool_false(DxgkPresentCoreFlipMayTargetOtherAdapter(TRUE, FALSE, FALSE), "a flip without a window stays on this adapter");
    ok_bool_false(DxgkPresentCoreFlipMayTargetOtherAdapter(FALSE, FALSE, TRUE), "a blt takes the window path");
}

START_TEST(DxgkPresentQueue)
{
    PVOID DeviceA = (PVOID)(ULONG_PTR)0x1000;
    PVOID DeviceB = (PVOID)(ULONG_PTR)0x2000;
    PVOID DeviceC = (PVOID)(ULONG_PTR)0x3000;
    PVOID DeviceD = (PVOID)(ULONG_PTR)0x4000;
    PVOID ContextX = (PVOID)(ULONG_PTR)0x5000;
    PVOID ContextY = (PVOID)(ULONG_PTR)0x6000;
    PVOID ContextZ = (PVOID)(ULONG_PTR)0x7000;
    DXGK_PRESENT_QUEUE_TEST_QUEUE Queue;
    DXGK_PRESENT_QUEUE_TEST_ENTRY Entry;
    ULONG Index;

    TestGdiCommandDdi();
    TestClipToScreen();
    TestVBlankWaitResult();
    TestCrossAdapterPresent();
    TestAdapterStartDeferral();
    TestPresentSource();
    TestFlipSourceMode();
    TestScanoutSize();
    TestSeededPathCount();
    TestDisplayOnlyDesktopMode();
    TestSourceFormatRank();
    TestFlipToOtherAdapter();

#if (REACTOS_WDDM_TARGET_LEVEL >= 1200)
    DxgkPresentQueueTestRefreshTargets();
#endif
    DxgkPresentQueueTestExecutionOrder();
    DxgkPresentQueueTestDmaGeometry();
    DxgkPresentQueueTestContract();
    DxgkPresentQueueTestBindingCreatesOpen();
    DxgkPresentQueueTestPostComposition();
    DxgkPresentQueueTestBltRects();
    DxgkPresentQueueTestLimits();
    DxgkPresentQueueTestLimitPerSource();

    DxgkPresentQueueTestInitialize(&Queue);
    Entry = DxgkPresentQueueTestEntry(1, DeviceA, ContextX);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestEntry(2, DeviceB, ContextY);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestEntry(3, DeviceA, ContextX);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestEntry(4, DeviceB, ContextY);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestPopFront(&Queue);
    ok_eq_ulong(Entry.Id, 1);
    Entry = DxgkPresentQueueTestPopFront(&Queue);
    ok_eq_ulong(Entry.Id, 2);
    Entry = DxgkPresentQueueTestEntry(5, DeviceC, ContextZ);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestEntry(6, DeviceD, ContextX);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);

    ok_eq_ulong(Queue.Head, 2);
    ok_eq_ulong(Queue.Tail, 1);
    ok_eq_ulong(Queue.Count, 4);
    ok_eq_ulong(DxgkPresentQueueTestLogicalId(&Queue, 0), 3);
    ok_eq_ulong(DxgkPresentQueueTestLogicalId(&Queue, 1), 4);
    ok_eq_ulong(DxgkPresentQueueTestLogicalId(&Queue, 2), 5);
    ok_eq_ulong(DxgkPresentQueueTestLogicalId(&Queue, 3), 6);

    ok_bool_true(DxgkPresentQueueTestRemove(&Queue, DeviceC, NULL), "remove wrapped middle entry by device");
    ok_eq_ulong(Queue.Head, 2);
    ok_eq_ulong(Queue.Tail, 0);
    ok_eq_ulong(Queue.Count, 3);
    ok_eq_ulong(DxgkPresentQueueTestLogicalId(&Queue, 0), 3);
    ok_eq_ulong(DxgkPresentQueueTestLogicalId(&Queue, 1), 4);
    ok_eq_ulong(DxgkPresentQueueTestLogicalId(&Queue, 2), 6);
    ok_eq_ulong(Queue.ReleasedIds[0], 5);

    ok_bool_false(DxgkPresentQueueTestRemove(&Queue, DeviceA, ContextY), "combined device/context mismatch must not remove");
    ok_eq_ulong(Queue.Head, 2);
    ok_eq_ulong(Queue.Tail, 0);
    ok_eq_ulong(Queue.Count, 3);

    ok_bool_true(DxgkPresentQueueTestRemove(&Queue, NULL, ContextX), "remove first matching context while preserving order");
    ok_eq_ulong(Queue.Head, 2);
    ok_eq_ulong(Queue.Tail, 4);
    ok_eq_ulong(Queue.Count, 2);
    ok_eq_ulong(DxgkPresentQueueTestLogicalId(&Queue, 0), 4);
    ok_eq_ulong(DxgkPresentQueueTestLogicalId(&Queue, 1), 6);
    ok_eq_ulong(Queue.ReleasedIds[1], 3);

    ok_bool_true(DxgkPresentQueueTestRemove(&Queue, DeviceB, ContextY), "remove exact device/context match");
    ok_bool_true(DxgkPresentQueueTestRemove(&Queue, NULL, NULL), "remove final remaining entry");
    ok_bool_false(DxgkPresentQueueTestRemove(&Queue, NULL, NULL), "empty queue removal must fail");
    ok_eq_ulong(Queue.Head, 2);
    ok_eq_ulong(Queue.Tail, 2);
    ok_eq_ulong(Queue.Count, 0);
    ok_eq_ulong(Queue.ReleaseCount, 4);
    ok_eq_ulong(Queue.ReleasedIds[0], 5);
    ok_eq_ulong(Queue.ReleasedIds[1], 3);
    ok_eq_ulong(Queue.ReleasedIds[2], 4);
    ok_eq_ulong(Queue.ReleasedIds[3], 6);
    ok_eq_long(InterlockedCompareExchange(&Queue.MatchOutsideLock, 0, 0), 0);
    ok_eq_long(InterlockedCompareExchange(&Queue.ReleaseInsideLock, 0, 0), 0);
    for (Index = 0; Index < DXGK_PRESENT_QUEUE_TEST_CAPACITY; ++Index)
    {
        ok_eq_ulong(Queue.Entries[Index].Id, 0);
        ok_eq_pointer(Queue.Entries[Index].Device, NULL);
        ok_eq_pointer(Queue.Entries[Index].Context, NULL);
    }

    DxgkPresentQueueTestInitialize(&Queue);
    Entry = DxgkPresentQueueTestEntry(11, DeviceA, ContextX);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestEntry(12, DeviceB, ContextY);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestEntry(13, DeviceA, ContextX);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestEntry(14, DeviceB, ContextY);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestPopFront(&Queue);
    ok_eq_ulong(Entry.Id, 11);
    Entry = DxgkPresentQueueTestPopFront(&Queue);
    ok_eq_ulong(Entry.Id, 12);
    Entry = DxgkPresentQueueTestEntry(15, DeviceC, ContextZ);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    Entry = DxgkPresentQueueTestEntry(16, DeviceD, ContextX);
    DxgkPresentQueueTestEnqueue(&Queue, &Entry);
    ok_eq_ulong(Queue.Head, 2);
    ok_eq_ulong(Queue.Tail, 1);
    ok_eq_ulong(Queue.Count, 4);
    ok_bool_true(DxgkPresentQueueTestRemove(&Queue, NULL, NULL), "cancel-all removes wrapped head 13");
    ok_bool_true(DxgkPresentQueueTestRemove(&Queue, NULL, NULL), "cancel-all removes wrapped head 14");
    ok_bool_true(DxgkPresentQueueTestRemove(&Queue, NULL, NULL), "cancel-all removes wrapped head 15");
    ok_bool_true(DxgkPresentQueueTestRemove(&Queue, NULL, NULL), "cancel-all removes wrapped head 16");
    ok_eq_ulong(Queue.ReleaseCount, 4);
    ok_eq_ulong(Queue.ReleasedIds[0], 13);
    ok_eq_ulong(Queue.ReleasedIds[1], 14);
    ok_eq_ulong(Queue.ReleasedIds[2], 15);
    ok_eq_ulong(Queue.ReleasedIds[3], 16);
    ok_eq_ulong(Queue.Head, 2);
    ok_eq_ulong(Queue.Tail, 2);
    ok_eq_ulong(Queue.Count, 0);
    ok_eq_long(InterlockedCompareExchange(&Queue.MatchOutsideLock, 0, 0), 0);
    ok_eq_long(InterlockedCompareExchange(&Queue.ReleaseInsideLock, 0, 0), 0);
    DxgkPresentQueueTestContextless();
    TestFlipWaitStatus();
    TestFaultEndsWithModeSet();
}
