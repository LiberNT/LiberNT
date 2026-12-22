/*
 * PROJECT:     LiberNT WDDM Null/Software GPU Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     VidPN DDI callbacks for softgpu.sys.
 *              Implements the Video Present Network miniport interface.
 * COPYRIGHT:   Copyright 2024 LiberNT WDDM Team
 *
 * VidPN (Video Present Network) overview
 * =======================================
 * A VidPN describes the mapping of rendering sources (primary surfaces) to
 * display targets (monitor connectors).  dxgkrnl manages the VidPN topology
 * and calls the miniport to:
 *
 *   IsSupportedVidPn         — validate a proposed VidPN topology.
 *   RecommendFunctionalVidPn — propose a full VidPN if none is given.
 *   EnumVidPnCofuncModality  — enumerate modes compatible with constraints.
 *   CommitVidPn              — activate a VidPN topology.
 *   SetVidPnSourceAddress    — program a new framebuffer address.
 *   SetVidPnSourceVisibility — toggle source display on/off.
 *
 * softgpu exposes one source, one target, and one identity path at the
 * firmware framebuffer's native size. The software renderer can extend an
 * unpinned VidPN with that mode, but it must reject pinned modes, transforms,
 * or topologies that the scanout path cannot implement.
 */

/* INCLUDES ******************************************************************/

#include "softgpu.h"
#include "softgpu_2d_core.h"
#include "vidpn_policy_core.h"

static NTSTATUS
SoftGpuScheduleScanout(
    _Inout_ PSOFTGPU_DEVICE Device);

/*
 * STATUS_GRAPHICS_NO_RECOMMENDED_VIDPN_TOPOLOGY and STATUS_MONITOR_NO_DESCRIPTOR
 * are defined in ntstatus.h (pulled in via ntddk.h / wdm.h).
 * No local defines needed.
 */

/* =========================================================================
 * DxgkDdiIsSupportedVidPn
 * =========================================================================
 */

static const USHORT SoftGpuDesktopSizes[][2] =
{
    { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1152, 864 }, { 1280, 720 },
    { 1280, 800 }, { 1280, 1024 }, { 1366, 768 }, { 1440, 900 }, { 1600, 900 },
    { 1600, 1200 }, { 1680, 1050 }, { 1920, 1080 }, { 1920, 1200 },
};

static ULONG
SoftGpuDisplayModeCount(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ BOOLEAN Source)
{
    if (Source && Device->PlatformCenteredSources)
        return 1 + RTL_NUMBER_OF(SoftGpuDesktopSizes);
    return Device->ModeCount != 0 ? Device->ModeCount : 1;
}

static BOOLEAN
SoftGpuGetDisplayModeSize(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ ULONG Index,
    _Out_ PULONG Width,
    _Out_ PULONG Height)
{
    if (Device->ModeCount != 0)
    {
        if (Index >= Device->ModeCount)
            return FALSE;
        *Width = Device->Modes[Index].Width;
        *Height = Device->Modes[Index].Height;
    }
    else if (Index == 0)
    {
        *Width = Device->Width;
        *Height = Device->Height;
    }
    else
    {
        if (!Device->PlatformCenteredSources || Index > RTL_NUMBER_OF(SoftGpuDesktopSizes))
            return FALSE;
        *Width = SoftGpuDesktopSizes[Index - 1][0];
        *Height = SoftGpuDesktopSizes[Index - 1][1];
        return *Width <= Device->Width && *Height <= Device->Height &&
               (*Width != Device->Width || *Height != Device->Height);
    }
    return TRUE;
}

static BOOLEAN
SoftGpuFindDisplayMode(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ BOOLEAN Source,
    _In_ LONG Width,
    _In_ LONG Height,
    _Out_opt_ PULONG ModeIndex)
{
    ULONG ModeWidth;
    ULONG ModeHeight;
    ULONG Index;

    for (Index = 0; Index < SoftGpuDisplayModeCount(Device, Source); Index++)
    {
        if (SoftGpuGetDisplayModeSize(Device, Index, &ModeWidth, &ModeHeight) &&
            Width == (LONG)ModeWidth && Height == (LONG)ModeHeight)
        {
            if (ModeIndex != NULL)
                *ModeIndex = Index;
            return TRUE;
        }
    }

    return FALSE;
}

static BOOLEAN
SoftGpuHasCenteredSource(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ ULONG Width,
    _In_ ULONG Height)
{
    ULONG Index;

    if (!Device->PlatformCenteredSources)
        return FALSE;
    if (Width || Height)
        return SoftGpuFindDisplayMode(Device, TRUE, Width, Height, &Index) && Index != 0;
    for (Index = 1; Index < SoftGpuDisplayModeCount(Device, TRUE); ++Index)
    {
        if (SoftGpuGetDisplayModeSize(Device, Index, &Width, &Height))
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN
SoftGpuCanRotateScanout(
    _In_ PSOFTGPU_DEVICE Device)
{
    return !Device->PlatformDirectScanout &&
           !Device->PlatformHardwarePointer &&
           !Device->PlatformSwitchablePointer;
}

static BOOLEAN
SoftGpuRotationSupportedOnDevice(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation)
{
    if (Rotation == D3DKMDT_VPPR_IDENTITY)
        return TRUE;
    return SoftGpuVidPnRotationSupported(Rotation) &&
           SoftGpuCanRotateScanout(Device);
}

static BOOLEAN
SoftGpuPathTransformSupported(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_VIDPN_PRESENT_PATH_SCALING Scaling,
    _In_ D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation,
    _In_ BOOLEAN Centered)
{
    if (!SoftGpuRotationSupportedOnDevice(Device, Rotation))
        return FALSE;
    if (Centered)
        return Device->PlatformCenteredSources && Scaling == D3DKMDT_VPPS_CENTERED;
    return SoftGpuVidPnActiveTransformSupported(Scaling, Rotation);
}

static BOOLEAN
SoftGpuSourceModeMatchesDisplay(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ const D3DKMDT_VIDPN_SOURCE_MODE *Mode,
    _Out_opt_ PULONG ModeIndex)
{
    return Mode->Type == D3DKMDT_RMT_GRAPHICS &&
           Mode->Format.Graphics.VisibleRegionSize.cx ==
               Mode->Format.Graphics.PrimSurfSize.cx &&
           Mode->Format.Graphics.VisibleRegionSize.cy ==
               Mode->Format.Graphics.PrimSurfSize.cy &&
           Mode->Format.Graphics.PrimSurfSize.cx > 0 &&
           Mode->Format.Graphics.Stride ==
               (ULONG)Mode->Format.Graphics.PrimSurfSize.cx *
                   SOFTGPU_DISPLAY_BYTES_PER_PIXEL &&
           (Mode->Format.Graphics.PixelFormat == D3DDDIFMT_X8R8G8B8 ||
            Mode->Format.Graphics.PixelFormat == D3DDDIFMT_A8R8G8B8) &&
           Mode->Format.Graphics.PixelValueAccessMode == D3DKMDT_PVAM_DIRECT &&
           SoftGpuFindDisplayMode(Device, TRUE,
                                  Mode->Format.Graphics.PrimSurfSize.cx,
                                  Mode->Format.Graphics.PrimSurfSize.cy,
                                  ModeIndex);
}

static BOOLEAN
SoftGpuTargetModeMatchesDisplay(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ const D3DKMDT_VIDPN_TARGET_MODE *Mode,
    _Out_opt_ PULONG ModeIndex)
{
    return Mode->VideoSignalInfo.ScanLineOrdering ==
               D3DDDI_VSSLO_PROGRESSIVE &&
           SoftGpuFindDisplayMode(Device, FALSE,
                                  Mode->VideoSignalInfo.ActiveSize.cx,
                                  Mode->VideoSignalInfo.ActiveSize.cy,
                                  ModeIndex);
}

static NTSTATUS
SoftGpuReleasePathInfo(
    _In_ CONST DXGK_VIDPNTOPOLOGY_INTERFACE *TopologyInterface,
    _In_ D3DKMDT_HVIDPNTOPOLOGY hTopology,
    _In_ CONST D3DKMDT_VIDPN_PRESENT_PATH *Path,
    _In_ NTSTATUS Status)
{
    NTSTATUS ReleaseStatus;

    ReleaseStatus =
        TopologyInterface->pfnReleasePathInfo(hTopology, Path);
    if (NT_SUCCESS(Status) && !NT_SUCCESS(ReleaseStatus))
        return ReleaseStatus;

    return Status;
}

static NTSTATUS
SoftGpuCheckPinnedSourceMode(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_ const DXGK_VIDPN_INTERFACE *VidPnInterface,
    _In_ D3DKMDT_VIDPN_PRESENT_PATH_SCALING Scaling,
    _Out_ PBOOLEAN Supported)
{
    D3DKMDT_HVIDPNSOURCEMODESET hModeSet = 0;
    const DXGK_VIDPNSOURCEMODESET_INTERFACE *ModeSetInterface = NULL;
    const D3DKMDT_VIDPN_SOURCE_MODE *PinnedMode = NULL;
    NTSTATUS Status;
    NTSTATUS ReleaseStatus;

    *Supported = FALSE;
    Status = VidPnInterface->pfnAcquireSourceModeSet(hVidPn,
                                                     0,
                                                     &hModeSet,
                                                     &ModeSetInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    if (ModeSetInterface == NULL)
    {
        Status = STATUS_GRAPHICS_INVALID_VIDPN_SOURCEMODESET;
        goto ReleaseModeSet;
    }

    Status = ModeSetInterface->pfnAcquirePinnedModeInfo(hModeSet,
                                                        &PinnedMode);
    if (NT_SUCCESS(Status))
    {
        ULONG ModeIndex;

        *Supported = PinnedMode == NULL ||
                     (SoftGpuSourceModeMatchesDisplay(Device, PinnedMode, &ModeIndex) &&
                      (!Device->PlatformCenteredSources || !SoftGpuVidPnScalingIsPinned(Scaling) ||
                       (Scaling == D3DKMDT_VPPS_CENTERED) == (ModeIndex != 0)));
    }

    if (PinnedMode != NULL)
    {
        ReleaseStatus = ModeSetInterface->pfnReleaseModeInfo(hModeSet,
                                                             PinnedMode);
        if (NT_SUCCESS(Status) && !NT_SUCCESS(ReleaseStatus))
            Status = ReleaseStatus;
    }

ReleaseModeSet:
    ReleaseStatus = VidPnInterface->pfnReleaseSourceModeSet(hVidPn, hModeSet);
    if (NT_SUCCESS(Status) && !NT_SUCCESS(ReleaseStatus))
        Status = ReleaseStatus;
    return Status;
}

static NTSTATUS
SoftGpuCheckPinnedTargetMode(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_ const DXGK_VIDPN_INTERFACE *VidPnInterface,
    _Out_ PBOOLEAN Supported)
{
    D3DKMDT_HVIDPNTARGETMODESET hModeSet = 0;
    const DXGK_VIDPNTARGETMODESET_INTERFACE *ModeSetInterface = NULL;
    const D3DKMDT_VIDPN_TARGET_MODE *PinnedMode = NULL;
    NTSTATUS Status;
    NTSTATUS ReleaseStatus;

    *Supported = FALSE;
    Status = VidPnInterface->pfnAcquireTargetModeSet(hVidPn,
                                                     SOFTGPU_CHILD_UID,
                                                     &hModeSet,
                                                     &ModeSetInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    if (ModeSetInterface == NULL)
    {
        Status = STATUS_GRAPHICS_INVALID_VIDPN_TARGETMODESET;
        goto ReleaseModeSet;
    }

    Status = ModeSetInterface->pfnAcquirePinnedModeInfo(hModeSet,
                                                        &PinnedMode);
    if (NT_SUCCESS(Status))
    {
        *Supported = PinnedMode == NULL ||
                     SoftGpuTargetModeMatchesDisplay(Device, PinnedMode, NULL);
    }

    if (PinnedMode != NULL)
    {
        ReleaseStatus = ModeSetInterface->pfnReleaseModeInfo(hModeSet,
                                                             PinnedMode);
        if (NT_SUCCESS(Status) && !NT_SUCCESS(ReleaseStatus))
            Status = ReleaseStatus;
    }

ReleaseModeSet:
    ReleaseStatus = VidPnInterface->pfnReleaseTargetModeSet(hVidPn, hModeSet);
    if (NT_SUCCESS(Status) && !NT_SUCCESS(ReleaseStatus))
        Status = ReleaseStatus;
    return Status;
}

static NTSTATUS
SoftGpuValidateCommittedSourceMode(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_ CONST DXGK_VIDPN_INTERFACE *VidPnInterface,
    _Out_ PULONG ModeIndex)
{
    D3DKMDT_HVIDPNSOURCEMODESET hModeSet = 0;
    CONST DXGK_VIDPNSOURCEMODESET_INTERFACE *ModeSetInterface = NULL;
    CONST D3DKMDT_VIDPN_SOURCE_MODE *PinnedMode = NULL;
    NTSTATUS Status;
    NTSTATUS ReleaseStatus;

    Status = VidPnInterface->pfnAcquireSourceModeSet(hVidPn,
                                                     0,
                                                     &hModeSet,
                                                     &ModeSetInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    if (ModeSetInterface == NULL)
    {
        Status = STATUS_GRAPHICS_INVALID_VIDPN_SOURCEMODESET;
        goto ReleaseModeSet;
    }

    Status = ModeSetInterface->pfnAcquirePinnedModeInfo(hModeSet,
                                                        &PinnedMode);
    if (!NT_SUCCESS(Status))
        goto ReleaseModeInfo;
    if (PinnedMode == NULL)
    {
        Status = STATUS_GRAPHICS_MODE_NOT_PINNED;
        goto ReleaseModeInfo;
    }
    if (!SoftGpuSourceModeMatchesDisplay(Device, PinnedMode, ModeIndex))
        Status = STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE_MODE;

ReleaseModeInfo:
    if (PinnedMode != NULL)
    {
        ReleaseStatus = ModeSetInterface->pfnReleaseModeInfo(hModeSet,
                                                             PinnedMode);
        if (NT_SUCCESS(Status) && !NT_SUCCESS(ReleaseStatus))
            Status = ReleaseStatus;
    }

ReleaseModeSet:
    ReleaseStatus = VidPnInterface->pfnReleaseSourceModeSet(hVidPn, hModeSet);
    if (NT_SUCCESS(Status) && !NT_SUCCESS(ReleaseStatus))
        Status = ReleaseStatus;
    return Status;
}

static NTSTATUS
SoftGpuValidateCommittedTargetMode(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_ CONST DXGK_VIDPN_INTERFACE *VidPnInterface,
    _Out_ PULONG ModeIndex)
{
    D3DKMDT_HVIDPNTARGETMODESET hModeSet = 0;
    CONST DXGK_VIDPNTARGETMODESET_INTERFACE *ModeSetInterface = NULL;
    CONST D3DKMDT_VIDPN_TARGET_MODE *PinnedMode = NULL;
    NTSTATUS Status;
    NTSTATUS ReleaseStatus;

    Status = VidPnInterface->pfnAcquireTargetModeSet(hVidPn,
                                                     SOFTGPU_CHILD_UID,
                                                     &hModeSet,
                                                     &ModeSetInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    if (ModeSetInterface == NULL)
    {
        Status = STATUS_GRAPHICS_INVALID_VIDPN_TARGETMODESET;
        goto ReleaseModeSet;
    }

    Status = ModeSetInterface->pfnAcquirePinnedModeInfo(hModeSet,
                                                        &PinnedMode);
    if (!NT_SUCCESS(Status))
        goto ReleaseModeInfo;
    if (PinnedMode == NULL)
    {
        Status = STATUS_GRAPHICS_MODE_NOT_PINNED;
        goto ReleaseModeInfo;
    }
    if (!SoftGpuTargetModeMatchesDisplay(Device, PinnedMode, ModeIndex))
        Status = STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_TARGET_MODE;

ReleaseModeInfo:
    if (PinnedMode != NULL)
    {
        ReleaseStatus = ModeSetInterface->pfnReleaseModeInfo(hModeSet,
                                                             PinnedMode);
        if (NT_SUCCESS(Status) && !NT_SUCCESS(ReleaseStatus))
            Status = ReleaseStatus;
    }

ReleaseModeSet:
    ReleaseStatus = VidPnInterface->pfnReleaseTargetModeSet(hVidPn, hModeSet);
    if (NT_SUCCESS(Status) && !NT_SUCCESS(ReleaseStatus))
        Status = ReleaseStatus;
    return Status;
}

/*
 * Validate the desired VidPN without changing it. An empty VidPN is always
 * supported. A non-empty VidPN is extensible only when its sole 0 -> 0 path,
 * any pinned modes, and any pinned transforms match the native scanout.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
APIENTRY
SoftGpuDdiIsSupportedVidPn(
    _In_    PVOID                     MiniportDeviceContext,
    _Inout_ PDXGKARG_ISSUPPORTEDVIDPN IsSupportedVidPn)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    const DXGK_VIDPN_INTERFACE *VidPnInterface = NULL;
    D3DKMDT_HVIDPNTOPOLOGY hTopology = 0;
    const DXGK_VIDPNTOPOLOGY_INTERFACE *TopologyInterface = NULL;
    const D3DKMDT_VIDPN_PRESENT_PATH *Path = NULL;
    SIZE_T NumPaths;
    BOOLEAN SourceModeSupported;
    BOOLEAN TargetModeSupported;
    BOOLEAN PathSupported;
    D3DKMDT_VIDPN_PRESENT_PATH_SCALING Scaling;
    NTSTATUS Status;
    NTSTATUS ReleaseStatus;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        IsSupportedVidPn == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    DPRINT("SOFTGPU: IsSupportedVidPn hDesiredVidPn=%p\n",
           (PVOID)IsSupportedVidPn->hDesiredVidPn);

    IsSupportedVidPn->IsVidPnSupported = FALSE;
    if (IsSupportedVidPn->hDesiredVidPn == 0)
    {
        IsSupportedVidPn->IsVidPnSupported = TRUE;
        return STATUS_SUCCESS;
    }

    if (Device->DxgkInterface.DxgkCbQueryVidPnInterface == NULL)
        return STATUS_GRAPHICS_INVALID_VIDPN;

    Status = Device->DxgkInterface.DxgkCbQueryVidPnInterface(
                 IsSupportedVidPn->hDesiredVidPn,
                 DXGK_VIDPN_INTERFACE_VERSION_V1,
                 &VidPnInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    if (VidPnInterface == NULL)
        return STATUS_GRAPHICS_INVALID_VIDPN;

    Status = VidPnInterface->pfnGetTopology(
                 IsSupportedVidPn->hDesiredVidPn,
                 &hTopology,
                 &TopologyInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    if (TopologyInterface == NULL)
        return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;

    Status = TopologyInterface->pfnGetNumPaths(hTopology, &NumPaths);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NumPaths == 0)
    {
        IsSupportedVidPn->IsVidPnSupported = TRUE;
        return STATUS_SUCCESS;
    }
    if (NumPaths != 1)
        return STATUS_SUCCESS;

    Status = TopologyInterface->pfnAcquireFirstPathInfo(hTopology, &Path);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Path == NULL)
        return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;

    Scaling = Path->ContentTransformation.Scaling;
    PathSupported =
        Path->VidPnSourceId == 0 &&
        Path->VidPnTargetId == SOFTGPU_CHILD_UID &&
        (Scaling == D3DKMDT_VPPS_IDENTITY ||
         (Scaling == D3DKMDT_VPPS_CENTERED && SoftGpuHasCenteredSource(Device, 0, 0)) ||
         Scaling == D3DKMDT_VPPS_UNPINNED || Scaling == D3DKMDT_VPPS_NOTSPECIFIED) &&
        (Path->ContentTransformation.Rotation == D3DKMDT_VPPR_UNPINNED ||
         Path->ContentTransformation.Rotation == D3DKMDT_VPPR_NOTSPECIFIED ||
         SoftGpuRotationSupportedOnDevice(Device, Path->ContentTransformation.Rotation));

    ReleaseStatus = TopologyInterface->pfnReleasePathInfo(hTopology, Path);
    if (!NT_SUCCESS(ReleaseStatus))
        return ReleaseStatus;
    if (!PathSupported)
        return STATUS_SUCCESS;

    Status = SoftGpuCheckPinnedSourceMode(Device,
                                          IsSupportedVidPn->hDesiredVidPn,
                                          VidPnInterface,
                                          Scaling,
                                          &SourceModeSupported);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!SourceModeSupported)
        return STATUS_SUCCESS;

    Status = SoftGpuCheckPinnedTargetMode(Device,
                                          IsSupportedVidPn->hDesiredVidPn,
                                          VidPnInterface,
                                          &TargetModeSupported);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!TargetModeSupported)
        return STATUS_SUCCESS;

    IsSupportedVidPn->IsVidPnSupported = TRUE;
    return STATUS_SUCCESS;
}


/* =========================================================================
 * DxgkDdiRecommendFunctionalVidPn
 * =========================================================================
 */

/*
 * SoftGpuDdiRecommendFunctionalVidPn
 *
 * Propose a functional VidPN when the OS has no prior state.
 * Since the ReactOS VidPN object model is not yet complete, we simply
 * return success without populating the VidPN object — dxgkrnl will
 * continue with whatever state it has.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
APIENTRY
SoftGpuDdiRecommendFunctionalVidPn(
    _In_ PVOID                                  MiniportDeviceContext,
    _In_ CONST DXGKARG_RECOMMENDFUNCTIONALVIDPN *RecommendFunctionalVidPn)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        RecommendFunctionalVidPn == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    DPRINT("SOFTGPU: RecommendFunctionalVidPn "
           "hRecommendedFunctionalVidPn=%p\n",
           (PVOID)RecommendFunctionalVidPn->hRecommendedFunctionalVidPn);

    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}


/* =========================================================================
 * DxgkDdiEnumVidPnCofuncModality
 * =========================================================================
 */

/* Ensure the source mode set for SourceId holds the current mode (no-op when
 * a mode is already pinned there). */
static NTSTATUS
SoftGpuUpdateSourceModeSet(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_ CONST DXGK_VIDPN_INTERFACE *VidPnInterface,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _In_ ULONG RequiredWidth,
    _In_ ULONG RequiredHeight)
{
    D3DKMDT_HVIDPNSOURCEMODESET hModeSet = 0;
    CONST DXGK_VIDPNSOURCEMODESET_INTERFACE *ModeSetInterface = NULL;
    CONST D3DKMDT_VIDPN_SOURCE_MODE *PinnedMode = NULL;
    D3DKMDT_VIDPN_SOURCE_MODE *NewMode = NULL;
    ULONG Width;
    ULONG Height;
    ULONG Index;
    NTSTATUS Status;

    Status = VidPnInterface->pfnAcquireSourceModeSet(hVidPn, SourceId,
                                                     &hModeSet,
                                                     &ModeSetInterface);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ModeSetInterface->pfnAcquirePinnedModeInfo(hModeSet, &PinnedMode);
    if (!NT_SUCCESS(Status))
    {
        VidPnInterface->pfnReleaseSourceModeSet(hVidPn, hModeSet);
        return Status;
    }
    if (PinnedMode != NULL)
    {
        ModeSetInterface->pfnReleaseModeInfo(hModeSet, PinnedMode);
        VidPnInterface->pfnReleaseSourceModeSet(hVidPn, hModeSet);
        return STATUS_SUCCESS;
    }
    VidPnInterface->pfnReleaseSourceModeSet(hVidPn, hModeSet);

    Status = VidPnInterface->pfnCreateNewSourceModeSet(hVidPn, SourceId,
                                                       &hModeSet,
                                                       &ModeSetInterface);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Index = 0; Index < SoftGpuDisplayModeCount(Device, TRUE) && NT_SUCCESS(Status); Index++)
    {
        if (!SoftGpuGetDisplayModeSize(Device, Index, &Width, &Height))
            continue;
        if (RequiredWidth && ((Device->PlatformCenteredSources ? Device->Width : Width) != RequiredWidth ||
                              (Device->PlatformCenteredSources ? Device->Height : Height) != RequiredHeight))
            continue;

        Status = ModeSetInterface->pfnCreateNewModeInfo(hModeSet, &NewMode);
        if (!NT_SUCCESS(Status))
            break;

        NewMode->Type = D3DKMDT_RMT_GRAPHICS;
        NewMode->Format.Graphics.PrimSurfSize.cx = Width;
        NewMode->Format.Graphics.PrimSurfSize.cy = Height;
        NewMode->Format.Graphics.VisibleRegionSize.cx = Width;
        NewMode->Format.Graphics.VisibleRegionSize.cy = Height;
        NewMode->Format.Graphics.Stride = Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
        NewMode->Format.Graphics.PixelFormat = D3DDDIFMT_A8R8G8B8;
        NewMode->Format.Graphics.ColorBasis = D3DKMDT_CB_SRGB;
        NewMode->Format.Graphics.PixelValueAccessMode = D3DKMDT_PVAM_DIRECT;

        Status = ModeSetInterface->pfnAddMode(hModeSet, NewMode);
        if (!NT_SUCCESS(Status))
            ModeSetInterface->pfnReleaseModeInfo(hModeSet, NewMode);
    }

    if (NT_SUCCESS(Status))
        Status = VidPnInterface->pfnAssignSourceModeSet(hVidPn, SourceId, hModeSet);
    if (!NT_SUCCESS(Status))
        VidPnInterface->pfnReleaseSourceModeSet(hVidPn, hModeSet);

    return Status;
}

/* Ensure the target mode set for TargetId holds the current mode. */
static NTSTATUS
SoftGpuUpdateTargetModeSet(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_ CONST DXGK_VIDPN_INTERFACE *VidPnInterface,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _In_ ULONG RequiredWidth,
    _In_ ULONG RequiredHeight)
{
    D3DKMDT_HVIDPNTARGETMODESET hModeSet = 0;
    CONST DXGK_VIDPNTARGETMODESET_INTERFACE *ModeSetInterface = NULL;
    CONST D3DKMDT_VIDPN_TARGET_MODE *PinnedMode = NULL;
    D3DKMDT_VIDPN_TARGET_MODE *NewMode = NULL;
    D3DKMDT_MODE_PREFERENCE Preference;
    ULONG Width;
    ULONG Height;
    ULONG Index;
    NTSTATUS Status;

    Status = VidPnInterface->pfnAcquireTargetModeSet(hVidPn, TargetId,
                                                     &hModeSet,
                                                     &ModeSetInterface);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ModeSetInterface->pfnAcquirePinnedModeInfo(hModeSet, &PinnedMode);
    if (!NT_SUCCESS(Status))
    {
        VidPnInterface->pfnReleaseTargetModeSet(hVidPn, hModeSet);
        return Status;
    }
    if (PinnedMode != NULL)
    {
        ModeSetInterface->pfnReleaseModeInfo(hModeSet, PinnedMode);
        VidPnInterface->pfnReleaseTargetModeSet(hVidPn, hModeSet);
        return STATUS_SUCCESS;
    }
    VidPnInterface->pfnReleaseTargetModeSet(hVidPn, hModeSet);

    Status = VidPnInterface->pfnCreateNewTargetModeSet(hVidPn, TargetId,
                                                       &hModeSet,
                                                       &ModeSetInterface);
    if (!NT_SUCCESS(Status))
        return Status;

    for (Index = 0; Index < SoftGpuDisplayModeCount(Device, FALSE) && NT_SUCCESS(Status); Index++)
    {
        if (!SoftGpuGetDisplayModeSize(Device, Index, &Width, &Height))
            continue;
        if (RequiredWidth && (Width != RequiredWidth || Height != RequiredHeight) &&
            !SoftGpuHasCenteredSource(Device, RequiredWidth, RequiredHeight))
            continue;

        Status = ModeSetInterface->pfnCreateNewModeInfo(hModeSet, &NewMode);
        if (!NT_SUCCESS(Status))
            break;

        Preference = (Device->ModeCount == 0 || Index == Device->PreferredMode) ?
                         D3DKMDT_MP_PREFERRED : D3DKMDT_MP_NOTPREFERRED;
        NewMode->VideoSignalInfo.VideoStandard = D3DKMDT_VSS_OTHER;
        NewMode->VideoSignalInfo.TotalSize.cx = Width;
        NewMode->VideoSignalInfo.TotalSize.cy = Height;
        NewMode->VideoSignalInfo.ActiveSize.cx = Width;
        NewMode->VideoSignalInfo.ActiveSize.cy = Height;
        NewMode->VideoSignalInfo.VSyncFreq.Numerator = 60;
        NewMode->VideoSignalInfo.VSyncFreq.Denominator = 1;
        NewMode->VideoSignalInfo.HSyncFreq.Numerator = 60 * Height;
        NewMode->VideoSignalInfo.HSyncFreq.Denominator = 1;
        NewMode->VideoSignalInfo.PixelRate = (SIZE_T)Width * Height * 60;
        NewMode->VideoSignalInfo.ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
#if (REACTOS_WDDM_TARGET_LEVEL >= 2200)
        NewMode->WireFormatAndPreference.Value = 0;
        NewMode->WireFormatAndPreference.Preference = Preference;
        NewMode->WireFormatAndPreference.Rgb =
            D3DKMDT_BITS_PER_COMPONENT_08;
#else
        NewMode->Preference = Preference;
#endif

        Status = ModeSetInterface->pfnAddMode(hModeSet, NewMode);
        if (!NT_SUCCESS(Status))
            ModeSetInterface->pfnReleaseModeInfo(hModeSet, NewMode);
    }

    if (NT_SUCCESS(Status))
        Status = VidPnInterface->pfnAssignTargetModeSet(hVidPn, TargetId, hModeSet);
    if (!NT_SUCCESS(Status))
        VidPnInterface->pfnReleaseTargetModeSet(hVidPn, hModeSet);

    return Status;
}

static VOID
SoftGpuQueryPinnedSourceSize(
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_ CONST DXGK_VIDPN_INTERFACE *VidPnInterface,
    _In_ D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId,
    _Out_ PULONG Width,
    _Out_ PULONG Height)
{
    D3DKMDT_HVIDPNSOURCEMODESET hModeSet = 0;
    CONST DXGK_VIDPNSOURCEMODESET_INTERFACE *ModeSetInterface = NULL;
    CONST D3DKMDT_VIDPN_SOURCE_MODE *PinnedMode = NULL;

    *Width = 0;
    *Height = 0;
    if (!NT_SUCCESS(VidPnInterface->pfnAcquireSourceModeSet(hVidPn, SourceId, &hModeSet, &ModeSetInterface)))
        return;

    if (ModeSetInterface != NULL &&
        NT_SUCCESS(ModeSetInterface->pfnAcquirePinnedModeInfo(hModeSet, &PinnedMode)) &&
        PinnedMode != NULL)
    {
        if (PinnedMode->Type == D3DKMDT_RMT_GRAPHICS)
        {
            *Width = (ULONG)PinnedMode->Format.Graphics.PrimSurfSize.cx;
            *Height = (ULONG)PinnedMode->Format.Graphics.PrimSurfSize.cy;
        }
        ModeSetInterface->pfnReleaseModeInfo(hModeSet, PinnedMode);
    }
    VidPnInterface->pfnReleaseSourceModeSet(hVidPn, hModeSet);
}

static VOID
SoftGpuQueryPinnedTargetSize(
    _In_ D3DKMDT_HVIDPN hVidPn,
    _In_ CONST DXGK_VIDPN_INTERFACE *VidPnInterface,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Out_ PULONG Width,
    _Out_ PULONG Height)
{
    D3DKMDT_HVIDPNTARGETMODESET hModeSet = 0;
    CONST DXGK_VIDPNTARGETMODESET_INTERFACE *ModeSetInterface = NULL;
    CONST D3DKMDT_VIDPN_TARGET_MODE *PinnedMode = NULL;

    *Width = 0;
    *Height = 0;
    if (!NT_SUCCESS(VidPnInterface->pfnAcquireTargetModeSet(hVidPn, TargetId, &hModeSet, &ModeSetInterface)))
        return;

    if (ModeSetInterface != NULL &&
        NT_SUCCESS(ModeSetInterface->pfnAcquirePinnedModeInfo(hModeSet, &PinnedMode)) &&
        PinnedMode != NULL)
    {
        *Width = (ULONG)PinnedMode->VideoSignalInfo.ActiveSize.cx;
        *Height = (ULONG)PinnedMode->VideoSignalInfo.ActiveSize.cy;
        ModeSetInterface->pfnReleaseModeInfo(hModeSet, PinnedMode);
    }
    VidPnInterface->pfnReleaseTargetModeSet(hVidPn, hModeSet);
}

/*
 * SoftGpuDdiEnumVidPnCofuncModality
 *
 * Populate unpinned source/target mode sets on every path of the
 * constraining VidPN with the current display mode (Basic Display model:
 * a single mode, the boot framebuffer's).
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
APIENTRY
SoftGpuDdiEnumVidPnCofuncModality(
    _In_ PVOID                                 MiniportDeviceContext,
    _In_ CONST DXGKARG_ENUMVIDPNCOFUNCMODALITY *EnumCofuncModality)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    CONST DXGK_VIDPN_INTERFACE *VidPnInterface = NULL;
    D3DKMDT_HVIDPNTOPOLOGY hTopology = 0;
    CONST DXGK_VIDPNTOPOLOGY_INTERFACE *TopologyInterface = NULL;
    CONST D3DKMDT_VIDPN_PRESENT_PATH *Path = NULL;
    CONST D3DKMDT_VIDPN_PRESENT_PATH *NextPath = NULL;
    D3DKMDT_VIDPN_PRESENT_PATH UpdatedPath;
    SOFTGPU_VIDPN_TRANSFORM_POLICY TransformPolicy;
    ULONG SourceWidth;
    ULONG SourceHeight;
    ULONG TargetWidth;
    ULONG TargetHeight;
    NTSTATUS Status;
    NTSTATUS ReleaseStatus;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        EnumCofuncModality == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Device->DxgkInterface.DxgkCbQueryVidPnInterface == NULL ||
        Device->Width == 0 || Device->Height == 0)
    {
        return STATUS_SUCCESS;
    }

    Status = Device->DxgkInterface.DxgkCbQueryVidPnInterface(
                 EnumCofuncModality->hConstrainingVidPn,
                 DXGK_VIDPN_INTERFACE_VERSION_V1,
                 &VidPnInterface);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = VidPnInterface->pfnGetTopology(EnumCofuncModality->hConstrainingVidPn,
                                            &hTopology,
                                            &TopologyInterface);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = TopologyInterface->pfnAcquireFirstPathInfo(hTopology, &Path);
    if (Status == STATUS_GRAPHICS_DATASET_IS_EMPTY)
        return STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
        return Status;
    if (Path == NULL)
        return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;

    while (Path != NULL)
    {
        SoftGpuQueryPinnedSourceSize(EnumCofuncModality->hConstrainingVidPn,
                                     VidPnInterface,
                                     Path->VidPnSourceId,
                                     &SourceWidth,
                                     &SourceHeight);
        SoftGpuQueryPinnedTargetSize(EnumCofuncModality->hConstrainingVidPn,
                                     VidPnInterface,
                                     Path->VidPnTargetId,
                                     &TargetWidth,
                                     &TargetHeight);

        if (!(EnumCofuncModality->EnumPivotType == D3DKMDT_EPT_VIDPNSOURCE &&
              EnumCofuncModality->EnumPivot.VidPnSourceId == Path->VidPnSourceId))
        {
            Status = SoftGpuUpdateSourceModeSet(Device,
                                                EnumCofuncModality->hConstrainingVidPn,
                                                VidPnInterface,
                                                Path->VidPnSourceId,
                                                TargetWidth,
                                                TargetHeight);
            if (!NT_SUCCESS(Status))
            {
                return SoftGpuReleasePathInfo(TopologyInterface,
                                              hTopology,
                                              Path,
                                              Status);
            }
        }

        if (!(EnumCofuncModality->EnumPivotType == D3DKMDT_EPT_VIDPNTARGET &&
              EnumCofuncModality->EnumPivot.VidPnTargetId == Path->VidPnTargetId))
        {
            Status = SoftGpuUpdateTargetModeSet(Device,
                                                EnumCofuncModality->hConstrainingVidPn,
                                                VidPnInterface,
                                                Path->VidPnTargetId,
                                                SourceWidth,
                                                SourceHeight);
            if (!NT_SUCCESS(Status))
            {
                return SoftGpuReleasePathInfo(TopologyInterface,
                                              hTopology,
                                              Path,
                                              Status);
            }
        }

        UpdatedPath = *Path;
        SoftGpuVidPnEvaluateTransformPolicy(
            EnumCofuncModality->EnumPivotType,
            EnumCofuncModality->EnumPivot.VidPnSourceId,
            EnumCofuncModality->EnumPivot.VidPnTargetId,
            Path->VidPnSourceId,
            Path->VidPnTargetId,
            Path->ContentTransformation.Scaling,
            Path->ContentTransformation.Rotation,
            &TransformPolicy);

        if (TransformPolicy.UpdateScalingSupport)
        {
            RtlZeroMemory(
                &UpdatedPath.ContentTransformation.ScalingSupport,
                sizeof(UpdatedPath.ContentTransformation.ScalingSupport));
            UpdatedPath.ContentTransformation.ScalingSupport.Identity =
                !Device->PlatformCenteredSources || !SourceWidth ||
                (SourceWidth == Device->Width && SourceHeight == Device->Height);
            UpdatedPath.ContentTransformation.ScalingSupport.Centered =
                (!TargetWidth || (TargetWidth == Device->Width && TargetHeight == Device->Height)) &&
                SoftGpuHasCenteredSource(Device, SourceWidth, SourceHeight);
        }

        if (TransformPolicy.UpdateRotationSupport)
        {
            RtlZeroMemory(
                &UpdatedPath.ContentTransformation.RotationSupport,
                sizeof(UpdatedPath.ContentTransformation.RotationSupport));
            UpdatedPath.ContentTransformation.RotationSupport.Identity = 1;
            UpdatedPath.ContentTransformation.RotationSupport.Rotate180 =
                SoftGpuCanRotateScanout(Device) ? 1 : 0;
#if (REACTOS_WDDM_TARGET_LEVEL >= 1300)
            UpdatedPath.ContentTransformation.RotationSupport.Offset0 = 1;
#endif
        }

        if (TransformPolicy.UpdateScalingSupport ||
            TransformPolicy.UpdateRotationSupport)
        {
            Status = TopologyInterface->pfnUpdatePathSupportInfo(
                         hTopology,
                         &UpdatedPath);
            if (!NT_SUCCESS(Status))
            {
                return SoftGpuReleasePathInfo(TopologyInterface,
                                              hTopology,
                                              Path,
                                              Status);
            }
        }

        NextPath = NULL;
        Status = TopologyInterface->pfnAcquireNextPathInfo(hTopology, Path, &NextPath);
        if (Status == STATUS_GRAPHICS_NO_MORE_ELEMENTS_IN_DATASET)
        {
            return SoftGpuReleasePathInfo(TopologyInterface,
                                          hTopology,
                                          Path,
                                          STATUS_SUCCESS);
        }
        if (!NT_SUCCESS(Status))
        {
            return SoftGpuReleasePathInfo(TopologyInterface,
                                          hTopology,
                                          Path,
                                          Status);
        }
        if (NextPath == NULL)
        {
            return SoftGpuReleasePathInfo(
                       TopologyInterface,
                       hTopology,
                       Path,
                       STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY);
        }

        ReleaseStatus =
            TopologyInterface->pfnReleasePathInfo(hTopology, Path);
        if (!NT_SUCCESS(ReleaseStatus))
        {
            TopologyInterface->pfnReleasePathInfo(hTopology, NextPath);
            return ReleaseStatus;
        }
        Path = NextPath;
    }

    return STATUS_SUCCESS;
}


static NTSTATUS
SoftGpuValidateFunctionalVidPn(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_HVIDPN hFunctionalVidPn,
    _Out_opt_ PSIZE_T ValidatedPathCount,
    _Out_ PULONG ModeIndex,
    _Out_ D3DKMDT_VIDPN_PRESENT_PATH_ROTATION *Rotation)
{
    CONST DXGK_VIDPN_INTERFACE *VidPnInterface = NULL;
    D3DKMDT_HVIDPNTOPOLOGY hTopology = 0;
    CONST DXGK_VIDPNTOPOLOGY_INTERFACE *TopologyInterface = NULL;
    CONST D3DKMDT_VIDPN_PRESENT_PATH *Path = NULL;
    SIZE_T NumPaths;
    ULONG SourceMode;
    ULONG TargetMode;
    D3DKMDT_VIDPN_PRESENT_PATH_SCALING Scaling;
    NTSTATUS Status;

    if (ValidatedPathCount != NULL)
        *ValidatedPathCount = 0;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC)
        return STATUS_INVALID_PARAMETER;

    *ModeIndex = Device->CurrentMode;
    *Rotation = D3DKMDT_VPPR_IDENTITY;
    if (hFunctionalVidPn == 0 ||
        Device->DxgkInterface.DxgkCbQueryVidPnInterface == NULL)
    {
        return STATUS_GRAPHICS_INVALID_VIDPN;
    }

    Status = Device->DxgkInterface.DxgkCbQueryVidPnInterface(
                 hFunctionalVidPn,
                 DXGK_VIDPN_INTERFACE_VERSION_V1,
                 &VidPnInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    if (VidPnInterface == NULL)
        return STATUS_GRAPHICS_INVALID_VIDPN;

    Status = VidPnInterface->pfnGetTopology(hFunctionalVidPn,
                                            &hTopology,
                                            &TopologyInterface);
    if (!NT_SUCCESS(Status))
        return Status;
    if (TopologyInterface == NULL)
        return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;

    Status = TopologyInterface->pfnGetNumPaths(hTopology, &NumPaths);
    if (!NT_SUCCESS(Status))
        return Status;
    if (ValidatedPathCount != NULL)
        *ValidatedPathCount = NumPaths;
    if (NumPaths == 0)
        return STATUS_SUCCESS;
    if (NumPaths != 1)
        return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;

    Status = TopologyInterface->pfnAcquireFirstPathInfo(hTopology, &Path);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Path == NULL)
        return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;

    Scaling = Path->ContentTransformation.Scaling;
    if (Path->VidPnSourceId != 0)
        Status = STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;
    else if (Path->VidPnTargetId != SOFTGPU_CHILD_UID)
        Status = STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_TARGET;
    else if (Path->GammaRamp.Type != D3DDDI_GAMMARAMP_DEFAULT)
        Status = STATUS_GRAPHICS_GAMMA_RAMP_NOT_SUPPORTED;
    else
    {
        *Rotation = Path->ContentTransformation.Rotation;
        Status = STATUS_SUCCESS;
    }

    Status = SoftGpuReleasePathInfo(TopologyInterface,
                                    hTopology,
                                    Path,
                                    Status);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = SoftGpuValidateCommittedSourceMode(
                 Device,
                 hFunctionalVidPn,
                 VidPnInterface,
                 &SourceMode);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = SoftGpuValidateCommittedTargetMode(
                 Device,
                 hFunctionalVidPn,
                 VidPnInterface,
                 &TargetMode);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!SoftGpuPathTransformSupported(Device, Scaling, *Rotation, SourceMode != TargetMode))
        return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;

    *ModeIndex = SourceMode;
    return STATUS_SUCCESS;
}

static NTSTATUS
SoftGpuSetCenteredSource(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ ULONG ModeIndex)
{
    ULONG Width, Height;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (!SoftGpuGetDisplayModeSize(Device, ModeIndex, &Width, &Height))
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE_MODE;
    if (!ExAcquireRundownProtection(&Device->ScanoutRundown))
        return STATUS_DELETE_PENDING;

    Status = KeWaitForSingleObject(&Device->ScanoutMutex, Executive, KernelMode, FALSE, NULL);
    if (!NT_SUCCESS(Status))
        goto CleanupRundown;
    if (InterlockedCompareExchange(&Device->Stopped, 0, 0) != 0)
    {
        Status = STATUS_DELETE_PENDING;
        goto Exit;
    }
    if (Width == Device->SourceWidth && Height == Device->SourceHeight)
        goto Exit;

    Status = KeWaitForSingleObject(&Device->PointerMutex, Executive, KernelMode, FALSE, NULL);
    if (!NT_SUCCESS(Status))
        goto Exit;

    KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
    SoftGpuPointerRestoreLocked(Device);
    KeReleaseSpinLock(&Device->PointerLock, OldIrql);

    KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
    Device->SourceWidth = Width;
    Device->SourceHeight = Height;
    Device->SourceLeft = (Device->Width - Width) / 2;
    Device->SourceTop = (Device->Height - Height) / 2;
    Device->BordersDirty = ModeIndex != 0;
    Device->CurrentPrimaryValid = FALSE;
    if (++Device->ScanoutGeneration == 0)
        ++Device->ScanoutGeneration;
    KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);

    KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
    SoftGpuPointerPositionLocked(Device, Device->PointerSourceX, Device->PointerSourceY);
    SoftGpuPointerDrawLocked(Device);
    KeMemoryBarrier();
    KeReleaseSpinLock(&Device->PointerLock, OldIrql);
    KeReleaseMutex(&Device->PointerMutex, FALSE);
    if (Device->PlatformRefreshPointer)
        Device->PlatformRefreshPointer(Device);
Exit:
    KeReleaseMutex(&Device->ScanoutMutex, FALSE);
CleanupRundown:
    ExReleaseRundownProtection(&Device->ScanoutRundown);
    return Status;
}

static NTSTATUS
SoftGpuSetDisplayMode(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ ULONG ModeIndex)
{
    const SOFTGPU_DISPLAY_MODE *Mode;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Device->PlatformCenteredSources)
        return SoftGpuSetCenteredSource(Device, ModeIndex);
    if (Device->ModeCount == 0 || ModeIndex == Device->CurrentMode)
        return STATUS_SUCCESS;
    if (ModeIndex >= Device->ModeCount || Device->PlatformSetMode == NULL)
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE_MODE;

    Mode = &Device->Modes[ModeIndex];
    Status = KeWaitForSingleObject(&Device->ScanoutMutex,
                                   Executive,
                                   KernelMode,
                                   FALSE,
                                   NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = Device->PlatformSetMode(Device, Mode);
    if (NT_SUCCESS(Status))
    {
        KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
        Device->Width = Mode->Width;
        Device->Height = Mode->Height;
        Device->SourceWidth = Mode->Width;
        Device->SourceHeight = Mode->Height;
        Device->ScanoutPitch = Mode->Pitch;
        Device->CurrentMode = ModeIndex;
        Device->CurrentPrimaryValid = FALSE;
        if (++Device->ScanoutGeneration == 0)
            ++Device->ScanoutGeneration;
        KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);

        if (Device->Scanout != NULL)
            RtlZeroMemory(Device->Scanout, (SIZE_T)Mode->Pitch * Mode->Height);
    }

    KeReleaseMutex(&Device->ScanoutMutex, FALSE);
    DPRINT("SOFTGPU: display mode %lux%lu pitch %lu: 0x%08lx\n",
            Mode->Width, Mode->Height, Mode->Pitch, Status);
    return Status;
}


static NTSTATUS
SoftGpuSetScanoutRotation(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation)
{
    KIRQL OldIrql;
    BOOLEAN Changed = FALSE;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(SoftGpuRotationSupportedOnDevice(Device, Rotation));

    Status = KeWaitForSingleObject(&Device->ScanoutMutex,
                                   Executive,
                                   KernelMode,
                                   FALSE,
                                   NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
    if ((Device->PointerRotation == D3DKMDT_VPPR_ROTATE180) != (Rotation == D3DKMDT_VPPR_ROTATE180))
    {
        SoftGpuPointerRestoreLocked(Device);
        Device->PointerRotation = Rotation;
    }
    KeReleaseSpinLock(&Device->PointerLock, OldIrql);

    KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
    if ((Device->ScanoutRotation == D3DKMDT_VPPR_ROTATE180) != (Rotation == D3DKMDT_VPPR_ROTATE180))
    {
        Device->ScanoutRotation = Rotation;
        if (++Device->ScanoutGeneration == 0)
            ++Device->ScanoutGeneration;
        Changed = TRUE;
    }
    KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);

    KeReleaseMutex(&Device->ScanoutMutex, FALSE);
    return Changed ? SoftGpuScheduleScanout(Device) : STATUS_SUCCESS;
}


/* =========================================================================
 * DxgkDdiCommitVidPn
 * =========================================================================
 */

/*
 * Activate the new VidPN for pre-WDDM 2.3 callers. StartDevice has already
 * fixed the adapter geometry from the validated POST/loader framebuffer.
 * Commit validates the pinned source and target modes against that geometry;
 * it never substitutes a fallback mode.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
APIENTRY
SoftGpuDdiCommitVidPn(
    _In_ PVOID                      MiniportDeviceContext,
    _In_ CONST DXGKARG_COMMITVIDPN *CommitVidPn)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation;
    SIZE_T PathCount;
    ULONG ModeIndex;
    NTSTATUS Status;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        CommitVidPn == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    DPRINT("SOFTGPU: CommitVidPn hFunctionalVidPn=%p\n",
           (PVOID)CommitVidPn->hFunctionalVidPn);

    if (CommitVidPn->AffectedVidPnSourceId != 0 &&
        CommitVidPn->AffectedVidPnSourceId != D3DDDI_ID_ALL)
    {
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;
    }

    if (CommitVidPn->MonitorConnectivityChecks != D3DKMDT_MCC_IGNORE &&
        CommitVidPn->MonitorConnectivityChecks != D3DKMDT_MCC_ENFORCE)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = SoftGpuValidateFunctionalVidPn(
                 Device,
                 CommitVidPn->hFunctionalVidPn,
                 &PathCount,
                 &ModeIndex,
                 &Rotation);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SOFTGPU: CommitVidPn rejected functional VidPN 0x%08lx\n",
                Status);
        return Status;
    }

    if (PathCount != 0)
    {
        Status = SoftGpuSetDisplayMode(Device, ModeIndex);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = SoftGpuSetScanoutRotation(Device, Rotation);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    DPRINT("SOFTGPU: CommitVidPn: committed %lux%lu format=%d\n",
           Device->SourceWidth, Device->SourceHeight, (int)Device->Format);

    return STATUS_SUCCESS;
}

#if (REACTOS_WDDM_TARGET_LEVEL >= 2300)
/*
 * WDDM 2.3 timing transaction. The platform binding exposes a single fixed
 * firmware scanout, so this callback accepts only that pinned mode, SDR
 * G22/P709 over 8-bit RGB, and target zero. No hardware queue, MPO, protected
 * session, or programmable-link capability is implied.
 */
NTSTATUS
APIENTRY
SoftGpuDdiSetTimingsFromVidPn(
    _In_ PVOID MiniportDeviceContext,
    IN_OUT_PDXGKARG_SETTIMINGSFROMVIDPN SetTimings)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    DXGK_SET_TIMING_PATH_INFO *PathInfo = NULL;
    D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation;
    SIZE_T VidPnPathCount;
    ULONG ModeIndex;
    BOOLEAN Active;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        SetTimings == NULL ||
        SetTimings->pResultsFlags == NULL ||
        SetTimings->SetFlags.Value != 0 ||
        SetTimings->PathCount > 1 ||
        (SetTimings->PathCount != 0 &&
         SetTimings->pSetTimingPathInfo == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    SetTimings->pResultsFlags->Value = 0;
    Status = SoftGpuValidateFunctionalVidPn(
                 Device,
                 SetTimings->hFunctionalVidPn,
                 &VidPnPathCount,
                 &ModeIndex,
                 &Rotation);
    if (!NT_SUCCESS(Status))
        return Status;

    if (SetTimings->PathCount != 0)
    {
        PathInfo = &SetTimings->pSetTimingPathInfo[0];
        if (PathInfo->VidPnTargetId != SOFTGPU_CHILD_UID ||
            (PathInfo->InputFlags & ~0x1FUL) != 0)
        {
            return STATUS_INVALID_PARAMETER;
        }
    }

    if (VidPnPathCount == 0)
    {
        if (PathInfo != NULL &&
            (PathInfo->Input.VidPnPathUpdates !=
                 DXGK_PATH_UPDATE_REMOVED ||
             PathInfo->Input.Active != 0))
        {
            return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;
        }
        Active = FALSE;
    }
    else
    {
        if (VidPnPathCount != 1 ||
            PathInfo == NULL ||
            PathInfo->Input.VidPnPathUpdates ==
                DXGK_PATH_UPDATE_REMOVED)
        {
            return STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY;
        }

        if (PathInfo->OutputWireColorSpace !=
                D3DDDI_OUTPUT_WIRE_COLOR_SPACE_G22_P709 ||
            PathInfo->SelectedWireFormat.Preference != 0 ||
            PathInfo->SelectedWireFormat.Rgb !=
                D3DKMDT_BITS_PER_COMPONENT_08 ||
            PathInfo->SelectedWireFormat.YCbCr444 != 0 ||
            PathInfo->SelectedWireFormat.YCbCr422 != 0 ||
            PathInfo->SelectedWireFormat.YCbCr420 != 0 ||
            PathInfo->SelectedWireFormat.Intensity != 0)
        {
            return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
        }
        Active = PathInfo->Input.Active ? TRUE : FALSE;

        Status = SoftGpuSetDisplayMode(Device, ModeIndex);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = SoftGpuSetScanoutRotation(Device, Rotation);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (PathInfo != NULL)
    {
        PathInfo->OutputFlags = 0;
        RtlZeroMemory(&PathInfo->TargetState,
                      sizeof(PathInfo->TargetState));
        PathInfo->TargetState.ConnectionChangeId = 1;
        PathInfo->TargetState.TargetId = SOFTGPU_CHILD_UID;
        PathInfo->TargetState.ConnectionStatus =
            MonitorStatusConnected;
        PathInfo->TargetState.MonitorConnect.LinkTargetType =
            Device->ChildOutputTechnology;
        PathInfo->DiagnosticInfo = 0;
        PathInfo->GlitchCause = DXGK_GLITCH_CAUSE_NONE;
        PathInfo->GlitchEffect = DXGK_GLITCH_EFFECT_SEAMLESS;
        PathInfo->GlitchDuration = DXGK_GLITCH_DURATION_NONE;
    }

    KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
    if (Device->TimingActive != Active)
        Device->PointerVisibilityDirty = TRUE;
    Device->TimingActive = Active;
    if (++Device->ScanoutGeneration == 0)
        ++Device->ScanoutGeneration;
    KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);

    Status = SoftGpuScheduleScanout(Device);
    if (!NT_SUCCESS(Status))
        return Status;

    DPRINT("SOFTGPU: SetTimingsFromVidPn path=%Iu active=%u\n",
           VidPnPathCount,
           Active);
    return STATUS_SUCCESS;
}
#endif


/* =========================================================================
 * DxgkDdiSetVidPnSourceAddress
 * =========================================================================
 */

typedef struct _SOFTGPU_SCANOUT_SNAPSHOT
{
    PVOID Source;
    SIZE_T SourceSize;
    PVOID Destination;
    SIZE_T DestinationSize;
    ULONG SourcePitch;
    ULONG DestinationPitch;
    ULONG Width;
    ULONG Height;
    ULONG Generation;
    PHYSICAL_ADDRESS PrimaryPhysicalAddress;
    BOOLEAN Valid;
    BOOLEAN Visible;
    BOOLEAN Direct;
    BOOLEAN Rotate180;
} SOFTGPU_SCANOUT_SNAPSHOT, *PSOFTGPU_SCANOUT_SNAPSHOT;

static VOID
SoftGpuTranslateSourceRect(_In_ PSOFTGPU_DEVICE Device, _Inout_ RECT *Rect)
{
    Rect->left += Device->SourceLeft;
    Rect->right += Device->SourceLeft;
    Rect->top += Device->SourceTop;
    Rect->bottom += Device->SourceTop;
}

static NTSTATUS
SoftGpuClearBorders(_In_ PSOFTGPU_DEVICE Device, _Inout_ PVOID Destination)
{
    LONG Left = Device->SourceLeft, Top = Device->SourceTop;
    LONG Right = Left + (LONG)Device->SourceWidth, Bottom = Top + (LONG)Device->SourceHeight;
    RECT Borders[] =
    {
        { 0, 0, Device->Width, Top },
        { 0, Bottom, Device->Width, Device->Height },
        { 0, Top, Left, Bottom },
        { Right, Top, Device->Width, Bottom },
    };
    ULONG Index;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Borders); ++Index)
    {
        const RECT *Rect = &Borders[Index];
        if (Rect->left == Rect->right || Rect->top == Rect->bottom)
            continue;
        Status = SoftGpu2dFillRect(Destination, Device->ScanoutSize, Device->ScanoutPitch, Rect, 0);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
SoftGpuCopyCurrentPrimaryToScanout(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    SOFTGPU_SCANOUT_SNAPSHOT Snapshot;
    KIRQL OldIrql;
    RECT SourceRect, DestinationRect, FrameRect;
    BOOLEAN RefreshPointer;
    BOOLEAN PointerRestored = FALSE;
    PVOID Target = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    Status = KeWaitForSingleObject(&Device->ScanoutMutex,
                                   Executive,
                                   KernelMode,
                                   FALSE,
                                   NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Snapshot, sizeof(Snapshot));
    KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
    if (InterlockedCompareExchange(&Device->Stopped, 0, 0) == 0 &&
        Device->FrameBuffer != NULL &&
        Device->CurrentPrimaryOffset <= Device->FrameBufferSize)
    {
        Snapshot.Source =
            (PUCHAR)Device->FrameBuffer +
            Device->CurrentPrimaryOffset;
        Snapshot.SourceSize =
            Device->FrameBufferSize -
            (SIZE_T)Device->CurrentPrimaryOffset;
        Snapshot.Destination = Device->Scanout;
        Snapshot.DestinationSize = Device->ScanoutSize;
        Snapshot.SourcePitch = Device->CurrentPrimaryPitch;
        Snapshot.DestinationPitch = Device->ScanoutPitch;
        Snapshot.Width = Device->CurrentPrimaryWidth;
        Snapshot.Height = Device->CurrentPrimaryHeight;
        Snapshot.Generation = Device->ScanoutGeneration;
        Snapshot.Valid = Device->CurrentPrimaryValid;
        Snapshot.Visible =
            Device->ScanoutVisible && Device->TimingActive;
        Snapshot.Direct = Device->PlatformDirectScanout;
        Snapshot.Rotate180 = Device->ScanoutRotation == D3DKMDT_VPPR_ROTATE180;
        Snapshot.PrimaryPhysicalAddress.QuadPart =
            Device->FrameBufferPhys.QuadPart +
            Device->CurrentPrimaryOffset;
    }
    RefreshPointer = Device->PointerVisibilityDirty;
    Device->PointerVisibilityDirty = FALSE;
    KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);

    if (RefreshPointer && Device->PlatformRefreshPointer)
        Device->PlatformRefreshPointer(Device);

    ASSERT(!Snapshot.Direct || !Snapshot.Rotate180);
    if (Snapshot.Direct)
    {
        if (Snapshot.Valid)
        {
            Status = SoftGpuPlatformSetPrimary(
                         Device,
                         Snapshot.PrimaryPhysicalAddress,
                         Snapshot.SourcePitch,
                         Snapshot.Width,
                         Snapshot.Height,
                         Snapshot.Visible);
        }
        else
        {
            Status = STATUS_SUCCESS;
        }
        goto Complete;
    }

    if (Snapshot.Destination == NULL)
    {
        /* A genuinely headless generic adapter has no firmware scanout. */
        Status = STATUS_SUCCESS;
        goto Complete;
    }
    if (!Snapshot.Valid)
    {
        /*
         * Initial timing and visibility transactions precede the first
         * SetVidPnSourceAddress call. There is no primary to copy yet; that
         * callback increments the generation and schedules the first present.
         */
        Status = STATUS_SUCCESS;
        goto Complete;
    }
    if (Snapshot.Source == NULL ||
        Snapshot.Width == 0 ||
        Snapshot.Height == 0 ||
        Snapshot.Width >
            MAXULONG / SOFTGPU_DISPLAY_BYTES_PER_PIXEL)
    {
        Status = STATUS_DEVICE_NOT_READY;
        goto Complete;
    }

    SourceRect.left = SourceRect.top = 0;
    SourceRect.right = (LONG)Snapshot.Width;
    SourceRect.bottom = (LONG)Snapshot.Height;
    DestinationRect = SourceRect;
    SoftGpuTranslateSourceRect(Device, &DestinationRect);
    FrameRect.left = FrameRect.top = 0;
    FrameRect.right = (LONG)Device->Width;
    FrameRect.bottom = (LONG)Device->Height;
    if (Device->PlatformBeginFrame && !Device->BlankedScanout)
    {
        Status = Device->PlatformBeginFrame(Device, FALSE, &Target);
        if (!NT_SUCCESS(Status))
            goto Complete;
        if (Target)
            Snapshot.Destination = Target;
    }
    if (!Target)
        (VOID)SoftGpuPlatformWaitForVerticalBlank(Device);
    if (Snapshot.Visible)
    {
        KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
        SoftGpuPointerRestoreLocked(Device);
        KeReleaseSpinLock(&Device->PointerLock, OldIrql);
        PointerRestored = TRUE;
        if (Device->BordersDirty || (Target && (Snapshot.Width != Device->Width || Snapshot.Height != Device->Height)))
        {
            Status = SoftGpuClearBorders(Device, Snapshot.Destination);
            if (!NT_SUCCESS(Status))
                goto Complete;
        }
        if (Snapshot.Rotate180)
        {
            Status = SoftGpu2dCopyRectRotate180(Snapshot.Source,
                                                Snapshot.SourceSize,
                                                Snapshot.SourcePitch,
                                                &SourceRect,
                                                Snapshot.Destination,
                                                Snapshot.DestinationSize,
                                                Snapshot.DestinationPitch,
                                                &DestinationRect);
        }
        else
        {
            Status = SoftGpu2dCopyRect(Snapshot.Source,
                                       Snapshot.SourceSize,
                                       Snapshot.SourcePitch,
                                       &SourceRect,
                                       Snapshot.Destination,
                                       Snapshot.DestinationSize,
                                       Snapshot.DestinationPitch,
                                       &DestinationRect);
        }
    }
    else
    {
        KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
        SoftGpuPointerRestoreLocked(Device);
        KeReleaseSpinLock(&Device->PointerLock, OldIrql);
        PointerRestored = TRUE;
        Status = SoftGpu2dFillRect(
                     Snapshot.Destination,
                     Snapshot.DestinationSize,
                     Snapshot.DestinationPitch,
                     &FrameRect,
                     0);
    }
    if (!NT_SUCCESS(Status))
        goto Complete;
    if (Target)
        Status = Device->PlatformFlipFrame(Device, &FrameRect);
    else
        SoftGpuPlatformScanoutWritten(Device, &FrameRect);
    if (NT_SUCCESS(Status))
        Device->BordersDirty = FALSE;

Complete:
    if (PointerRestored)
    {
        KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
        SoftGpuPointerDrawLocked(Device);
        KeMemoryBarrier();
        KeReleaseSpinLock(&Device->PointerLock, OldIrql);
    }
    if (NT_SUCCESS(Status))
    {
        KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
        if (Device->ScanoutGeneration == Snapshot.Generation)
        {
            Device->ScanoutPresentedGeneration =
                Snapshot.Generation;
        }
        KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
    }
    KeReleaseMutex(&Device->ScanoutMutex, FALSE);
    return Status;
}

static VOID
NTAPI
SoftGpuScanoutWorker(
    _In_ PVOID Context)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)Context;

    for (;;)
    {
        NTSTATUS Status =
            SoftGpuCopyCurrentPrimaryToScanout(Device);
        KIRQL OldIrql;
        BOOLEAN Repeat;

        KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
        Repeat =
            NT_SUCCESS(Status) &&
            InterlockedCompareExchange(&Device->Stopped, 0, 0) == 0 &&
            Device->ScanoutPresentedGeneration !=
                Device->ScanoutGeneration;
        if (!Repeat)
            InterlockedExchange(&Device->ScanoutWorkQueued, 0);
        KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);

        if (!Repeat)
            break;
    }

    ExReleaseRundownProtection(&Device->ScanoutRundown);
}

VOID
SoftGpuScanoutInitializeDevice(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    KeInitializeSpinLock(&Device->ScanoutLock);
    KeInitializeMutex(&Device->ScanoutMutex, 0);
    KeInitializeMutex(&Device->PointerMutex, 0);
    KeInitializeSpinLock(&Device->PointerLock);
    ExInitializeRundownProtection(&Device->ScanoutRundown);
    ExInitializeWorkItem(&Device->ScanoutWorkItem,
                         SoftGpuScanoutWorker,
                         Device);
    Device->ScanoutRundownCompleted = FALSE;
    Device->ScanoutWorkQueued = 0;
}

NTSTATUS
SoftGpuScanoutStart(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const SOFTGPU_PLATFORM_CONFIG *Config)
{
    PVOID Mapping;
    SIZE_T MappingSize;
    ULONGLONG RequiredSize;
    KIRQL OldIrql;

    PAGED_CODE();

    if (Device == NULL || Config == NULL ||
        Device->Magic != SOFTGPU_DEVICE_MAGIC)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (Device->ScanoutRundownCompleted)
    {
        ExReInitializeRundownProtection(&Device->ScanoutRundown);
        Device->ScanoutRundownCompleted = FALSE;
    }

    if (Config->ScanoutPhysicalAddress.QuadPart == 0)
        return STATUS_SUCCESS;

    if (Device->Scanout != NULL ||
        Config->Width == 0 ||
        Config->Height == 0 ||
        Config->Width > SOFTGPU_MAX_DISPLAY_WIDTH ||
        Config->Height > SOFTGPU_MAX_DISPLAY_HEIGHT ||
        Config->Width >
            MAXULONG / SOFTGPU_DISPLAY_BYTES_PER_PIXEL ||
        Config->ScanoutPitch <
            Config->Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL ||
        Config->ScanoutPitch > SOFTGPU_MAX_DISPLAY_PITCH ||
        Config->ScanoutSize == 0 ||
        Config->ScanoutSize > SOFTGPU_MAX_SURFACE_SIZE ||
        Config->ScanoutSize > MAXULONG_PTR)
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    RequiredSize =
        (ULONGLONG)Config->ScanoutPitch * Config->Height;
    if (RequiredSize == 0 || RequiredSize > Config->ScanoutSize)
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    MappingSize = (SIZE_T)Config->ScanoutSize;
    Mapping = Config->ScanoutShadow;
    if (Mapping == NULL)
    {
        Mapping = MmMapIoSpace(Config->ScanoutPhysicalAddress,
                               MappingSize,
                               MmWriteCombined);
    }
    if (Mapping == NULL)
    {
        Mapping = MmMapIoSpace(Config->ScanoutPhysicalAddress,
                               MappingSize,
                               MmNonCached);
    }
    if (Mapping == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
    Device->Scanout = Mapping;
    Device->ScanoutPhys = Config->ScanoutPhysicalAddress;
    Device->ScanoutSize = MappingSize;
    Device->ScanoutPitch = Config->ScanoutPitch;
    Device->ScanoutShadowed = Config->ScanoutShadow != NULL;
    Device->CurrentPrimaryOffset = 0;
    Device->CurrentPrimaryPitch = 0;
    Device->CurrentPrimaryWidth = 0;
    Device->CurrentPrimaryHeight = 0;
    Device->CurrentPrimaryValid = FALSE;
    Device->ScanoutVisible = TRUE;
    Device->TimingActive = TRUE;
    Device->ScanoutGeneration = 1;
    Device->ScanoutPresentedGeneration = 0;
    KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
    KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
    Device->PointerBackingValid = FALSE;
    KeReleaseSpinLock(&Device->PointerLock, OldIrql);
    SoftGpuPlatformInitializeTiming(Device);
    return STATUS_SUCCESS;
}

NTSTATUS
SoftGpuScanoutSetBlank(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ BOOLEAN Blank)
{
    PVOID Screen;
    PVOID Copy;
    BOOLEAN Refresh = FALSE;
    SIZE_T FrameSize;
    RECT Frame;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device != NULL && Device->Magic == SOFTGPU_DEVICE_MAGIC);

    if (Device->PlatformDirectScanout)
        return STATUS_NOT_SUPPORTED;
    if (!ExAcquireRundownProtection(&Device->ScanoutRundown))
        return STATUS_DELETE_PENDING;

    Status = KeWaitForSingleObject(&Device->ScanoutMutex, Executive, KernelMode, FALSE, NULL);
    if (!NT_SUCCESS(Status))
        goto CleanupRundown;
    Status = KeWaitForSingleObject(&Device->PointerMutex, Executive, KernelMode, FALSE, NULL);
    if (!NT_SUCCESS(Status))
        goto CleanupScanoutMutex;

    if (Device->Scanout == NULL || Blank == (Device->BlankedScanout != NULL))
        goto CleanupPointerMutex;

    if (Device->PlatformRestoreFrame)
    {
        Status = Device->FrameSuspended ? STATUS_DEVICE_NOT_READY : Device->PlatformRestoreFrame(Device, FALSE);
        if (!NT_SUCCESS(Status))
            goto CleanupPointerMutex;
    }
    FrameSize = (SIZE_T)Device->ScanoutPitch * Device->Height;
    ASSERT(FrameSize <= Device->ScanoutSize);
    Frame.left = 0;
    Frame.top = 0;
    Frame.right = (LONG)Device->Width;
    Frame.bottom = (LONG)Device->Height;

    if (Blank)
    {
        Screen = Device->Scanout;
        Copy = ExAllocatePoolWithTag(NonPagedPool, Device->ScanoutSize, SOFTGPU_POOL_TAG);
        if (Copy == NULL)
        {
            DPRINT1("SOFTGPU: no memory to keep the picture, the screen stays on\n");
            Status = STATUS_NOT_SUPPORTED;
            goto CleanupPointerMutex;
        }
        RtlCopyMemory(Copy, Screen, FrameSize);
        RtlZeroMemory((PUCHAR)Copy + FrameSize, Device->ScanoutSize - FrameSize);
        KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
        Device->BlankedScanout = Screen;
        KeMemoryBarrier();
        Device->Scanout = Copy;
        KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
        RtlZeroMemory(Screen, Device->ScanoutSize);
        SoftGpuPlatformScanoutWritten(Device, &Frame);
    }
    else
    {
        Screen = Device->BlankedScanout;
        Copy = Device->Scanout;
        RtlCopyMemory(Screen, Copy, FrameSize);
        KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
        Device->Scanout = Screen;
        KeMemoryBarrier();
        Device->BlankedScanout = NULL;
        KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
        SoftGpuPlatformScanoutWritten(Device, &Frame);
        ExFreePoolWithTag(Copy, SOFTGPU_POOL_TAG);
    }
    Refresh = TRUE;
    KeMemoryBarrier();

CleanupPointerMutex:
    KeReleaseMutex(&Device->PointerMutex, FALSE);
    if (Refresh && Device->PlatformRefreshPointer)
        Device->PlatformRefreshPointer(Device);
CleanupScanoutMutex:
    KeReleaseMutex(&Device->ScanoutMutex, FALSE);
CleanupRundown:
    ExReleaseRundownProtection(&Device->ScanoutRundown);
    return Status;
}

NTSTATUS
SoftGpuScanoutStop(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PVOID Copy = NULL;
    PVOID Mapping;
    SIZE_T MappingSize;
    KIRQL OldIrql;

    PAGED_CODE();

    if (Device == NULL)
        return STATUS_SUCCESS;

    if (!Device->ScanoutRundownCompleted)
    {
        ExWaitForRundownProtectionRelease(&Device->ScanoutRundown);
        Device->ScanoutRundownCompleted = TRUE;
    }

    if (Device->PlatformRestoreFrame)
    {
        NTSTATUS Status = Device->PlatformRestoreFrame(Device, TRUE);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
    SoftGpuPointerRestoreLocked(Device);
    KeMemoryBarrier();
    KeReleaseSpinLock(&Device->PointerLock, OldIrql);
    if (Device->PresentStage != NULL)
    {
        ExFreePoolWithTag(Device->PresentStage, SOFTGPU_POOL_TAG);
        Device->PresentStage = NULL;
        Device->PresentStageWidth = 0;
    }
    KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
    if (Device->BlankedScanout != NULL)
    {
        Copy = Device->Scanout;
        Device->Scanout = Device->BlankedScanout;
        Device->BlankedScanout = NULL;
    }
    Mapping = Device->ScanoutShadowed ? NULL : Device->Scanout;
    MappingSize = Device->ScanoutSize;
    Device->ScanoutShadowed = FALSE;
    Device->Scanout = NULL;
    Device->ScanoutPhys.QuadPart = 0;
    Device->ScanoutSize = 0;
    Device->ScanoutPitch = 0;
    Device->CurrentPrimaryValid = FALSE;
    Device->ScanoutVisible = FALSE;
    Device->TimingActive = FALSE;
    Device->ScanoutGeneration++;
    Device->ScanoutPresentedGeneration =
        Device->ScanoutGeneration;
    InterlockedExchange(&Device->ScanoutVBlankAvailable, 0);
    KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);

    if (Copy != NULL)
        ExFreePoolWithTag(Copy, SOFTGPU_POOL_TAG);
    if (Mapping != NULL && MappingSize != 0)
        MmUnmapIoSpace(Mapping, MappingSize);
    return STATUS_SUCCESS;
}

static PUCHAR
SoftGpuSystemDisplayScanout(
    _In_ PSOFTGPU_DEVICE Device)
{
    PUCHAR Scanout = (PUCHAR)*(PVOID volatile *)&Device->BlankedScanout;

    if (Scanout == NULL)
        Scanout = Device->PlatformActiveFrame ? Device->PlatformActiveFrame(Device) :
                  (PUCHAR)*(PVOID volatile *)&Device->Scanout;
    if (!Device->PlatformSystemDisplay || Scanout == NULL || Device->ScanoutShadowed ||
        Device->Width == 0 || Device->Height == 0 ||
        Device->ScanoutPitch < Device->Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL ||
        (ULONGLONG)Device->ScanoutPitch * Device->Height > Device->ScanoutSize)
    {
        return NULL;
    }

    return Scanout;
}

NTSTATUS
APIENTRY
SoftGpuDdiSystemDisplayEnable(
    _In_ PVOID MiniportDeviceContext,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _In_ PDXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS Flags,
    _Out_ PUINT Width,
    _Out_ PUINT Height,
    _Out_ D3DDDIFORMAT *ColorFormat)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    PUCHAR Scanout;
    ULONG Row;

    UNREFERENCED_PARAMETER(Flags);

    *Width = 0;
    *Height = 0;
    *ColorFormat = D3DDDIFMT_UNKNOWN;

    if (Device == NULL || TargetId != SOFTGPU_CHILD_UID)
        return STATUS_NOT_SUPPORTED;

    Scanout = SoftGpuSystemDisplayScanout(Device);
    if (Scanout == NULL)
        return STATUS_NOT_SUPPORTED;

    for (Row = 0; Row < Device->Height; Row++)
    {
        RtlZeroMemory(Scanout + (SIZE_T)Row * Device->ScanoutPitch,
                      (SIZE_T)Device->Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL);
    }
    KeMemoryBarrier();

    *Width = Device->Width;
    *Height = Device->Height;
    *ColorFormat = D3DDDIFMT_X8R8G8B8;
    return STATUS_SUCCESS;
}

VOID
APIENTRY
SoftGpuDdiSystemDisplayWrite(
    _In_ PVOID MiniportDeviceContext,
    _In_ PVOID Source,
    _In_ UINT SourceWidth,
    _In_ UINT SourceHeight,
    _In_ UINT SourceStride,
    _In_ UINT PositionX,
    _In_ UINT PositionY)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    PUCHAR Scanout;
    UINT Width;
    UINT Height;
    UINT Row;

    if (Device == NULL || Source == NULL)
        return;

    Scanout = SoftGpuSystemDisplayScanout(Device);
    if (Scanout == NULL || PositionX >= Device->Width || PositionY >= Device->Height)
        return;

    Width = min(SourceWidth, Device->Width - PositionX);
    Height = min(SourceHeight, Device->Height - PositionY);
    if (SourceStride < Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL)
        return;

    for (Row = 0; Row < Height; Row++)
    {
        RtlCopyMemory(Scanout + (SIZE_T)(PositionY + Row) * Device->ScanoutPitch +
                          (SIZE_T)PositionX * SOFTGPU_DISPLAY_BYTES_PER_PIXEL,
                      (const UCHAR *)Source + (SIZE_T)Row * SourceStride,
                      (SIZE_T)Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL);
    }
    KeMemoryBarrier();
}

static BOOLEAN
SoftGpuClipPresentRect(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ const RECT *Input,
    _Out_ RECT *Output)
{
    *Output = *Input;
    if (Output->left < 0)
        Output->left = 0;
    if (Output->top < 0)
        Output->top = 0;
    if (Output->right > (LONG)Device->SourceWidth)
        Output->right = (LONG)Device->SourceWidth;
    if (Output->bottom > (LONG)Device->SourceHeight)
        Output->bottom = (LONG)Device->SourceHeight;

    return Output->left < Output->right && Output->top < Output->bottom;
}

static NTSTATUS
SoftGpuPresentRectStaged(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const VOID *Source,
    _In_ SIZE_T SourceSize,
    _In_ ULONG SourcePitch,
    _Inout_ PVOID Destination,
    _In_ SIZE_T DestinationSize,
    _In_ ULONG DestinationPitch,
    _In_ BOOLEAN Composite,
    _In_ BOOLEAN Rotate180,
    _In_ const RECT *Rect,
    _In_ const RECT *DestinationRect)
{
    ULONG Width = (ULONG)(Rect->right - Rect->left);
    SIZE_T RowBytes = (SIZE_T)Width * sizeof(ULONG);
    LONG Top;
    KIRQL OldIrql;

    if (Device->PresentStage == NULL || Device->PresentStageWidth < Width)
    {
        PULONG Stage;

        if (Device->SourceWidth < Width)
            return STATUS_INVALID_PARAMETER;
        Stage = ExAllocatePoolWithTag(NonPagedPool,
                                      (SIZE_T)Device->SourceWidth * sizeof(ULONG) * SOFTGPU_PRESENT_CHUNK_ROWS,
                                      SOFTGPU_POOL_TAG);
        if (Stage == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        if (Device->PresentStage != NULL)
            ExFreePoolWithTag(Device->PresentStage, SOFTGPU_POOL_TAG);
        Device->PresentStage = Stage;
        Device->PresentStageWidth = Device->SourceWidth;
    }
    ASSERT(DestinationRect->right - DestinationRect->left == Rect->right - Rect->left);
    ASSERT(DestinationRect->bottom - DestinationRect->top == Rect->bottom - Rect->top);
    ASSERT(Rotate180 || (DestinationRect->left == Rect->left + Device->SourceLeft &&
                         DestinationRect->top == Rect->top + Device->SourceTop));
    if ((SIZE_T)(Rect->bottom - 1) * SourcePitch + (SIZE_T)Rect->right * sizeof(ULONG) > SourceSize ||
        (SIZE_T)(DestinationRect->bottom - 1) * DestinationPitch +
            (SIZE_T)DestinationRect->right * sizeof(ULONG) > DestinationSize)
    {
        return STATUS_INVALID_BUFFER_SIZE;
    }
    for (Top = DestinationRect->top; Top < DestinationRect->bottom; Top += SOFTGPU_PRESENT_CHUNK_ROWS)
    {
        RECT Chunk;
        LONG Rows;
        LONG Y;
        PUCHAR Dst;

        Chunk.left = DestinationRect->left;
        Chunk.top = Top;
        Chunk.right = DestinationRect->right;
        Chunk.bottom = min(Top + (LONG)SOFTGPU_PRESENT_CHUNK_ROWS, DestinationRect->bottom);
        Rows = Chunk.bottom - Chunk.top;
        Dst = (PUCHAR)Destination + (SIZE_T)Chunk.top * DestinationPitch + (SIZE_T)Chunk.left * sizeof(ULONG);
        for (Y = 0; Y < Rows; ++Y)
        {
            LONG Offset = Chunk.top + Y - DestinationRect->top;
            LONG SourceRow = Rotate180 ? Rect->bottom - 1 - Offset : Rect->top + Offset;
            const ULONG *Src = (const ULONG *)((const UCHAR *)Source + (SIZE_T)SourceRow * SourcePitch) + Rect->left;
            PULONG Stage = Device->PresentStage + (SIZE_T)Y * Width;
            ULONG X;

            if (!Rotate180)
            {
                RtlCopyMemory(Stage, Src, RowBytes);
                continue;
            }
            for (X = 0; X < Width; ++X)
                Stage[X] = Src[Width - 1 - X];
        }
        KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
        if (Composite)
            SoftGpuPointerCompositeStage(Device, Device->PresentStage, Width, &Chunk);
        for (Y = 0; Y < Rows; ++Y)
            RtlCopyMemory(Dst + (SIZE_T)Y * DestinationPitch, Device->PresentStage + (SIZE_T)Y * Width, RowBytes);
        KeReleaseSpinLock(&Device->PointerLock, OldIrql);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
SoftGpuDdiPresentDisplayOnly(
    _In_ PVOID MiniportDeviceContext,
    _In_ const DXGKARG_PRESENT_DISPLAYONLY *PresentDisplayOnly)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    PVOID Destination;
    SIZE_T DestinationSize;
    ULONG DestinationPitch;
    ULONGLONG PrimaryOffset = 0;
    RECT Rect;
    SIZE_T SourceSize;
    ULONG Index;
    BOOLEAN DirectPrimaryValid = FALSE;
    BOOLEAN Composite;
    BOOLEAN Rotate180;
    RECT DestinationRect, Damage = {0};
    PVOID Target = NULL;
    ULONG Pass;
    NTSTATUS Status;

    PAGED_CODE();

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        PresentDisplayOnly == NULL || PresentDisplayOnly->pSource == NULL ||
        PresentDisplayOnly->VidPnSourceId != 0 ||
        PresentDisplayOnly->BytesPerPixel !=
            SOFTGPU_DISPLAY_BYTES_PER_PIXEL ||
        PresentDisplayOnly->Pitch <= 0 ||
        PresentDisplayOnly->Flags.Value != 0 ||
        (PresentDisplayOnly->NumMoves != 0 &&
         PresentDisplayOnly->pMoves == NULL) ||
        (PresentDisplayOnly->NumDirtyRects != 0 &&
         PresentDisplayOnly->pDirtyRect == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (PresentDisplayOnly->NumMoves == 0 &&
        PresentDisplayOnly->NumDirtyRects == 0)
    {
        return STATUS_SUCCESS;
    }
    if (!ExAcquireRundownProtection(&Device->ScanoutRundown))
        return STATUS_DELETE_PENDING;

    Status = KeWaitForSingleObject(&Device->ScanoutMutex,
                                   Executive,
                                   KernelMode,
                                   FALSE,
                                   NULL);
    if (!NT_SUCCESS(Status))
        goto CleanupRundown;

    if (InterlockedCompareExchange(&Device->Stopped, 0, 0) != 0)
    {
        Status = STATUS_DELETE_PENDING;
        goto CleanupMutex;
    }
    if ((ULONG)PresentDisplayOnly->Pitch < Device->SourceWidth * SOFTGPU_DISPLAY_BYTES_PER_PIXEL ||
        Device->SourceHeight > MAXULONG_PTR / (ULONG)PresentDisplayOnly->Pitch)
    {
        Status = STATUS_INVALID_BUFFER_SIZE;
        goto CleanupMutex;
    }
    SourceSize = (SIZE_T)(ULONG)PresentDisplayOnly->Pitch * Device->SourceHeight;
    if (Device->PlatformDirectScanout)
    {
        Status = SoftGpuPlatformPresentDisplayOnly(Device,
                                                   PresentDisplayOnly);
        if (Status != STATUS_NOT_SUPPORTED)
            goto CleanupMutex;
    }
    if (Device->PlatformDirectScanout)
    {
        KIRQL OldIrql;

        KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
        DirectPrimaryValid = Device->CurrentPrimaryValid;
        if (DirectPrimaryValid)
        {
            PrimaryOffset = Device->CurrentPrimaryOffset;
            DestinationPitch = Device->CurrentPrimaryPitch;
        }
        else
        {
            PrimaryOffset = 0;
            DestinationPitch = Device->ScanoutPitch;
        }
        KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);

        if (DirectPrimaryValid)
        {
            if (PrimaryOffset > Device->FrameBufferSize)
            {
                Status = STATUS_DEVICE_NOT_READY;
                goto CleanupMutex;
            }

            Destination = (PUCHAR)Device->FrameBuffer + PrimaryOffset;
            DestinationSize =
                Device->FrameBufferSize - (SIZE_T)PrimaryOffset;
        }
        else
        {
            Destination = Device->Scanout;
            DestinationSize = Device->ScanoutSize;
        }
    }
    else
    {
        Destination = Device->Scanout;
        DestinationSize = Device->ScanoutSize;
        DestinationPitch = Device->ScanoutPitch;
    }

    if (Destination == NULL)
    {
        Status = STATUS_SUCCESS;
        goto CleanupMutex;
    }

    Composite = !Device->PlatformHardwarePointer && Destination == Device->Scanout;
    Rotate180 = Device->ScanoutRotation == D3DKMDT_VPPR_ROTATE180;
    ASSERT(!Rotate180 || Destination == Device->Scanout);
    Status = STATUS_SUCCESS;
    for (Pass = 0; Pass < 2 && NT_SUCCESS(Status); ++Pass)
    {
        ULONG Count = Pass ? PresentDisplayOnly->NumDirtyRects : PresentDisplayOnly->NumMoves;

        for (Index = 0; Index < Count; ++Index)
        {
            const RECT *Input = Pass ? &PresentDisplayOnly->pDirtyRect[Index] :
                                       &PresentDisplayOnly->pMoves[Index].DestRect;

            if (!SoftGpuClipPresentRect(Device, Input, &Rect))
                continue;
            DestinationRect = Rect;
            if (Rotate180 && !SoftGpu2dRotateRect180(Device->SourceWidth, Device->SourceHeight, &Rect, &DestinationRect))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            SoftGpuTranslateSourceRect(Device, &DestinationRect);
            if (!Damage.right)
            {
                BOOLEAN Preserve = Rect.left || Rect.top || (ULONG)Rect.right != Device->SourceWidth ||
                                   (ULONG)Rect.bottom != Device->SourceHeight;

                if (Device->PlatformBeginFrame && !Device->BlankedScanout)
                {
                    Status = Device->PlatformBeginFrame(Device, Preserve, &Target);
                    if (!NT_SUCCESS(Status))
                        break;
                    if (Target)
                        Destination = Target;
                }
                if (Device->BordersDirty || (Target && !Preserve &&
                    (Device->SourceWidth != Device->Width || Device->SourceHeight != Device->Height)))
                {
                    Status = SoftGpuClearBorders(Device, Destination);
                    if (!NT_SUCCESS(Status))
                        break;
                    Damage.right = Device->Width;
                    Damage.bottom = Device->Height;
                }
            }
            Status = SoftGpuPresentRectStaged(Device, PresentDisplayOnly->pSource, SourceSize,
                                              (ULONG)PresentDisplayOnly->Pitch, Destination, DestinationSize,
                                              DestinationPitch, Composite, Rotate180, &Rect, &DestinationRect);
            if (!NT_SUCCESS(Status))
                break;
            if (!Damage.right)
                Damage = DestinationRect;
            else if (Target)
            {
                Damage.left = min(Damage.left, DestinationRect.left);
                Damage.top = min(Damage.top, DestinationRect.top);
                Damage.right = max(Damage.right, DestinationRect.right);
                Damage.bottom = max(Damage.bottom, DestinationRect.bottom);
            }
            if (!Target && Destination == Device->Scanout)
                SoftGpuPlatformScanoutWritten(Device, &DestinationRect);
        }
    }
    KeMemoryBarrier();
    if (Target && NT_SUCCESS(Status))
        Status = Device->PlatformFlipFrame(Device, &Damage);
    if (Damage.right && NT_SUCCESS(Status))
        Device->BordersDirty = FALSE;

CleanupMutex:
    KeReleaseMutex(&Device->ScanoutMutex, FALSE);
CleanupRundown:
    ExReleaseRundownProtection(&Device->ScanoutRundown);
    return Status;
}

static NTSTATUS
SoftGpuScheduleScanout(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    KIRQL CurrentIrql;
    KIRQL OldIrql;
    BOOLEAN QueueWork;
    NTSTATUS Status;

    if (!ExAcquireRundownProtection(&Device->ScanoutRundown))
        return STATUS_DELETE_PENDING;

    CurrentIrql = KeGetCurrentIrql();
    if (CurrentIrql == PASSIVE_LEVEL)
    {
        Status = SoftGpuCopyCurrentPrimaryToScanout(Device);
        ExReleaseRundownProtection(&Device->ScanoutRundown);
        return Status;
    }
    if (CurrentIrql > DISPATCH_LEVEL)
    {
        ExReleaseRundownProtection(&Device->ScanoutRundown);
        return STATUS_INVALID_DEVICE_STATE;
    }

    QueueWork = FALSE;
    KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
    if (InterlockedCompareExchange(&Device->Stopped, 0, 0) != 0)
    {
        Status = STATUS_DELETE_PENDING;
    }
    else if (InterlockedCompareExchange(
                 &Device->ScanoutWorkQueued, 1, 0) == 0)
    {
        QueueWork = TRUE;
        Status = STATUS_SUCCESS;
    }
    else
    {
        Status = STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);

    if (QueueWork)
    {
        ExQueueWorkItem(&Device->ScanoutWorkItem,
                        DelayedWorkQueue);
        /* The queued worker owns this rundown reference. */
        return STATUS_SUCCESS;
    }

    ExReleaseRundownProtection(&Device->ScanoutRundown);
    return Status;
}

/*
 * Validate a primary placement inside the software allocation slab, remember
 * its exact linear geometry, and copy it to the fixed firmware framebuffer.
 * Platform providers remain responsible only for validating and describing
 * the firmware scanout; the shared engine contains no bus or vendor policy.
 */
NTSTATUS
APIENTRY
SoftGpuDdiSetVidPnSourceAddress(
    _In_ PVOID                              MiniportDeviceContext,
    _In_ CONST DXGKARG_SETVIDPNSOURCEADDRESS *SetVidPnSourceAddress)
{
    PSOFTGPU_DEVICE  Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    ULONGLONG        PrimaryAddress;
    ULONGLONG        FbBase;
    ULONGLONG        FbEnd;
    ULONGLONG        SurfaceSize;
    ULONGLONG        SurfaceSpan;
    PSOFTGPU_ALLOC   Allocation;
    ULONG            Width;
    ULONG            Height;
    ULONG            Pitch;
    KIRQL            OldIrql;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        SetVidPnSourceAddress == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    DPRINT("SOFTGPU: SetVidPnSourceAddress Source=%u PA=0x%I64x\n",
           SetVidPnSourceAddress->VidPnSourceId,
           SetVidPnSourceAddress->PrimaryAddress.QuadPart);

    if (SetVidPnSourceAddress->VidPnSourceId != 0)
    {
        DPRINT1("SOFTGPU: SetVidPnSourceAddress: invalid source %u\n",
                SetVidPnSourceAddress->VidPnSourceId);
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;
    }

    if (SetVidPnSourceAddress->PrimarySegment != 0 &&
        SetVidPnSourceAddress->PrimarySegment != SOFTGPU_SEGMENT_ID)
    {
        return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
    }

    FbBase = (ULONGLONG)Device->FrameBufferPhys.QuadPart;
    if (Device->FrameBufferSize > (SIZE_T)(((ULONGLONG)-1) - FbBase))
        return STATUS_INTEGER_OVERFLOW;

    FbEnd = FbBase + (ULONGLONG)Device->FrameBufferSize;
    PrimaryAddress = (ULONGLONG)SetVidPnSourceAddress->PrimaryAddress.QuadPart;

    if (PrimaryAddress != 0)
    {
        Allocation =
            (PSOFTGPU_ALLOC)SetVidPnSourceAddress->hAllocation;
        if (Allocation == NULL ||
            Allocation->Magic != SOFTGPU_ALLOC_MAGIC)
        {
            return STATUS_INVALID_HANDLE;
        }

        Width = Allocation->Width;
        Height = Allocation->Height;
        if (!Width || !Height)
        {
            KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
            if (!Width)
                Width = Device->SourceWidth;
            if (!Height)
                Height = Device->SourceHeight;
            KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
        }
        Pitch = Allocation->Pitch != 0 ?
                    Allocation->Pitch :
                    Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;

        if (Width == 0 ||
            Height == 0 ||
            Width >
                MAXULONG / SOFTGPU_DISPLAY_BYTES_PER_PIXEL)
        {
            return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
        }

        SurfaceSize =
            (ULONGLONG)Width *
            SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
        if (Pitch < SurfaceSize ||
            Pitch > SOFTGPU_MAX_DISPLAY_PITCH ||
            Height > (~(ULONGLONG)0) / Pitch)
        {
            return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
        }
        SurfaceSpan =
            (ULONGLONG)Pitch * (Height - 1) + SurfaceSize;

        if (PrimaryAddress < FbBase ||
            PrimaryAddress >= FbEnd ||
            SurfaceSpan > FbEnd - PrimaryAddress ||
            SurfaceSpan > Allocation->Size)
        {
            DPRINT1("SOFTGPU: SetVidPnSourceAddress: PA 0x%I64x outside "
                    "framebuffer [0x%I64x, 0x%I64x) for %I64u-byte surface\n",
                    PrimaryAddress,
                    FbBase,
                    FbEnd,
                    SurfaceSpan);
            return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
        }

        KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
        if (Width != Device->SourceWidth || Height != Device->SourceHeight)
        {
            KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
            return STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE;
        }
        Device->CurrentPrimaryOffset =
            PrimaryAddress - FbBase;
        Device->CurrentPrimaryPitch = Pitch;
        Device->CurrentPrimaryWidth = Width;
        Device->CurrentPrimaryHeight = Height;
        Device->CurrentPrimaryValid = TRUE;
        if (++Device->ScanoutGeneration == 0)
            ++Device->ScanoutGeneration;
        KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
    }
    else
    {
        KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
        Device->CurrentPrimaryValid = FALSE;
        if (++Device->ScanoutGeneration == 0)
            ++Device->ScanoutGeneration;
        KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
    }

    return SoftGpuScheduleScanout(Device);
}


/* =========================================================================
 * DxgkDdiSetVidPnSourceVisibility
 * =========================================================================
 */

NTSTATUS
APIENTRY
SoftGpuDdiSetVidPnSourceVisibility(
    _In_ PVOID                                 MiniportDeviceContext,
    _In_ CONST DXGKARG_SETVIDPNSOURCEVISIBILITY *SetVidPnSourceVisibility)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        SetVidPnSourceVisibility == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    DPRINT("SOFTGPU: SetVidPnSourceVisibility Source=%u Visible=%d\n",
           SetVidPnSourceVisibility->VidPnSourceId,
           (int)SetVidPnSourceVisibility->Visible);

    if (SetVidPnSourceVisibility->VidPnSourceId != 0)
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;

    {
        KIRQL OldIrql;

        KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
        if (Device->ScanoutVisible != !!SetVidPnSourceVisibility->Visible)
            Device->PointerVisibilityDirty = TRUE;
        Device->ScanoutVisible =
            SetVidPnSourceVisibility->Visible ? TRUE : FALSE;
        if (++Device->ScanoutGeneration == 0)
            ++Device->ScanoutGeneration;
        KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
    }

    return SoftGpuScheduleScanout(Device);
}


/* =========================================================================
 * DxgkDdiUpdateActiveVidPnPresentPath
 * =========================================================================
 */

NTSTATUS
APIENTRY
SoftGpuDdiUpdateActiveVidPnPresentPath(
    _In_ PVOID                                      MiniportDeviceContext,
    _In_ CONST DXGKARG_UPDATEACTIVEVIDPNPRESENTPATH *UpdateActiveVidPnPresentPath)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    const D3DKMDT_VIDPN_PRESENT_PATH *Path;
    KIRQL OldIrql;
    BOOLEAN Centered;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        UpdateActiveVidPnPresentPath == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (UpdateActiveVidPnPresentPath->VidPnPresentPathInfo.VidPnSourceId != 0)
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;

    if (UpdateActiveVidPnPresentPath->VidPnPresentPathInfo.VidPnTargetId != SOFTGPU_CHILD_UID)
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_TARGET;

    Path = &UpdateActiveVidPnPresentPath->VidPnPresentPathInfo;
    KeAcquireSpinLock(&Device->ScanoutLock, &OldIrql);
    Centered = Device->SourceWidth != Device->Width || Device->SourceHeight != Device->Height;
    KeReleaseSpinLock(&Device->ScanoutLock, OldIrql);
    if (!SoftGpuPathTransformSupported(Device, Path->ContentTransformation.Scaling,
                                       Path->ContentTransformation.Rotation, Centered))
    {
        return STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED;
    }

    return SoftGpuSetScanoutRotation(Device, Path->ContentTransformation.Rotation);
}


/* =========================================================================
 * DxgkDdiRecommendMonitorModes
 * =========================================================================
 */

NTSTATUS
APIENTRY
SoftGpuDdiRecommendMonitorModes(
    _In_ PVOID                              MiniportDeviceContext,
    _In_ CONST DXGKARG_RECOMMENDMONITORMODES *RecommendMonitorModes)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        RecommendMonitorModes == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    DPRINT("SOFTGPU: RecommendMonitorModes TargetId=%u\n",
           RecommendMonitorModes->VideoPresentTargetId);

    if (RecommendMonitorModes->VideoPresentTargetId != SOFTGPU_CHILD_UID)
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_TARGET;

    return STATUS_GRAPHICS_NO_PREFERRED_MODE;
}


/* =========================================================================
 * DxgkDdiRecommendVidPnTopology
 * =========================================================================
 */

NTSTATUS
APIENTRY
SoftGpuDdiRecommendVidPnTopology(
    _In_ PVOID                                  MiniportDeviceContext,
    _In_ CONST DXGKARG_RECOMMENDVIDPNTOPOLOGY *RecommendVidPnTopology)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        RecommendVidPnTopology == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    DPRINT("SOFTGPU: RecommendVidPnTopology\n");

    /*
     * Returning STATUS_GRAPHICS_NO_RECOMMENDED_VIDPN_TOPOLOGY tells
     * dxgkrnl that the miniport has no topology recommendation; the OS
     * will use its own heuristics.
     */
    return STATUS_GRAPHICS_NO_RECOMMENDED_VIDPN_TOPOLOGY;
}


/* =========================================================================
 * DxgkDdiQueryDeviceDescriptor
 * =========================================================================
 */

/*
 * SoftGpuDdiQueryDeviceDescriptor
 *
 * Returns STATUS_MONITOR_NO_DESCRIPTOR to indicate that no EDID or other
 * device descriptor is available for the virtual monitor.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
APIENTRY
SoftGpuDdiQueryDeviceDescriptor(
    _In_    PVOID                   MiniportDeviceContext,
    _In_    ULONG                   ChildUid,
    _Inout_ PDXGK_DEVICE_DESCRIPTOR DeviceDescriptor)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        DeviceDescriptor == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (ChildUid != SOFTGPU_CHILD_UID)
        return STATUS_INVALID_PARAMETER;

    DPRINT("SOFTGPU: QueryDeviceDescriptor ChildUid=%lu\n", ChildUid);
    return SoftGpuPlatformQueryDescriptor(Device, DeviceDescriptor);
}

/* EOF */
