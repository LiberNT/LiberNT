#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A stretched desktop keeps the display path of the monitor's mode mapped while it exists
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'subsystems/win/win32k/drivers/displays/cdd/surface.c').read_text()


def function(name):
    match = re.search(r'(?ms)^(?:static \w+|VOID APIENTRY)\n' + name + r'\(.*?^\}\n', source)
    return match.group(0) if match else ''


code = function('RcddUnmapOutput') + function('RcddStretchedEnableSurface') + function('RcddDisableSurface')
program = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef void VOID, *PVOID, *HANDLE, *HSURF, *HBITMAP, *DHPDEV, *HDEV;
typedef int BOOL;
typedef unsigned long ULONG, DWORD;
typedef struct { int cx, cy; } SIZEL;
typedef struct { long lDelta; PVOID pvBits, pvScan0; } SURFOBJ;
typedef struct { PVOID RequestedVirtualAddress; } VIDEO_MEMORY;
typedef struct { PVOID VideoRamBase; ULONG VideoRamLength; PVOID FrameBufferBase; ULONG FrameBufferLength; } VIDEO_MEMORY_INFORMATION;
typedef struct
{
    HANDLE hDriver; HDEV hDevEng; HSURF hSurfEng; PVOID DxgkAdapter, ScreenPtr, OutputPtr; BOOL Stretched;
    int ScreenWidth, ScreenHeight, BitsPerPixel; long ScreenDelta; int CaptureMutex; BOOL ScreenMirrorValid, ScreenMirrorProbed;
    SURFOBJ *CaptureSurface; HSURF CaptureBitmap;
} RCDD_PDEV, *PRCDD_PDEV;
#define IN
#define APIENTRY
#define TRUE 1
#define FALSE 0
#define ASSERT assert
#define RCDD_SURFACE_HOOKS 1
#define BMF_32BPP 6
#define BMF_TOPDOWN 1
#define RtlZeroMemory(p, n) memset(p, 0, n)
enum { IOCTL_VIDEO_SET_CURRENT_MODE = 1, IOCTL_VIDEO_MAP_VIDEO_MEMORY, IOCTL_VIDEO_UNMAP_VIDEO_MEMORY };
enum { Executive, KernelMode };
#define KeWaitForSingleObject(...)
#define KeReleaseMutex(...)
static int Mappings, Surfaces, FailAt, Step, Failures, WrongMode;
static char FrameBuffer[16], Bits[16];
static SURFOBJ Surface = { 3200, Bits, Bits };
static BOOL Fails(void) { return ++Step == FailAt; }
static DWORD EngDeviceIoControl(HANDLE h, DWORD Code, PVOID In, DWORD InSize, PVOID Out, DWORD OutSize, ULONG *Returned)
{
    if (Code == IOCTL_VIDEO_UNMAP_VIDEO_MEMORY)
    {
        assert(((VIDEO_MEMORY *)In)->RequestedVirtualAddress == FrameBuffer);
        --Mappings;
        return 0;
    }
    if (Fails())
        return 1;
    if (Code == IOCTL_VIDEO_SET_CURRENT_MODE)
        WrongMode += *(ULONG *)In != 0;
    else
    {
        ((VIDEO_MEMORY_INFORMATION *)Out)->FrameBufferBase = FrameBuffer;
        *Returned = sizeof(VIDEO_MEMORY_INFORMATION);
        ++Mappings;
    }
    return 0;
}
static HBITMAP EngCreateBitmap(SIZEL Size, long Delta, ULONG Format, ULONG Flags, PVOID p) { if (Fails()) return NULL; ++Surfaces; return &Surface; }
static SURFOBJ *EngLockSurface(HSURF h) { return Fails() ? NULL : &Surface; }
static void EngUnlockSurface(SURFOBJ *s) { }
static void EngDeleteSurface(HSURF h) { --Surfaces; }
static void RcddDxgkDisableSource(PRCDD_PDEV p) { }
static BOOL EngAssociateSurface(HSURF h, HDEV d, ULONG Hooks) { return !Fails(); }
CODE
static RCDD_PDEV Create(void)
{
    RCDD_PDEV Pdev = { 0 };
    Pdev.Stretched = TRUE;
    Pdev.BitsPerPixel = 32;
    Pdev.ScreenWidth = 800;
    Pdev.ScreenHeight = 600;
    Step = 0;
    return Pdev;
}
static void Check(BOOL Condition, const char *What, int Detail)
{
    if (!Condition)
    {
        printf("FAIL %s (%d)\n", What, Detail);
        ++Failures;
    }
}
int main(void)
{
    RCDD_PDEV Pdev = Create();
    int Steps;

    Check(RcddStretchedEnableSurface(&Pdev) != NULL, "the surface is created", 0);
    Check(Mappings == 1, "the monitor's frame buffer stays mapped", Mappings);
    Check(!WrongMode, "the monitor keeps its mode", 0);
    Check(Pdev.ScreenPtr == Bits, "GDI draws into its own memory", 0);
    Steps = Step;
    RcddDisableSurface(&Pdev);
    Check(Mappings == 0 && Surfaces == 0 && Pdev.ScreenPtr == NULL, "disabling releases everything", Mappings);
    RcddDisableSurface(&Pdev);
    Check(Mappings == 0, "disabling twice releases once", Mappings);
    for (FailAt = 1; FailAt <= Steps; ++FailAt)
    {
        Pdev = Create();
        Check(RcddStretchedEnableSurface(&Pdev) == NULL, "a failed step fails the surface", FailAt);
        Check(Mappings == 0 && Surfaces == 0 && Pdev.ScreenPtr == NULL, "a failed step leaves nothing", FailAt);
    }
    if (!Failures)
        puts("cdd stretched surface: PASS");
    return Failures != 0;
}
'''
with tempfile.TemporaryDirectory() as directory:
    binary = pathlib.Path(directory) / 'test'
    subprocess.run([args.cc, '-std=gnu11', '-w', '-x', 'c', '-', '-o', binary],
                   input=program.replace('CODE', code), text=True, check=True)
    raise SystemExit(subprocess.call([binary]))
