#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     New compositor surfaces keep a Direct3D device that is still being prepared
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
dwm = pathlib.Path(args.root) / 'base/system/dwm'
match = re.search(r'^static BOOL\nDwmCreateSurfaces\([^;{]*?\)\n\{.*?^\}\n', (dwm / 'dwm.c').read_text(), re.M | re.S)
if not match:
    raise RuntimeError('DwmCreateSurfaces not found in base/system/dwm/dwm.c')

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int BOOL, LONG;
typedef unsigned int DWORD, ULONG, UINT;
typedef unsigned char BYTE;
typedef void *HDC, *HBITMAP, *HGDIOBJ;
typedef struct { DWORD biSize; LONG biWidth, biHeight; int biPlanes, biBitCount; DWORD biCompression; } BITMAPINFOHEADER;
typedef struct { BITMAPINFOHEADER bmiHeader; } BITMAPINFO;
#define TRUE 1
#define FALSE 0
#define BI_RGB 0
#define DIB_RGB_COLORS 0
#define MEM_COMMIT 1
#define MEM_RESERVE 2
#define PAGE_READWRITE 4
#define DWM_FRAME_BYTES 64
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#include "gpuretry.h"

static int Failures, Objects;
static BYTE Pixels[4], Frame[DWM_FRAME_BYTES];
static HDC g_hdcBackdrop;
static HBITMAP g_hbmBackdrop;
static void *g_backdropBits;
static BYTE *g_buf;
static ULONG g_bufSize;
static LONG g_W, g_H;

static HDC CreateCompatibleDC(HDC Dc) { (void)Dc; Objects++; return &Objects; }
static HBITMAP CreateDIBSection(HDC Dc, const BITMAPINFO *Info, UINT Usage, void **Bits, void *Section, DWORD Offset)
{
    (void)Dc; (void)Info; (void)Usage; (void)Section; (void)Offset;
    Objects++;
    *Bits = Pixels;
    return Pixels;
}
static HGDIOBJ SelectObject(HDC Dc, HGDIOBJ Object) { (void)Dc; return Object; }
static BOOL DeleteObject(HGDIOBJ Object) { (void)Object; Objects--; return TRUE; }
static BOOL DeleteDC(HDC Dc) { (void)Dc; Objects--; return TRUE; }
static void *VirtualAlloc(void *Address, ULONG Size, DWORD Type, DWORD Protect)
{
    (void)Address; (void)Size; (void)Type; (void)Protect;
    return Frame;
}
static void DwmLog(const char *Message) { (void)Message; }

/* The device of gpud3d.cpp: prepared in the background, installed by the first call after that, dropped by a shutdown */
static int Prepared, Preparing, Installed, Shutdowns, Dropped;
static BOOL Resizes, Finished;
static DWM_GPU_INITIALIZE_RESULT Outcome;

static BOOL DwmGpuComposeIsActive(void) { return Installed != 0; }
static BOOL DwmGpuComposeResize(LONG Width, LONG Height) { (void)Width; (void)Height; return Resizes; }

static void DwmGpuComposeShutdown(void)
{
    Shutdowns++;
    if (Preparing)
        Dropped++;
    Preparing = Installed = 0;
    Finished = FALSE;
}

static DWM_GPU_INITIALIZE_RESULT DwmGpuComposeInitialize(LONG Width, LONG Height)
{
    if (Width != g_W || Height != g_H)
    {
        printf("FAIL the device is initialized for %dx%d, the surfaces are %dx%d\n", Width, Height, g_W, g_H);
        Failures++;
    }
    if (Installed)
        return DWM_GPU_INITIALIZE_READY;
    if (Outcome != DWM_GPU_INITIALIZE_READY)
        return Outcome;
    if (!Preparing)
        Preparing = ++Prepared;
    if (!Finished)
        return DWM_GPU_INITIALIZE_PENDING;
    Installed = Preparing;
    Preparing = 0;
    return DWM_GPU_INITIALIZE_READY;
}
'''

harness = r'''
static void Start(void)
{
    Prepared = Installed = 1;
    Preparing = Shutdowns = Dropped = 0;
    Resizes = Finished = FALSE;
    Outcome = DWM_GPU_INITIALIZE_READY;
}

static void Expect(const char *Case, int ExpectedPreparing, int ExpectedInstalled, int ExpectedShutdowns)
{
    if (Preparing != ExpectedPreparing || Installed != ExpectedInstalled || Shutdowns != ExpectedShutdowns || Dropped != 0)
    {
        printf("FAIL %s: device %d is being prepared, expected %d; device %d is installed, expected %d; %d shutdowns, expected %d; "
               "%d dropped\n", Case, Preparing, ExpectedPreparing, Installed, ExpectedInstalled, Shutdowns, ExpectedShutdowns, Dropped);
        Failures++;
    }
}

static void Create(const char *Case, LONG Width, LONG Height)
{
    if (!DwmCreateSurfaces(NULL, Width, Height) || g_W != Width || g_H != Height || Objects != 2)
    {
        printf("FAIL %s: the surfaces are %dx%d with %d objects\n", Case, g_W, g_H, Objects);
        Failures++;
    }
}

int main(void)
{
    Start();
    Resizes = TRUE;
    Create("a resized output", 800, 600);
    Expect("a resized output", 0, 1, 0);

    Start();
    Create("a pending device", 1024, 768);
    Expect("a pending device", 2, 0, 1);
    Create("new surfaces while the device is pending", 1280, 720);
    Expect("new surfaces while the device is pending", 2, 0, 1);
    Finished = TRUE;
    if (DwmGpuComposeInitialize(g_W, g_H) != DWM_GPU_INITIALIZE_READY)
    {
        printf("FAIL the prepared device is not ready\n");
        Failures++;
    }
    Expect("the prepared device", 0, 2, 1);

    Start();
    Outcome = DWM_GPU_INITIALIZE_FAILED;
    Create("a failed device", 1024, 768);
    Expect("a failed device", 0, 0, 2);

    Start();
    Outcome = DWM_GPU_INITIALIZE_OUTPUT_FAILED;
    Create("a failed output", 1024, 768);
    Expect("a failed output", 0, 0, 2);

    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''


def sanitizers(work):
    """The sanitizer flags, none for a compiler without their runtime"""
    flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
    probe = pathlib.Path(work) / 'probe.c'
    probe.write_text('int main(void) { return 0; }\n')
    built = subprocess.run([args.cc, *flags, str(probe), '-o', str(probe.with_suffix(''))], capture_output=True)
    return flags if built.returncode == 0 else []


with tempfile.TemporaryDirectory() as work:
    unit = pathlib.Path(work) / 'device-recreation.c'
    program = pathlib.Path(work) / 'device-recreation'
    unit.write_text(fixture + match.group(0) + harness)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-but-set-variable', '-g', '-O1', *sanitizers(work),
                    '-I', str(dwm), str(unit), '-o', str(program)], check=True)
    sys.exit(subprocess.run([str(program)]).returncode)
