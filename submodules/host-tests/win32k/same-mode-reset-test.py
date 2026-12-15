#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     A reset to the active display mode keeps the PDEV and the composition surfaces
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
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
display = (pathlib.Path(args.root) / 'subsystems/win/win32k/user/ntuser/display.c').read_text()


def fail(what):
    print('FAIL ' + what)
    print('same mode reset: FAIL')
    sys.exit(1)


functions = ''
for pattern in (r'^static\nLONG\nIntStoreDisplaySettings\(.*?^\}\n', r'^static\nLONG\nIntChangeDisplaySettings\(.*?^\}\n', r'^LONG\nAPIENTRY\nUserChangeDisplaySettings\(.*?^\}\n'):
    function = re.search('(?ms)' + pattern, display)
    if function is None:
        fail('the display settings functions found')
    functions += function.group(0)

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
typedef void VOID, *PVOID, *LPVOID;
typedef int LONG, BOOL, NTSTATUS;
typedef unsigned int ULONG, DWORD;
typedef unsigned short WORD, USHORT;
typedef unsigned long long ULONG_PTR, SIZE_T;
typedef void *HKEY;
typedef struct { USHORT Length, MaximumLength; void *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _DEVMODEW
{
    WORD dmSize;
    WORD dmDriverExtra;
    DWORD dmFields;
    DWORD dmBitsPerPel;
    DWORD dmPelsWidth;
    DWORD dmPelsHeight;
    DWORD dmDisplayOrientation;
    DWORD dmDisplayFlags;
    DWORD dmDisplayFrequency;
    DWORD dmICMMethod;
    DWORD dmPanningWidth;
    DWORD dmPanningHeight;
} DEVMODEW, *PDEVMODEW, *LPDEVMODEW;
typedef struct { int Unused; } GRAPHICS_DEVICE, *PGRAPHICS_DEVICE;
typedef struct { PDEVMODEW pdmwDev; PGRAPHICS_DEVICE pGraphicsDevice; } PDEVOBJ, *PPDEVOBJ;
typedef struct { ULONG cDev; } MDEVOBJ;
typedef struct { WORD BitCount; } SERVERINFO;
#define TRUE 1
#define FALSE 0
#define APIENTRY
#define _In_
#define _In_opt_
#define NT_SUCCESS(s) ((s) >= 0)
#define FIELD_OFFSET(t, f) ((LONG)offsetof(t, f))
#define DM_BITSPERPEL 0x00040000
#define DM_PELSWIDTH 0x00080000
#define DM_PELSHEIGHT 0x00100000
#define DM_DISPLAYFREQUENCY 0x00400000
#define CDS_UPDATEREGISTRY 0x00000001
#define CDS_TEST 0x00000002
#define CDS_FULLSCREEN 0x00000004
#define CDS_GLOBAL 0x00000008
#define CDS_RESET 0x40000000
#define CDS_NORESET 0x10000000
#define DISP_CHANGE_SUCCESSFUL 0
#define DISP_CHANGE_RESTART 1
#define DISP_CHANGE_FAILED (-1)
#define DISP_CHANGE_BADMODE (-2)
#define DISP_CHANGE_NOTUPDATED (-3)
#define DISP_CHANGE_BADPARAM (-5)
#define GDITAG_DEVMODE 0
#define ERR(...)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
static int Failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); Failures++; } } while (0)
#define ASSERT(c) CHECK(c)

static SERVERINFO ServerInfo = { 32 };
static SERVERINFO *gpsi = &ServerInfo;
static MDEVOBJ *gpmdev;
static GRAPHICS_DEVICE Graphics;
static PDEVOBJ Pdev = { NULL, &Graphics };
static DEVMODEW Registry;
static PDEVMODEW Listed;
static int Switches, Begins, Ends, Notifies, Fullscreens, Infos, Captures, Frees;

static PDEVMODEW NewMode(const DEVMODEW *Template, WORD Extra, unsigned char ExtraByte)
{
    PDEVMODEW Mode = malloc(sizeof(DEVMODEW) + Extra);
    memcpy(Mode, Template, sizeof(DEVMODEW));
    Mode->dmSize = sizeof(DEVMODEW);
    Mode->dmDriverExtra = Extra;
    memset(Mode + 1, ExtraByte, Extra);
    return Mode;
}
static NTSTATUS UserEnumRegistryDisplaySettings(PUNICODE_STRING Device, DEVMODEW *Mode) { *Mode = Registry; return 0; }
static LONG UserApplyStoredDisplaySettings(DWORD Flags) { CHECK(!"stored settings applied"); return DISP_CHANGE_FAILED; }
static BOOL UserChangeDisplayTopology(PUNICODE_STRING Device, DEVMODEW *Mode, DWORD Flags, LONG *Result) { return FALSE; }
static BOOL UserDisplayTopologyChanged(VOID) { return FALSE; }
static PPDEVOBJ EngpGetPDEV(PUNICODE_STRING Device) { return &Pdev; }
static VOID PDEVOBJ_vRelease(PPDEVOBJ ppdev) { CHECK(ppdev == &Pdev); }
static VOID PDEVOBJ_vRefreshModeList(PPDEVOBJ ppdev) { }
static BOOL LDEVOBJ_bProbeAndCaptureDevmode(PGRAPHICS_DEVICE Device, DEVMODEW *Request, PDEVMODEW *Selected, BOOL Search)
{
    Captures++;
    *Selected = NewMode(Listed, Listed->dmDriverExtra, Listed->dmDriverExtra ? *(unsigned char *)(Listed + 1) : 0);
    return TRUE;
}
static NTSTATUS UserOpenDisplaySettingsKey(HKEY *Key, PUNICODE_STRING Device, DWORD Global) { return -1; }
static VOID RegWriteDisplaySettings(HKEY Key, PDEVMODEW Mode) { }
static VOID ZwClose(HKEY Key) { }
static PVOID Cursor = &Cursor;
static PVOID UserSetCursor(PVOID New, BOOL ForceChange) { PVOID Old = Cursor; Cursor = New; return Old; }
static VOID IntRestorePointerShape(VOID) { }
static VOID IntCompositionOnDisplayChangeBegin(VOID) { Begins++; }
static VOID IntCompositionOnDisplayChangeEnd(VOID) { Ends++; }
static BOOL PDEVOBJ_bSwitchMode(PPDEVOBJ ppdev, PDEVMODEW Mode) { Switches++; return TRUE; }
static VOID UserUpdateFullscreen(DWORD Flags) { Fullscreens++; }
static VOID UserUpdateDisplayInfo(PPDEVOBJ ppdev) { Infos++; }
static VOID UserNotifyDisplayChange(WORD OrigBC, DWORD Flags) { Notifies++; }
static VOID ExFreePoolWithTag(PVOID Pool, ULONG Tag) { Frees++; free(Pool); }
static SIZE_T RtlCompareMemory(const void *A, const void *B, SIZE_T Length)
{
    SIZE_T Index = 0;
    while (Index < Length && ((const unsigned char *)A)[Index] == ((const unsigned char *)B)[Index])
        Index++;
    return Index;
}
'''

driver = r'''
static VOID Reset(const DEVMODEW *Active, WORD ActiveExtra, const DEVMODEW *Mode, WORD ModeExtra, unsigned char ModeByte)
{
    if (Pdev.pdmwDev)
        free(Pdev.pdmwDev);
    Pdev.pdmwDev = NewMode(Active, ActiveExtra, 0x5A);
    if (Listed)
        free(Listed);
    Listed = NewMode(Mode, ModeExtra, ModeByte);
    Switches = Begins = Ends = Notifies = Fullscreens = Infos = Captures = Frees = 0;
}

int main(void)
{
    DEVMODEW Active = { 0 }, Other;
    PDEVMODEW Before;
    LONG Result;

    Active.dmSize = sizeof(DEVMODEW);
    Active.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;
    Active.dmBitsPerPel = 32;
    Active.dmPelsWidth = 1920;
    Active.dmPelsHeight = 1080;
    Active.dmDisplayFrequency = 60;
    Registry = Active;

    /* A reset to the active mode keeps the PDEV and the window surfaces, and still notifies. */
    Reset(&Active, 0, &Active, 0, 0);
    Before = Pdev.pdmwDev;
    Result = UserChangeDisplaySettings(NULL, &Active, CDS_RESET, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0);
    CHECK(Begins == 0);
    CHECK(Ends == 0);
    CHECK(Notifies == 1);
    CHECK(Fullscreens == 1);
    CHECK(Pdev.pdmwDev == Before);
    CHECK(Captures == 1 && Frees == 1);
    CHECK(Cursor == &Cursor);

    /* The same with the registry mode and with full screen requested. */
    Reset(&Active, 0, &Active, 0, 0);
    Result = UserChangeDisplaySettings(NULL, NULL, CDS_RESET | CDS_FULLSCREEN, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0 && Begins == 0 && Ends == 0);
    CHECK(Notifies == 1 && Fullscreens == 1);

    /* The active mode without a reset changes nothing. */
    Reset(&Active, 0, &Active, 0, 0);
    Result = UserChangeDisplaySettings(NULL, &Active, 0, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0 && Begins == 0 && Ends == 0 && Notifies == 0 && Fullscreens == 0);
    CHECK(Frees == 1);

    /* No reset: CDS_NORESET with a reset to the active mode applies nothing either. */
    Reset(&Active, 0, &Active, 0, 0);
    Result = UserChangeDisplaySettings(NULL, &Active, CDS_RESET | CDS_NORESET, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0 && Notifies == 0);
    CHECK(Frees == 1);

    /* A different driver-private part is a different mode: the reset switches. */
    Reset(&Active, 4, &Active, 4, 0x33);
    Result = UserChangeDisplaySettings(NULL, &Active, CDS_RESET, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 1 && Begins == 1 && Ends == 1 && Notifies == 1);

    /* A new resolution switches, rebuilds the surfaces and takes the new mode. */
    Other = Active;
    Other.dmPelsWidth = 1280;
    Other.dmPelsHeight = 720;
    Reset(&Active, 0, &Other, 0, 0);
    Before = Pdev.pdmwDev;
    Result = UserChangeDisplaySettings(NULL, &Other, 0, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 1 && Begins == 1 && Ends == 1 && Notifies == 1 && Infos == 1);
    CHECK(Pdev.pdmwDev != Before && Pdev.pdmwDev->dmPelsWidth == 1280);
    CHECK(Cursor == &Cursor);

    free(Pdev.pdmwDev);
    free(Listed);
    if (Failures)
        return 1;
    printf("same mode reset: PASS\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    src = pathlib.Path(tmp) / 'same-mode-reset.c'
    exe = pathlib.Path(tmp) / 'same-mode-reset'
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
        fail('same mode reset contract')
