/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A shared texture is owned by its adapter and by the display adapter that renders through it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"
#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

#define SHARE 0x4d4d4553u

static const LUID RenderLuid = {10, 0}, DisplayLuid = {11, 0}, OtherLuid = {12, 0}, OtherRenderLuid = {13, 0};
static DXGKRNL_ADAPTER Render, OtherRender;
static DXGKRNL_DEVICE Device;
static DXGKVMM_RESOURCE Resource;
static DXGKVMM_ALLOCATION Allocation;
static PDXGKRNL_ADAPTER Partner = &Render;
static LONG PartnerReferences;
static ULONG OwnerProcess, OtherProcess;

PDXGKRNL_ADAPTER
DxgkReferenceBasicRender(const LUID *Luid)
{
    if (Partner == NULL || !RtlEqualLuid(Luid, &DisplayLuid))
        return NULL;
    PartnerReferences++;
    return Partner;
}

VOID
DxgkDereferenceAdapter(PDXGKRNL_ADAPTER Adapter)
{
    HOST_CHECK(Adapter == Partner);
    PartnerReferences--;
}

static VOID
Check(PCSTR Case, const LUID *Luid, PVOID Process, NTSTATUS Expected)
{
    NTSTATUS Status = DxgkVidMmValidateSharedResourceOwner(SHARE, Luid, (PEPROCESS)Process);

    HOST_CHECK_MSG(Status == Expected, "%s: 0x%08x, expected 0x%08x", Case, (unsigned)Status, (unsigned)Expected);
    HOST_CHECK_MSG(PartnerReferences == 0, "%s: %d adapter references left", Case, (int)PartnerReferences);
    HOST_CHECK_MSG(Resource.ReferenceCount == 1, "%s: %d resource references", Case, (int)Resource.ReferenceCount);
}

int
main(void)
{
    DxgkpVidMmEnsureGlobalsInitialized();
    Render.AdapterLuid = RenderLuid;
    OtherRender.AdapterLuid = OtherRenderLuid;
    Device.Adapter = &Render;
    Device.OwnerProcess = (PEPROCESS)&OwnerProcess;
    Resource.Adapter = &Render;
    Resource.Device = &Device;
    Resource.Handle = SHARE;
    Resource.GlobalShareHandle = SHARE;
    Resource.Shareable = TRUE;
    Resource.ReferenceCount = 1;
    Resource.AllocationCount = 1;
    InitializeListHead(&Resource.AllocationList);
    InsertTailList(&DxgkVidMmResourceListHead, &Resource.GlobalResourceEntry);
    InsertTailList(&DxgkVidMmShareHashHeads[SHARE & (DXGKVMM_ALLOCATION_HASH_BUCKETS - 1)], &Resource.ShareHashEntry);
    Allocation.Resource = &Resource;
    Allocation.Device = &Device;
    Allocation.Adapter = &Render;
    InsertTailList(&Resource.AllocationList, &Allocation.ResourceEntry);

    Check("render adapter", &RenderLuid, &OwnerProcess, STATUS_SUCCESS);
    Check("its display adapter", &DisplayLuid, &OwnerProcess, STATUS_SUCCESS);
    Check("another adapter", &OtherLuid, &OwnerProcess, STATUS_INVALID_PARAMETER);
    Check("another process", &DisplayLuid, &OtherProcess, STATUS_ACCESS_DENIED);
    Partner = &OtherRender;
    Check("display of another renderer", &DisplayLuid, &OwnerProcess, STATUS_INVALID_PARAMETER);
    Partner = NULL;
    Check("display without a renderer", &DisplayLuid, &OwnerProcess, STATUS_INVALID_PARAMETER);
    return HOST_CHECK_DONE();
}
