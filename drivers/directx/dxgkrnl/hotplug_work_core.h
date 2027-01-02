/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Hot-plug rebuild generation and worker-state transitions
 */

#ifndef _DXGK_HOTPLUG_WORK_CORE_H_
#define _DXGK_HOTPLUG_WORK_CORE_H_

#include <ntddk.h>

#define DXGK_HOTPLUG_MAX_TRANSIENT_RETRIES 6
#define DXGK_HOTPLUG_RETRY_BASE_MS 10
#define DXGK_HOTPLUG_RETRY_MAX_MS 100

/* The caller serializes generation, activation, and enumeration helpers with
 * one lock.  A successful activation owns rundown before the embedded work
 * item is queued; the retry-policy helpers are side-effect free. */
FORCEINLINE LONG64 DxgkHotPlugWorkCorePublishLocked(_Inout_ volatile LONG64 *Generation)
{
    return InterlockedIncrement64(Generation);
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreTryActivateLocked(_Inout_ volatile LONG *Active)
{
    if (*Active != 0)
        return FALSE;
    *Active = 1;
    return TRUE;
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreCompleteLocked(_In_ volatile const LONG64 *Generation, _Inout_ volatile LONG *Active, _In_ LONG64 ObservedGeneration, _In_ BOOLEAN LifecycleOpen)
{
    ASSERT(*Active != 0);
    if (LifecycleOpen && *Generation != ObservedGeneration)
        return FALSE;
    *Active = 0;
    return TRUE;
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreNeedsRebuildLocked(_In_ volatile const LONG64 *Generation, _In_ LONG64 RebuiltGeneration)
{
    ASSERT(*Generation >= RebuiltGeneration);
    return *Generation != RebuiltGeneration;
}

/* A monitor is announced once the rebuild of its connection is over: whoever hears of it finds its modes */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreAwaitsRebuildLocked(_In_ BOOLEAN Connected, _In_ ULONG64 ConnectSequence, _In_ LONG64 RebuiltGeneration)
{
    ASSERT(RebuiltGeneration >= 0);
    return Connected && ConnectSequence > (ULONG64)RebuiltGeneration;
}

FORCEINLINE LONG64 DxgkHotPlugWorkCoreBeginEnumerationEpochLocked(_Inout_ volatile LONG64 *Epoch, _Inout_ volatile LONG *Enumerated)
{
    LONG64 NextEpoch = InterlockedIncrement64(Epoch);

    if (NextEpoch == 0)
        NextEpoch = InterlockedIncrement64(Epoch);
    InterlockedExchange(Enumerated, 0);
    return NextEpoch;
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCorePublishEnumerationLocked(_In_ volatile const LONG64 *Epoch, _Inout_ volatile LONG *Enumerated, _In_ LONG64 ExpectedEpoch)
{
    if (*Epoch != ExpectedEpoch || *Enumerated != 0)
        return FALSE;
    *Enumerated = 1;
    return TRUE;
}

FORCEINLINE NTSTATUS DxgkHotPlugWorkCoreValidateEnumerationLocked(_In_ volatile const LONG64 *Epoch, _In_ volatile const LONG *Enumerated, _In_ LONG64 ExpectedEpoch)
{
    if (*Epoch != ExpectedEpoch)
        return STATUS_RETRY;
    if (*Enumerated == 0)
        return STATUS_DEVICE_NOT_READY;
    return STATUS_SUCCESS;
}

/* Which connected output carries the desktop: the one the current topology already drives, then one
 * with an EDID, then the one connected last.  A newly connected output joins the desktop; it does not
 * take the main display from the output showing it. */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCorePrefersOutput(
    _In_ BOOLEAN CandidateDriven, _In_ BOOLEAN CandidateEdid, _In_ ULONG64 CandidateSequence,
    _In_ BOOLEAN CurrentDriven, _In_ BOOLEAN CurrentEdid, _In_ ULONG64 CurrentSequence)
{
    if (CandidateDriven != CurrentDriven)
        return CandidateDriven;
    if (CandidateEdid != CurrentEdid)
        return CandidateEdid;
    return CandidateSequence > CurrentSequence;
}

/* Path importance ordinals are unique within a topology (D3DKMDT_VIDPN_PRESENT_PATH_IMPORTANCE): 1 is primary */
FORCEINLINE ULONG DxgkHotPlugWorkCorePathImportance(_In_ SIZE_T PathIndex)
{
    ASSERT(PathIndex < 255);
    return (ULONG)(1 + PathIndex);
}

/* A further connected output extends the desktop on a source of its own; with no source left it clones source 0 */
FORCEINLINE ULONG DxgkHotPlugWorkCoreExtraPathSource(_In_ SIZE_T PathIndex, _In_ SIZE_T NumSources)
{
    ASSERT(PathIndex != 0);
    return PathIndex < NumSources ? (ULONG)PathIndex : 0;
}

/* With several outputs connected, or a monitor that keeps its mode, the system lays out the desktop. The driver's recommendation answers the display hot key (DXGK_RFVR_HOTKEY) and may clone them */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreDriverChoosesTopology(_In_ ULONG ConnectedOutputs, _In_ BOOLEAN KeepsMode)
{
    return ConnectedOutputs <= 1 && !KeepsMode;
}

#define DXGK_HOTPLUG_MAX_ORDER_OUTPUTS 16
#define DXGK_HOTPLUG_MAX_OUTPUT_ORDERS 8

/* The outputs of one extended desktop, in the order of the sources that drive them */
typedef struct _DXGK_HOTPLUG_OUTPUT_ORDER
{
    ULONG Count;
    ULONG Target[DXGK_HOTPLUG_MAX_ORDER_OUTPUTS];
} DXGK_HOTPLUG_OUTPUT_ORDER, *PDXGK_HOTPLUG_OUTPUT_ORDER;

FORCEINLINE ULONG DxgkHotPlugWorkCoreOutputRank(_In_ const DXGK_HOTPLUG_OUTPUT_ORDER *Order, _In_ ULONG Target)
{
    ULONG Index;

    ASSERT(Order->Count <= DXGK_HOTPLUG_MAX_ORDER_OUTPUTS);
    for (Index = 0; Index < Order->Count; Index++)
    {
        if (Order->Target[Index] == Target)
            return Index;
    }
    return MAXULONG;
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreOrderContains(_In_ const DXGK_HOTPLUG_OUTPUT_ORDER *Order, _In_ const DXGK_HOTPLUG_OUTPUT_ORDER *Outputs)
{
    ULONG Index;

    ASSERT(Outputs->Count <= DXGK_HOTPLUG_MAX_ORDER_OUTPUTS);
    for (Index = 0; Index < Outputs->Count; Index++)
    {
        if (DxgkHotPlugWorkCoreOutputRank(Order, Outputs->Target[Index]) == MAXULONG)
            return FALSE;
    }
    return TRUE;
}

/* The order last used with exactly these outputs, so each monitor returns to the source whose layout it had */
FORCEINLINE const DXGK_HOTPLUG_OUTPUT_ORDER *DxgkHotPlugWorkCoreFindOutputOrder(
    _In_reads_(DXGK_HOTPLUG_MAX_OUTPUT_ORDERS) const DXGK_HOTPLUG_OUTPUT_ORDER *Orders,
    _In_ const DXGK_HOTPLUG_OUTPUT_ORDER *Outputs)
{
    ULONG Slot;

    ASSERT(Outputs->Count <= DXGK_HOTPLUG_MAX_ORDER_OUTPUTS);
    if (Outputs->Count < 2)
        return NULL;
    for (Slot = 0; Slot < DXGK_HOTPLUG_MAX_OUTPUT_ORDERS; Slot++)
    {
        if (Orders[Slot].Count == Outputs->Count && DxgkHotPlugWorkCoreOrderContains(&Orders[Slot], Outputs))
            return &Orders[Slot];
    }
    return NULL;
}

/* Outputs never used together before stay in the order in use, or else in that of the last desktop that had all of them;
 * those that neither knows are left out */
FORCEINLINE VOID DxgkHotPlugWorkCoreOrderOutputs(
    _In_reads_(DXGK_HOTPLUG_MAX_OUTPUT_ORDERS) const DXGK_HOTPLUG_OUTPUT_ORDER *Orders,
    _In_ const DXGK_HOTPLUG_OUTPUT_ORDER *InUse,
    _In_ const DXGK_HOTPLUG_OUTPUT_ORDER *Outputs,
    _Out_ PDXGK_HOTPLUG_OUTPUT_ORDER Order)
{
    const DXGK_HOTPLUG_OUTPUT_ORDER *Known = DxgkHotPlugWorkCoreFindOutputOrder(Orders, Outputs);
    ULONG Slot, Index;

    for (Index = 0; Known == NULL && Index < InUse->Count; Index++)
    {
        if (DxgkHotPlugWorkCoreOutputRank(Outputs, InUse->Target[Index]) != MAXULONG)
            Known = InUse;
    }
    for (Slot = 0; Known == NULL && Slot < DXGK_HOTPLUG_MAX_OUTPUT_ORDERS; Slot++)
    {
        if (DxgkHotPlugWorkCoreOrderContains(&Orders[Slot], Outputs))
            Known = &Orders[Slot];
    }
    if (Known == NULL)
        Known = InUse;
    RtlZeroMemory(Order, sizeof(*Order));
    for (Index = 0; Index < Known->Count; Index++)
    {
        if (DxgkHotPlugWorkCoreOutputRank(Outputs, Known->Target[Index]) != MAXULONG)
            Order->Target[Order->Count++] = Known->Target[Index];
    }
    ASSERT(Order->Count <= Outputs->Count);
}

/* The newest order comes first and the oldest one is forgotten */
FORCEINLINE VOID DxgkHotPlugWorkCoreRememberOutputOrder(
    _Inout_updates_(DXGK_HOTPLUG_MAX_OUTPUT_ORDERS) PDXGK_HOTPLUG_OUTPUT_ORDER Orders,
    _In_ const DXGK_HOTPLUG_OUTPUT_ORDER *Order)
{
    const DXGK_HOTPLUG_OUTPUT_ORDER *Known = DxgkHotPlugWorkCoreFindOutputOrder(Orders, Order);
    ULONG Slot;

    if (Order->Count < 2)
        return;
    Slot = Known != NULL ? (ULONG)(Known - Orders) : DXGK_HOTPLUG_MAX_OUTPUT_ORDERS - 1;
    ASSERT(Slot < DXGK_HOTPLUG_MAX_OUTPUT_ORDERS);
    for (; Slot != 0; Slot--)
        Orders[Slot] = Orders[Slot - 1];
    Orders[0] = *Order;
}

/* While monitors appear one after the other, some of them are in use alone before the known order of all of them applies.
 * An order in between that does not agree with it is not one to return to */
FORCEINLINE VOID DxgkHotPlugWorkCoreForgetOverruledOrder(
    _Inout_updates_(DXGK_HOTPLUG_MAX_OUTPUT_ORDERS) PDXGK_HOTPLUG_OUTPUT_ORDER Orders,
    _In_ const DXGK_HOTPLUG_OUTPUT_ORDER *InUse,
    _In_ const DXGK_HOTPLUG_OUTPUT_ORDER *Order)
{
    const DXGK_HOTPLUG_OUTPUT_ORDER *Known = DxgkHotPlugWorkCoreFindOutputOrder(Orders, InUse);
    BOOLEAN Agrees = TRUE;
    ULONG Slot, Index;

    if (Known == NULL || InUse->Count >= Order->Count || !DxgkHotPlugWorkCoreOrderContains(Order, InUse))
        return;
    for (Index = 1; Index < InUse->Count; Index++)
    {
        if (DxgkHotPlugWorkCoreOutputRank(Order, InUse->Target[Index - 1]) > DxgkHotPlugWorkCoreOutputRank(Order, InUse->Target[Index]))
            Agrees = FALSE;
    }
    if (Agrees)
        return;
    for (Slot = (ULONG)(Known - Orders); Slot < DXGK_HOTPLUG_MAX_OUTPUT_ORDERS - 1; Slot++)
        Orders[Slot] = Orders[Slot + 1];
    RtlZeroMemory(&Orders[Slot], sizeof(Orders[Slot]));
}

#define DXGK_HOTPLUG_SAVED_ORDERS_VERSION 1

/* The remembered orders as they are saved for the next start */
typedef struct _DXGK_HOTPLUG_SAVED_ORDERS
{
    ULONG Version;
    DXGK_HOTPLUG_OUTPUT_ORDER Orders[DXGK_HOTPLUG_MAX_OUTPUT_ORDERS];
} DXGK_HOTPLUG_SAVED_ORDERS, *PDXGK_HOTPLUG_SAVED_ORDERS;

C_ASSERT(sizeof(DXGK_HOTPLUG_SAVED_ORDERS) ==
         sizeof(ULONG) * (1 + DXGK_HOTPLUG_MAX_OUTPUT_ORDERS * (1 + DXGK_HOTPLUG_MAX_ORDER_OUTPUTS)));

/* Saved orders come from the registry, so one that dxgkrnl would not have written makes all of them invalid */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreSavedOrdersValid(_In_reads_bytes_(Length) const DXGK_HOTPLUG_SAVED_ORDERS *Saved, _In_ ULONG Length)
{
    const DXGK_HOTPLUG_OUTPUT_ORDER *Order;
    ULONG Slot, Index;

    if (Length != sizeof(*Saved) || Saved->Version != DXGK_HOTPLUG_SAVED_ORDERS_VERSION)
        return FALSE;
    for (Slot = 0; Slot < DXGK_HOTPLUG_MAX_OUTPUT_ORDERS; Slot++)
    {
        Order = &Saved->Orders[Slot];
        if (Order->Count == 0)
            continue;
        if (Order->Count < 2 || Order->Count > DXGK_HOTPLUG_MAX_ORDER_OUTPUTS ||
            (Slot != 0 && Saved->Orders[Slot - 1].Count == 0))
        {
            return FALSE;
        }
        for (Index = 0; Index < Order->Count; Index++)
        {
            if (DxgkHotPlugWorkCoreOutputRank(Order, Order->Target[Index]) != Index)
                return FALSE;
        }
    }
    /* Only now is every count in range */
    for (Slot = 0; Slot < DXGK_HOTPLUG_MAX_OUTPUT_ORDERS; Slot++)
    {
        Order = &Saved->Orders[Slot];
        if (Order->Count != 0 && DxgkHotPlugWorkCoreFindOutputOrder(Saved->Orders, Order) != Order)
            return FALSE;
    }
    return TRUE;
}

/* A further source of an extended desktop scans out a primary of its own; the desktop source keeps the adapter's shared primary */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreSourceHasOwnPrimary(_In_ ULONG SourceId, _In_ ULONG DesktopSourceId, _In_ ULONG NumSources, _In_ ULONG MaxSourcePrimaries)
{
    return SourceId != 0 && SourceId != DesktopSourceId && SourceId < NumSources && SourceId < MaxSourcePrimaries;
}

/* A connector change is taken only by a worker that can drain it; before start completes it stays pending for the
 * start path to queue again. */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreTakeConnectorChange(_Inout_ volatile LONG *Pending, _In_ BOOLEAN AdapterStarted)
{
    if (!AdapterStarted)
        return FALSE;
    return InterlockedExchange(Pending, 0) != 0;
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreCanAcquireLevel3AfterRundown(_In_ volatile const LONG *Active)
{
    return *Active == 0;
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreIsTransientStatus(_In_ NTSTATUS Status)
{
    return Status == STATUS_RETRY || Status == STATUS_INSUFFICIENT_RESOURCES || Status == STATUS_NO_MEMORY || Status == STATUS_DEVICE_NOT_READY || Status == STATUS_DEVICE_BUSY || Status == STATUS_IO_TIMEOUT;
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreAwaitsEnumerationLocked(_In_ volatile const LONG *Enumerated)
{
    return *Enumerated == 0;
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreShouldRetry(_In_ NTSTATUS Status, _In_ ULONG RetryCount)
{
    return RetryCount < DXGK_HOTPLUG_MAX_TRANSIENT_RETRIES && DxgkHotPlugWorkCoreIsTransientStatus(Status);
}

FORCEINLINE ULONG DxgkHotPlugWorkCoreRetryDelayMs(_In_ ULONG RetryCount)
{
    ULONG DelayMs = DXGK_HOTPLUG_RETRY_BASE_MS;

    while (RetryCount-- != 0 && DelayMs < DXGK_HOTPLUG_RETRY_MAX_MS)
        DelayMs = min(DelayMs * 2, DXGK_HOTPLUG_RETRY_MAX_MS);
    return DelayMs;
}

/* A rebuild tells the session of a display change once per monitor connection, and otherwise only when the
 * committed paths or the desktop size changed; an adapter with no output left keeps its desktop mode silently. */
/* An adapter whose display win32k never opened has no session to tell; the desktop's session finds the new monitor. */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreMonitorEventGoesToDesktop(
    _In_ BOOLEAN DeliveredToAdapterSession)
{
    return !DeliveredToAdapterSession;
}

/* An unplugged monitor that was announced is announced again as gone, so the desktop can drop its display. */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreMonitorDeparted(
    _In_ BOOLEAN MonitorAnnounced,
    _In_ BOOLEAN OutputDriven,
    _In_ BOOLEAN Connected)
{
    return (MonitorAnnounced || OutputDriven) && !Connected;
}

/* A source that leaves the desktop stops showing its last frame; one without a committed path shows nothing already. */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreSetsSourceVisibility(
    _In_ BOOLEAN VidPnCommitted,
    _In_ BOOLEAN SourceInRange,
    _In_ BOOLEAN MiniportSetsVisibility)
{
    return VidPnCommitted && SourceInRange && MiniportSetsVisibility;
}

/* A source off the desktop has no path, so its output is switched off as Windows does */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreKeepsSourcePath(_In_ ULONG SourceId, _In_ ULONG OffDesktopSources)
{
    return SourceId >= 32 || (OffDesktopSources & (1UL << SourceId)) == 0;
}

/* Without an output the adapter lists one stand-in mode, which must not hide the modes of the source that left the desktop */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreListsKeptModes(
    _In_ BOOLEAN Kept,
    _In_ BOOLEAN QueriesKeptSource,
    _In_ BOOLEAN QueriesAdapter,
    _In_ BOOLEAN Listed,
    _In_ BOOLEAN ListedForOutput)
{
    return Kept && (QueriesKeptSource || (QueriesAdapter && (!Listed || !ListedForOutput)));
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreSessionHearsMonitorEvent(
    _In_ BOOLEAN VidPnCommitted,
    _In_ BOOLEAN HeadlessDesktop)
{
    return VidPnCommitted || HeadlessDesktop;
}

/* Connect sequences only grow, so a monitor on any connected output arrived when the newest one was not announced yet */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreMonitorArrived(
    _In_ BOOLEAN Connected,
    _In_ BOOLEAN MonitorAnnounced,
    _In_ ULONG AnnouncedUid,
    _In_ ULONG64 AnnouncedSequence,
    _In_ ULONG DesktopUid,
    _In_ ULONG64 DesktopSequence,
    _In_ ULONG64 NewestSequence)
{
    ASSERT(!Connected || NewestSequence >= DesktopSequence);
    return Connected && (!MonitorAnnounced || AnnouncedUid != DesktopUid || NewestSequence > AnnouncedSequence);
}

/* A monitor arriving on a source held off the desktop lights nothing, so it is announced for the session to decide whether its display rejoins */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreAnnouncesHeldOffMonitor(
    _In_ BOOLEAN MonitorArrived,
    _In_ BOOLEAN PathHeldOff)
{
    return MonitorArrived && PathHeldOff;
}

FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreNotifiesDisplayChange(
    _In_ BOOLEAN VidPnCommitted,
    _In_ BOOLEAN MonitorArrived,
    _In_ BOOLEAN DesktopSized,
    _In_ BOOLEAN PathsChanged,
    _In_ BOOLEAN SizeChanged)
{
    return VidPnCommitted && (MonitorArrived || (DesktopSized && (PathsChanged || SizeChanged)));
}

/* An empty topology, the last output unplugged, has no path to make cofunctional; it is committed as it is. */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreCommitEnumeratesCofuncModality(
    _In_ BOOLEAN Negotiates,
    _In_ BOOLEAN TopologyEmpty)
{
    return Negotiates && !TopologyEmpty;
}

/* An empty topology is supported on every adapter (WDK, DXGKDDI_ISSUPPORTEDVIDPN); the miniport is not asked. */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreCommitAsksSupport(
    _In_ BOOLEAN Asks,
    _In_ BOOLEAN TopologyEmpty)
{
    return Asks && !TopologyEmpty;
}

/* One source published by a pass tells the desktop, whatever the sources after it do */
FORCEINLINE BOOLEAN DxgkHotPlugWorkCoreDisplaysAdded(_In_ BOOLEAN AddedSoFar, _In_ BOOLEAN WasPublished, _In_ BOOLEAN Published)
{
    return AddedSoFar || (!WasPublished && Published);
}

/* Outputs are listed by target id from a cursor, so outputs that come and go between calls never shift the others */
FORCEINLINE BOOLEAN DxgkTargetEnumCoreCloser(_In_ ULONG TargetId, _In_ ULONG Cursor, _In_ BOOLEAN HaveBest, _In_ ULONG BestId)
{
    return TargetId >= Cursor && (!HaveBest || TargetId < BestId);
}

#endif /* _DXGK_HOTPLUG_WORK_CORE_H_ */
