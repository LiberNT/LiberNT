/*
 * PROJECT:     LiberNT graphics host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Run the Pi4 VidPN DDIs with modeled WDK references, pivots and OS pins
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <string.h>

#define APIENTRY
#define NT_SUCCESS(x) ((x) >= 0)
#define RtlZeroMemory(p,n) memset(p,0,n)
#define TRUE 1
#define FALSE 0
#define MAXLONG INT32_MAX
#define D3DKMDT_FREQUENCY_NOTSPECIFIED (~1u)
#define D3DDDI_ID_ALL (~2u)
typedef void VOID, *PVOID, *D3DKMDT_HVIDPN, *D3DKMDT_HVIDPNTOPOLOGY;
typedef size_t SIZE_T;
typedef unsigned UINT;
typedef int BOOLEAN, NTSTATUS;
enum { STATUS_SUCCESS, STATUS_GRAPHICS_MODE_NOT_PINNED = 0x401e0307,
       STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED = -20, STATUS_INVALID_DEVICE_STATE,
       STATUS_DEVICE_NOT_READY, STATUS_NOT_SUPPORTED, STATUS_INVALID_PARAMETER, STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE,
       STATUS_GRAPHICS_MODE_ALREADY_IN_MODESET, STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN };
enum { D3DKMDT_VSS_OTHER=1, D3DDDI_VSSLO_OTHER, D3DKMDT_RMT_GRAPHICS, D3DDDIFMT_A8R8G8B8,
       D3DDDIFMT_X8R8G8B8, D3DKMDT_CB_SCRGB, D3DKMDT_CB_SRGB, D3DKMDT_PVAM_DIRECT,
       D3DKMDT_MP_PREFERRED, D3DDDI_GAMMARAMP_DEFAULT, D3DKMDT_VPPMT_NOPROTECTION,
       D3DKMDT_VPPS_IDENTITY, D3DKMDT_VPPS_UNPINNED, D3DKMDT_VPPR_IDENTITY, D3DKMDT_VPPR_UNPINNED,
       D3DKMDT_EPT_VIDPNSOURCE, D3DKMDT_EPT_VIDPNTARGET, D3DKMDT_EPT_SCALING, D3DKMDT_EPT_ROTATION,
       DXGK_VIDPN_INTERFACE_VERSION_V1, D3DKMDT_MCO_DRIVER };
typedef struct { UINT cx,cy; } REGION;
typedef struct { UINT Width,Height; } DXGK_DISPLAY_INFORMATION;
typedef struct { UINT Numerator,Denominator; } RATE;
typedef struct {
    UINT VideoStandard,ScanLineOrdering;
    REGION ActiveSize,TotalSize;
    RATE VSyncFreq,HSyncFreq;
    uint64_t PixelRate;
} D3DKMDT_VIDEO_SIGNAL_INFO;
typedef struct {
    REGION VisibleRegionSize,PrimSurfSize;
    UINT Stride,PixelFormat,ColorBasis,PixelValueAccessMode;
} D3DKMDT_GRAPHICS_RENDERING_FORMAT;
typedef struct {
    UINT Type,Preference;
    struct { D3DKMDT_GRAPHICS_RENDERING_FORMAT Graphics; } Format;
    D3DKMDT_VIDEO_SIGNAL_INFO VideoSignalInfo;
    UINT Origin,ColorBasis;
    struct { UINT FirstChannel,SecondChannel,ThirdChannel,FourthChannel; } ColorCoeffDynamicRanges;
} MODE, D3DKMDT_VIDPN_SOURCE_MODE, D3DKMDT_VIDPN_TARGET_MODE, D3DKMDT_MONITOR_SOURCE_MODE;
typedef struct {
    UINT VidPnSourceId,VidPnTargetId;
    REGION VisibleFromActiveTLOffset,VisibleFromActiveBROffset;
    struct {UINT Type,DataSize;} GammaRamp;
    struct {UINT CopyProtectionType;} CopyProtection;
    struct {UINT Scaling,Rotation; struct {UINT Identity;} ScalingSupport,RotationSupport;} ContentTransformation;
} D3DKMDT_VIDPN_PRESENT_PATH;
typedef struct { int Pin,Ref,ModeRef,Added,Assigned; MODE Mode; } SET, *D3DKMDT_HVIDPNSOURCEMODESET, *D3DKMDT_HVIDPNTARGETMODESET;
typedef struct {
    NTSTATUS (*pfnAcquirePinnedModeInfo)(SET*,const MODE**);
    NTSTATUS (*pfnReleaseModeInfo)(SET*,const MODE*);
    NTSTATUS (*pfnCreateNewModeInfo)(SET*,MODE**);
    NTSTATUS (*pfnAddMode)(SET*,MODE*);
} OPS, DXGK_VIDPNSOURCEMODESET_INTERFACE, DXGK_VIDPNTARGETMODESET_INTERFACE, DXGK_MONITORSOURCEMODESET_INTERFACE;
typedef struct {
    NTSTATUS (*pfnGetNumPaths)(void*,size_t*);
    NTSTATUS (*pfnAcquireFirstPathInfo)(void*,const D3DKMDT_VIDPN_PRESENT_PATH**);
    NTSTATUS (*pfnReleasePathInfo)(void*,const D3DKMDT_VIDPN_PRESENT_PATH*);
    NTSTATUS (*pfnUpdatePathSupportInfo)(void*,const D3DKMDT_VIDPN_PRESENT_PATH*);
} DXGK_VIDPNTOPOLOGY_INTERFACE;
typedef NTSTATUS (*ACQ)(void*,UINT,SET**,const OPS**);
typedef NTSTATUS (*REL)(void*,SET*);
typedef NTSTATUS (*ASSN)(void*,UINT,SET*);
typedef struct {
    NTSTATUS (*pfnGetTopology)(void*,void**,const DXGK_VIDPNTOPOLOGY_INTERFACE**);
    ACQ pfnAcquireSourceModeSet,pfnAcquireTargetModeSet,pfnCreateNewSourceModeSet,pfnCreateNewTargetModeSet;
    REL pfnReleaseSourceModeSet,pfnReleaseTargetModeSet;
    ASSN pfnAssignSourceModeSet,pfnAssignTargetModeSet;
} DXGK_VIDPN_INTERFACE;
typedef struct {
    NTSTATUS (*QueryVidPn)(void*,int,const DXGK_VIDPN_INTERFACE**);
    struct { void *Pixels; DXGK_DISPLAY_INFORMATION Mode; } Scanout;
    int Mutex,Committed;
} PI4_DISPLAY;
typedef struct {void *hConstrainingVidPn;UINT EnumPivotType;struct {UINT VidPnSourceId,VidPnTargetId;} EnumPivot;} DXGKARG_ENUMVIDPNCOFUNCMODALITY;
typedef struct {void *hDesiredVidPn;BOOLEAN IsVidPnSupported;} DXGKARG_ISSUPPORTEDVIDPN;
typedef struct {void *hFunctionalVidPn;UINT AffectedVidPnSourceId;struct {UINT PathPowerTransition,PathPoweredOff,Reserved;} Flags;} DXGKARG_COMMITVIDPN;
typedef struct {D3DKMDT_VIDPN_PRESENT_PATH VidPnPresentPathInfo;} DXGKARG_UPDATEACTIVEVIDPNPRESENTPATH;
typedef struct {UINT VideoPresentTargetId;SET *hMonitorSourceModeSet;const OPS *pMonitorSourceModeSetInterface;} DXGKARG_RECOMMENDMONITORMODES;
typedef struct {UINT Unused;} DXGKARG_RECOMMENDFUNCTIONALVIDPN;
typedef struct {UINT SourceId,TargetId;struct {UINT Value;} VidPnHWCaps;} DXGKARG_QUERYVIDPNHWCAPABILITY;
static void Pi4Lock(PI4_DISPLAY *D) { assert(!D->Mutex); D->Mutex=1; }
static void KeReleaseMutex(int *M,int Wait) { assert(*M && !Wait); *M=0; }
static int Hidden;
#define Pi4SetVisible(s,v) (Hidden = !(v), STATUS_SUCCESS)
#include "../../../drivers/directx/rpi4v3d/display/vidpn.h"

static SET Src,Tgt;
static D3DKMDT_VIDPN_PRESENT_PATH Path;
static size_t Count=1;
static int FailAssign,FailAdd,PathRef;
static NTSTATUS Pin(SET *S,const MODE **M) { assert(S->Ref); if (!S->Pin) return STATUS_GRAPHICS_MODE_NOT_PINNED; ++S->ModeRef; *M=&S->Mode; return 0; }
static NTSTATUS FreeMode(SET *S,const MODE *M) { assert(M==&S->Mode && S->ModeRef==1); --S->ModeRef; return 0; }
static NTSTATUS New(SET *S,MODE **M) { assert(!S->ModeRef); ++S->ModeRef; *M=&S->Mode; return 0; }
static NTSTATUS Add(SET *S,MODE *M) { assert(S->ModeRef && M==&S->Mode); if(FailAdd)return -100; --S->ModeRef; ++S->Added; return 0; }
static const OPS Ops={Pin,FreeMode,New,Add};
static NTSTATUS Get(SET *S,UINT Id,SET **A,const OPS **O) { assert(!Id && !S->Ref); ++S->Ref; *A=S; *O=&Ops; return 0; }
static NTSTATUS Source(void *V,UINT Id,SET **A,const OPS **O) {return Get(&Src,Id,A,O);}
static NTSTATUS Target(void *V,UINT Id,SET **A,const OPS **O) {return Get(&Tgt,Id,A,O);}
static NTSTATUS Release(void *V,SET *S) { assert(S->Ref==1 && !S->ModeRef); --S->Ref; return 0; }
static NTSTATUS Assign(void *V,UINT Id,SET *S) { assert(!Id && S->Ref==1 && S->Added); if(FailAssign)return -101; ++S->Assigned; return Release(V,S); }
static NTSTATUS Paths(void *T,size_t *N) {*N=Count;return 0;}
static NTSTATUS First(void *T,const D3DKMDT_VIDPN_PRESENT_PATH **P) {assert(!PathRef);++PathRef;*P=&Path;return 0;}
static NTSTATUS FreePath(void *T,const D3DKMDT_VIDPN_PRESENT_PATH *P) {assert(P==&Path && PathRef);--PathRef;return 0;}
static NTSTATUS Update(void *T,const D3DKMDT_VIDPN_PRESENT_PATH *P) {Path=*P;return 0;}
static const DXGK_VIDPNTOPOLOGY_INTERFACE Top={Paths,First,FreePath,Update};
static NTSTATUS GetTop(void *V,void **T,const DXGK_VIDPNTOPOLOGY_INTERFACE **I) {*T=V;*I=&Top;return 0;}
static const DXGK_VIDPN_INTERFACE Vid={GetTop,Source,Target,Source,Target,Release,Release,Assign,Assign};
static NTSTATUS Query(void *V,int Version,const DXGK_VIDPN_INTERFACE **I) {assert(V && Version==DXGK_VIDPN_INTERFACE_VERSION_V1);*I=&Vid;return 0;}

int main(void)
{
    PI4_DISPLAY D={.QueryVidPn=Query,.Scanout={&Src,{800,600}}};
    DXGKARG_ENUMVIDPNCOFUNCMODALITY E={.hConstrainingVidPn=&D};
    DXGKARG_COMMITVIDPN C={.hFunctionalVidPn=&D};
    DXGKARG_ISSUPPORTEDVIDPN S={.hDesiredVidPn=&D};
    DXGKARG_QUERYVIDPNHWCAPABILITY Caps={0};
    DXGKARG_UPDATEACTIVEVIDPNPRESENTPATH U={0};
    DXGKARG_RECOMMENDMONITORMODES Mon={0,&Tgt,&Ops};
    Path.CopyProtection.CopyProtectionType=D3DKMDT_VPPMT_NOPROTECTION;
    Path.GammaRamp.Type=D3DDDI_GAMMARAMP_DEFAULT;
    Path.ContentTransformation.Scaling=D3DKMDT_VPPS_IDENTITY;
    Path.ContentTransformation.Rotation=D3DKMDT_VPPR_IDENTITY;
    assert(!Pi4Supported(&D,&S) && S.IsVidPnSupported);
    assert(Pi4Commit(&D,&C)<0 && !D.Committed);
    FailAdd=1;
    assert(Pi4Enum(&D,&E)==-100 && !Src.ModeRef && !Src.Ref);
    FailAdd=0; FailAssign=1;
    assert(Pi4Enum(&D,&E)==-101 && !Src.ModeRef && !Src.Ref);
    FailAssign=0;
    E.EnumPivotType=D3DKMDT_EPT_VIDPNSOURCE;
    assert(!Pi4Enum(&D,&E) && !Src.Assigned && Tgt.Assigned==1);
    Tgt.Pin=1; E.EnumPivotType=0;
    Path.ContentTransformation.Rotation=D3DKMDT_VPPR_UNPINNED;
    assert(!Pi4Enum(&D,&E) && Src.Assigned==1 && Tgt.Assigned==1);
    assert(Path.ContentTransformation.RotationSupport.Identity);
    Src.Pin=1;
    assert(Pi4Commit(&D,&C)<0 && !D.Committed);
    Path.ContentTransformation.Rotation=D3DKMDT_VPPR_IDENTITY;
    assert(!Pi4Commit(&D,&C) && D.Committed);
    C.Flags.PathPoweredOff=1;
    assert(Pi4Commit(&D,&C)==STATUS_NOT_SUPPORTED && D.Committed);
    C.Flags.PathPoweredOff=0;
    assert(Src.Mode.Format.Graphics.Stride==3200 && Tgt.Mode.VideoSignalInfo.ActiveSize.cy==600);
    Tgt.Mode.VideoSignalInfo.PixelRate=123456;
    assert(!Pi4Supported(&D,&S) && !S.IsVidPnSupported);
    assert(Pi4Commit(&D,&C)<0 && D.Committed);
    Tgt.Mode.VideoSignalInfo.PixelRate=D3DKMDT_FREQUENCY_NOTSPECIFIED;
    Src.Mode.Format.Graphics.VisibleRegionSize.cx=798;
    assert(Pi4Commit(&D,&C)<0 && D.Committed);
    Count=2;
    assert(Pi4Enum(&D,&E)<0 && !PathRef);
    Count=0;
    assert(!Pi4Commit(&D,&C) && !D.Committed && Hidden);
    assert(Pi4Update(&D,&U)==STATUS_DEVICE_NOT_READY);
    assert(!Pi4VidPnCaps(&D,&Caps) && !Caps.VidPnHWCaps.Value);
    assert(Pi4Recommend(&D,NULL)==STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN);
    assert(!Pi4Monitor(&D,&Mon) && Tgt.Mode.ColorCoeffDynamicRanges.ThirdChannel==8);
    assert(!PathRef && !Src.Ref && !Src.ModeRef && !Tgt.Ref && !Tgt.ModeRef && !D.Mutex);
    D.Scanout.Pixels=NULL;
    assert(Pi4Enum(&D,&E)==STATUS_DEVICE_NOT_READY && Pi4Commit(&D,&C)==STATUS_DEVICE_NOT_READY);
    return 0;
}
