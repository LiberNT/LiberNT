/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     dxgkrnl hot-plug rebuild worker-state tests
 */

#include <kmt_test.h>
#include "hotplug_work_core.h"

static VOID DxgkHotPlugWorkTestCoalescing(VOID)
{
    volatile LONG64 Generation = 0;
    volatile LONG Active = 0;
    LONG64 ObservedGeneration;

    { LONGLONG Observed = DxgkHotPlugWorkCorePublishLocked(&Generation); ok_eq_longlong(Observed, 1); }
    ok_bool_true(DxgkHotPlugWorkCoreTryActivateLocked(&Active), "idle publication activates the worker");
    ok_bool_false(DxgkHotPlugWorkCoreTryActivateLocked(&Active), "an active worker cannot be queued twice");
    ObservedGeneration = Generation;
    { LONGLONG Observed = DxgkHotPlugWorkCorePublishLocked(&Generation); ok_eq_longlong(Observed, 2); }
    ok_bool_false(DxgkHotPlugWorkCoreCompleteLocked(&Generation, &Active, ObservedGeneration, TRUE), "publication during rebuild keeps the worker active");
    ok_eq_long(Active, 1);
    ObservedGeneration = Generation;
    ok_bool_true(DxgkHotPlugWorkCoreCompleteLocked(&Generation, &Active, ObservedGeneration, TRUE), "a stable generation retires the worker");
    ok_eq_long(Active, 0);
}

static VOID DxgkHotPlugWorkTestDrainWithoutRebuild(VOID)
{
    volatile LONG64 Generation = 0;
    volatile LONG Active = 0;
    LONG64 Rebuilt = 0;

    ok_bool_false(DxgkHotPlugWorkCoreNeedsRebuildLocked(&Generation, Rebuilt), "a connection-change drain alone needs no rebuild");
    ok_bool_true(DxgkHotPlugWorkCoreTryActivateLocked(&Active), "a drain request activates the worker");
    ok_bool_true(DxgkHotPlugWorkCoreCompleteLocked(&Generation, &Active, Generation, TRUE), "the drain retires without a new generation");
    ok_eq_long(Active, 0);
    { LONGLONG Observed = DxgkHotPlugWorkCorePublishLocked(&Generation); ok_eq_longlong(Observed, 1); }
    ok_bool_true(DxgkHotPlugWorkCoreNeedsRebuildLocked(&Generation, Rebuilt), "a topology change needs a rebuild");
    Rebuilt = Generation;
    ok_bool_false(DxgkHotPlugWorkCoreNeedsRebuildLocked(&Generation, Rebuilt), "a rebuilt generation is not rebuilt again");
}

static VOID DxgkHotPlugWorkTestRebuildAwaitsEnumeration(VOID)
{
    volatile LONG64 Epoch = 0;
    volatile LONG Enumerated = 0;
    volatile LONG64 Generation = 0;
    LONG64 ExpectedEpoch;

    { LONGLONG Observed = DxgkHotPlugWorkCorePublishLocked(&Generation); ok_eq_longlong(Observed, 1); }
    ok_bool_true(DxgkHotPlugWorkCoreAwaitsEnumerationLocked(&Enumerated), "a rebuild before the first child enumeration is left to it");
    ExpectedEpoch = DxgkHotPlugWorkCoreBeginEnumerationEpochLocked(&Epoch, &Enumerated);
    ok_bool_true(DxgkHotPlugWorkCoreAwaitsEnumerationLocked(&Enumerated), "a rebuild during a child enumeration is left to it");
    ok_bool_true(DxgkHotPlugWorkCorePublishEnumerationLocked(&Epoch, &Enumerated, ExpectedEpoch), "the enumeration publishes its children");
    ok_bool_false(DxgkHotPlugWorkCoreAwaitsEnumerationLocked(&Enumerated), "a rebuild after the enumeration runs");
}

static VOID DxgkHotPlugWorkTestLifecycleClose(VOID)
{
    volatile LONG64 Generation = 7;
    volatile LONG Active = 0;

    ok_bool_true(DxgkHotPlugWorkCoreTryActivateLocked(&Active), "worker activates before stop");
    { LONGLONG Observed = DxgkHotPlugWorkCorePublishLocked(&Generation); ok_eq_longlong(Observed, 8); }
    ok_bool_true(DxgkHotPlugWorkCoreCompleteLocked(&Generation, &Active, 7, FALSE), "stop retires the worker even when a generation is pending");
    ok_eq_long(Active, 0);
    ok_bool_true(DxgkHotPlugWorkCoreTryActivateLocked(&Active), "restart can activate the retained generation");
    ok_bool_true(DxgkHotPlugWorkCoreCompleteLocked(&Generation, &Active, Generation, TRUE), "restart drains the retained generation");
}

static VOID DxgkHotPlugWorkTestEnumerationEpoch(VOID)
{
    volatile LONG64 Epoch = 0;
    volatile LONG Enumerated = 1;
    LONG64 FirstEpoch;
    LONG64 SecondEpoch;

    FirstEpoch = DxgkHotPlugWorkCoreBeginEnumerationEpochLocked(&Epoch, &Enumerated);
    ok_eq_longlong(FirstEpoch, 1);
    ok_eq_long(Enumerated, 0);
    { NTSTATUS Observed = DxgkHotPlugWorkCoreValidateEnumerationLocked(&Epoch, &Enumerated, FirstEpoch); ok_eq_hex(Observed, STATUS_DEVICE_NOT_READY); }
    ok_bool_true(DxgkHotPlugWorkCorePublishEnumerationLocked(&Epoch, &Enumerated, FirstEpoch), "the current start epoch publishes once");
    { NTSTATUS Observed = DxgkHotPlugWorkCoreValidateEnumerationLocked(&Epoch, &Enumerated, FirstEpoch); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_bool_false(DxgkHotPlugWorkCorePublishEnumerationLocked(&Epoch, &Enumerated, FirstEpoch), "an enumeration epoch cannot publish twice");
    SecondEpoch = DxgkHotPlugWorkCoreBeginEnumerationEpochLocked(&Epoch, &Enumerated);
    ok_eq_longlong(SecondEpoch, 2);
    { NTSTATUS Observed = DxgkHotPlugWorkCoreValidateEnumerationLocked(&Epoch, &Enumerated, FirstEpoch); ok_eq_hex(Observed, STATUS_RETRY); }
    ok_bool_false(DxgkHotPlugWorkCorePublishEnumerationLocked(&Epoch, &Enumerated, FirstEpoch), "a stale start cannot publish observations");
}

static VOID DxgkHotPlugWorkTestZeroPresentEnumeration(VOID)
{
    volatile LONG64 Epoch = 4;
    volatile LONG Enumerated = 0;

    ok_bool_true(DxgkHotPlugWorkCorePublishEnumerationLocked(&Epoch, &Enumerated, Epoch), "an empty but completed child enumeration is publishable");
    { NTSTATUS Observed = DxgkHotPlugWorkCoreValidateEnumerationLocked(&Epoch, &Enumerated, Epoch); ok_eq_hex(Observed, STATUS_SUCCESS); }
}

static VOID DxgkHotPlugWorkTestStopRecoveryOrdering(VOID)
{
    volatile LONG64 Generation = 11;
    volatile LONG Active = 0;

    ok_bool_true(DxgkHotPlugWorkCoreCanAcquireLevel3AfterRundown(&Active), "stop may acquire Level3 while no hot-plug worker owns rundown");
    ok_bool_true(DxgkHotPlugWorkCoreTryActivateLocked(&Active), "rollback recovery owns the worker slot");
    ok_bool_false(DxgkHotPlugWorkCoreCanAcquireLevel3AfterRundown(&Active), "stop must drain rollback recovery before Level3");
    ok_bool_true(DxgkHotPlugWorkCoreCompleteLocked(&Generation, &Active, Generation, FALSE), "rundown retires rollback recovery");
    ok_bool_true(DxgkHotPlugWorkCoreCanAcquireLevel3AfterRundown(&Active), "Level3 is safe after worker drain");
}

static VOID DxgkHotPlugWorkTestBoundedRetry(VOID)
{
    ULONG RetryCount;
    ULONG PreviousDelay = 0;

    for (RetryCount = 0; RetryCount < DXGK_HOTPLUG_MAX_TRANSIENT_RETRIES; ++RetryCount)
    {
        ULONG DelayMs = DxgkHotPlugWorkCoreRetryDelayMs(RetryCount);

        ok(DxgkHotPlugWorkCoreShouldRetry(STATUS_INSUFFICIENT_RESOURCES, RetryCount), "transient retry %lu remains admitted\n", RetryCount);
        ok(DelayMs >= PreviousDelay && DelayMs <= DXGK_HOTPLUG_RETRY_MAX_MS, "retry delay %lu is bounded after %lu\n", DelayMs, PreviousDelay);
        PreviousDelay = DelayMs;
    }
    ok_bool_false(DxgkHotPlugWorkCoreShouldRetry(STATUS_INSUFFICIENT_RESOURCES, DXGK_HOTPLUG_MAX_TRANSIENT_RETRIES), "the retry budget is finite");
    ok_bool_false(DxgkHotPlugWorkCoreShouldRetry(STATUS_NOT_SUPPORTED, 0), "permanent failures are not retried");
}

static VOID DxgkHotPlugWorkTestDesktopOutput(VOID)
{
    ok_bool_false(DxgkHotPlugWorkCorePrefersOutput(FALSE, TRUE, 9, TRUE, TRUE, 3), "a newly connected output does not take the desktop from the output showing it");
    ok_bool_true(DxgkHotPlugWorkCorePrefersOutput(TRUE, FALSE, 1, FALSE, TRUE, 5), "the output the topology drives keeps the desktop");
    ok_bool_true(DxgkHotPlugWorkCorePrefersOutput(FALSE, TRUE, 1, FALSE, FALSE, 5), "an output with an EDID wins among undriven outputs");
    ok_bool_true(DxgkHotPlugWorkCorePrefersOutput(FALSE, TRUE, 7, FALSE, TRUE, 5), "the last connected output wins among equal undriven outputs");
    ok_bool_false(DxgkHotPlugWorkCorePrefersOutput(TRUE, TRUE, 5, TRUE, TRUE, 5), "an equal output does not replace the chosen one");
}

static VOID DxgkHotPlugWorkTestPathImportance(VOID)
{
    ok_eq_ulong(DxgkHotPlugWorkCorePathImportance(0), 1UL);
    ok_eq_ulong(DxgkHotPlugWorkCorePathImportance(1), 2UL);
    ok_eq_ulong(DxgkHotPlugWorkCorePathImportance(15), 16UL);
}

static VOID DxgkHotPlugWorkTestExtendSource(VOID)
{
    ok_eq_ulong(DxgkHotPlugWorkCoreExtraPathSource(1, 4), 1UL);
    ok_eq_ulong(DxgkHotPlugWorkCoreExtraPathSource(3, 4), 3UL);
    ok_eq_ulong(DxgkHotPlugWorkCoreExtraPathSource(1, 1), 0UL);
    ok_eq_ulong(DxgkHotPlugWorkCoreExtraPathSource(4, 4), 0UL);
}

static VOID DxgkHotPlugWorkTestSourcePrimary(VOID)
{
    ok_bool_true(DxgkHotPlugWorkCoreSourceHasOwnPrimary(1, 0, 4, 16), "a further source has a primary of its own");
    ok_bool_true(DxgkHotPlugWorkCoreSourceHasOwnPrimary(3, 0, 4, 16), "every further source has one");
    ok_bool_false(DxgkHotPlugWorkCoreSourceHasOwnPrimary(0, 0, 4, 16), "the desktop source keeps the shared primary");
    ok_bool_false(DxgkHotPlugWorkCoreSourceHasOwnPrimary(2, 2, 4, 16), "the source holding the shared primary has no second one");
    ok_bool_false(DxgkHotPlugWorkCoreSourceHasOwnPrimary(4, 0, 4, 16), "a source the adapter does not have gets none");
    ok_bool_false(DxgkHotPlugWorkCoreSourceHasOwnPrimary(16, 0, 32, 16), "a source beyond the primary table gets none");
}

static VOID DxgkHotPlugWorkTestDisplayChangeNotice(VOID)
{
    ok_bool_false(DxgkHotPlugWorkCoreNotifiesDisplayChange(TRUE, FALSE, TRUE, FALSE, FALSE), "the same monitor on the same paths and size changes nothing for the session");
    ok_bool_true(DxgkHotPlugWorkCoreNotifiesDisplayChange(TRUE, TRUE, TRUE, FALSE, FALSE), "a monitor connection is announced once");
    ok_bool_true(DxgkHotPlugWorkCoreNotifiesDisplayChange(TRUE, TRUE, FALSE, FALSE, FALSE), "a monitor connection is announced even before the desktop has a size");
    ok_bool_true(DxgkHotPlugWorkCoreNotifiesDisplayChange(TRUE, FALSE, TRUE, TRUE, FALSE), "a path joining or leaving the desktop is a display change");
    ok_bool_true(DxgkHotPlugWorkCoreNotifiesDisplayChange(TRUE, FALSE, TRUE, FALSE, TRUE), "a new desktop size is a display change");
    ok_bool_false(DxgkHotPlugWorkCoreNotifiesDisplayChange(TRUE, FALSE, FALSE, TRUE, TRUE), "an adapter with no output left keeps its desktop mode without a notice");
    ok_bool_false(DxgkHotPlugWorkCoreNotifiesDisplayChange(FALSE, TRUE, TRUE, TRUE, TRUE), "nothing is announced without a committed VidPN");
    ok_bool_true(DxgkHotPlugWorkCoreAnnouncesHeldOffMonitor(TRUE, TRUE), "a monitor plugged back into a display taken off the desktop with its monitor is announced");
    ok_bool_false(DxgkHotPlugWorkCoreAnnouncesHeldOffMonitor(TRUE, FALSE), "a monitor whose path is committed is announced with the commit");
    ok_bool_false(DxgkHotPlugWorkCoreAnnouncesHeldOffMonitor(FALSE, TRUE), "a display held off the desktop is not announced again without a new monitor");
    ok_bool_true(DxgkHotPlugWorkCoreMonitorArrived(TRUE, FALSE, 0, 0, 0, 1, 2), "a monitor never announced has arrived");
    ok_bool_false(DxgkHotPlugWorkCoreMonitorArrived(TRUE, TRUE, 0, 2, 0, 1, 2), "two announced monitors that stay have not arrived again");
    ok_bool_true(DxgkHotPlugWorkCoreMonitorArrived(TRUE, TRUE, 0, 2, 0, 1, 3), "a monitor plugged back into another output of the adapter has arrived");
    ok_bool_true(DxgkHotPlugWorkCoreMonitorArrived(TRUE, TRUE, 0, 3, 0, 4, 4), "a monitor plugged back into the desktop output has arrived");
    ok_bool_true(DxgkHotPlugWorkCoreMonitorArrived(TRUE, TRUE, 0, 3, 1, 2, 2), "the desktop moving to another output is announced");
    ok_bool_false(DxgkHotPlugWorkCoreMonitorArrived(TRUE, TRUE, 0, 3, 0, 1, 1), "another output that lost its monitor has no arrival");
    ok_bool_false(DxgkHotPlugWorkCoreMonitorArrived(FALSE, TRUE, 0, 3, 0, 0, 0), "nothing has arrived without a connected monitor");
}

static VOID DxgkHotPlugWorkTestMonitorDeparture(VOID)
{
    ok_bool_true(DxgkHotPlugWorkCoreMonitorDeparted(TRUE, TRUE, FALSE), "an announced monitor that is unplugged is announced as gone");
    ok_bool_false(DxgkHotPlugWorkCoreMonitorDeparted(TRUE, TRUE, TRUE), "a monitor still connected has not left");
    ok_bool_true(DxgkHotPlugWorkCoreMonitorDeparted(TRUE, FALSE, FALSE), "an announced monitor whose output is off is announced as gone");
    ok_bool_true(DxgkHotPlugWorkCoreMonitorDeparted(FALSE, TRUE, FALSE), "a monitor that was there since the adapter started is announced as gone");
    ok_bool_false(DxgkHotPlugWorkCoreMonitorDeparted(FALSE, TRUE, TRUE), "a monitor that was there since the adapter started and stays has not left");
    ok_bool_false(DxgkHotPlugWorkCoreMonitorDeparted(FALSE, FALSE, FALSE), "a monitor never announced nor driven is not announced as gone");
    ok_bool_true(DxgkHotPlugWorkCoreSessionHearsMonitorEvent(FALSE, TRUE), "an adapter left with no output still tells its session");
    ok_bool_true(DxgkHotPlugWorkCoreSessionHearsMonitorEvent(TRUE, FALSE), "an adapter with a committed VidPN tells its session");
    ok_bool_false(DxgkHotPlugWorkCoreSessionHearsMonitorEvent(FALSE, FALSE), "an adapter without a desktop has nothing to tell");
}

static VOID DxgkHotPlugWorkTestSourceLeavesDesktop(VOID)
{
    ok_bool_true(DxgkHotPlugWorkCoreSetsSourceVisibility(TRUE, TRUE, TRUE), "a source leaving the desktop is hidden");
    ok_bool_false(DxgkHotPlugWorkCoreSetsSourceVisibility(FALSE, TRUE, TRUE), "a source without a committed path shows nothing to hide");
    ok_bool_false(DxgkHotPlugWorkCoreSetsSourceVisibility(TRUE, FALSE, TRUE), "a source the adapter does not have is not asked");
    ok_bool_false(DxgkHotPlugWorkCoreSetsSourceVisibility(TRUE, TRUE, FALSE), "a miniport without the visibility DDI is not asked");
}

static VOID DxgkHotPlugWorkTestSourceOffDesktopLosesPath(VOID)
{
    ok_bool_false(DxgkHotPlugWorkCoreKeepsSourcePath(0, 1UL << 0), "the output of a source off the desktop is switched off");
    ok_bool_false(DxgkHotPlugWorkCoreKeepsSourcePath(31, 1UL << 31), "the last source off the desktop loses its output too");
    ok_bool_true(DxgkHotPlugWorkCoreKeepsSourcePath(1, 1UL << 0), "another source of the adapter keeps its output");
    ok_bool_true(DxgkHotPlugWorkCoreKeepsSourcePath(0, 0), "a source on the desktop keeps its output");
    ok_bool_true(DxgkHotPlugWorkCoreListsKeptModes(TRUE, FALSE, TRUE, TRUE, FALSE), "the stand-in mode of an adapter without an output does not hide the kept modes");
    ok_bool_true(DxgkHotPlugWorkCoreListsKeptModes(TRUE, FALSE, TRUE, FALSE, FALSE), "an adapter that lists nothing lists the kept modes");
    ok_bool_false(DxgkHotPlugWorkCoreListsKeptModes(TRUE, FALSE, TRUE, TRUE, TRUE), "another output of the adapter lists its own modes");
    ok_bool_false(DxgkHotPlugWorkCoreListsKeptModes(FALSE, FALSE, TRUE, TRUE, FALSE), "an adapter without kept modes lists its stand-in mode");
    ok_bool_true(DxgkHotPlugWorkCoreListsKeptModes(TRUE, TRUE, FALSE, TRUE, FALSE), "the source that left the desktop lists its kept modes");
    ok_bool_false(DxgkHotPlugWorkCoreListsKeptModes(TRUE, FALSE, FALSE, TRUE, FALSE), "another source asked for by itself lists its own mode");
    ok_bool_false(DxgkHotPlugWorkCoreListsKeptModes(TRUE, FALSE, FALSE, FALSE, FALSE), "another source without modes does not list the kept ones");
}

static VOID DxgkHotPlugWorkTestMonitorOnDetachedDisplay(VOID)
{
    ok_bool_true(DxgkHotPlugWorkCoreMonitorEventGoesToDesktop(FALSE), "a monitor on a display the session never opened is announced to the desktop");
    ok_bool_false(DxgkHotPlugWorkCoreMonitorEventGoesToDesktop(TRUE), "a monitor on a desktop display is announced once, to its own session");
}

static VOID DxgkHotPlugWorkTestConnectorChangeBeforeStart(VOID)
{
    volatile LONG Pending = 1;

    ok_bool_false(DxgkHotPlugWorkCoreTakeConnectorChange(&Pending, FALSE), "a starting adapter does not take the change");
    ok_eq_long(Pending, 1L);
    ok_bool_true(DxgkHotPlugWorkCoreTakeConnectorChange(&Pending, TRUE), "a started adapter takes the change");
    ok_eq_long(Pending, 0L);
    ok_bool_false(DxgkHotPlugWorkCoreTakeConnectorChange(&Pending, TRUE), "nothing pending, nothing taken");
    ok_eq_long(Pending, 0L);
}

static VOID DxgkHotPlugWorkTestEmptyTopologyCommit(VOID)
{
    ok_bool_false(DxgkHotPlugWorkCoreCommitEnumeratesCofuncModality(TRUE, TRUE), "the last output unplugged is committed without cofunctional modality");
    ok_bool_true(DxgkHotPlugWorkCoreCommitEnumeratesCofuncModality(TRUE, FALSE), "a topology with a path is made cofunctional");
    ok_bool_false(DxgkHotPlugWorkCoreCommitEnumeratesCofuncModality(FALSE, FALSE), "an adapter that does not negotiate is not asked");
    ok_bool_false(DxgkHotPlugWorkCoreCommitAsksSupport(TRUE, TRUE), "an empty topology is supported without asking the miniport");
    ok_bool_true(DxgkHotPlugWorkCoreCommitAsksSupport(TRUE, FALSE), "a topology with a path is checked by the miniport");
    ok_bool_false(DxgkHotPlugWorkCoreCommitAsksSupport(FALSE, FALSE), "an adapter that is not asked stays unasked");
}

static VOID DxgkHotPlugWorkTestDisplaysAdded(VOID)
{
    BOOLEAN Added = FALSE;

    Added = DxgkHotPlugWorkCoreDisplaysAdded(Added, FALSE, TRUE);
    Added = DxgkHotPlugWorkCoreDisplaysAdded(Added, FALSE, FALSE);
    ok_bool_true(Added, "a source that failed to publish hid the one published before it");
    Added = DxgkHotPlugWorkCoreDisplaysAdded(FALSE, TRUE, TRUE);
    ok_bool_false(Added, "a source published before counted as added");
    Added = DxgkHotPlugWorkCoreDisplaysAdded(FALSE, FALSE, FALSE);
    ok_bool_false(Added, "a source that failed to publish counted as added");
}

static ULONG DxgkHotPlugWorkTestEnumNext(_In_reads_(Count) const ULONG *Ids, _In_ ULONG Count, _In_ ULONG Cursor)
{
    ULONG Index, Best = MAXULONG;
    BOOLEAN HaveBest = FALSE;

    for (Index = 0; Index < Count; Index++)
    {
        if (DxgkTargetEnumCoreCloser(Ids[Index], Cursor, HaveBest, Best))
        {
            Best = Ids[Index];
            HaveBest = TRUE;
        }
    }
    return HaveBest ? Best : MAXULONG;
}

static VOID DxgkHotPlugWorkTestTargetEnumCursor(VOID)
{
    const ULONG Before[] = { 0x104, 0x101, 0x103 };
    const ULONG Arrived[] = { 0x100, 0x104, 0x101, 0x103 };
    const ULONG Left[] = { 0x104, 0x103 };
    ULONG Id;

    Id = DxgkHotPlugWorkTestEnumNext(Before, RTL_NUMBER_OF(Before), 0);
    ok_eq_ulong(Id, 0x101UL);
    Id = DxgkHotPlugWorkTestEnumNext(Arrived, RTL_NUMBER_OF(Arrived), Id + 1);
    ok_eq_ulong(Id, 0x103UL);
    Id = DxgkHotPlugWorkTestEnumNext(Left, RTL_NUMBER_OF(Left), Id + 1);
    ok_eq_ulong(Id, 0x104UL);
    Id = DxgkHotPlugWorkTestEnumNext(Left, RTL_NUMBER_OF(Left), Id + 1);
    ok_eq_ulong(Id, MAXULONG);
}

static VOID DxgkHotPlugWorkTestSystemChoosesTopology(VOID)
{
    ok_bool_true(DxgkHotPlugWorkCoreDriverChoosesTopology(0, FALSE), "an adapter with no output still asks its driver");
    ok_bool_true(DxgkHotPlugWorkCoreDriverChoosesTopology(1, FALSE), "one output leaves nothing to lay out");
    ok_bool_false(DxgkHotPlugWorkCoreDriverChoosesTopology(2, FALSE), "the driver must not clone a second monitor");
    ok_bool_false(DxgkHotPlugWorkCoreDriverChoosesTopology(3, FALSE), "the driver must not clone further monitors");
    ok_bool_false(DxgkHotPlugWorkCoreDriverChoosesTopology(1, TRUE), "a monitor in use keeps its mode when another one leaves");
}

static VOID DxgkHotPlugWorkTestOutputOrder(VOID)
{
    DXGK_HOTPLUG_OUTPUT_ORDER Orders[DXGK_HOTPLUG_MAX_OUTPUT_ORDERS];
    DXGK_HOTPLUG_OUTPUT_ORDER FirstBefore = { 2, { 10, 11 } };
    DXGK_HOTPLUG_OUTPUT_ORDER Replugged = { 2, { 11, 10 } };
    DXGK_HOTPLUG_OUTPUT_ORDER Three = { 3, { 12, 11, 10 } };
    DXGK_HOTPLUG_OUTPUT_ORDER Single = { 1, { 10 } };
    DXGK_HOTPLUG_OUTPUT_ORDER Other = { 2, { 0, 0 } };
    const DXGK_HOTPLUG_OUTPUT_ORDER *Found;
    ULONG Index;

    RtlZeroMemory(Orders, sizeof(Orders));
    ok_eq_pointer(DxgkHotPlugWorkCoreFindOutputOrder(Orders, &Replugged), NULL);
    DxgkHotPlugWorkCoreRememberOutputOrder(Orders, &Single);
    ok_eq_ulong(Orders[0].Count, 0UL);
    ok_eq_pointer(DxgkHotPlugWorkCoreFindOutputOrder(Orders, &Single), NULL);

    DxgkHotPlugWorkCoreRememberOutputOrder(Orders, &FirstBefore);
    Found = DxgkHotPlugWorkCoreFindOutputOrder(Orders, &Replugged);
    ok(Found != NULL, "the outputs of a known desktop are recognized in any order\n");
    if (Found != NULL)
    {
        ok_eq_ulong(DxgkHotPlugWorkCoreOutputRank(Found, 10), 0UL);
        ok_eq_ulong(DxgkHotPlugWorkCoreOutputRank(Found, 11), 1UL);
        ok_eq_ulong(DxgkHotPlugWorkCoreOutputRank(Found, 12), MAXULONG);
    }
    ok_eq_pointer(DxgkHotPlugWorkCoreFindOutputOrder(Orders, &Three), NULL);

    DxgkHotPlugWorkCoreRememberOutputOrder(Orders, &Three);
    ok_eq_ulong(Orders[0].Count, 3UL);
    ok_eq_ulong(Orders[1].Count, 2UL);
    DxgkHotPlugWorkCoreRememberOutputOrder(Orders, &Replugged);
    ok_eq_ulong(Orders[0].Count, 2UL);
    ok_eq_ulong(Orders[0].Target[0], 11UL);
    ok_eq_ulong(Orders[1].Count, 3UL);
    ok_eq_ulong(Orders[2].Count, 0UL);

    for (Index = 0; Index < DXGK_HOTPLUG_MAX_OUTPUT_ORDERS - 1; Index++)
    {
        Other.Target[0] = 100 + 2 * Index;
        Other.Target[1] = 101 + 2 * Index;
        DxgkHotPlugWorkCoreRememberOutputOrder(Orders, &Other);
    }
    ok(DxgkHotPlugWorkCoreFindOutputOrder(Orders, &Replugged) != NULL, "the newest orders are kept\n");
    ok_eq_pointer(DxgkHotPlugWorkCoreFindOutputOrder(Orders, &Three), NULL);
}

static VOID DxgkHotPlugWorkTestNewOutputs(VOID)
{
    static const struct
    {
        DXGK_HOTPLUG_OUTPUT_ORDER InUse, Outputs, Expected;
    } Cases[] =
    {
        { { 0 },             { 2, { 1, 2 } },    { 0 } },
        { { 2, { 2, 1 } },   { 3, { 1, 2, 3 } }, { 2, { 2, 1 } } },
        { { 1, { 3 } },      { 2, { 1, 3 } },    { 1, { 3 } } },
        { { 1, { 4 } },      { 2, { 5, 7 } },    { 2, { 7, 5 } } },
        { { 1, { 5 } },      { 2, { 5, 7 } },    { 1, { 5 } } },
        { { 2, { 6, 7 } },   { 2, { 5, 7 } },    { 1, { 7 } } },
        { { 2, { 5, 6 } },   { 3, { 7, 6, 5 } }, { 3, { 7, 5, 6 } } },
        { { 1, { 6 } },      { 2, { 5, 6 } },    { 2, { 6, 5 } } },
        { { 2, { 1, 2 } },   { 0 },              { 0 } },
    };
    DXGK_HOTPLUG_OUTPUT_ORDER Orders[DXGK_HOTPLUG_MAX_OUTPUT_ORDERS], Order;
    ULONG Index;

    RtlZeroMemory(Orders, sizeof(Orders));
    Orders[0].Count = 3;
    Orders[0].Target[0] = 7;
    Orders[0].Target[1] = 5;
    Orders[0].Target[2] = 6;
    Orders[1].Count = 2;
    Orders[1].Target[0] = 6;
    Orders[1].Target[1] = 5;
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        DxgkHotPlugWorkCoreOrderOutputs(Orders, &Cases[Index].InUse, &Cases[Index].Outputs, &Order);
        ok(RtlEqualMemory(&Order, &Cases[Index].Expected, sizeof(Order)), "case %lu: %lu outputs, %lu, %lu, %lu\n", Index,
           Order.Count, Order.Target[0], Order.Target[1], Order.Target[2]);
    }
}

static VOID DxgkHotPlugWorkTestOverruledOrder(VOID)
{
    static const DXGK_HOTPLUG_OUTPUT_ORDER Two = { 2, { 1, 2 } }, Swapped = { 2, { 2, 1 } }, Three = { 3, { 2, 3, 1 } }, Other = { 2, { 4, 5 } };
    DXGK_HOTPLUG_OUTPUT_ORDER Orders[DXGK_HOTPLUG_MAX_OUTPUT_ORDERS];

    RtlZeroMemory(Orders, sizeof(Orders));
    DxgkHotPlugWorkCoreRememberOutputOrder(Orders, &Other);
    DxgkHotPlugWorkCoreRememberOutputOrder(Orders, &Swapped);
    DxgkHotPlugWorkCoreForgetOverruledOrder(Orders, &Swapped, &Three);
    ok(RtlEqualMemory(&Orders[0], &Swapped, sizeof(Swapped)), "an order that agrees is kept\n");
    DxgkHotPlugWorkCoreRememberOutputOrder(Orders, &Two);
    DxgkHotPlugWorkCoreForgetOverruledOrder(Orders, &Other, &Three);
    DxgkHotPlugWorkCoreForgetOverruledOrder(Orders, &Two, &Swapped);
    ok_eq_ulong(Orders[1].Count, 2UL);
    ok(RtlEqualMemory(&Orders[0], &Two, sizeof(Two)), "only a larger desktop overrules an order\n");
    DxgkHotPlugWorkCoreForgetOverruledOrder(Orders, &Two, &Three);
    ok(RtlEqualMemory(&Orders[0], &Other, sizeof(Other)), "the order in between is still first\n");
    ok_eq_ulong(Orders[1].Count, 0UL);
}

static VOID DxgkHotPlugWorkTestSavedOrders(VOID)
{
    static const DXGK_HOTPLUG_OUTPUT_ORDER Two = { 2, { 10, 11 } }, Swapped = { 2, { 11, 10 } }, Three = { 3, { 12, 11, 10 } };
    DXGK_HOTPLUG_SAVED_ORDERS Saved;

    RtlZeroMemory(&Saved, sizeof(Saved));
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "a value without a version");
    Saved.Version = DXGK_HOTPLUG_SAVED_ORDERS_VERSION;
    ok_bool_true(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "no order");
    Saved.Orders[0] = Two;
    Saved.Orders[1] = Three;
    ok_bool_true(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "two orders");
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved) - 1), "a short value");
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, 0), "an empty value");
    Saved.Version++;
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "another version");
    Saved.Version--;
    Saved.Orders[1] = Swapped;
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "the same outputs twice");
    Saved.Orders[1] = Three;
    Saved.Orders[1].Target[2] = 12;
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "an output twice in an order");
    Saved.Orders[1] = Three;
    Saved.Orders[0].Count = 1;
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "an order of one output");
    Saved.Orders[0].Count = DXGK_HOTPLUG_MAX_ORDER_OUTPUTS + 1;
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "too many outputs");
    Saved.Orders[0].Count = MAXULONG;
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "a count out of range");
    Saved.Orders[0].Count = 0;
    ok_bool_false(DxgkHotPlugWorkCoreSavedOrdersValid(&Saved, sizeof(Saved)), "an order after an empty one");
}

START_TEST(DxgkHotPlugWork)
{
    DxgkHotPlugWorkTestSystemChoosesTopology();
    DxgkHotPlugWorkTestOutputOrder();
    DxgkHotPlugWorkTestOverruledOrder();
    DxgkHotPlugWorkTestSavedOrders();
    DxgkHotPlugWorkTestNewOutputs();
    DxgkHotPlugWorkTestMonitorOnDetachedDisplay();
    DxgkHotPlugWorkTestMonitorDeparture();
    DxgkHotPlugWorkTestSourceLeavesDesktop();
    DxgkHotPlugWorkTestSourceOffDesktopLosesPath();
    DxgkHotPlugWorkTestEmptyTopologyCommit();
    DxgkHotPlugWorkTestCoalescing();
    DxgkHotPlugWorkTestDrainWithoutRebuild();
    DxgkHotPlugWorkTestRebuildAwaitsEnumeration();
    DxgkHotPlugWorkTestLifecycleClose();
    DxgkHotPlugWorkTestEnumerationEpoch();
    DxgkHotPlugWorkTestZeroPresentEnumeration();
    DxgkHotPlugWorkTestStopRecoveryOrdering();
    DxgkHotPlugWorkTestBoundedRetry();
    DxgkHotPlugWorkTestDesktopOutput();
    DxgkHotPlugWorkTestPathImportance();
    DxgkHotPlugWorkTestExtendSource();
    DxgkHotPlugWorkTestSourcePrimary();
    DxgkHotPlugWorkTestDisplayChangeNotice();
    DxgkHotPlugWorkTestConnectorChangeBeforeStart();
    DxgkHotPlugWorkTestTargetEnumCursor();
    DxgkHotPlugWorkTestDisplaysAdded();
}
