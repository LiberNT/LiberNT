/*
 * PROJECT:     LiberNT BCM2711 display
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Shared transaction for the two differently typed WDK mode-set interfaces
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
static NTSTATUS
MODESET_FN(const DXGK_DISPLAY_INFORMATION *Fb, D3DKMDT_HVIDPN V,
           const DXGK_VIDPN_INTERFACE *I, BOOLEAN Populate, BOOLEAN NeedPin)
{
    SET_HANDLE Set;
    const SET_IFACE *Ops;
    const SET_MODE *Pinned = NULL;
    SET_MODE *New;
    NTSTATUS Status, Release;

    Status = I->ACQUIRE(V, 0, &Set, &Ops);
    if (Status != STATUS_SUCCESS) return Status;
    Status = Ops->pfnAcquirePinnedModeInfo(Set, &Pinned);
    if (Status == STATUS_SUCCESS && Pinned)
    {
        Status = MATCH(Fb, Pinned) ? STATUS_SUCCESS : STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
        Release = Ops->pfnReleaseModeInfo(Set, Pinned);
        if (!NT_SUCCESS(Release)) Status = Release;
    }
    else if (Status == STATUS_SUCCESS)
        Status = STATUS_INVALID_DEVICE_STATE;
    Release = I->RELEASE(V, Set);
    if (!NT_SUCCESS(Release)) return Release;
    if (Status != STATUS_GRAPHICS_MODE_NOT_PINNED) return Status;
    if (NeedPin) return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
    if (!Populate) return STATUS_SUCCESS;

    Status = I->CREATE(V, 0, &Set, &Ops);
    if (Status != STATUS_SUCCESS) return Status;
    Status = Ops->pfnCreateNewModeInfo(Set, &New);
    if (Status == STATUS_SUCCESS)
    {
        FILL(Fb, New);
        Status = Ops->pfnAddMode(Set, New);
        if (Status != STATUS_SUCCESS) Ops->pfnReleaseModeInfo(Set, New);
        else Status = I->ASSIGN(V, 0, Set);
    }
    if (Status != STATUS_SUCCESS) I->RELEASE(V, Set);
    return Status;
}
#undef MODESET_FN
#undef SET_HANDLE
#undef SET_IFACE
#undef SET_MODE
#undef ACQUIRE
#undef RELEASE
#undef CREATE
#undef ASSIGN
#undef MATCH
#undef FILL
