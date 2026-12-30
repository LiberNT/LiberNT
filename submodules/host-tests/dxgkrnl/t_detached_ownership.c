/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The VidPN ownership query reports a detached desktop's source as occluded, as its flips are
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/directx/dxgkrnl/vidpn.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER TheAdapter;
static DXGKP_SOURCE_OWNER_ADAPTER_STATE TheOwners;
static LONG MutexDepth;

PDXGKRNL_ADAPTER DxgkLookupAdapterByHandle(D3DKMT_HANDLE hAdapter) { return hAdapter == 1 ? &TheAdapter : NULL; }
VOID DxgkDereferenceAdapter(PDXGKRNL_ADAPTER Adapter) { HOST_CHECK(Adapter == &TheAdapter); }

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)WaitReason; (void)WaitMode; (void)Alertable;
    HOST_CHECK(Object == &TheAdapter.VidPnMutex && Timeout == NULL);
    MutexDepth++;
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    (void)Wait;
    HOST_CHECK(Mutex == &TheAdapter.VidPnMutex);
    MutexDepth--;
    return 0;
}

int main(void)
{
    D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP Check0 = { 1, 0 }, Check9 = { 1, 9 };

    DxgkpEnsureSourceOwnerMutex();
    TheOwners.Adapter = &TheAdapter;
    InsertTailList(&g_SourceOwnerAdapterList, &TheOwners.Entry);
    TheAdapter.State = DxgkAdapterStateStarted;
    TheAdapter.NumberOfVideoPresentSources = 2;
    TheAdapter.VidPnCommitted = TRUE;
    HOST_CHECK_MSG(DxgkCheckVidPnExclusiveOwnership(&Check0) == STATUS_SUCCESS, "a source scanned out and unowned is free");

    TheAdapter.VidPnCommitted = FALSE;
    TheAdapter.HeadlessDesktop = TRUE;
    HOST_CHECK_MSG(DxgkCheckVidPnExclusiveOwnership(&Check0) == STATUS_GRAPHICS_PRESENT_OCCLUDED, "the source of a detached desktop is occluded, as its flips are");

    TheAdapter.VidPnCommitted = TRUE;
    TheAdapter.HeadlessDesktop = FALSE;
    TheOwners.Owners[0].OwnerDevice = (PVOID)&TheOwners;
    TheOwners.Owners[0].OwnerType = D3DKMT_VIDPNSOURCEOWNER_EXCLUSIVE;
    HOST_CHECK_MSG(DxgkCheckVidPnExclusiveOwnership(&Check0) == STATUS_GRAPHICS_PRESENT_OCCLUDED, "an exclusively owned source is occluded");

    HOST_CHECK_MSG(DxgkCheckVidPnExclusiveOwnership(&Check9) == STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE, "a source past the adapter's is invalid");
    HOST_CHECK_MSG(MutexDepth == 0, "the VidPN mutex is released on every path");
    HOST_CHECK(g_SourceOwnerMutex.Owner == NULL && KeGetCurrentIrql() == PASSIVE_LEVEL);
    return HOST_CHECK_DONE();
}
