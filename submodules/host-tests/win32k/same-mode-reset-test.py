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


ldev = (pathlib.Path(args.root) / 'subsystems/win/win32k/gdi/eng/ldevobj.c').read_text()
probe = ldev[ldev.index('static\nBOOL\nLDEVOBJ_bGetClosestMode('):ldev.index('/** Exported functions', ldev.index('LDEVOBJ_bProbeAndCaptureDevmode('))]
settings = (pathlib.Path(args.root) / 'base/applications/systemsettings/page_system.cpp').read_text()
frequency_action = re.search(r'(?s)\[host, device, current, frequencies\]\(int index\)\s*\{(.*?)ApplyDisplayMode\(', settings)[1]
functions = 'static DEVMODEW gdmStretchedOutput;\n'
for pattern in (r'^static VOID\nUserKeepCurrentMode\(.*?^\}\n', r'^static BOOL\nUserCompletePartialDisplayMode\(.*?^\}\n',
                r'^static\nBOOL\nUserIsStretchedMode\(.*?^\}\n', r'^static\nBOOL\nUserCanStretchMode\(.*?^\}\n',
                r'^static\nLONG\nIntChangeDisplaySettings\(.*?^\}\n', r'^LONG\nAPIENTRY\nUserChangeDisplaySettings\(.*?^\}\n',
                r'^BOOL\nFASTCALL\nUserGetStretchedOutput\(.*?^\}\n', r'^VOID\nFASTCALL\nUserEndStretchedMode\(.*?^\}\n'):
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
typedef int LONG, BOOL, NTSTATUS, *PLONG;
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
    DWORD dmDisplayFixedOutput;
    DWORD dmDisplayFlags;
    DWORD dmDisplayFrequency;
    struct { LONG x, y; } dmPosition;
    DWORD dmICMMethod;
    DWORD dmPanningWidth;
    DWORD dmPanningHeight;
} DEVMODEW, *PDEVMODEW, *LPDEVMODEW;
typedef struct { PDEVMODEW pdm; } ModeEntry;
typedef struct { ULONG cDevModes; ModeEntry *pDevModeList; struct { LONG cx, cy; } sizlOwn; PVOID DeviceObject; LONG lMonitorEvent; } GRAPHICS_DEVICE, *PGRAPHICS_DEVICE;
typedef struct { PDEVMODEW pdmwDev; PGRAPHICS_DEVICE pGraphicsDevice; ULONG flFlags; } PDEVOBJ, *PPDEVOBJ;
typedef struct { ULONG cDev; struct { PPDEVOBJ ppdev; } dev[1]; } MDEVOBJ;
typedef struct { WORD BitCount; } SERVERINFO;
#define TRUE 1
#define FALSE 0
#define APIENTRY
#define NT_SUCCESS(s) ((s) >= 0)
#define FIELD_OFFSET(t, f) ((LONG)offsetof(t, f))
#define DM_BITSPERPEL 0x00040000
#define DM_DISPLAYFIXEDOUTPUT 0x20000000
#define DMDFO_STRETCH 1
#define FASTCALL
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
#define ERROR_SUCCESS 0
#define ERROR_INVALID_FUNCTION 1
static DWORD EngDeviceIoControl(PVOID Device, DWORD Code, PVOID In, DWORD InSize, PVOID Out, DWORD OutSize, ULONG *Returned)
{
    CHECK(!"the driver asked for its current mode although the desktop has a size");
    return ERROR_INVALID_FUNCTION;
}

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
static LONG UserApplyStoredDisplaySettings(DWORD Flags, BOOL Force) { CHECK(!"stored settings applied"); return DISP_CHANGE_FAILED; }
static BOOL UserChangeDisplayTopology(PUNICODE_STRING Device, DEVMODEW *Mode, DWORD Flags, LONG *Result) { return FALSE; }
static BOOL UserDisplayTopologyChanged(VOID) { return FALSE; }
static BOOL UserStoredSettingsDetach(PUNICODE_STRING Device) { return FALSE; }
static BOOL UserChangeDisplayRearranged(PUNICODE_STRING Device, DEVMODEW *Mode, DWORD Flags, LONG *Result) { return FALSE; }
#define PDEV_DISABLED 0x00000400
#define InterlockedExchange(p, v) (*(p) = (v))
#define UserQueueDisplayConfigurationUpdate() CHECK(!"a display update was queued")
#define MultiPrimaryDisplay(m) ((m)->dev[0].ppdev)
#define PDEVOBJ_vReference(p) ((void)(p))
static PPDEVOBJ EngpGetPDEV(PUNICODE_STRING Device) { return &Pdev; }
static VOID PDEVOBJ_vRelease(PPDEVOBJ ppdev) { CHECK(ppdev == &Pdev); }
static VOID PDEVOBJ_vRefreshModeList(PPDEVOBJ ppdev) { }
#define _In_
#define _Inout_
#define _Out_
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(x) else
#define _SEH2_END
#define DM_POSITION 0x20
#define DM_DISPLAYORIENTATION 0x80
#define DM_PANNINGWIDTH 0x08000000
#define DM_PANNINGHEIGHT 0x10000000
#define TRACE(...)
#define RtlZeroMemory(p,n) memset(p,0,n)
#define RtlCopyMemory memcpy
#define EngpGetDisplayDriverParameters(d,m) (*(m) = Registry,0)
#define LDEVOBJ_bBuildDevmodeList(d) TRUE
#define ExAllocatePoolZero(pool,n,tag) calloc(1,n)
#define ExAllocatePoolWithTag(pool,n,tag) malloc(n)
#define MAXULONGLONG (~0ULL)
#define MAXULONG (~0U)
#define DM_DISPLAYFLAGS 0x00200000
#define DM_INTERLACED 2
#define NTAPI
#define HANDLE PVOID
#define IOCTL_VIDEO_QUERY_CURRENT_MODE 0
#define _In_opt_
typedef struct { ULONG VisScreenWidth, VisScreenHeight, Frequency; } VIDEO_MODE_INFORMATION;
typedef unsigned long long ULONGLONG;
typedef char *PCHAR;
PROBE
static BOOL CaptureMode(PGRAPHICS_DEVICE Device, DEVMODEW *Request, PDEVMODEW *Selected, BOOL Search)
{
    Captures++;
    if (Device->cDevModes)
        return LDEVOBJ_bProbeAndCaptureDevmode(Device, Request, Selected, Search);
    *Selected = NewMode(Listed, Listed->dmDriverExtra, Listed->dmDriverExtra ? *(unsigned char *)(Listed + 1) : 0);
    return TRUE;
}
#define LDEVOBJ_bProbeAndCaptureDevmode CaptureMode
static NTSTATUS UserOpenDisplaySettingsKey(HKEY *Key, PUNICODE_STRING Device, DWORD Global) { *Key = &Registry; return 0; }
static VOID RegWriteDisplaySettings(HKEY Key, PDEVMODEW Mode) { CHECK(Key == &Registry); Registry = *Mode; }
static VOID ZwClose(HKEY Key) { }
static PVOID Cursor = &Cursor;
static PVOID UserSetCursor(PVOID New, BOOL ForceChange) { PVOID Old = Cursor; Cursor = New; return Old; }
static VOID IntRestorePointerShape(VOID) { }
static VOID IntCompositionOnDisplayChangeBegin(VOID) { Begins++; }
static VOID IntCompositionOnDisplayChangeEnd(VOID) { Ends++; }
static BOOL LastStretched, GpuOutput;
static BOOL IntCompositionHasGpuOutput(VOID) { return GpuOutput; }
static PDEVMODEW ParkedMode;
static BOOL PDEVOBJ_bSwitchMode(PPDEVOBJ ppdev, PDEVMODEW Mode)
{
    Switches++;
    LastStretched = (Mode->dmFields & DM_DISPLAYFIXEDOUTPUT) && Mode->dmDisplayFixedOutput == DMDFO_STRETCH;
    free(ParkedMode);
    ParkedMode = ppdev->pdmwDev;
    ppdev->pdmwDev = malloc(sizeof(*Mode));
    *ppdev->pdmwDev = *Mode;
    return TRUE;
}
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

functions += r'''
static LONG ApplyRefresh(DEVMODEW current, const DWORD *frequencies, int index)
{
''' + frequency_action + r'''
    return UserChangeDisplaySettings(NULL, &mode, CDS_UPDATEREGISTRY, NULL);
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

    Reset(&Active, 0, &Active, 0, 0);
    Result = IntChangeDisplaySettings(NULL, &Active, CDS_RESET, TRUE);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 1 && Begins == 1 && Ends == 1 && Notifies == 1);

    Reset(&Active, 0, &Active, 0, 0);
    Result = UserChangeDisplaySettings(NULL, NULL, CDS_RESET | CDS_FULLSCREEN, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0 && Begins == 0 && Ends == 0);
    CHECK(Notifies == 1 && Fullscreens == 1);

    Reset(&Active, 0, &Active, 0, 0);
    Result = UserChangeDisplaySettings(NULL, &Active, 0, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0 && Begins == 0 && Ends == 0 && Notifies == 0 && Fullscreens == 0);
    CHECK(Frees == 1);

    Reset(&Active, 0, &Active, 0, 0);
    Result = UserChangeDisplaySettings(NULL, &Active, CDS_RESET | CDS_NORESET, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 0 && Notifies == 0);
    CHECK(Frees == 1);

    Reset(&Active, 4, &Active, 4, 0x33);
    Result = UserChangeDisplaySettings(NULL, &Active, CDS_RESET, NULL);
    CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 1 && Begins == 1 && Ends == 1 && Notifies == 1);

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

    DEVMODEW Request = Other;
    DEVMODEW Fast = Active;
    Fast.dmPelsWidth = 2560;
    Fast.dmPelsHeight = 1440;
    Fast.dmDisplayFrequency = 144;
    Registry = Fast;
    ModeEntry Modes[] = {{&Fast}, {&Other}};
    Graphics.cDevModes = 2;
    Graphics.pDevModeList = Modes;
    for (int order = 0; order != 2; ++order)
    {
        Modes[order].pdm = &Fast;
        Modes[1-order].pdm = &Other;
        for (int explicitZero = 0; explicitZero != 2; ++explicitZero)
        {
            Request.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | (explicitZero ? DM_DISPLAYFREQUENCY : 0);
            Request.dmDisplayFrequency = explicitZero ? 0 : 144;
            Reset(&Fast, 0, &Other, 0, 0);
            Result = UserChangeDisplaySettings(NULL, &Request, CDS_FULLSCREEN | CDS_TEST, NULL);
            CHECK(Result == DISP_CHANGE_SUCCESSFUL && Switches == 0 && Begins == 0 && Ends == 0);
            Result = UserChangeDisplaySettings(NULL, &Request, CDS_FULLSCREEN, NULL);
            CHECK(Result == DISP_CHANGE_SUCCESSFUL);
            CHECK(Switches == 1 && Begins == 1 && Ends == 1 && Notifies == 1);
            CHECK(Pdev.pdmwDev->dmPelsWidth == 1280 && Pdev.pdmwDev->dmPelsHeight == 720);
            CHECK(Pdev.pdmwDev->dmDisplayFrequency == 60);
            CHECK(Request.dmDisplayFrequency == (explicitZero ? 0 : 144));
            Result = UserChangeDisplaySettings(NULL, NULL, 0, NULL);
            CHECK(Result == DISP_CHANGE_SUCCESSFUL && Pdev.pdmwDev->dmPelsWidth == 2560);
        }
        Request.dmDisplayFrequency = 144;
        Reset(&Fast, 0, &Other, 0, 0);
        Result = UserChangeDisplaySettings(NULL, &Request, CDS_FULLSCREEN, NULL);
        CHECK(Result == DISP_CHANGE_BADMODE && !Switches && !Begins && !Ends);
    }
    DEVMODEW Desktop = Fast;
    Desktop.dmDisplayFrequency = 59;
    DWORD Rates[] = {59, 60, 144};
    ModeEntry Available[] = {{&Desktop}, {&Fast}, {&Other}};
    Graphics.cDevModes = 3;
    Graphics.pDevModeList = Available;
    Registry = Desktop;
    Reset(&Desktop, 0, &Fast, 0, 0);
    CHECK(ApplyRefresh(Desktop, Rates, 2) == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 1 && Registry.dmDisplayFrequency == 144);
    CHECK(Pdev.pdmwDev->dmPelsWidth == 2560 && Pdev.pdmwDev->dmPelsHeight == 1440);
    CHECK(Pdev.pdmwDev->dmDisplayFrequency == 144);
    CHECK(ApplyRefresh(*Pdev.pdmwDev, Rates, 0) == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 2 && Registry.dmDisplayFrequency == 59 && Pdev.pdmwDev->dmDisplayFrequency == 59);
    CHECK(ApplyRefresh(Desktop, Rates, 1) == DISP_CHANGE_BADMODE);
    CHECK(Registry.dmDisplayFrequency == 59 && Switches == 2);

    DEVMODEW Refused = Other;
    Refused.dmPelsWidth = 3840;
    Refused.dmPelsHeight = 2160;
    ModeEntry Stretch[] = {{&Desktop}, {&Other}, {&Refused}};
    MDEVOBJ Single = {1, {{&Pdev}}}, Dual = {2, {{&Pdev}}};
    LONG Cx = 0, Cy = 0;
    Graphics.pDevModeList = Stretch;
    Request.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    gpmdev = &Single;
    GpuOutput = TRUE;
    Reset(&Desktop, 0, &Other, 0, 0);
    CHECK(!UserGetStretchedOutput(&Cx, &Cy));
    CHECK(UserChangeDisplaySettings(NULL, &Request, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL);
    CHECK(Switches == 1 && LastStretched && Infos == 1 && Notifies == 1);
    CHECK(Pdev.pdmwDev->dmPelsWidth == 1280 && Pdev.pdmwDev->dmPelsHeight == 720);
    CHECK(UserGetStretchedOutput(&Cx, &Cy) && Cx == 2560 && Cy == 1440);
    Other.dmPelsWidth = 800;
    Other.dmPelsHeight = 600;
    Request.dmPelsWidth = 800;
    Request.dmPelsHeight = 600;
    CHECK(UserChangeDisplaySettings(NULL, &Request, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL);
    CHECK(LastStretched && UserGetStretchedOutput(&Cx, &Cy) && Cx == 2560 && Cy == 1440);
    CHECK(UserChangeDisplaySettings(NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL);
    CHECK(!LastStretched && Pdev.pdmwDev->dmPelsWidth == 2560 && !UserGetStretchedOutput(&Cx, &Cy));
    CHECK(UserChangeDisplaySettings(NULL, &Request, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL && LastStretched);
    CHECK(UserChangeDisplaySettings(NULL, &Desktop, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL);
    CHECK(!LastStretched && !UserGetStretchedOutput(&Cx, &Cy));
    CHECK(UserChangeDisplaySettings(NULL, &Request, CDS_FULLSCREEN, NULL) == DISP_CHANGE_SUCCESSFUL && LastStretched);
    GpuOutput = FALSE;
    UserEndStretchedMode();
    CHECK(!LastStretched && Pdev.pdmwDev->dmPelsWidth == 2560 && !UserGetStretchedOutput(&Cx, &Cy));
    Switches = 0;
    UserEndStretchedMode();
    CHECK(Switches == 0);
    for (int Case = 0; Case != 4; ++Case)
    {
        DWORD Flags = Case == 0 ? CDS_UPDATEREGISTRY : CDS_FULLSCREEN;
        Registry = Desktop;
        GpuOutput = Case != 3;
        gpmdev = Case == 2 ? &Dual : &Single;
        Request.dmPelsWidth = Case == 1 ? 3840 : 800;
        Request.dmPelsHeight = Case == 1 ? 2160 : 600;
        Reset(&Desktop, 0, &Other, 0, 0);
        CHECK(UserChangeDisplaySettings(NULL, &Request, Flags, NULL) == DISP_CHANGE_SUCCESSFUL);
        CHECK(Switches == 1 && !LastStretched && !UserGetStretchedOutput(&Cx, &Cy));
    }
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
    src.write_text(fixture.replace("PROBE", probe) + functions + driver)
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
