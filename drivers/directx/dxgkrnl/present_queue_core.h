/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Stable circular present-queue removal core
 */

#ifndef _DXGK_PRESENT_QUEUE_CORE_H_
#define _DXGK_PRESENT_QUEUE_CORE_H_

#include <ntddk.h>

#define DXGKRNL_DEFAULT_QUEUED_PRESENT_LIMIT 3
#define DXGKRNL_DEFAULT_PENDING_FLIP_LIMIT 1
#define DXGK_PRESENT_LIMIT_SOURCES 16

typedef BOOLEAN (NTAPI *PDXGK_PRESENT_QUEUE_MATCH)(_In_ const VOID *Entry, _In_opt_ PVOID Context);

typedef NTSTATUS (NTAPI *PDXGK_PRESENT_QUEUE_PROCESS)(_In_ PVOID Context);

/* The callback owns both dequeue and execution. Never wait with QueueLock
 * held, and retain the queue's lifetime reference until this returns. */
NTSTATUS
DxgkPresentQueueCoreProcess(
    _Inout_ PKMUTEX ExecutionMutex,
    _In_ PDXGK_PRESENT_QUEUE_PROCESS Process,
    _In_ PVOID Context);

typedef struct _DXGK_PRESENT_LIMIT_CORE
{
    KSPIN_LOCK Lock;
    KEVENT AvailableEvent;
    ULONG Limit;
    ULONG RequestedLimit;
    ULONG Reserved;
} DXGK_PRESENT_LIMIT_CORE, *PDXGK_PRESENT_LIMIT_CORE;

VOID DxgkPresentLimitCoreInitialize(_Out_ PDXGK_PRESENT_LIMIT_CORE State, _In_ ULONG DefaultLimit);
NTSTATUS DxgkPresentLimitCoreSet(_Inout_ PDXGK_PRESENT_LIMIT_CORE State, _In_ ULONG RequestedLimit, _In_ ULONG DefaultLimit, _In_ ULONG MaximumLimit);
BOOLEAN DxgkPresentLimitCoreTryReserve(_Inout_ PDXGK_PRESENT_LIMIT_CORE State);
VOID DxgkPresentLimitCoreRelease(_Inout_ PDXGK_PRESENT_LIMIT_CORE State);
BOOLEAN DxgkPresentLimitCoreIsReached(_Inout_ PDXGK_PRESENT_LIMIT_CORE State);
ULONG DxgkPresentLimitCoreGetLimit(_Inout_ PDXGK_PRESENT_LIMIT_CORE State);
ULONG DxgkPresentLimitCoreGetReserved(_Inout_ PDXGK_PRESENT_LIMIT_CORE State);

/* The limit is one per device, and each video present source counts its own presents against it */
typedef struct _DXGK_DEVICE_PRESENT_LIMIT
{
    DXGK_PRESENT_LIMIT_CORE Source[DXGK_PRESENT_LIMIT_SOURCES];
} DXGK_DEVICE_PRESENT_LIMIT, *PDXGK_DEVICE_PRESENT_LIMIT;

VOID DxgkDevicePresentLimitInitialize(_Out_ PDXGK_DEVICE_PRESENT_LIMIT Limit, _In_ ULONG DefaultLimit);
NTSTATUS DxgkDevicePresentLimitSet(_Inout_ PDXGK_DEVICE_PRESENT_LIMIT Limit, _In_ ULONG RequestedLimit, _In_ ULONG DefaultLimit, _In_ ULONG MaximumLimit);
PDXGK_PRESENT_LIMIT_CORE DxgkDevicePresentLimitForSource(_In_ PDXGK_DEVICE_PRESENT_LIMIT Limit, _In_ ULONG SourceId);

/* Match executes under Lock at DISPATCH_LEVEL. The removed entry is returned
 * after Lock has been released so its owner can release resources safely. */
BOOLEAN
DxgkPresentQueueCoreRemove(
    _Inout_ PKSPIN_LOCK Lock,
    _Inout_ PVOID Entries,
    _In_ SIZE_T EntrySize,
    _In_ ULONG Capacity,
    _Inout_ PULONG Head,
    _Inout_ PULONG Tail,
    _Inout_ PULONG Count,
    _In_ PDXGK_PRESENT_QUEUE_MATCH Match,
    _In_opt_ PVOID MatchContext,
    _Out_ PVOID RemovedEntry);

/* Armed: the miniport was given the flip, so it completes whether or not its presenter still exists. */
NTSTATUS
DxgkFlipCoreWaitStatus(
    _In_ BOOLEAN Armed,
    _In_ BOOLEAN AdapterStopped,
    _In_ BOOLEAN PresenterGone);

/* The flip that closed a source's queue, and the mode set it was armed under. */
typedef struct _DXGK_FLIP_FAULT_CORE
{
    NTSTATUS Status;
    LONG64 ModeSetGeneration;
} DXGK_FLIP_FAULT_CORE, *PDXGK_FLIP_FAULT_CORE;

VOID DxgkFlipCoreRecordFault(_Inout_ PDXGK_FLIP_FAULT_CORE Fault, _In_ NTSTATUS Status, _In_ LONG64 ModeSetGeneration);
/* A mode set restarts the source: the fault belongs to the previous mode. */
BOOLEAN DxgkFlipCoreFaultSuperseded(_In_ const DXGK_FLIP_FAULT_CORE *Fault, _In_ LONG64 ModeSetGeneration);

/* Windows bounds a D3DKMT v-blank wait to 80 ms and then reports STATUS_TIMEOUT. */
#define DXGK_VBLANK_WAIT_TIMEOUT_100NS (80ULL * 10000ULL)

NTSTATUS DxgkPresentVBlankWaitResult(_In_ BOOLEAN VBlankArrived);

NTSTATUS
DxgkPresentVBlankSourceStatus(
    _In_ BOOLEAN VsyncInterruptEnabled,
    _In_ BOOLEAN ModeKnown,
    _In_ BOOLEAN ScanoutPath);

BOOLEAN
DxgkPresentVBlankSourceSynthesized(
    _In_ BOOLEAN VsyncInterruptEnabled,
    _In_ BOOLEAN ModeKnown,
    _In_ BOOLEAN ScanoutPath);

ULONGLONG
DxgkPresentVBlankSynthesizedPeriod(
    _In_ ULONG RefreshNumerator,
    _In_ ULONG RefreshDenominator);

LONGLONG
DxgkPresentVBlankSynthesizedNextDue(
    _In_ ULONGLONG InterruptTime,
    _In_ ULONGLONG Period);

VOID
DxgkPresentSynthesizedScanLine(
    _In_ ULONGLONG InterruptTime,
    _In_ ULONGLONG Period,
    _In_ ULONG ActiveHeight,
    _Out_ PULONG ScanLine,
    _Out_ PBOOLEAN InVerticalBlank);

typedef enum _DXGK_CROSS_PRESENT_ACTION
{
    DxgkCrossPresentCopy,
    DxgkCrossPresentCopyThenWait,
    DxgkCrossPresentQueue
} DXGK_CROSS_PRESENT_ACTION;

/* One frame may wait for its v-blank: the presenter draws the next one into the buffer of the frame before it. */
#define DXGK_CROSS_PRESENT_QUEUE_LIMIT 1

DXGK_CROSS_PRESENT_ACTION
DxgkPresentCrossAdapterAction(
    _In_ ULONG FlipInterval,
    _In_ BOOLEAN VBlankDelivered);

/* A queued present runs at the first v-blank that ends the interval of the present before it. */
BOOLEAN
DxgkPresentIntervalElapsed(
    _In_ LONG64 VBlankCount,
    _In_ LONG64 LastPresentVBlank,
    _In_ ULONG FlipInterval);

#endif /* _DXGK_PRESENT_QUEUE_CORE_H_ */
