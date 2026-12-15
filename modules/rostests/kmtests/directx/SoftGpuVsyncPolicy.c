/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     SoftGPU VSync phase and notification policy tests
 */

#include <kmt_test.h>
#include <windef.h>
#include <dispmprt.h>
#include "adapter_start_core.h"
#include "vsync_policy_core.h"

static VOID
CheckPolicy(
    _In_ ULONG State,
    _In_ BOOLEAN Valid,
    _In_ BOOLEAN PhaseEnabled,
    _In_ BOOLEAN NotificationEnabled,
    _In_ BOOLEAN CancelTimer)
{
    SOFTGPU_VSYNC_POLICY Policy;

    RtlFillMemory(&Policy, sizeof(Policy), 0x55);
    ok_eq_bool(SoftGpuVsyncEvaluatePolicy(State, &Policy), Valid);
    ok_eq_bool(Policy.PhaseEnabled, PhaseEnabled);
    ok_eq_bool(Policy.NotificationEnabled, NotificationEnabled);
    ok_eq_bool(Policy.CancelTimer, CancelTimer);
}

static VOID
CheckControlSource(VOID)
{
    /* The request dxgkrnl makes when it starts a display adapter */
    ok_eq_bool(SoftGpuVsyncControlSourceValid(DxgkAdapterStartVsyncControlSourceId(), 1), TRUE);
    ok_eq_bool(SoftGpuVsyncControlSourceValid(D3DDDI_ID_ALL, 1), TRUE);
    ok_eq_bool(SoftGpuVsyncControlSourceValid(D3DDDI_ID_ALL, 2), TRUE);
    ok_eq_bool(SoftGpuVsyncControlSourceValid(0, 1), TRUE);
    ok_eq_bool(SoftGpuVsyncControlSourceValid(1, 2), TRUE);
    ok_eq_bool(SoftGpuVsyncControlSourceValid(1, 1), FALSE);
    ok_eq_bool(SoftGpuVsyncControlSourceValid(D3DDDI_ID_UNINITIALIZED, 1), FALSE);
}

START_TEST(SoftGpuVsyncPolicy)
{
    CheckControlSource();

    CheckPolicy(
        SoftGpuVsyncEnable,
        TRUE,
        TRUE,
        TRUE,
        FALSE);
    CheckPolicy(
        SoftGpuVsyncDisableKeepPhase,
        TRUE,
        TRUE,
        FALSE,
        FALSE);
    CheckPolicy(
        SoftGpuVsyncDisableNoPhase,
        TRUE,
        FALSE,
        FALSE,
        TRUE);
    CheckPolicy(
        MAXULONG,
        FALSE,
        FALSE,
        FALSE,
        FALSE);

    ok_eq_bool(SoftGpuVsyncCanDeliverNotification(TRUE, TRUE, TRUE, TRUE), TRUE);
    ok_eq_bool(SoftGpuVsyncCanDeliverNotification(FALSE, TRUE, TRUE, TRUE), FALSE);
    ok_eq_bool(SoftGpuVsyncCanDeliverNotification(TRUE, FALSE, TRUE, TRUE), FALSE);
    ok_eq_bool(SoftGpuVsyncCanDeliverNotification(TRUE, TRUE, FALSE, TRUE), FALSE);
    ok_eq_bool(SoftGpuVsyncCanDeliverNotification(TRUE, TRUE, TRUE, FALSE), FALSE);
}

/* EOF */
