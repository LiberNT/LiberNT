/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a compositor output finds its own display when two displays duplicate each other
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <apitest.h>
#include <windows.h>
#include <d3dkmthk.h>
#include <dwmoutput.h>

typedef struct _DISPLAY_SPOT
{
    WCHAR Name[CCHDEVICENAME];
    RECT Rect;
} DISPLAY_SPOT;

static ULONG
DesktopDisplays(DISPLAY_SPOT *Spots, ULONG Capacity)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    ULONG Count = 0;
    DWORD Index;

    for (Index = 0; Count < Capacity; Index++)
    {
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ||
            (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER))
            continue;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsExW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Mode, 0))
            continue;
        lstrcpynW(Spots[Count].Name, Device.DeviceName, ARRAYSIZE(Spots[Count].Name));
        SetRect(&Spots[Count].Rect, Mode.dmPosition.x, Mode.dmPosition.y, Mode.dmPosition.x + (LONG)Mode.dmPelsWidth,
                Mode.dmPosition.y + (LONG)Mode.dmPelsHeight);
        Count++;
    }
    return Count;
}

static BOOL
DisplaySource(PCWSTR Name, LUID *AdapterLuid, D3DDDI_VIDEO_PRESENT_SOURCE_ID *VidPnSourceId)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_CLOSEADAPTER Close;

    ZeroMemory(&Open, sizeof(Open));
    lstrcpynW(Open.DeviceName, Name, ARRAYSIZE(Open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0)
        return FALSE;
    ZeroMemory(&Close, sizeof(Close));
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    *AdapterLuid = Open.AdapterLuid;
    *VidPnSourceId = Open.VidPnSourceId;
    return TRUE;
}

static void
TestOutputOnDisplay(const DISPLAY_SPOT *Spot)
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID ExpectedSource = 0, Source = 0;
    LUID Expected = { 0, 0 }, Luid = { 0, 0 };
    HWND Window;

    ok(DisplaySource(Spot->Name, &Expected, &ExpectedSource), "%ls has no adapter\n", Spot->Name);
    Window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", Spot->Name, WS_POPUP, Spot->Rect.left,
                             Spot->Rect.top, Spot->Rect.right - Spot->Rect.left, Spot->Rect.bottom - Spot->Rect.top,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowEx failed with %lu\n", GetLastError());
    if (Window == NULL)
        return;
    ok(DwmGpuOutputDisplay(Window, &Luid, &Source), "the output window for %ls finds no display\n", Spot->Name);
    ok(Luid.LowPart == Expected.LowPart && Luid.HighPart == Expected.HighPart && Source == ExpectedSource,
       "the output window for %ls at %s scans out adapter %lx source %u, %ls is adapter %lx source %u\n", Spot->Name,
       wine_dbgstr_rect(&Spot->Rect), Luid.LowPart, Source, Spot->Name, Expected.LowPart, ExpectedSource);
    DestroyWindow(Window);
}

START_TEST(gpu_output)
{
    DISPLAY_SPOT Spots[8];
    ULONG Count, First, Second;

    Count = DesktopDisplays(Spots, ARRAYSIZE(Spots));
    for (First = 0; First < Count; First++)
    {
        for (Second = First + 1; Second < Count; Second++)
        {
            if (!EqualRect(&Spots[First].Rect, &Spots[Second].Rect))
                continue;
            TestOutputOnDisplay(&Spots[First]);
            TestOutputOnDisplay(&Spots[Second]);
            return;
        }
    }
    skip("no two of the %lu displays duplicate each other, choose Duplicate first\n", Count);
}
