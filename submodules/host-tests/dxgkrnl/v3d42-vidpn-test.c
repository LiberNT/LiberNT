/*
 * PROJECT:     LiberNT graphics host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Run the Pi4 VidPN DDIs with modeled WDK references, pivots and OS pins
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/directx/rpi4v3d/wddm.c"
#include <hostrt.h>

#define WIDTH 800
#define HEIGHT 600
#define FAIL_ADD ((NTSTATUS)0xE0000100)
#define FAIL_ASSIGN ((NTSTATUS)0xE0000101)

typedef struct
{
    int Pin, Ref, ModeRef, Added, Assigned;
    union
    {
        D3DKMDT_VIDPN_SOURCE_MODE Source;
        D3DKMDT_VIDPN_TARGET_MODE Target;
        D3DKMDT_MONITOR_SOURCE_MODE Monitor;
    } Mode;
} SET;

static V3D42_ADAPTER Adapter;
static SET Src, Tgt, Mon;
static D3DKMDT_VIDPN_PRESENT_PATH Path;
static SIZE_T Count = 1;
static int FailAssign, FailAdd, PathRef;
static UCHAR Pixels[WIDTH * HEIGHT * 4];

#define SET_OF(Handle) ((SET *)(ULONG_PTR)(Handle))
#define VIDPN ((D3DKMDT_HVIDPN)&Adapter)

static NTSTATUS PinMode(SET *S)
{
    HOST_CHECK(S->Ref);
    if (!S->Pin) return STATUS_GRAPHICS_MODE_NOT_PINNED;
    ++S->ModeRef;
    return STATUS_SUCCESS;
}

static NTSTATUS FreeMode(SET *S, const VOID *M)
{
    HOST_CHECK(M == &S->Mode && S->ModeRef == 1);
    --S->ModeRef;
    return STATUS_SUCCESS;
}

static NTSTATUS NewMode(SET *S)
{
    HOST_CHECK(!S->ModeRef);
    ++S->ModeRef;
    return STATUS_SUCCESS;
}

static NTSTATUS AddMode(SET *S, const VOID *M)
{
    HOST_CHECK(S->ModeRef && M == &S->Mode);
    if (FailAdd) return FAIL_ADD;
    --S->ModeRef;
    ++S->Added;
    return STATUS_SUCCESS;
}

static NTSTATUS ReleaseSet(SET *S)
{
    HOST_CHECK(S->Ref == 1 && !S->ModeRef);
    --S->Ref;
    return STATUS_SUCCESS;
}

static NTSTATUS AssignSet(UINT Id, SET *S)
{
    HOST_CHECK(!Id && S->Ref == 1 && S->Added);
    if (FailAssign) return FAIL_ASSIGN;
    ++S->Assigned;
    return ReleaseSet(S);
}

#define MODE_OPERATIONS(Name, Handle, Type) \
static NTSTATUS APIENTRY Name##Pin(Handle S, const Type **M) { *M = (const Type *)&SET_OF(S)->Mode; return PinMode(SET_OF(S)); } \
static NTSTATUS APIENTRY Name##Free(Handle S, const Type *M) { return FreeMode(SET_OF(S), M); } \
static NTSTATUS APIENTRY Name##New(Handle S, Type **M) { *M = (Type *)&SET_OF(S)->Mode; return NewMode(SET_OF(S)); } \
static NTSTATUS APIENTRY Name##Add(Handle S, Type *M) { return AddMode(SET_OF(S), M); }
#define SET_OPERATIONS(Name, Handle, Interface, Set) \
static const Interface Name##Ops = {.pfnAcquirePinnedModeInfo = Name##Pin, .pfnReleaseModeInfo = Name##Free, \
                                    .pfnCreateNewModeInfo = Name##New, .pfnAddMode = Name##Add}; \
static NTSTATUS APIENTRY Name##Get(D3DKMDT_HVIDPN V, UINT Id, Handle *S, const Interface **I) \
{ HOST_CHECK(V == VIDPN && !Id && !(Set).Ref); ++(Set).Ref; *S = (Handle)&(Set); *I = &Name##Ops; return STATUS_SUCCESS; } \
static NTSTATUS APIENTRY Name##Release(D3DKMDT_HVIDPN V, Handle S) { HOST_CHECK(V == VIDPN); return ReleaseSet(SET_OF(S)); } \
static NTSTATUS APIENTRY Name##Assign(D3DKMDT_HVIDPN V, UINT Id, Handle S) { HOST_CHECK(V == VIDPN); return AssignSet(Id, SET_OF(S)); }

MODE_OPERATIONS(Source, D3DKMDT_HVIDPNSOURCEMODESET, D3DKMDT_VIDPN_SOURCE_MODE)
SET_OPERATIONS(Source, D3DKMDT_HVIDPNSOURCEMODESET, DXGK_VIDPNSOURCEMODESET_INTERFACE, Src)
MODE_OPERATIONS(Target, D3DKMDT_HVIDPNTARGETMODESET, D3DKMDT_VIDPN_TARGET_MODE)
SET_OPERATIONS(Target, D3DKMDT_HVIDPNTARGETMODESET, DXGK_VIDPNTARGETMODESET_INTERFACE, Tgt)

static NTSTATUS APIENTRY MonitorFree(D3DKMDT_HMONITORSOURCEMODESET S, const D3DKMDT_MONITOR_SOURCE_MODE *M) { return FreeMode(SET_OF(S), M); }
static NTSTATUS APIENTRY MonitorNew(D3DKMDT_HMONITORSOURCEMODESET S, D3DKMDT_MONITOR_SOURCE_MODE **M) { *M = &SET_OF(S)->Mode.Monitor; return NewMode(SET_OF(S)); }
static NTSTATUS APIENTRY MonitorAdd(D3DKMDT_HMONITORSOURCEMODESET S, D3DKMDT_MONITOR_SOURCE_MODE *M) { return AddMode(SET_OF(S), M); }
static const DXGK_MONITORSOURCEMODESET_INTERFACE MonitorOps =
{
    .pfnCreateNewModeInfo = MonitorNew, .pfnAddMode = MonitorAdd, .pfnReleaseModeInfo = MonitorFree
};

static NTSTATUS APIENTRY Paths(D3DKMDT_HVIDPNTOPOLOGY T, SIZE_T *N) { *N = Count; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY First(D3DKMDT_HVIDPNTOPOLOGY T, const D3DKMDT_VIDPN_PRESENT_PATH **P) { HOST_CHECK(!PathRef); ++PathRef; *P = &Path; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY FreePath(D3DKMDT_HVIDPNTOPOLOGY T, const D3DKMDT_VIDPN_PRESENT_PATH *P) { HOST_CHECK(P == &Path && PathRef); --PathRef; return STATUS_SUCCESS; }
static NTSTATUS APIENTRY Update(D3DKMDT_HVIDPNTOPOLOGY T, const D3DKMDT_VIDPN_PRESENT_PATH *P) { Path = *P; return STATUS_SUCCESS; }
static const DXGK_VIDPNTOPOLOGY_INTERFACE Top =
{
    .pfnGetNumPaths = Paths, .pfnAcquireFirstPathInfo = First, .pfnReleasePathInfo = FreePath, .pfnUpdatePathSupportInfo = Update
};

static NTSTATUS APIENTRY GetTop(D3DKMDT_HVIDPN V, D3DKMDT_HVIDPNTOPOLOGY *T, const DXGK_VIDPNTOPOLOGY_INTERFACE **I)
{
    *T = (D3DKMDT_HVIDPNTOPOLOGY)&Path;
    *I = &Top;
    return STATUS_SUCCESS;
}

static const DXGK_VIDPN_INTERFACE Vid =
{
    .Version = DXGK_VIDPN_INTERFACE_VERSION_V1, .pfnGetTopology = GetTop,
    .pfnAcquireSourceModeSet = SourceGet, .pfnReleaseSourceModeSet = SourceRelease,
    .pfnCreateNewSourceModeSet = SourceGet, .pfnAssignSourceModeSet = SourceAssign,
    .pfnAcquireTargetModeSet = TargetGet, .pfnReleaseTargetModeSet = TargetRelease,
    .pfnCreateNewTargetModeSet = TargetGet, .pfnAssignTargetModeSet = TargetAssign
};

static NTSTATUS APIENTRY Query(const D3DKMDT_HVIDPN V, const DXGK_VIDPN_INTERFACE_VERSION Version, const DXGK_VIDPN_INTERFACE **I)
{
    HOST_CHECK(V == VIDPN && Version == DXGK_VIDPN_INTERFACE_VERSION_V1);
    *I = &Vid;
    return STATUS_SUCCESS;
}

int main(void)
{
    PI4_DISPLAY *D = &Adapter.Display;
    DXGKARG_ENUMVIDPNCOFUNCMODALITY E={.hConstrainingVidPn=VIDPN};
    DXGKARG_COMMITVIDPN C={.hFunctionalVidPn=VIDPN};
    DXGKARG_ISSUPPORTEDVIDPN S={.hDesiredVidPn=VIDPN};
    DXGKARG_QUERYVIDPNHWCAPABILITY Caps={0};
    DXGKARG_UPDATEACTIVEVIDPNPRESENTPATH U={0};
    DXGKARG_RECOMMENDMONITORMODES Monitor={0,(D3DKMDT_HMONITORSOURCEMODESET)&Mon,&MonitorOps};
    D->QueryVidPn = Query;
    D->Scanout.Pixels = Pixels;
    D->Scanout.Mode.Width = WIDTH;
    D->Scanout.Mode.Height = HEIGHT;
    D->Scanout.Mode.Pitch = WIDTH * 4;
    D->Scanout.Bytes = sizeof(Pixels);
    memset(Pixels, 0x5a, sizeof(Pixels));
    KeInitializeMutex(&D->Mutex, 0);
    Path.CopyProtection.CopyProtectionType=D3DKMDT_VPPMT_NOPROTECTION;
    Path.GammaRamp.Type=D3DDDI_GAMMARAMP_DEFAULT;
    Path.ContentTransformation.Scaling=D3DKMDT_VPPS_IDENTITY;
    Path.ContentTransformation.Rotation=D3DKMDT_VPPR_IDENTITY;
    HOST_CHECK(!Pi4Supported(&Adapter,&S) && S.IsVidPnSupported);
    HOST_CHECK(Pi4Commit(&Adapter,&C)<0 && !D->Committed);
    FailAdd=1;
    HOST_CHECK(Pi4Enum(&Adapter,&E)==FAIL_ADD && !Src.ModeRef && !Src.Ref);
    FailAdd=0; FailAssign=1;
    HOST_CHECK(Pi4Enum(&Adapter,&E)==FAIL_ASSIGN && !Src.ModeRef && !Src.Ref);
    FailAssign=0;
    E.EnumPivotType=D3DKMDT_EPT_VIDPNSOURCE;
    HOST_CHECK(!Pi4Enum(&Adapter,&E) && !Src.Assigned && Tgt.Assigned==1);
    Tgt.Pin=1; E.EnumPivotType=0;
    Path.ContentTransformation.Rotation=D3DKMDT_VPPR_UNPINNED;
    HOST_CHECK(!Pi4Enum(&Adapter,&E) && Src.Assigned==1 && Tgt.Assigned==1);
    HOST_CHECK(Path.ContentTransformation.RotationSupport.Identity);
    Src.Pin=1;
    HOST_CHECK(Pi4Commit(&Adapter,&C)<0 && !D->Committed);
    Path.ContentTransformation.Rotation=D3DKMDT_VPPR_IDENTITY;
    HOST_CHECK(!Pi4Commit(&Adapter,&C) && D->Committed);
    C.Flags.PathPoweredOff=1;
    HOST_CHECK(Pi4Commit(&Adapter,&C)==STATUS_NOT_SUPPORTED && D->Committed);
    C.Flags.PathPoweredOff=0;
    HOST_CHECK(Src.Mode.Source.Format.Graphics.Stride==3200 && Tgt.Mode.Target.VideoSignalInfo.ActiveSize.cy==600);
    Tgt.Mode.Target.VideoSignalInfo.PixelRate=123456;
    HOST_CHECK(!Pi4Supported(&Adapter,&S) && !S.IsVidPnSupported);
    HOST_CHECK(Pi4Commit(&Adapter,&C)<0 && D->Committed);
    Tgt.Mode.Target.VideoSignalInfo.PixelRate=D3DKMDT_FREQUENCY_NOTSPECIFIED;
    Src.Mode.Source.Format.Graphics.VisibleRegionSize.cx=798;
    HOST_CHECK(Pi4Commit(&Adapter,&C)<0 && D->Committed);
    Count=2;
    HOST_CHECK(Pi4Enum(&Adapter,&E)<0 && !PathRef);
    Count=0;
    HOST_CHECK(!Pi4Commit(&Adapter,&C) && !D->Committed && D->Scanout.Hidden && !Pixels[0] && D->Scanout.Hidden[0]==0x5a);
    HOST_CHECK(Pi4Update(&Adapter,&U)==STATUS_DEVICE_NOT_READY);
    HOST_CHECK(!Pi4VidPnCaps(&Adapter,&Caps) && !Caps.VidPnHWCaps.Value);
    HOST_CHECK(Pi4Recommend(&Adapter,NULL)==STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN);
    HOST_CHECK(!Pi4Monitor(&Adapter,&Monitor) && Mon.Mode.Monitor.ColorCoeffDynamicRanges.ThirdChannel==8);
    HOST_CHECK(!PathRef && !Src.Ref && !Src.ModeRef && !Tgt.Ref && !Tgt.ModeRef && !Mon.ModeRef && KeReadStateMutex(&D->Mutex)==1);
    HOST_CHECK(!Pi4SetVisible(&D->Scanout,TRUE) && Pixels[0]==0x5a);
    D->Scanout.Pixels=NULL;
    HOST_CHECK(Pi4Enum(&Adapter,&E)==STATUS_DEVICE_NOT_READY && Pi4Commit(&Adapter,&C)==STATUS_DEVICE_NOT_READY);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
