/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Raspberry Pi 5 driver turns the picture for its portrait panel itself, so its path is not rotated
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/* The host is not the ARM64 machine of this driver */
#define _ARM64_BARRIER_SY 0xF
#define __dsb(Type) __sync_synchronize()

#include "drivers/directx/rpi5vc4/rpi5vc4_vidpn.c"
#include <hostrt.h>

static RPI5VC4_DEVICE_EXTENSION Extension;
static D3DKMDT_VIDPN_PRESENT_PATH Path;
static D3DKMDT_VIDPN_SOURCE_MODE PinnedSource;
static D3DKMDT_VIDPN_TARGET_MODE PinnedTarget;
static ULONG Held;

static NTSTATUS APIENTRY
NumPaths(D3DKMDT_HVIDPNTOPOLOGY Topology, SIZE_T *Count)
{
    *Count = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FirstPath(D3DKMDT_HVIDPNTOPOLOGY Topology, CONST D3DKMDT_VIDPN_PRESENT_PATH **Info)
{
    *Info = &Path;
    Held++;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
NextPath(D3DKMDT_HVIDPNTOPOLOGY Topology, CONST D3DKMDT_VIDPN_PRESENT_PATH *Current,
         CONST D3DKMDT_VIDPN_PRESENT_PATH **Info)
{
    *Info = NULL;
    return STATUS_GRAPHICS_NO_MORE_ELEMENTS_IN_DATASET;
}

static NTSTATUS APIENTRY
ReleasePath(D3DKMDT_HVIDPNTOPOLOGY Topology, CONST D3DKMDT_VIDPN_PRESENT_PATH *Info)
{
    Held--;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
UpdateSupport(D3DKMDT_HVIDPNTOPOLOGY Topology, CONST D3DKMDT_VIDPN_PRESENT_PATH *Info)
{
    Path.ContentTransformation.RotationSupport = Info->ContentTransformation.RotationSupport;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
SourcePinned(D3DKMDT_HVIDPNSOURCEMODESET Set, CONST D3DKMDT_VIDPN_SOURCE_MODE **Mode)
{
    *Mode = &PinnedSource;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
ReleaseSourceMode(D3DKMDT_HVIDPNSOURCEMODESET Set, CONST D3DKMDT_VIDPN_SOURCE_MODE *Mode)
{
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
TargetPinned(D3DKMDT_HVIDPNTARGETMODESET Set, CONST D3DKMDT_VIDPN_TARGET_MODE **Mode)
{
    *Mode = &PinnedTarget;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
ReleaseTargetMode(D3DKMDT_HVIDPNTARGETMODESET Set, CONST D3DKMDT_VIDPN_TARGET_MODE *Mode)
{
    return STATUS_SUCCESS;
}

static const DXGK_VIDPNTOPOLOGY_INTERFACE Topology =
{
    .pfnGetNumPaths = NumPaths,
    .pfnAcquireFirstPathInfo = FirstPath,
    .pfnAcquireNextPathInfo = NextPath,
    .pfnReleasePathInfo = ReleasePath,
    .pfnUpdatePathSupportInfo = UpdateSupport,
};
static const DXGK_VIDPNSOURCEMODESET_INTERFACE SourceSet =
{
    .pfnAcquirePinnedModeInfo = SourcePinned,
    .pfnReleaseModeInfo = ReleaseSourceMode,
};
static const DXGK_VIDPNTARGETMODESET_INTERFACE TargetSet =
{
    .pfnAcquirePinnedModeInfo = TargetPinned,
    .pfnReleaseModeInfo = ReleaseTargetMode,
};

static NTSTATUS APIENTRY
GetTopology(D3DKMDT_HVIDPN VidPn, D3DKMDT_HVIDPNTOPOLOGY *Handle, CONST DXGK_VIDPNTOPOLOGY_INTERFACE **Interface)
{
    *Interface = &Topology;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
GetSources(D3DKMDT_HVIDPN VidPn, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source, D3DKMDT_HVIDPNSOURCEMODESET *Handle,
           CONST DXGK_VIDPNSOURCEMODESET_INTERFACE **Interface)
{
    *Interface = &SourceSet;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FreeSources(D3DKMDT_HVIDPN VidPn, D3DKMDT_HVIDPNSOURCEMODESET Set)
{
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
GetTargets(D3DKMDT_HVIDPN VidPn, D3DDDI_VIDEO_PRESENT_TARGET_ID Target, D3DKMDT_HVIDPNTARGETMODESET *Handle,
           CONST DXGK_VIDPNTARGETMODESET_INTERFACE **Interface)
{
    *Interface = &TargetSet;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY
FreeTargets(D3DKMDT_HVIDPN VidPn, D3DKMDT_HVIDPNTARGETMODESET Set)
{
    return STATUS_SUCCESS;
}

static const DXGK_VIDPN_INTERFACE Interface =
{
    .pfnGetTopology = GetTopology,
    .pfnAcquireSourceModeSet = GetSources,
    .pfnReleaseSourceModeSet = FreeSources,
    .pfnAcquireTargetModeSet = GetTargets,
    .pfnReleaseTargetModeSet = FreeTargets,
};

static NTSTATUS APIENTRY
QueryInterface(IN_CONST_D3DKMDT_HVIDPN VidPn, IN_CONST_DXGK_VIDPN_INTERFACE_VERSION Version,
               DEREF_OUT_CONST_PPDXGK_VIDPN_INTERFACE Out)
{
    *Out = &Interface;
    return STATUS_SUCCESS;
}

int
main(void)
{
    static const D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Panels[] = { D3DKMDT_VPPR_IDENTITY, D3DKMDT_VPPR_ROTATE90 };
    DXGKARG_ENUMVIDPNCOFUNCMODALITY Enum = { 0 };
    DXGKARG_UPDATEACTIVEVIDPNPRESENTPATH Update;
    DXGKARG_ISSUPPORTEDVIDPN Supported;
    ULONG Panel, Rotation;

    Extension.DxgkInterface.DxgkCbQueryVidPnInterface = QueryInterface;
    for (Panel = 0; Panel < RTL_NUMBER_OF(Panels); Panel++)
    {
        Extension.PathRotation = Panels[Panel];
        RtlZeroMemory(&Path, sizeof(Path));
        Path.ContentTransformation.Scaling = D3DKMDT_VPPS_IDENTITY;
        Path.ContentTransformation.Rotation = D3DKMDT_VPPR_UNPINNED;
        Enum.EnumPivotType = D3DKMDT_EPT_NOPIVOT;
        HOST_CHECK(Rpi5Vc4DdiEnumVidPnCofuncModality(&Extension, &Enum) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Path.ContentTransformation.RotationSupport.Identity, "panel %u: no unrotated path", Panel);
        HOST_CHECK_MSG(!Path.ContentTransformation.RotationSupport.Rotate90 && !Path.ContentTransformation.RotationSupport.Rotate180 &&
                       !Path.ContentTransformation.RotationSupport.Rotate270, "panel %u: a rotated path, which would be turned twice", Panel);
        for (Rotation = D3DKMDT_VPPR_IDENTITY; Rotation <= D3DKMDT_VPPR_ROTATE270; Rotation++)
        {
            Path.ContentTransformation.Rotation = Rotation;
            RtlZeroMemory(&Supported, sizeof(Supported));
            Supported.hDesiredVidPn = (D3DKMDT_HVIDPN)(ULONG_PTR)1;
            HOST_CHECK(Rpi5Vc4DdiIsSupportedVidPn(&Extension, &Supported) == STATUS_SUCCESS);
            HOST_CHECK_MSG(Supported.IsVidPnSupported == (Rotation == D3DKMDT_VPPR_IDENTITY), "panel %u: rotation %u supported %u", Panel,
                           Rotation, Supported.IsVidPnSupported);
            RtlZeroMemory(&Update, sizeof(Update));
            Update.VidPnPresentPathInfo = Path;
            HOST_CHECK_MSG(NT_SUCCESS(Rpi5Vc4DdiUpdateActiveVidPnPresentPath(&Extension, &Update)) == (Rotation == D3DKMDT_VPPR_IDENTITY),
                           "panel %u: active path with rotation %u", Panel, Rotation);
        }
        HOST_CHECK(Held == 0);
    }
    return HOST_CHECK_DONE();
}
