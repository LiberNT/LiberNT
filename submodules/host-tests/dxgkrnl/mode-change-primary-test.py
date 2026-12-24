#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A size change on a SetTimingsFromVidPn driver scans the new primary out before the old one is freed
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = args.root / 'drivers/directx/dxgkrnl'
display = (root / 'display.c').read_text()
present = (root / 'present.c').read_text()
vidpn = (root / 'vidpn.c').read_text()


def function(text, name):
    match = re.search(r'(?ms)^(?:static )?\w+\n' + name + r'\(.*?^\}\n', text)
    if match is None:
        raise SystemExit(f'FAIL {name} not found')
    return match[0]


body = function(vidpn, 'DxgkVidPnSetVideoMode')
success = body.find('DxgkpDestroyParkedSharedPrimaryLocked(Adapter, &ParkedPrimary, TRUE)')
if success < 0:
    raise SystemExit('FAIL DxgkVidPnSetVideoMode no longer frees the parked primary')
if 'DxgkpWaitForVerticalBlank(' not in body[body.rfind('if (SwitchPrimary)', 0, success):success]:
    raise SystemExit('FAIL the parked primary is freed before a vertical blank follows the new scan-out')
for call in re.finditer(r'DxgkPresentApplyPendingModeChange\(', body):
    raise SystemExit('FAIL DxgkVidPnSetVideoMode programs the switched primary without the SetTimings path')

fixture = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN;
typedef unsigned int ULONG, UINT, D3DDDI_VIDEO_PRESENT_SOURCE_ID;
typedef long NTSTATUS;
typedef void *HANDLE, *PVOID;
#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define PAGED_CODE()
#define ASSERT assert
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184L)
#define DXGKDDI_INTERFACE_VERSION 2
#define DXGKDDI_INTERFACE_VERSION_WDDM2_1 1
#define DXGK_CAPS_CORE_LEVEL_WDDM_2_3 0x2300
typedef void (*CALLBACK)(void);
typedef struct {
    CALLBACK DxgkDdiCommitVidPn, DxgkDdiSetTimingsFromVidPn, DxgkDdiSetVidPnSourceAddress,
             DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay, DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3;
    ULONG Version;
} INIT;
typedef struct { BOOLEAN IsDisplayOnlyDriver, UseDodLayout; struct { INIT s, dod; } InitData; } MINI;
typedef struct { PVOID OwnerThread; } KMUTEX;
typedef struct {
    MINI *MiniportContext;
    KMUTEX SharedPrimaryMutex;
    HANDLE SharedPrimaryAllocationHandle;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID SharedPrimaryVidPnSourceId;
    ULONG SharedPrimaryWidth, SharedPrimaryHeight;
} ADAPTER, *PDXGKRNL_ADAPTER;
typedef struct { int Id; } ALLOC, *PDXGKVMM_ALLOCATION;
#define DXGK_CB(Adapter, Field) \
    ((Adapter)->MiniportContext->UseDodLayout ? (Adapter)->MiniportContext->InitData.dod.Field \
                                              : (Adapter)->MiniportContext->InitData.s.Field)
#define DXGK_CB_FULL(Adapter, Field) \
    ((Adapter)->MiniportContext->UseDodLayout ? (CALLBACK)0 : (Adapter)->MiniportContext->InitData.s.Field)
static PVOID current = (PVOID)1;
#define KeGetCurrentThread() current
static BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG Version, ULONG Level) { return Version >= Level; }
static ALLOC primary = {7};
static int applied, scanned, scanned_width, scanned_height;
static NTSTATUS DxgkPresentApplyPendingModeChange(PDXGKRNL_ADAPTER Adapter, D3DDDI_VIDEO_PRESENT_SOURCE_ID Id)
{
    (void)Adapter; (void)Id;
    ++applied;
    return STATUS_SUCCESS;
}
static NTSTATUS DxgkVidMmReferenceAllocation(HANDLE Handle, PDXGKRNL_ADAPTER Adapter, PVOID Device, PDXGKVMM_ALLOCATION *Out)
{
    (void)Adapter; (void)Device;
    assert(Handle == (HANDLE)&primary);
    *Out = &primary;
    return STATUS_SUCCESS;
}
static void DxgkVidMmDereferenceAllocation(PDXGKVMM_ALLOCATION Allocation) { assert(Allocation == &primary); }
static NTSTATUS DxgkPresentScanOutSourcePrimary(PDXGKRNL_ADAPTER Adapter, PDXGKVMM_ALLOCATION Allocation,
                                                D3DDDI_VIDEO_PRESENT_SOURCE_ID Id, ULONG Width, ULONG Height)
{
    (void)Adapter;
    assert(Allocation == &primary && Id == 0);
    ++scanned;
    scanned_width = Width;
    scanned_height = Height;
    return STATUS_SUCCESS;
}
''' + function(present, 'DxgkpHasPrimaryScanout') + function(display, 'DxgkpDisplayUsesSetTimings') + \
    function(display, 'DxgkpDisplayCommitSwitchesPrimary') + function(display, 'DxgkpDisplayScanOutSwitchedPrimaryLocked') + r'''
static void cb(void) {}
int main(void)
{
    MINI nvidia = {0}, vmware = {0}, dod = {0}, bare = {0};
    ADAPTER a = {0};
    nvidia.InitData.s.Version = 0x3200;
    nvidia.InitData.s.DxgkDdiCommitVidPn = cb;
    nvidia.InitData.s.DxgkDdiSetTimingsFromVidPn = cb;
    nvidia.InitData.s.DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay3 = cb;
    vmware.InitData.s.Version = 0x1300;
    vmware.InitData.s.DxgkDdiCommitVidPn = cb;
    vmware.InitData.s.DxgkDdiSetVidPnSourceAddress = cb;
    dod.IsDisplayOnlyDriver = TRUE;
    bare.InitData.s.Version = 0x3200;
    bare.InitData.s.DxgkDdiSetTimingsFromVidPn = cb;
    a.MiniportContext = &nvidia;
    assert(DxgkpDisplayCommitSwitchesPrimary(&a));
    a.MiniportContext = &vmware;
    assert(DxgkpDisplayCommitSwitchesPrimary(&a));
    a.MiniportContext = &dod;
    assert(!DxgkpDisplayCommitSwitchesPrimary(&a));
    a.MiniportContext = &bare;
    assert(!DxgkpDisplayCommitSwitchesPrimary(&a));

    a.SharedPrimaryMutex.OwnerThread = current;
    a.SharedPrimaryAllocationHandle = (HANDLE)&primary;
    a.SharedPrimaryWidth = 1280;
    a.SharedPrimaryHeight = 720;
    a.MiniportContext = &nvidia;
    assert(DxgkpDisplayScanOutSwitchedPrimaryLocked(&a, 0) == STATUS_SUCCESS);
    assert(scanned == 1 && applied == 0 && scanned_width == 1280 && scanned_height == 720);
    a.MiniportContext = &vmware;
    assert(DxgkpDisplayScanOutSwitchedPrimaryLocked(&a, 0) == STATUS_SUCCESS);
    assert(scanned == 1 && applied == 1);
    a.MiniportContext = &nvidia;
    a.SharedPrimaryVidPnSourceId = 1;
    assert(DxgkpDisplayScanOutSwitchedPrimaryLocked(&a, 0) == STATUS_INVALID_DEVICE_STATE);
    assert(scanned == 1);
    puts("PASS a SetTimings size change scans the new primary out through the flip DDIs");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    source = Path(tmp) / 'mode.c'
    binary = Path(tmp) / 'mode'
    source.write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
