/*
 * PROJECT:     LiberNT BCM2711 display
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Negotiate one source and the unchanged POST raster
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#ifndef PI4_DISPLAY_OF
#define PI4_DISPLAY_OF(Context) ((PI4_DISPLAY *)(Context))
#endif

static VOID Pi4Signal(const DXGK_DISPLAY_INFORMATION *Fb, D3DKMDT_VIDEO_SIGNAL_INFO *S)
{
    RtlZeroMemory(S, sizeof(*S));
    S->VideoStandard = D3DKMDT_VSS_OTHER;
    S->ActiveSize.cx = Fb->Width;
    S->ActiveSize.cy = Fb->Height;
    S->TotalSize = S->ActiveSize;
    S->VSyncFreq.Numerator = S->VSyncFreq.Denominator = D3DKMDT_FREQUENCY_NOTSPECIFIED;
    S->HSyncFreq = S->VSyncFreq;
    S->PixelRate = D3DKMDT_FREQUENCY_NOTSPECIFIED;
    S->ScanLineOrdering = D3DDDI_VSSLO_OTHER;
}

static VOID Pi4FillSource(const DXGK_DISPLAY_INFORMATION *Fb, D3DKMDT_VIDPN_SOURCE_MODE *M)
{
    D3DKMDT_GRAPHICS_RENDERING_FORMAT *G = &M->Format.Graphics;
    M->Type = D3DKMDT_RMT_GRAPHICS;
    G->PrimSurfSize.cx = Fb->Width;
    G->PrimSurfSize.cy = Fb->Height;
    G->VisibleRegionSize = G->PrimSurfSize;
    G->Stride = Fb->Width * 4;
    G->PixelFormat = D3DDDIFMT_A8R8G8B8;
    G->ColorBasis = D3DKMDT_CB_SCRGB;
    G->PixelValueAccessMode = D3DKMDT_PVAM_DIRECT;
}

static BOOLEAN Pi4MatchSource(const DXGK_DISPLAY_INFORMATION *Fb, const D3DKMDT_VIDPN_SOURCE_MODE *M)
{
    const D3DKMDT_GRAPHICS_RENDERING_FORMAT *G = &M->Format.Graphics;
    return M->Type == D3DKMDT_RMT_GRAPHICS &&
        G->PrimSurfSize.cx == Fb->Width && G->PrimSurfSize.cy == Fb->Height &&
        G->VisibleRegionSize.cx == Fb->Width && G->VisibleRegionSize.cy == Fb->Height &&
        G->Stride >= Fb->Width * 4 && G->Stride <= MAXLONG &&
        (G->ColorBasis == D3DKMDT_CB_SCRGB || G->ColorBasis == D3DKMDT_CB_SRGB) &&
        G->PixelValueAccessMode == D3DKMDT_PVAM_DIRECT &&
        (G->PixelFormat == D3DDDIFMT_A8R8G8B8 || G->PixelFormat == D3DDDIFMT_X8R8G8B8);
}

static VOID Pi4FillTarget(const DXGK_DISPLAY_INFORMATION *Fb, D3DKMDT_VIDPN_TARGET_MODE *M)
{
    Pi4Signal(Fb, &M->VideoSignalInfo);
    M->Preference = D3DKMDT_MP_PREFERRED;
}

static BOOLEAN Pi4MatchTarget(const DXGK_DISPLAY_INFORMATION *Fb, const D3DKMDT_VIDPN_TARGET_MODE *M)
{
    const D3DKMDT_VIDEO_SIGNAL_INFO *S = &M->VideoSignalInfo;
    return S->VideoStandard == D3DKMDT_VSS_OTHER &&
           S->ActiveSize.cx == Fb->Width && S->ActiveSize.cy == Fb->Height &&
           S->TotalSize.cx == Fb->Width && S->TotalSize.cy == Fb->Height &&
           S->PixelRate == D3DKMDT_FREQUENCY_NOTSPECIFIED &&
           S->VSyncFreq.Numerator == D3DKMDT_FREQUENCY_NOTSPECIFIED &&
           S->VSyncFreq.Denominator == D3DKMDT_FREQUENCY_NOTSPECIFIED &&
           S->HSyncFreq.Numerator == D3DKMDT_FREQUENCY_NOTSPECIFIED &&
           S->HSyncFreq.Denominator == D3DKMDT_FREQUENCY_NOTSPECIFIED &&
           S->ScanLineOrdering == D3DDDI_VSSLO_OTHER;
}

#define MODESET_FN Pi4SourceSet
#define SET_HANDLE D3DKMDT_HVIDPNSOURCEMODESET
#define SET_IFACE DXGK_VIDPNSOURCEMODESET_INTERFACE
#define SET_MODE D3DKMDT_VIDPN_SOURCE_MODE
#define ACQUIRE pfnAcquireSourceModeSet
#define RELEASE pfnReleaseSourceModeSet
#define CREATE pfnCreateNewSourceModeSet
#define ASSIGN pfnAssignSourceModeSet
#define MATCH Pi4MatchSource
#define FILL Pi4FillSource
#include "modeset.inl"
#define MODESET_FN Pi4TargetSet
#define SET_HANDLE D3DKMDT_HVIDPNTARGETMODESET
#define SET_IFACE DXGK_VIDPNTARGETMODESET_INTERFACE
#define SET_MODE D3DKMDT_VIDPN_TARGET_MODE
#define ACQUIRE pfnAcquireTargetModeSet
#define RELEASE pfnReleaseTargetModeSet
#define CREATE pfnCreateNewTargetModeSet
#define ASSIGN pfnAssignTargetModeSet
#define MATCH Pi4MatchTarget
#define FILL Pi4FillTarget
#include "modeset.inl"

static BOOLEAN Pi4MatchPath(const D3DKMDT_VIDPN_PRESENT_PATH *P, BOOLEAN NeedPin)
{
    return !P->VidPnSourceId && !P->VidPnTargetId &&
        !P->VisibleFromActiveTLOffset.cx && !P->VisibleFromActiveTLOffset.cy &&
        !P->VisibleFromActiveBROffset.cx && !P->VisibleFromActiveBROffset.cy &&
        P->GammaRamp.Type == D3DDDI_GAMMARAMP_DEFAULT && !P->GammaRamp.DataSize &&
        P->CopyProtection.CopyProtectionType == D3DKMDT_VPPMT_NOPROTECTION &&
        (P->ContentTransformation.Scaling == D3DKMDT_VPPS_IDENTITY ||
         (!NeedPin && P->ContentTransformation.Scaling == D3DKMDT_VPPS_UNPINNED)) &&
        (P->ContentTransformation.Rotation == D3DKMDT_VPPR_IDENTITY ||
         (!NeedPin && P->ContentTransformation.Rotation == D3DKMDT_VPPR_UNPINNED));
}

static NTSTATUS Pi4Negotiate(PI4_DISPLAY *D, D3DKMDT_HVIDPN V,
    const DXGKARG_ENUMVIDPNCOFUNCMODALITY *E, BOOLEAN Commit)
{
    const DXGK_VIDPN_INTERFACE *I;
    const DXGK_VIDPNTOPOLOGY_INTERFACE *T;
    const D3DKMDT_VIDPN_PRESENT_PATH *Path;
    D3DKMDT_VIDPN_PRESENT_PATH P;
    D3DKMDT_HVIDPNTOPOLOGY Top;
    SIZE_T Count = 0;
    NTSTATUS Status;
    BOOLEAN Pivot;
    if (!D->Scanout.Pixels || !D->QueryVidPn) return STATUS_DEVICE_NOT_READY;
    Status = D->QueryVidPn(V, DXGK_VIDPN_INTERFACE_VERSION_V1, &I);
    if (Status != STATUS_SUCCESS) return Status;
    Status = I->pfnGetTopology(V, &Top, &T);
    if (Status != STATUS_SUCCESS) return Status;
    Status = T->pfnGetNumPaths(Top, &Count);
    if (Status != STATUS_SUCCESS) return Status;
    if (!Count)
    {
        if (!Commit) return STATUS_SUCCESS;
        Status = Pi4SetVisible(&D->Scanout, FALSE);
        if (NT_SUCCESS(Status)) D->Committed = FALSE;
        return Status;
    }
    if (Count != 1) return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
    Status = T->pfnAcquireFirstPathInfo(Top, &Path);
    if (Status != STATUS_SUCCESS || !Path) return NT_SUCCESS(Status) ? STATUS_INVALID_DEVICE_STATE : Status;
    P = *Path;
    Status = T->pfnReleasePathInfo(Top, Path);
    if (Status != STATUS_SUCCESS) return Status;
    if (!Pi4MatchPath(&P, Commit)) return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;

    Status = Pi4SourceSet(&D->Scanout.Mode, V, I, E &&
        !(E->EnumPivotType == D3DKMDT_EPT_VIDPNSOURCE && !E->EnumPivot.VidPnSourceId), Commit);
    if (Status != STATUS_SUCCESS) return Status;
    Status = Pi4TargetSet(&D->Scanout.Mode, V, I, E &&
        !(E->EnumPivotType == D3DKMDT_EPT_VIDPNTARGET && !E->EnumPivot.VidPnTargetId), Commit);
    if (Status != STATUS_SUCCESS) return Status;
    if (E)
    {
        BOOLEAN Changed = FALSE;
        Pivot = !E->EnumPivot.VidPnSourceId && !E->EnumPivot.VidPnTargetId;
        if (P.ContentTransformation.Scaling == D3DKMDT_VPPS_UNPINNED && !(Pivot && E->EnumPivotType == D3DKMDT_EPT_SCALING))
        {
            RtlZeroMemory(&P.ContentTransformation.ScalingSupport, sizeof(P.ContentTransformation.ScalingSupport));
            P.ContentTransformation.ScalingSupport.Identity = 1;
            Changed = TRUE;
        }
        if (P.ContentTransformation.Rotation == D3DKMDT_VPPR_UNPINNED && !(Pivot && E->EnumPivotType == D3DKMDT_EPT_ROTATION))
        {
            RtlZeroMemory(&P.ContentTransformation.RotationSupport, sizeof(P.ContentTransformation.RotationSupport));
            P.ContentTransformation.RotationSupport.Identity = 1;
            Changed = TRUE;
        }
        if (Changed) return T->pfnUpdatePathSupportInfo(Top, &P);
    }
    if (Commit) D->Committed = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY Pi4Supported(PVOID Context, DXGKARG_ISSUPPORTEDVIDPN *A)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    NTSTATUS Status;
    if (!D || !A) return STATUS_INVALID_PARAMETER;
    Pi4Lock(D);
    Status = A->hDesiredVidPn ? Pi4Negotiate(D, A->hDesiredVidPn, NULL, FALSE) :
             (D->Scanout.Pixels ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY);
    A->IsVidPnSupported = Status == STATUS_SUCCESS;
    KeReleaseMutex(&D->Mutex, FALSE);
    return Status == STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED ? STATUS_SUCCESS : Status;
}

static NTSTATUS APIENTRY Pi4Enum(PVOID Context, const DXGKARG_ENUMVIDPNCOFUNCMODALITY *A)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    NTSTATUS Status;
    if (!D || !A || !A->hConstrainingVidPn) return STATUS_INVALID_PARAMETER;
    Pi4Lock(D);
    Status = Pi4Negotiate(D, A->hConstrainingVidPn, A, FALSE);
    KeReleaseMutex(&D->Mutex, FALSE);
    return Status;
}

static NTSTATUS APIENTRY Pi4Commit(PVOID Context, const DXGKARG_COMMITVIDPN *A)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    NTSTATUS Status;
    if (!D || !A || !A->hFunctionalVidPn) return STATUS_INVALID_PARAMETER;
    if (A->AffectedVidPnSourceId && A->AffectedVidPnSourceId != D3DDDI_ID_ALL)
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;
    if (A->Flags.PathPowerTransition || A->Flags.PathPoweredOff || A->Flags.Reserved)
        return STATUS_NOT_SUPPORTED;
    Pi4Lock(D);
    Status = Pi4Negotiate(D, A->hFunctionalVidPn, NULL, TRUE);
    KeReleaseMutex(&D->Mutex, FALSE);
    return Status;
}

static NTSTATUS APIENTRY Pi4Update(PVOID Context, const DXGKARG_UPDATEACTIVEVIDPNPRESENTPATH *A)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    NTSTATUS Status;
    if (!D || !A) return STATUS_INVALID_PARAMETER;
    Pi4Lock(D);
    Status = !D->Committed ? STATUS_DEVICE_NOT_READY : Pi4MatchPath(&A->VidPnPresentPathInfo, TRUE)
        ? STATUS_SUCCESS : STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
    KeReleaseMutex(&D->Mutex, FALSE);
    return Status;
}

static NTSTATUS APIENTRY Pi4Monitor(PVOID Context, const DXGKARG_RECOMMENDMONITORMODES *A)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    D3DKMDT_MONITOR_SOURCE_MODE *M;
    const DXGK_MONITORSOURCEMODESET_INTERFACE *I;
    NTSTATUS Status = STATUS_DEVICE_NOT_READY;
    if (!D || !A || A->VideoPresentTargetId || !A->hMonitorSourceModeSet ||
        !(I = A->pMonitorSourceModeSetInterface)) return STATUS_INVALID_PARAMETER;
    Pi4Lock(D);
    if (D->Scanout.Pixels)
    {
        Status = I->pfnCreateNewModeInfo(A->hMonitorSourceModeSet, &M);
        if (Status == STATUS_SUCCESS)
        {
            Pi4Signal(&D->Scanout.Mode, &M->VideoSignalInfo);
            M->Origin = D3DKMDT_MCO_DRIVER;
            M->Preference = D3DKMDT_MP_PREFERRED;
            M->ColorBasis = D3DKMDT_CB_SRGB;
            M->ColorCoeffDynamicRanges.FirstChannel = M->ColorCoeffDynamicRanges.SecondChannel =
                M->ColorCoeffDynamicRanges.ThirdChannel = 8;
            M->ColorCoeffDynamicRanges.FourthChannel = 0;
            Status = I->pfnAddMode(A->hMonitorSourceModeSet, M);
            if (Status != STATUS_SUCCESS)
            {
                NTSTATUS Release = I->pfnReleaseModeInfo(A->hMonitorSourceModeSet, M);
                if (Status == STATUS_GRAPHICS_MODE_ALREADY_IN_MODESET) Status = Release;
            }
        }
    }
    KeReleaseMutex(&D->Mutex, FALSE);
    return Status;
}

static NTSTATUS APIENTRY Pi4Recommend(PVOID Context, const DXGKARG_RECOMMENDFUNCTIONALVIDPN *A)
{
    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}

static NTSTATUS APIENTRY Pi4VidPnCaps(PVOID Context, DXGKARG_QUERYVIDPNHWCAPABILITY *A)
{
    if (!Context || !A || A->SourceId || A->TargetId) return STATUS_INVALID_PARAMETER;
    A->VidPnHWCaps.Value = 0;
    return STATUS_SUCCESS;
}
