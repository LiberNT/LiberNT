/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     VidPN topology validation
 *
 * A topology says which framebuffer feeds which monitor.  Two sources on one
 * target is not clone mode, it is two writers to one scanout.
 */

#include <kmt_test.h>
#include "display_core.h"

static VOID TestAddAndFind(VOID)
{
    DXGK_VIDPN_TOPOLOGY Topology;
    ULONG SourceId = 0xFFFFFFFF;

    DxgkVidPnCoreTopologyInitialize(&Topology);
    ok_eq_ulong(Topology.PathCount, 0UL);

    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 0, 0); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_eq_ulong(Topology.PathCount, 1UL);
    ok_bool_true(DxgkVidPnCoreFindPath(&Topology, 0, 0), "path present");
    ok_bool_false(DxgkVidPnCoreFindPath(&Topology, 0, 1), "other target absent");

    ok_bool_true(DxgkVidPnCoreTargetIsDriven(&Topology, 0, &SourceId), "target driven");
    ok_eq_ulong(SourceId, 0UL);
    ok_bool_false(DxgkVidPnCoreTargetIsDriven(&Topology, 1, &SourceId), "target not driven");

    /* The same path twice is a caller bug, not a second display. */
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 0, 0); ok_eq_hex(Observed, STATUS_OBJECT_NAME_COLLISION); }
    ok_eq_ulong(Topology.PathCount, 1UL);
}

static VOID TestCloneAndConflict(VOID)
{
    DXGK_VIDPN_TOPOLOGY Topology;

    DxgkVidPnCoreTopologyInitialize(&Topology);

    /* One source driving several targets is clone mode and is allowed. */
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 0, 0); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 0, 1); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 0, 2); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { ULONG Observed = DxgkVidPnCoreCountTargetsForSource(&Topology, 0); ok_eq_ulong(Observed, 3UL); }

    /*
     * A monitor takes its picture from exactly one source.  Two sources on one
     * target would have two framebuffers scanning out to the same display.
     */
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 1, 0); ok_eq_hex(Observed, STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY); }
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 1, 3); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { ULONG Observed = DxgkVidPnCoreCountTargetsForSource(&Topology, 1); ok_eq_ulong(Observed, 1UL); }
    { ULONG Observed = DxgkVidPnCoreCountTargetsForSource(&Topology, 9); ok_eq_ulong(Observed, 0UL); }
}

static VOID TestRemoval(VOID)
{
    DXGK_VIDPN_TOPOLOGY Topology;
    ULONG SourceId;

    DxgkVidPnCoreTopologyInitialize(&Topology);
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 0, 0); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 0, 1); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 1, 2); ok_eq_hex(Observed, STATUS_SUCCESS); }

    { NTSTATUS Observed = DxgkVidPnCoreRemovePath(&Topology, 0, 1); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_eq_ulong(Topology.PathCount, 2UL);
    ok_bool_false(DxgkVidPnCoreFindPath(&Topology, 0, 1), "removed");
    /* Removing the middle entry must not disturb the others. */
    ok_bool_true(DxgkVidPnCoreFindPath(&Topology, 0, 0), "first survives");
    ok_bool_true(DxgkVidPnCoreFindPath(&Topology, 1, 2), "last survives");

    { NTSTATUS Observed = DxgkVidPnCoreRemovePath(&Topology, 0, 1); ok_eq_hex(Observed, STATUS_NOT_FOUND); }

    /* A freed target may be driven by a different source afterwards. */
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 2, 1); ok_eq_hex(Observed, STATUS_SUCCESS); }
    ok_bool_true(DxgkVidPnCoreTargetIsDriven(&Topology, 1, &SourceId), "redriven");
    ok_eq_ulong(SourceId, 2UL);
}

static VOID TestValidation(VOID)
{
    DXGK_VIDPN_TOPOLOGY Topology;

    DxgkVidPnCoreTopologyInitialize(&Topology);
    { NTSTATUS Observed = DxgkVidPnCoreValidateTopology(&Topology, 2, 2); ok_eq_hex(Observed, STATUS_SUCCESS); }

    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 0, 0); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 1, 1); ok_eq_hex(Observed, STATUS_SUCCESS); }
    { NTSTATUS Observed = DxgkVidPnCoreValidateTopology(&Topology, 2, 2); ok_eq_hex(Observed, STATUS_SUCCESS); }

    /* A path naming hardware the adapter does not have would index past the
     * source or target array the first time it is walked. */
    { NTSTATUS Observed = DxgkVidPnCoreValidateTopology(&Topology, 1, 2); ok_eq_hex(Observed, STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE); }
    { NTSTATUS Observed = DxgkVidPnCoreValidateTopology(&Topology, 2, 1); ok_eq_hex(Observed, STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_TARGET); }
}

static VOID TestCapacity(VOID)
{
    DXGK_VIDPN_TOPOLOGY Topology;
    ULONG Added;

    DxgkVidPnCoreTopologyInitialize(&Topology);
    for (Added = 0; Added < DXGK_VIDPN_CORE_MAX_PATHS; ++Added)
    {
        if (!NT_SUCCESS(DxgkVidPnCoreAddPath(&Topology, 0, Added)))
            break;
    }
    ok_eq_ulong(Added, (ULONG)DXGK_VIDPN_CORE_MAX_PATHS);
    { NTSTATUS Observed = DxgkVidPnCoreAddPath(&Topology, 0, 999); ok_eq_hex(Observed, STATUS_INSUFFICIENT_RESOURCES); }
}

static VOID TestOrientation(VOID)
{
    D3DKMDT_VIDPN_PRESENT_PATH_ROTATION_SUPPORT Support;

    ok_eq_ulong(DxgkVidPnCoreOrientation(D3DKMDT_VPPR_IDENTITY), 0UL);
    ok_eq_ulong(DxgkVidPnCoreOrientation(D3DKMDT_VPPR_ROTATE90), 1UL);
    ok_eq_ulong(DxgkVidPnCoreOrientation(D3DKMDT_VPPR_ROTATE180), 2UL);
    ok_eq_ulong(DxgkVidPnCoreOrientation(D3DKMDT_VPPR_ROTATE270), 3UL);
    ok_eq_ulong(DxgkVidPnCoreOrientation(D3DKMDT_VPPR_UNPINNED), 0UL);
    ok_eq_ulong(DxgkVidPnCoreOrientation(D3DKMDT_VPPR_NOTSPECIFIED), 0UL);
    RtlZeroMemory(&Support, sizeof(Support));
    Support.Rotate270 = 1;
    ok_bool_false(DxgkVidPnCoreRotationSupported(Support, D3DKMDT_VPPR_ROTATE90), "only 270 degrees are supported");
    ok_bool_false(DxgkVidPnCoreRotationSupported(Support, D3DKMDT_VPPR_ROTATE180), "only 270 degrees are supported");
    ok_bool_true(DxgkVidPnCoreRotationSupported(Support, D3DKMDT_VPPR_ROTATE270), "270 degrees are supported");
    ok_bool_true(DxgkVidPnCoreRotationSupported(Support, D3DKMDT_VPPR_IDENTITY), "a path that rotates also goes back");
}

static VOID TestSelectRotation(VOID)
{
    D3DKMDT_VIDPN_PRESENT_PATH_ROTATION_SUPPORT Support;

    RtlZeroMemory(&Support, sizeof(Support));
    ok_eq_int(DxgkVidPnCoreSelectRotation(Support), D3DKMDT_VPPR_IDENTITY);
    Support.Rotate90 = 1;
    ok_eq_int(DxgkVidPnCoreSelectRotation(Support), D3DKMDT_VPPR_ROTATE90);
    Support.Identity = 1;
    ok_eq_int(DxgkVidPnCoreSelectRotation(Support), D3DKMDT_VPPR_IDENTITY);
    RtlZeroMemory(&Support, sizeof(Support));
    Support.Rotate180 = 1;
    Support.Rotate270 = 1;
    ok_eq_int(DxgkVidPnCoreSelectRotation(Support), D3DKMDT_VPPR_ROTATE180);
    Support.Rotate180 = 0;
    ok_eq_int(DxgkVidPnCoreSelectRotation(Support), D3DKMDT_VPPR_ROTATE270);
    RtlZeroMemory(&Support, sizeof(Support));
    Support.Offset90 = 1;
    ok_eq_int(DxgkVidPnCoreSelectRotation(Support), D3DKMDT_VPPR_IDENTITY);
}

START_TEST(DxgkVidPnTopology)
{
    TestAddAndFind();
    TestCloneAndConflict();
    TestRemoval();
    TestValidation();
    TestCapacity();
    TestSelectRotation();
    TestOrientation();
}

/* EOF */
