#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The desktop display starts in another listed mode when the stored mode cannot be set
# COPYRIGHT:   Copyright 2026 LiberNT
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
source = (pathlib.Path(args.root) / 'subsystems/win/win32k/gdi/eng/mdevobj.c').read_text()


def fail(what):
    print('FAIL ' + what)
    print('stored mode fallback: FAIL')
    sys.exit(1)


functions = ''
for pattern in (r'^static\nPPDEVOBJ\nMDEVOBJ_CreateFallbackPdev\(.*?^\}\n', r'^PMDEVOBJ\nMDEVOBJ_Create\(.*?^\}\n'):
    function = re.search('(?ms)' + pattern, source)
    if function is None and 'Fallback' in pattern:
        continue
    if function is None:
        fail('MDEVOBJ_Create found')
    functions += function.group(0)

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef void VOID, *PVOID;
typedef int BOOL;
typedef unsigned int ULONG, DWORD;
typedef unsigned short USHORT;
typedef wchar_t WCHAR;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _DEVMODEW
{
    USHORT dmSize;
    DWORD dmFields;
    DWORD dmBitsPerPel;
    DWORD dmPelsWidth;
    DWORD dmPelsHeight;
    DWORD dmDisplayFrequency;
} DEVMODEW, *PDEVMODEW;
typedef struct { DWORD dwFlags; PDEVMODEW pdm; } DEVMODEENTRY, *PDEVMODEENTRY;
typedef struct { WCHAR szWinDeviceName[16]; ULONG cDevModes; PDEVMODEENTRY pDevModeList; } GRAPHICS_DEVICE, *PGRAPHICS_DEVICE;
typedef struct { DWORD Width; } PDEVOBJ, *PPDEVOBJ;
typedef struct { PPDEVOBJ ppdev; } MDEVDISPLAY;
typedef struct { ULONG cDev; PPDEVOBJ ppdevGlobal; MDEVDISPLAY dev[]; } MDEVOBJ, *PMDEVOBJ;
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Inout_
#define PagedPool 1
#define GDITAG_MDEV 1
#define GDITAG_DEVMODE 2
#define LDEV_DEVICE_DISPLAY 1
#define DM_BITSPERPEL 0x00040000
#define DM_PELSWIDTH 0x00080000
#define DM_PELSHEIGHT 0x00100000
#define DM_DISPLAYFREQUENCY 0x00400000
#define TRACE(...)
#define WARN(...)
#define ERR(...)
#define RtlZeroMemory(d, l) memset((d), 0, (l))
#define RtlCopyMemory(d, s, l) memcpy((d), (s), (l))
static int Failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); Failures++; } } while (0)
#define ASSERT(c) CHECK(c)

static GRAPHICS_DEVICE Device = { L"\\\\.\\DISPLAY1" };
static DEVMODEW Modes[3];
static DEVMODEENTRY Entries[3];
static DEVMODEW Stored;
static DWORD Refused[3];
static int Allocations, Creates, Pdevs;

static PVOID ExAllocatePoolZero(int Pool, size_t Size, int Tag) { Allocations++; return calloc(1, Size); }
static VOID ExFreePoolWithTag(PVOID Pointer, int Tag) { if (Pointer) Allocations--; free(Pointer); }
static PGRAPHICS_DEVICE EngpFindGraphicsDevice(PUNICODE_STRING Name, ULONG Index) { return Index == 0 ? &Device : NULL; }
static BOOL EngpIsDisplayAttached(PGRAPHICS_DEVICE GraphicsDevice) { return TRUE; }
static DWORD EngpGetDisplayDriverAccelerationLevel(PGRAPHICS_DEVICE GraphicsDevice) { return 0; }

static BOOL LDEVOBJ_bProbeAndCaptureDevmode(PGRAPHICS_DEVICE GraphicsDevice, PDEVMODEW Requested, PDEVMODEW *Selected, BOOL Closest)
{
    const DEVMODEW *Search = Requested->dmFields ? Requested : &Stored;
    ULONG i;

    for (i = 0; i < GraphicsDevice->cDevModes; i++)
    {
        PDEVMODEW Mode = GraphicsDevice->pDevModeList[i].pdm;
        if (Mode->dmPelsWidth == Search->dmPelsWidth && Mode->dmPelsHeight == Search->dmPelsHeight &&
            Mode->dmBitsPerPel == Search->dmBitsPerPel)
        {
            *Selected = malloc(sizeof(DEVMODEW));
            **Selected = *Mode;
            Allocations++;
            return TRUE;
        }
    }
    return FALSE;
}

static PPDEVOBJ PDEVOBJ_Create(PGRAPHICS_DEVICE GraphicsDevice, PDEVMODEW Mode, DWORD Acceleration, int Type)
{
    PPDEVOBJ ppdev;
    ULONG i;

    Creates++;
    for (i = 0; i < 3; i++)
    {
        if (Refused[i] == Mode->dmPelsWidth)
            return NULL;
    }
    ppdev = malloc(sizeof(*ppdev));
    ppdev->Width = Mode->dmPelsWidth;
    Pdevs++;
    return ppdev;
}

static VOID PDEVOBJ_vRelease(PPDEVOBJ ppdev) { Pdevs--; free(ppdev); }
static VOID MDEVOBJ_vDestroy(PMDEVOBJ pmdev) { ExFreePoolWithTag(pmdev, GDITAG_MDEV); }
'''

driver = r'''
static VOID SetMode(ULONG Index, DWORD Width, DWORD Height)
{
    Modes[Index].dmSize = sizeof(DEVMODEW);
    Modes[Index].dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;
    Modes[Index].dmBitsPerPel = 32;
    Modes[Index].dmPelsWidth = Width;
    Modes[Index].dmPelsHeight = Height;
    Modes[Index].dmDisplayFrequency = 60;
    Entries[Index].pdm = &Modes[Index];
}

static VOID Reset(DWORD First, DWORD Second, DWORD Third)
{
    Refused[0] = First;
    Refused[1] = Second;
    Refused[2] = Third;
    Creates = 0;
}

static VOID Destroy(PMDEVOBJ pmdev)
{
    ULONG i;

    for (i = 0; i < pmdev->cDev; i++)
        PDEVOBJ_vRelease(pmdev->dev[i].ppdev);
    MDEVOBJ_vDestroy(pmdev);
}

int main(void)
{
    PMDEVOBJ pmdev;
    DEVMODEW Request;

    SetMode(0, 800, 600);
    SetMode(1, 1600, 768);
    SetMode(2, 1024, 768);
    Device.cDevModes = 3;
    Device.pDevModeList = Entries;
    Stored = Modes[1];

    /* The stored mode works: it is used and nothing else is tried. */
    Reset(0, 0, 0);
    pmdev = MDEVOBJ_Create(NULL, NULL);
    CHECK(pmdev != NULL);
    if (pmdev)
    {
        CHECK(pmdev->cDev == 1 && pmdev->dev[0].ppdev->Width == 1600);
        CHECK(Creates == 1);
        Destroy(pmdev);
    }

    /* The stored mode is refused: the desktop still gets a display in another listed mode. */
    Reset(1600, 0, 0);
    pmdev = MDEVOBJ_Create(NULL, NULL);
    CHECK(pmdev != NULL);
    if (pmdev)
    {
        CHECK(pmdev->cDev == 1);
        CHECK(pmdev->dev[0].ppdev->Width != 1600);
        Destroy(pmdev);
    }

    /* Several listed modes are refused: the first one that works is kept. */
    Reset(1600, 1024, 0);
    pmdev = MDEVOBJ_Create(NULL, NULL);
    CHECK(pmdev != NULL);
    if (pmdev)
    {
        CHECK(pmdev->cDev == 1 && pmdev->dev[0].ppdev->Width == 800);
        Destroy(pmdev);
    }

    /* No mode works: no display, and nothing leaks. */
    Reset(1600, 1024, 800);
    pmdev = MDEVOBJ_Create(NULL, NULL);
    CHECK(pmdev == NULL);
    CHECK(Creates == 3);

    /* A mode the caller asked for is not replaced by another one. */
    Reset(1600, 0, 0);
    Request = Modes[1];
    pmdev = MDEVOBJ_Create(NULL, &Request);
    CHECK(pmdev == NULL);
    CHECK(Creates == 1);

    CHECK(Allocations == 0);
    CHECK(Pdevs == 0);
    if (Failures)
        return 1;
    printf("stored mode fallback: PASS\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    src = pathlib.Path(tmp) / 'stored-mode-fallback.c'
    exe = pathlib.Path(tmp) / 'stored-mode-fallback'
    src.write_text(fixture + functions + driver)
    build = subprocess.run([args.cc, '-std=gnu99', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                            '-Wno-unused-but-set-variable', '-fsanitize=address,undefined', '-o', str(exe), str(src)],
                           capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        fail('fixture built')
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout + run.stderr)
    if run.returncode != 0:
        fail('stored mode fallback contract')
