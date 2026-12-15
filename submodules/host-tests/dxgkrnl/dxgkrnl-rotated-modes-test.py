#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The 180 degree modes are listed when the driver reports the rotation for a pinned source mode only
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'drivers/directx/dxgkrnl/vidpn.c').read_text()


def function(name):
    match = re.search(r'(?ms)^static (?:VOID|NTSTATUS|BOOLEAN)\n' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source)
    if not match:
        raise RuntimeError(name + ' not found in vidpn.c')
    return match.group(0) + '\n'


def structure(name):
    match = re.search(r'(?ms)^typedef struct _' + name + r'\n\{.*?^\} ' + name + r';\n', source)
    if not match:
        raise RuntimeError(name + ' not found in vidpn.c')
    return match.group(0) + '\n'


fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG, UINT;
typedef int LONG, NTSTATUS;
typedef long long LONG64;
typedef unsigned long long ULONGLONG;
typedef size_t SIZE_T;
typedef void VOID, *PVOID;
#define TRUE 1
#define FALSE 0
#define CONST const
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_DELETE_PENDING ((NTSTATUS)0xC0000056)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_RETRY ((NTSTATUS)0xC000022D)
#define STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED ((NTSTATUS)0xC01E0306)
#define STATUS_GRAPHICS_INVALID_VIDPN_TOPOLOGY ((NTSTATUS)0xC01E0300)
#define STATUS_GRAPHICS_NO_AVAILABLE_VIDPN_TARGET ((NTSTATUS)0xC01E0333)
#define MAXULONG 0xffffffffu
#define DXGKP_MAX_SOURCES 2
#define DXGKP_MAX_TARGETS 2
#define DXGKP_MAX_MODES 8
#define DXGKP_DISPLAY_MODE_INDEX_MASK 0xfff
#define DXGKP_DISPLAY_MODE_GENERATION_MASK 0x3ffff
#define D3DDDI_ID_UNINITIALIZED 0xffffffffu
#define Executive 0
#define KernelMode 0
#define PagedPool 0
#define TAG_DXGK_MODE 0
#define TAG_DXGK_MODESET 0
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory memcpy
#define RtlEqualMemory(a, b, n) (memcmp(a, b, n) == 0)
#define DXGKRNL_WARN(...) ((void)0)
static int Failures, Checks;
#define ASSERT(x) do { if (!(x)) { printf("assertion failed: %s\n", #x); Failures++; } } while (0)
typedef ULONG D3DDDI_VIDEO_PRESENT_SOURCE_ID, D3DDDI_VIDEO_PRESENT_TARGET_ID;
typedef PVOID D3DKMDT_HVIDPN;
typedef enum { D3DKMDT_VPPR_UNINITIALIZED, D3DKMDT_VPPR_IDENTITY, D3DKMDT_VPPR_ROTATE90, D3DKMDT_VPPR_ROTATE180,
               D3DKMDT_VPPR_ROTATE270, D3DKMDT_VPPR_UNPINNED = 254 } D3DKMDT_VIDPN_PRESENT_PATH_ROTATION;
enum { D3DKMDT_RMT_GRAPHICS = 1 };
enum { D3DDDI_ROTATION_IDENTITY = 1, D3DDDI_ROTATION_180 = 3 };
enum { D3DDDI_VSSLO_PROGRESSIVE = 1 };
enum { D3DKMDT_EPT_VIDPNSOURCE = 1, D3DKMDT_EPT_NOPIVOT = 5 };
typedef struct { UINT Numerator, Denominator; } RATE;
typedef struct { RATE VSyncFreq; int ScanLineOrdering; } D3DKMDT_VIDEO_SIGNAL_INFO;
typedef struct { struct { LONG cx, cy; } PrimSurfSize; int PixelFormat; } GRAPHICS;
typedef struct { UINT Id; int Type; union { GRAPHICS Graphics; } Format; } D3DKMDT_VIDPN_SOURCE_MODE;
typedef struct { UINT Id; D3DKMDT_VIDEO_SIGNAL_INFO VideoSignalInfo; } D3DKMDT_VIDPN_TARGET_MODE;
typedef struct { UINT Width, Height; int Format; UINT IntegerRefreshRate; RATE RefreshRate; int ScanLineOrdering, DisplayOrientation; } D3DKMT_DISPLAYMODE;
typedef struct { SIZE_T NumModes; D3DKMDT_VIDPN_SOURCE_MODE Modes[DXGKP_MAX_MODES]; UINT PinnedModeId, NextModeId; } DXGKP_VIDPN_SOURCE_MODESET, *PDXGKP_VIDPN_SOURCE_MODESET;
typedef struct { SIZE_T NumModes; D3DKMDT_VIDPN_TARGET_MODE Modes[DXGKP_MAX_MODES]; UINT PinnedModeId, NextModeId; } DXGKP_VIDPN_TARGET_MODESET, *PDXGKP_VIDPN_TARGET_MODESET;
typedef struct { UINT Identity : 1, Rotate90 : 1, Rotate180 : 1, Rotate270 : 1; } SUPPORT, D3DKMDT_VIDPN_PRESENT_PATH_ROTATION_SUPPORT;
typedef struct { ULONG VidPnSourceId, VidPnTargetId; struct { D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Rotation; SUPPORT RotationSupport; } ContentTransformation; } PATH;
typedef struct { SIZE_T NumPaths; PATH Paths[2]; PDXGKP_VIDPN_SOURCE_MODESET SourceModeSets[DXGKP_MAX_SOURCES];
                 PDXGKP_VIDPN_TARGET_MODESET TargetModeSets[DXGKP_MAX_TARGETS]; DXGKP_VIDPN_SOURCE_MODESET S; DXGKP_VIDPN_TARGET_MODESET T; } DXGKP_VIDPN, *PDXGKP_VIDPN;
typedef struct { PVOID hConstrainingVidPn; int EnumPivotType; struct { ULONG VidPnSourceId, VidPnTargetId; } EnumPivot; } DXGKARG_ENUMVIDPNCOFUNCMODALITY;
typedef struct { BOOLEAN IsBasicDisplayFallback, BasicDisplayNegotiatesModes; } MINIPORT;
struct _DXGKP_DISPLAY_MODE_CACHE;
typedef struct { struct _DXGKP_DISPLAY_MODE_CACHE *DisplayModeCache; LONG64 HotPlugGeneration; int VidPnMutex; PVOID VidPn; BOOLEAN HeadlessDesktop;
                 MINIPORT *MiniportContext; PVOID MiniportDeviceContext; ULONG DisplayModeGeneration; } DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
static int Objects, Pool, Calls, Transactions;
static PVOID ExAllocatePoolWithTag(int t, SIZE_T n, int tag) { (void)t; (void)tag; Pool++; return malloc(n); }
static PVOID ExAllocatePoolZero(int t, SIZE_T n, int tag) { (void)t; (void)tag; Pool++; return calloc(1, n); }
static void ExFreePoolWithTag(PVOID p, int tag) { (void)tag; Pool--; free(p); }
static LONG64 InterlockedCompareExchange64(LONG64 *p, LONG64 a, LONG64 b) { (void)a; (void)b; return *p; }
static NTSTATUS KeWaitForSingleObject(int *m, int r, int mode, BOOLEAN a, PVOID t) { (void)m; (void)r; (void)mode; (void)a; (void)t; return 0; }
static LONG KeReleaseMutex(int *m, BOOLEAN w) { (void)m; (void)w; return 0; }
static BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER a) { (void)a; Transactions++; return TRUE; }
static void DxgkEndKmdTransaction(PDXGKRNL_ADAPTER a) { (void)a; Transactions--; }
static BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER a) { (void)a; Calls++; return TRUE; }
static void DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a) { (void)a; Calls--; }
static BOOLEAN DxgkVidPnReference(PVOID v) { if (!v) return FALSE; Objects++; return TRUE; }
static ULONG DxgkVidPnTargetIndexFromId(PDXGKP_VIDPN v, ULONG id) { (void)v; return id; }
static DXGKP_VIDPN Live;
static void Bind(PDXGKP_VIDPN v) { v->SourceModeSets[0] = &v->S; v->TargetModeSets[0] = &v->T; }
static NTSTATUS DxgkVidPnClone(PVOID v, PVOID *out) { PDXGKP_VIDPN n = malloc(sizeof(*n)); *n = *(PDXGKP_VIDPN)v; Bind(n); Objects++; *out = n; return 0; }
static void DxgkVidPnDestroy(PVOID v) { Objects--; if (v != &Live) free(v); }
static BOOLEAN DxgkpIsRefreshRateSpecified(const RATE *r) { return r->Numerator && r->Denominator; }
static void DxgkpInitializeDisplayMode(D3DKMT_DISPLAYMODE *m, UINT w, UINT h) { memset(m, 0, sizeof(*m)); m->Width = w; m->Height = h; }
static NTSTATUS Driver(PVOID Context, DXGKARG_ENUMVIDPNCOFUNCMODALITY *Args);
#define DXGK_CB(a, n) Driver
'''

harness = r'''
/* Support to report with no pinned source mode, and for each of the two source modes */
static SUPPORT Unpinned, Pinned[2];
static BOOLEAN Answers[2];
static const LONG Widths[2] = { 1920, 1280 }, Heights[2] = { 1080, 720 };

static NTSTATUS Driver(PVOID Context, DXGKARG_ENUMVIDPNCOFUNCMODALITY *Args)
{
    PDXGKP_VIDPN v = Args->hConstrainingVidPn;
    UINT i;

    (void)Context;
    if (v->S.PinnedModeId == (UINT)-1)
    {
        for (i = 0; i < 2; i++)
            v->S.Modes[i] = (D3DKMDT_VIDPN_SOURCE_MODE){ i, D3DKMDT_RMT_GRAPHICS, { { { Widths[i], Heights[i] }, 21 } } };
        v->S.NumModes = 2;
        v->Paths[0].ContentTransformation.RotationSupport = Unpinned;
        return 0;
    }
    if (v->T.PinnedModeId == (UINT)-1)
    {
        v->T.Modes[0] = (D3DKMDT_VIDPN_TARGET_MODE){ 0, { { 60, 1 }, 1 } };
        v->T.Modes[1] = (D3DKMDT_VIDPN_TARGET_MODE){ 1, { { 75, 1 }, 1 } };
        v->T.NumModes = 2;
    }
    i = v->S.Modes[0].Format.Graphics.PrimSurfSize.cx == Widths[0] ? 0 : 1;
    if (Answers[i])
        v->Paths[0].ContentTransformation.RotationSupport = Pinned[i];
    return 0;
}

static void Check(const char *Case, const char *What, ULONG Value, ULONG Expected)
{
    Checks++;
    if (Value == Expected)
        return;
    printf("FAIL %s: %s is %u, expected %u\n", Case, What, Value, Expected);
    Failures++;
}

/* First and Second are -1 when the driver leaves the support as it is for that source mode */
static void Run(const char *Case, int AnyMode, int First, int Second, D3DKMDT_VIDPN_PRESENT_PATH_ROTATION Current, BOOLEAN Fixed)
{
    MINIPORT Miniport = { Fixed, FALSE };
    DXGKRNL_ADAPTER Adapter = { 0 };
    ULONG Count[2][2] = { { 0 } }, Index, Other, Twice = 0;

    memset(&Live, 0, sizeof(Live));
    Bind(&Live);
    Live.NumPaths = 1;
    Live.Paths[0].ContentTransformation.Rotation = Current;
    Live.S.Modes[0] = (D3DKMDT_VIDPN_SOURCE_MODE){ 0, D3DKMDT_RMT_GRAPHICS, { { { Widths[0], Heights[0] }, 21 } } };
    Live.T.Modes[0] = (D3DKMDT_VIDPN_TARGET_MODE){ 0, { { 60, 1 }, 1 } };
    Live.S.NumModes = Live.T.NumModes = 1;
    Unpinned = (SUPPORT){ AnyMode, 0, AnyMode, 0 };
    Answers[0] = First >= 0;
    Answers[1] = Second >= 0;
    First = First < 0 ? AnyMode : First;
    Second = Second < 0 ? AnyMode : Second;
    Pinned[0] = (SUPPORT){ 1, 1, First, 1 };
    Pinned[1] = (SUPPORT){ 1, 1, Second, 1 };
    Adapter.VidPn = &Live;
    Adapter.MiniportContext = &Miniport;

    Check(Case, "status", DxgkpEnsureDisplayModeCacheLocked(&Adapter), STATUS_SUCCESS);
    if (Adapter.DisplayModeCache)
    {
        DXGKP_DISPLAY_MODE_CACHE *Cache = Adapter.DisplayModeCache;

        for (Index = 0; Index < Cache->Count; Index++)
        {
            DXGKP_DISPLAY_MODE_ENTRY *Entry = &Cache->Entries[Index];

            Count[Entry->Mode.Width == 1280][Entry->Rotation == D3DKMDT_VPPR_ROTATE180]++;
            Check(Case, "orientation", Entry->Mode.DisplayOrientation,
                  Entry->Rotation == D3DKMDT_VPPR_ROTATE180 ? D3DDDI_ROTATION_180 : D3DDDI_ROTATION_IDENTITY);
            for (Other = 0; Other < Index; Other++)
                Twice += DxgkpDisplayModesEqual(&Entry->Mode, &Cache->Entries[Other].Mode);
        }
        Check(Case, "rotation of the first mode", Cache->Entries[0].Rotation, Current);
        Check(Case, "width of the first mode", Cache->Entries[0].Mode.Width, 1920);
        DxgkpFreeDisplayModeCache(Cache);
    }
    Check(Case, "large modes", Count[0][0], Fixed ? 1 : 2);
    Check(Case, "rotated large modes", Count[0][1], First ? (Fixed ? 1 : 2) : Current == D3DKMDT_VPPR_ROTATE180);
    Check(Case, "small modes", Count[1][0], Fixed ? 0 : 2);
    Check(Case, "rotated small modes", Count[1][1], !Fixed && Second ? 2 : 0);
    Check(Case, "modes listed twice", Twice, 0);
    Check(Case, "pool blocks left", Pool, 0);
    Check(Case, "VidPNs left", Objects, 0);
    Check(Case, "driver calls open", Calls, 0);
    Check(Case, "transactions open", Transactions, 0);
}

int main(void)
{
    Run("no rotation", 0, 0, 0, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("reported without a pinned mode only", 1, -1, -1, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("withdrawn for each pinned mode", 1, 0, 0, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("withdrawn for the small mode", 1, 1, 0, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("withdrawn for the large mode", 1, 0, 1, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("withdrawn for the large mode, no answer for the small mode", 1, 0, -1, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("reported for the large mode, no answer for the small mode", 0, 1, -1, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("reported for each pinned mode", 0, 1, 1, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("reported for the large mode", 0, 1, 0, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("reported for the small mode", 0, 0, 1, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("reported both ways", 1, 1, 1, D3DKMDT_VPPR_IDENTITY, FALSE);
    Run("rotated now", 0, 1, 1, D3DKMDT_VPPR_ROTATE180, FALSE);
    Run("fixed mode", 0, 1, 1, D3DKMDT_VPPR_IDENTITY, TRUE);
    Run("fixed mode without rotation", 0, 0, 0, D3DKMDT_VPPR_IDENTITY, TRUE);
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
'''
program = fixture + structure('DXGKP_DISPLAY_MODE_ENTRY') + structure('DXGKP_DISPLAY_MODE_CACHE')
for name in ('DxgkpFreeDisplayModeCache', 'DxgkpDisplayModeFromVidPnModes', 'DxgkpDisplayModesEqual', 'DxgkpAppendDisplayMode',
             'DxgkpEnumerateDisplayModeCandidate', 'DxgkpResetCloneTargetModeSets', 'DxgkpEnsureDisplayModeCacheLocked'):
    program += function(name)
program += harness
with tempfile.TemporaryDirectory() as directory:
    probe = pathlib.Path(directory) / 'rotated-modes.c'
    probe.write_text(program)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wno-unused-function', '-Wno-unused-but-set-variable', '-Wno-address', '-g', str(probe), '-o',
                    str(probe.with_suffix(''))], check=True)
    sys.exit(subprocess.run([str(probe.with_suffix(''))]).returncode)
