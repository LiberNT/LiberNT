/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The flip queue and vsync pacing
 *
 * A flip changes what the display scans out.  Flipping without owning the
 * VidPN source lets one client display over another's output.
 */

#include <kmt_test.h>
#include "display_core.h"

static VOID TestSourceOwnership(VOID)
{
    DXGK_FLIP_QUEUE Queue;

    DxgkFlipCoreInitialize(&Queue, 0);
    ok_bool_false(Queue.OwnsSource, "no ownership by default");

    /* Scanning out requires owning the source. */
    { NTSTATUS Observed = DxgkFlipCoreQueue(&Queue, 0x100, DxgkFlipIntervalImmediate); ok_eq_hex(Observed, STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE); }
    { ULONG Observed = DxgkFlipCoreQueuedCount(&Queue); ok_eq_ulong(Observed, 0UL); }

    DxgkFlipCoreSetSourceOwnership(&Queue, TRUE);
    { NTSTATUS Observed = DxgkFlipCoreQueue(&Queue, 0x100, DxgkFlipIntervalImmediate); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { ULONG Observed = DxgkFlipCoreQueuedCount(&Queue); ok_eq_ulong(Observed, 1UL); }

    /* Losing ownership stops further flips but does not discard queued ones. */
    DxgkFlipCoreSetSourceOwnership(&Queue, FALSE);
    { NTSTATUS Observed = DxgkFlipCoreQueue(&Queue, 0x200, DxgkFlipIntervalImmediate); ok_eq_hex(Observed, STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE); }
    { ULONG Observed = DxgkFlipCoreQueuedCount(&Queue); ok_eq_ulong(Observed, 1UL); }
}

static VOID TestImmediateFlip(VOID)
{
    DXGK_FLIP_QUEUE Queue;
    ULONGLONG Presented = 0;

    DxgkFlipCoreInitialize(&Queue, 0);
    DxgkFlipCoreSetSourceOwnership(&Queue, TRUE);

    ok_bool_false(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "an empty queue presents nothing");

    { NTSTATUS Observed = DxgkFlipCoreQueue(&Queue, 0x100, DxgkFlipIntervalImmediate); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_bool_true(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "immediate flip presents");
    ok_eq_ulonglong(Presented, 0x100ULL);
    ok_eq_ulonglong(Queue.ScannedOutCookie, 0x100ULL);
    { ULONG Observed = DxgkFlipCoreQueuedCount(&Queue); ok_eq_ulong(Observed, 0UL); }
}

static VOID TestIntervalPacing(VOID)
{
    DXGK_FLIP_QUEUE Queue;
    ULONGLONG Presented = 0;

    DxgkFlipCoreInitialize(&Queue, 0);
    DxgkFlipCoreSetSourceOwnership(&Queue, TRUE);

    /* An interval of two must wait two vsyncs; presenting early is a tear. */
    { NTSTATUS Observed = DxgkFlipCoreQueue(&Queue, 0x300, DxgkFlipIntervalTwo); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_bool_false(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "first vsync waits");
    ok_bool_false(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "second vsync waits");
    ok_bool_true(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "third vsync presents");
    ok_eq_ulonglong(Presented, 0x300ULL);

    { NTSTATUS Observed = DxgkFlipCoreQueue(&Queue, 0x400, (DXGK_FLIP_INTERVAL)99); ok_eq_hex(Observed, STATUS_INVALID_PARAMETER); }
    { NTSTATUS Observed = DxgkFlipCoreQueue(&Queue, 0, DxgkFlipIntervalOne); ok_eq_hex(Observed, STATUS_INVALID_PARAMETER); }
}

static VOID TestQueueOrderAndDepth(VOID)
{
    DXGK_FLIP_QUEUE Queue;
    ULONGLONG Presented = 0;
    ULONG Queued;

    DxgkFlipCoreInitialize(&Queue, 0);
    DxgkFlipCoreSetSourceOwnership(&Queue, TRUE);

    for (Queued = 0; Queued < DXGK_FLIP_CORE_MAX_QUEUED; ++Queued)
    {
        if (!NT_SUCCESS(DxgkFlipCoreQueue(&Queue, 0x1000 + Queued, DxgkFlipIntervalImmediate)))
            break;
    }
    ok_eq_ulong(Queued, (ULONG)DXGK_FLIP_CORE_MAX_QUEUED);

    /* A full queue must refuse rather than overwrite a pending flip. */
    { NTSTATUS Observed = DxgkFlipCoreQueue(&Queue, 0x9999, DxgkFlipIntervalImmediate); ok_eq_hex(Observed, STATUS_GRAPHICS_TOO_MANY_REFERENCES); }

    /* Flips present in the order they were queued, or frames arrive out of
     * order on screen. */
    ok_bool_true(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "first");
    ok_eq_ulonglong(Presented, 0x1000ULL);
    ok_bool_true(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "second");
    ok_eq_ulonglong(Presented, 0x1001ULL);

    /* Space frees as flips retire, and the ring wraps rather than filling up. */
    { NTSTATUS Observed = DxgkFlipCoreQueue(&Queue, 0x2000, DxgkFlipIntervalImmediate); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_bool_true(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "third");
    ok_eq_ulonglong(Presented, 0x1002ULL);
    ok_bool_true(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "fourth");
    ok_eq_ulonglong(Presented, 0x1003ULL);
    ok_bool_true(DxgkFlipCoreNotifyVSync(&Queue, &Presented), "wrapped entry");
    ok_eq_ulonglong(Presented, 0x2000ULL);
    { ULONG Observed = DxgkFlipCoreQueuedCount(&Queue); ok_eq_ulong(Observed, 0UL); }
}

static VOID TestScanoutStatus(VOID)
{
    { NTSTATUS Observed = DxgkFlipCoreScanoutStatus(STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE); ok_eq_hex(Observed, STATUS_GRAPHICS_PRESENT_OCCLUDED); }
    { NTSTATUS Observed = DxgkFlipCoreScanoutStatus(STATUS_GRAPHICS_PRESENT_OCCLUDED); ok_eq_hex(Observed, STATUS_GRAPHICS_PRESENT_OCCLUDED); }
    { NTSTATUS Observed = DxgkFlipCoreScanoutStatus(STATUS_SUCCESS); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { NTSTATUS Observed = DxgkFlipCoreScanoutStatus(STATUS_DEVICE_REMOVED); ok_eq_hex(Observed, STATUS_DEVICE_REMOVED); }
}

static VOID TestRefusedFlip(VOID)
{
    static const NTSTATUS Refused[] =
    {
        STATUS_INSUFFICIENT_RESOURCES,
        STATUS_IO_TIMEOUT,
        STATUS_NOT_SUPPORTED,
        STATUS_INVALID_PARAMETER,
        STATUS_GRAPHICS_NO_VIDEO_MEMORY,
        STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE,
    };
    static const NTSTATUS Kept[] =
    {
        STATUS_SUCCESS,
        STATUS_PENDING,
        STATUS_RETRY,
        STATUS_CANCELLED,
        STATUS_DEVICE_BUSY,
        STATUS_DELETE_PENDING,
        STATUS_DEVICE_REMOVED,
        STATUS_INVALID_HANDLE,
        STATUS_THREAD_IS_TERMINATING,
        STATUS_GRAPHICS_ADAPTER_WAS_RESET,
        STATUS_GRAPHICS_ALLOCATION_BUSY,
        STATUS_GRAPHICS_PRESENT_OCCLUDED,
        STATUS_GRAPHICS_VIDPN_SOURCE_IN_USE,
    };
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Refused); ++Index)
        ok(DxgkFlipCoreRefused(Refused[Index]), "0x%08lX is a refusal\n", Refused[Index]);
    for (Index = 0; Index < RTL_NUMBER_OF(Kept); ++Index)
        ok(!DxgkFlipCoreRefused(Kept[Index]), "0x%08lX is not a refusal\n", Kept[Index]);
}

static VOID TestCompositorOcclusion(VOID)
{
    ok_bool_true(DxgkFlipCoreCompositorOccluded(FALSE, TRUE), "another device's exclusive ownership");
    ok_bool_false(DxgkFlipCoreCompositorOccluded(TRUE, TRUE), "the compositor's own exclusive ownership");
    ok_bool_false(DxgkFlipCoreCompositorOccluded(FALSE, FALSE), "another device's shared ownership");
    ok_bool_false(DxgkFlipCoreCompositorOccluded(TRUE, FALSE), "the compositor's own shared ownership");
}

START_TEST(DxgkFlipQueue)
{
    TestScanoutStatus();
    TestRefusedFlip();
    TestCompositorOcclusion();
    TestSourceOwnership();
    TestImmediateFlip();
    TestIntervalPacing();
    TestQueueOrderAndDepth();
}

/* EOF */
