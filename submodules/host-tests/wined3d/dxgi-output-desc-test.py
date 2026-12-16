#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     GetDesc lists the display devices only for an output that has no monitor of its own name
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
source = (pathlib.Path(args.root) / 'dll/directx/wine/dxgi/output.c').read_text()
match = re.search(r'^static DXGI_MODE_ROTATION dxgi_rotation_from_devmode\(.*?^static HRESULT dxgi_query_output_desc\(.*?^\}\n',
                  source, re.M | re.S)
if not match:
    raise RuntimeError('dxgi_query_output_desc not found')

fixture = r'''
#include <stdio.h>
#include <string.h>
typedef int BOOL, LONG, HRESULT, HDC, DXGI_MODE_ROTATION;
typedef unsigned int DWORD, UINT;
typedef unsigned short WCHAR;
typedef const WCHAR *LPCWSTR;
typedef void *HMONITOR;
typedef __INTPTR_TYPE__ LPARAM;
typedef struct { LONG left, top, right, bottom; } RECT, *LPRECT;
typedef struct { DWORD cbSize; RECT rcMonitor; } MONITORINFO;
typedef struct { DWORD cbSize; RECT rcMonitor; WCHAR szDevice[32]; } MONITORINFOEXW;
typedef struct { DWORD cb; WCHAR DeviceName[32]; DWORD StateFlags; } DISPLAY_DEVICEW;
typedef struct { DWORD dmSize, dmFields; struct { LONG x, y; } dmPosition; DWORD dmPelsWidth, dmPelsHeight, dmDisplayOrientation; } DEVMODEW;
typedef struct { WCHAR DeviceName[32]; RECT DesktopCoordinates; BOOL AttachedToDesktop; DXGI_MODE_ROTATION Rotation; HMONITOR Monitor; } DXGI_OUTPUT_DESC;
struct dxgi_output { WCHAR device_name[32]; DXGI_OUTPUT_DESC attached_desc; };
typedef BOOL (*MONITORENUMPROC)(HMONITOR, HDC, LPRECT, LPARAM);
enum { DXGI_MODE_ROTATION_IDENTITY = 1, DXGI_MODE_ROTATION_ROTATE90, DXGI_MODE_ROTATION_ROTATE180, DXGI_MODE_ROTATION_ROTATE270 };
enum { DMDO_DEFAULT, DMDO_90, DMDO_180, DMDO_270 };
#define CALLBACK
#define TRUE 1
#define FALSE 0
#define S_OK 0
#define DXGI_ERROR_NOT_CURRENTLY_AVAILABLE ((HRESULT)0x887A0022)
#define DM_DISPLAYORIENTATION 0x80
#define DISPLAY_DEVICE_ATTACHED_TO_DESKTOP 1
#define ENUM_CURRENT_SETTINGS ((DWORD)-1)
#define MONITOR_DEFAULTTOPRIMARY 1
#define ARRAY_SIZE(Array) (sizeof(Array) / sizeof((Array)[0]))

typedef struct { const WCHAR *Name; DWORD Flags; BOOL HasMode; LONG X, Y; DWORD Width, Height, Orientation; } DISPLAY;
typedef struct { const WCHAR *Name; RECT Rect; } SCREEN;
static const DISPLAY *Displays;
static const SCREEN *Screens;
static UINT DisplayCount, ScreenCount, Enumerations, Checks, Failures;
#define CHECK(Condition, Text) do { ++Checks; if (!(Condition)) { ++Failures; printf("FAILED: %s: %s\n", Name, Text); } } while (0)

static int wcsicmp(const WCHAR *Left, const WCHAR *Right)
{
    for (;; ++Left, ++Right)
    {
        WCHAR l = *Left >= 'A' && *Left <= 'Z' ? *Left + 32 : *Left, r = *Right >= 'A' && *Right <= 'Z' ? *Right + 32 : *Right;
        if (l != r || !l) return l - r;
    }
}

static void lstrcpynW(WCHAR *Target, const WCHAR *Source, size_t Count)
{
    while (--Count && *Source) *Target++ = *Source++;
    *Target = 0;
}

static BOOL EnumDisplayDevicesW(LPCWSTR Device, DWORD Index, DISPLAY_DEVICEW *Data, DWORD Flags)
{
    (void)Device; (void)Flags;
    ++Enumerations;
    if (Index >= DisplayCount || Data->cb != sizeof(*Data)) return FALSE;
    lstrcpynW(Data->DeviceName, Displays[Index].Name, 32);
    Data->StateFlags = Displays[Index].Flags;
    return TRUE;
}

static BOOL EnumDisplaySettingsExW(LPCWSTR Device, DWORD Mode, DEVMODEW *Data, DWORD Flags)
{
    (void)Flags;
    for (UINT i = 0; i < DisplayCount; ++i)
    {
        const DISPLAY *Display = &Displays[i];
        if (wcsicmp(Display->Name, Device)) continue;
        if (Mode != ENUM_CURRENT_SETTINGS || !Display->HasMode || Data->dmSize != sizeof(*Data)) return FALSE;
        Data->dmFields = DM_DISPLAYORIENTATION;
        Data->dmPosition.x = Display->X; Data->dmPosition.y = Display->Y;
        Data->dmPelsWidth = Display->Width; Data->dmPelsHeight = Display->Height;
        Data->dmDisplayOrientation = Display->Orientation;
        return TRUE;
    }
    return FALSE;
}

static BOOL GetMonitorInfoW(HMONITOR Monitor, MONITORINFO *Info)
{
    const SCREEN *Screen = Monitor;
    MONITORINFOEXW *Extended = (MONITORINFOEXW *)Info;
    if (Info->cbSize != sizeof(*Extended)) return FALSE;
    Extended->rcMonitor = Screen->Rect;
    lstrcpynW(Extended->szDevice, Screen->Name, 32);
    return TRUE;
}

static BOOL EnumDisplayMonitors(void *Dc, const RECT *Clip, MONITORENUMPROC Proc, LPARAM Context)
{
    (void)Dc; (void)Clip;
    for (UINT i = 0; i < ScreenCount; ++i)
    {
        RECT Rect = Screens[i].Rect;
        if (!Proc((HMONITOR)&Screens[i], 0, &Rect, Context)) return FALSE;
    }
    return TRUE;
}

static HMONITOR MonitorFromRect(const RECT *Rect, DWORD Flags)
{
    (void)Flags;
    for (UINT i = 0; i < ScreenCount; ++i)
        if (!memcmp(Rect, &Screens[i].Rect, sizeof(*Rect))) return (HMONITOR)&Screens[i];
    return (HMONITOR)&Screens[0];
}
'''

cases = r'''
static const DISPLAY AllDisplays[] =
{
    { u"\\\\.\\DISPLAY1", DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, TRUE, 0, 0, 1920, 1080, DMDO_DEFAULT },
    { u"\\\\.\\DISPLAY2", DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, TRUE, 1920, -100, 1080, 1920, DMDO_90 },
    { u"\\\\.\\DISPLAY3", DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, TRUE, 1920, -100, 1080, 1920, DMDO_90 },
    { u"\\\\.\\DISPLAY4", 0, FALSE, 0, 0, 0, 0, DMDO_DEFAULT },
    { u"\\\\.\\DISPLAY5", DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, FALSE, 0, 0, 0, 0, DMDO_DEFAULT },
    { u"\\\\.\\DISPLAY6", DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, FALSE, 0, 0, 0, 0, DMDO_DEFAULT },
};
static const SCREEN AllScreens[] =
{
    { u"\\\\.\\DISPLAY1", { 0, 0, 1920, 1080 } },
    { u"\\\\.\\DISPLAY2", { 1920, -100, 3000, 1820 } },
    { u"\\\\.\\DISPLAY5", { 3000, 0, 3800, 600 } },
};

static HRESULT Query(const WCHAR *Device, const DXGI_OUTPUT_DESC *Attached, DXGI_OUTPUT_DESC *Desc)
{
    struct dxgi_output Output;

    memset(&Output, 0, sizeof(Output));
    lstrcpynW(Output.device_name, Device, 32);
    if (Attached) Output.attached_desc = *Attached;
    memset(Desc, 0xCC, sizeof(*Desc));
    Enumerations = 0;
    return dxgi_query_output_desc(&Output, Desc);
}

static void OnDesktop(const char *Name, const WCHAR *Device, UINT Display, UINT Screen, BOOL Enumerates)
{
    DXGI_OUTPUT_DESC Desc;

    CHECK(Query(Device, NULL, &Desc) == S_OK, "the description succeeds");
    CHECK(Enumerates ? Enumerations == Display + 1 : Enumerations == 0, "the number of display device calls");
    CHECK(Desc.AttachedToDesktop == TRUE, "the output is on the desktop");
    CHECK(!wcsicmp(Desc.DeviceName, AllDisplays[Display].Name), "the device name");
    CHECK(!memcmp(&Desc.DesktopCoordinates, &AllScreens[Screen].Rect, sizeof(RECT)), "the place on the desktop");
    CHECK(Desc.Rotation == (AllDisplays[Display].Orientation == DMDO_90 ? DXGI_MODE_ROTATION_ROTATE90 : DXGI_MODE_ROTATION_IDENTITY),
          "the rotation");
    CHECK(Desc.Monitor == (HMONITOR)&AllScreens[Screen], "the monitor");
}

static void OffDesktop(const char *Name, const WCHAR *Device, UINT Calls)
{
    DXGI_OUTPUT_DESC Attached, Desc;

    memset(&Attached, 0, sizeof(Attached));
    lstrcpynW(Attached.DeviceName, Device, 32);
    Attached.DesktopCoordinates.right = 640;
    Attached.DesktopCoordinates.bottom = 480;
    Attached.AttachedToDesktop = TRUE;
    Attached.Rotation = DXGI_MODE_ROTATION_ROTATE180;
    CHECK(Query(Device, &Attached, &Desc) == S_OK, "the description succeeds");
    CHECK(Enumerations == Calls, "the display devices are listed");
    CHECK(!Desc.AttachedToDesktop, "the output is off the desktop");
    Attached.AttachedToDesktop = FALSE;
    CHECK(!memcmp(&Desc, &Attached, sizeof(Desc)), "the last description on the desktop is returned");
}

int main(void)
{
    const char *Name = "no current mode";
    DXGI_OUTPUT_DESC Desc;

    Displays = AllDisplays; DisplayCount = ARRAY_SIZE(AllDisplays);
    Screens = AllScreens; ScreenCount = ARRAY_SIZE(AllScreens);
    OnDesktop("main display", u"\\\\.\\DISPLAY1", 0, 0, FALSE);
    OnDesktop("second display", u"\\\\.\\DISPLAY2", 1, 1, FALSE);
    OnDesktop("name in lower case", u"\\\\.\\display2", 1, 1, FALSE);
    OnDesktop("duplicated display", u"\\\\.\\DISPLAY3", 2, 1, TRUE);
    OffDesktop("detached display", u"\\\\.\\DISPLAY4", 4);
    OffDesktop("display that is gone", u"\\\\.\\DISPLAY9", ARRAY_SIZE(AllDisplays) + 1);
    CHECK(Query(u"\\\\.\\DISPLAY5", NULL, &Desc) == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE, "with a monitor the description is refused");
    CHECK(Enumerations == 0, "with a monitor no display device is listed");
    CHECK(Query(u"\\\\.\\DISPLAY6", NULL, &Desc) == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE, "without a monitor the description is refused");
    CHECK(Enumerations == 6, "without a monitor the display devices are listed");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
'''


def sanitizers(work):
    flags = ['-fsanitize=address,undefined', '-fno-sanitize-recover=all']
    probe = pathlib.Path(work) / 'probe.c'
    probe.write_text('int main(void) { return 0; }\n')
    built = subprocess.run([args.cc, *flags, str(probe), '-o', str(probe.with_suffix(''))], capture_output=True)
    return flags if built.returncode == 0 else []


with tempfile.TemporaryDirectory(prefix='dxgi-output-desc-') as temporary:
    path = pathlib.Path(temporary)
    (path / 'test.c').write_text(fixture + match.group(0) + cases)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-g', *sanitizers(temporary),
                    str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    sys.exit(subprocess.run([str(path / 'test')]).returncode)
