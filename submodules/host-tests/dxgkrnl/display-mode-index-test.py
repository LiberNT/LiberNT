#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Recounting native display modes must preserve the saved framebuffer mode index
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = args.root / 'drivers/directx/dxgkrnl'
display = (root / 'display.c').read_text()
vidpn = (root / 'vidpn.c').read_text()


def section(text, begin, end):
    start = text.index(begin)
    return text[start:text.index(end, start)]


fixture = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned int ULONG, *PULONG, UINT, D3DDDI_VIDEO_PRESENT_SOURCE_ID, D3DDDI_VIDEO_PRESENT_TARGET_ID;
typedef unsigned long long ULONGLONG;
typedef long long LONG64;
typedef int BOOLEAN, NTSTATUS;
#define VOID void
#define CONST const
#define TRUE 1
#define FALSE 0
#define _In_
#define _Out_
#define _Out_writes_opt_(x)
#define PAGED_CODE()
#define D3DDDI_ID_ALL (~0u)
#define D3DDDI_ID_UNINITIALIZED (~0u)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define ASSERT assert
#define D3DDDIFMT_A8R8G8B8 21
#define D3DDDI_VSSLO_INTERLACED_UPPERFIELDFIRST 2
#define D3DDDI_VSSLO_INTERLACED_LOWERFIELDFIRST 3
#define D3DKMDT_VPPR_ROTATE180 3
#define VIDEO_MODE_COLOR 1
#define VIDEO_MODE_GRAPHICS 2
#define VIDEO_MODE_INTERLACED 16
#define DXGK_DISP_DRIVERSPEC_SYSMEM_FB 1
#define DXGK_DISP_DRIVERSPEC_ORIENTATION_180 2
#define RtlZeroMemory(p,n) memset(p,0,n)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER -1
#define STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE -2
#define STATUS_GRAPHICS_VIDPN_MODALITY_NOT_SUPPORTED -3
#define STATUS_BUFFER_TOO_SMALL -4
#define STATUS_NOT_SUPPORTED -5
#define NT_SUCCESS(s) ((s) >= 0)
#define DXGKRNL_TRACE(...)
#define IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES 1
#define DxgkResetHoldsMiniport(a) 0
typedef struct {
    ULONG Width, Height, Format, IntegerRefreshRate, ScanLineOrdering, DisplayOrientation;
    struct { ULONG Numerator, Denominator; } RefreshRate;
} D3DKMT_DISPLAYMODE;
typedef struct { ULONG VidPnSourceId; D3DKMT_DISPLAYMODE DisplayMode; } D3DKMT_CURRENTDISPLAYMODE;
typedef struct { D3DKMT_DISPLAYMODE Mode; ULONG Rotation; } DXGKP_DISPLAY_MODE_ENTRY;
typedef struct {
    ULONG Length, ModeIndex, VisScreenWidth, VisScreenHeight, ScreenStride, NumberOfPlanes,
          BitsPerPlane, Frequency, XMillimeter, YMillimeter, NumberRedBits, NumberGreenBits,
          NumberBlueBits, RedMask, GreenMask, BlueMask, AttributeFlags, VideoMemoryBitmapWidth,
          VideoMemoryBitmapHeight, DriverSpecificAttributeFlags;
} VIDEO_MODE_INFORMATION, *PVIDEO_MODE_INFORMATION;
typedef struct { ULONG NumModes, ModeInformationLength; } VIDEO_NUM_MODES, *PVIDEO_NUM_MODES;
''' + section(vidpn, '#define DXGKP_DISPLAY_MODE_INDEX_BITS', 'static VOID\nDxgkpFreeDisplayModeCache') + r'''
typedef struct { BOOLEAN IsDisplayOnlyDriver; } MINI;
typedef struct {
    MINI *MiniportContext;
    DXGKP_DISPLAY_MODE_CACHE *DisplayModeCache, *SourceModeCaches[2], *OffDesktopModeCaches[2];
    LONG64 HotPlugGeneration;
    ULONG DisplayModeGeneration, SharedPrimaryMutex;
    void *ShadowFb;
    ULONG ShadowFbPoolOwned, SharedShadowWidth, SharedShadowHeight, ShadowFbPitch;
} ADAPTER, *PDXGKRNL_ADAPTER;
static DXGKP_DISPLAY_MODE_ENTRY entries[] = {
    {{2560,1440,D3DDDIFMT_A8R8G8B8,144,1,1,{144,1}},1},
    {{1280,720,D3DDDIFMT_A8R8G8B8,59,1,1,{60000,1001}},1}
};
#define KeWaitForSingleObject(m,...) lock(m)
#define KeReleaseMutex(m,...) unlock(m)
static void lock(ULONG *depth) { assert(!*depth); ++*depth; }
static void unlock(ULONG *depth) { assert(*depth == 1); --*depth; }
static BOOLEAN
''' + section((root / 'hotplug_work_core.h').read_text(), 'DxgkHotPlugWorkCoreListsKeptModes(', '\n}\n') + '\n}\n' + r'''
#define DxgkpFindOffDesktopModesLocked(a, s) ((DXGKP_DISPLAY_MODE_CACHE *)NULL)
static void DxgkVidPnForgetDesktopModes(PDXGKRNL_ADAPTER a)
{
    assert(!a->SharedPrimaryMutex);
    a->DisplayModeCache = NULL;
}
static NTSTATUS DxgkpEnsureDisplayModeCacheLocked(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId, DXGKP_DISPLAY_MODE_CACHE **OutCache)
{
    static DXGKP_DISPLAY_MODE_CACHE storage;
    DXGKP_DISPLAY_MODE_CACHE *Cache = &storage;
    LONG64 Generation = Adapter->HotPlugGeneration;
    assert(Adapter->SharedPrimaryMutex);
    *OutCache = NULL;
''' + section(vidpn, '    if (Adapter->DisplayModeCache != NULL &&', '    if (!DxgkBeginKmdTransaction') + r'''
    Cache->Entries = entries;
    Cache->Count = 2;
    Cache->HotPlugGeneration = Generation;
''' + section(vidpn, '    Adapter->DisplayModeGeneration = (', '    DxgkpFreeDisplayModeCache') + r'''
    Adapter->DisplayModeCache = Cache;
    *OutCache = Cache;
    return STATUS_SUCCESS;
}
static NTSTATUS DxgkVidPnQueryCurrentDisplayMode(PDXGKRNL_ADAPTER a, D3DKMT_CURRENTDISPLAYMODE *mode)
{
    assert(a->SharedPrimaryMutex);
    mode->DisplayMode = entries[0].Mode;
    return STATUS_SUCCESS;
}
''' + section(vidpn, 'static BOOLEAN\nDxgkpDisplayModesEqual(', 'static NTSTATUS\nDxgkpAppendDisplayMode(') + section(
    vidpn, 'static VOID\nDxgkpVideoModeFromDisplayMode(', 'NTSTATUS\nNTAPI\nDxgkGetDisplayModeList(') + r'''
static ULONG recount(PDXGKRNL_ADAPTER Adapter)
{
    VIDEO_NUM_MODES out = {0};
    struct request { struct { void *SystemBuffer; } AssociatedIrp; } irp = {{&out}}, *Irp = &irp;
    struct stack { struct { struct { ULONG OutputBufferLength; } DeviceIoControl; } Parameters; }
        stack = {{{sizeof(out)}}}, *Stack = &stack;
    ULONG BytesReturned = 0;
    NTSTATUS Status = STATUS_NOT_SUPPORTED;
    switch (IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES)
    {
''' + section(display, '        case IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES:', '        case IOCTL_VIDEO_QUERY_AVAIL_MODES:') + r'''
    }
    assert(Status == STATUS_SUCCESS && BytesReturned == sizeof(out));
    assert(out.ModeInformationLength == sizeof(VIDEO_MODE_INFORMATION));
    return out.NumModes;
}
static NTSTATUS validate(DXGKP_DISPLAY_MODE_CACHE *Cache, ULONG ModeIndex)
{
    ULONG Index;
    NTSTATUS Status = STATUS_SUCCESS;
''' + section(vidpn, '    Index = ModeIndex & DXGKP_DISPLAY_MODE_INDEX_MASK;', '    Entry = &Cache->Entries[Index];') + r'''
Cleanup:
    return Status;
}
int main(void)
{
    MINI mini = {0};
    ADAPTER a = {.MiniportContext = &mini};
    VIDEO_MODE_INFORMATION saved, list[3];
    ULONG count;
    assert(recount(&a) == 3);
    assert(DxgkVidPnQueryVideoModes(&a,0,&saved,1,&count,TRUE) == STATUS_SUCCESS && count == 1);
    assert(saved.VisScreenWidth == 2560 && saved.Frequency == 144);
    assert(recount(&a) == 3);
    assert(DxgkVidPnQueryVideoModes(&a,0,list,2,&count,FALSE) == STATUS_BUFFER_TOO_SMALL && count == 3);
    assert(DxgkVidPnQueryVideoModes(&a,0,list,3,&count,FALSE) == STATUS_SUCCESS && count == 3);
    assert(list[1].Frequency == 59 && list[2].Frequency == 60 && list[1].ModeIndex == list[2].ModeIndex);
    assert(validate(a.DisplayModeCache,saved.ModeIndex) == STATUS_SUCCESS);
    assert(list[0].ModeIndex == saved.ModeIndex);
    ++a.HotPlugGeneration;
    assert(recount(&a) == 3);
    assert(validate(a.DisplayModeCache,saved.ModeIndex) == STATUS_INVALID_PARAMETER);
    mini.IsDisplayOnlyDriver = TRUE;
    assert(DxgkVidPnQueryVideoModes(&a,0,&saved,1,&count,TRUE) == STATUS_SUCCESS);
    assert(recount(&a) == 3);
    assert(validate(a.DisplayModeCache,saved.ModeIndex) == STATUS_INVALID_PARAMETER);
    assert(!a.SharedPrimaryMutex);
    puts("PASS native mode indexes, fractional aliases, hot plug and display-only refresh");
}
'''

with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / 'modes.c'
    binary = Path(tmp) / 'modes'
    source.write_text(fixture)
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Wextra', '-Werror', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
