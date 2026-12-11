/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Multiple displays choice and Make this my main display of the Settings Display page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#include <windows.h>

#define MAX_DISPLAYS 16

typedef struct _DISPLAY
{
    WCHAR Name[32];
    DWORD State;
    DEVMODEW Mode;
} DISPLAY;

static ULONG
ConnectedDisplays(DISPLAY *Displays)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    ULONG Count = 0;
    DWORD Index;

    for (Index = 0; Count < MAX_DISPLAYS; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if ((Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER) || !EnumDisplaySettingsExW(Device.DeviceName, 0, &Mode, 0))
            continue;
        lstrcpynW(Displays[Count].Name, Device.DeviceName, ARRAYSIZE(Displays[Count].Name));
        Displays[Count].State = Device.StateFlags;
        ZeroMemory(&Displays[Count].Mode, sizeof(Displays[Count].Mode));
        Displays[Count].Mode.dmSize = sizeof(Displays[Count].Mode);
        if (Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
            EnumDisplaySettingsExW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Displays[Count].Mode, 0);
        Count++;
    }
    return Count;
}

static DWORD
Arrange(LPCWSTR Arguments)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest display-layout %s", Path, Arguments);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hProcess);
    CloseHandle(Info.hThread);
    return Code;
}

static void
TestDuplicate(ULONG Count)
{
    DISPLAY Displays[MAX_DISPLAYS];
    ULONG Index;

    ok(Arrange(L"duplicate") == ERROR_SUCCESS, "duplicating the displays failed\n");
    ok(ConnectedDisplays(Displays) == Count, "the connected displays changed\n");
    for (Index = 0; Index < Count; Index++)
    {
        ok(Displays[Index].State & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, "%ls is not on the desktop\n", Displays[Index].Name);
        ok(Displays[Index].Mode.dmPosition.x == 0 && Displays[Index].Mode.dmPosition.y == 0 &&
           Displays[Index].Mode.dmPelsWidth == Displays[0].Mode.dmPelsWidth &&
           Displays[Index].Mode.dmPelsHeight == Displays[0].Mode.dmPelsHeight,
           "%ls shows %lux%lu at (%ld,%ld), %ls %lux%lu at the origin\n", Displays[Index].Name,
           Displays[Index].Mode.dmPelsWidth, Displays[Index].Mode.dmPelsHeight, Displays[Index].Mode.dmPosition.x,
           Displays[Index].Mode.dmPosition.y, Displays[0].Name, Displays[0].Mode.dmPelsWidth, Displays[0].Mode.dmPelsHeight);
    }
    ok(GetSystemMetrics(SM_CXVIRTUALSCREEN) == (int)Displays[0].Mode.dmPelsWidth &&
       GetSystemMetrics(SM_CYVIRTUALSCREEN) == (int)Displays[0].Mode.dmPelsHeight,
       "the duplicated desktop is %dx%d\n", GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
}

static void
TestDuplicateFrom(ULONG Count, ULONG Source)
{
    DISPLAY Before[MAX_DISPLAYS], Displays[MAX_DISPLAYS];
    WCHAR Arguments[32];
    ULONG Index;

    ok(ConnectedDisplays(Before) == Count, "the connected displays changed\n");
    wsprintfW(Arguments, L"duplicate %lu", Source + 1);
    ok(Arrange(Arguments) == ERROR_SUCCESS, "duplicating display %lu failed\n", Source + 1);
    ok(ConnectedDisplays(Displays) == Count, "the connected displays changed\n");
    ok(Displays[Source].State & DISPLAY_DEVICE_PRIMARY_DEVICE, "the duplicated display %ls is not the main one\n",
       Displays[Source].Name);
    for (Index = 0; Index < Count; Index++)
    {
        ok(Displays[Index].Mode.dmPosition.x == 0 && Displays[Index].Mode.dmPosition.y == 0 &&
           Displays[Index].Mode.dmPelsWidth == Displays[Source].Mode.dmPelsWidth &&
           Displays[Index].Mode.dmPelsHeight == Displays[Source].Mode.dmPelsHeight,
           "%ls shows %lux%lu at (%ld,%ld), not the picture of %ls\n", Displays[Index].Name,
           Displays[Index].Mode.dmPelsWidth, Displays[Index].Mode.dmPelsHeight, Displays[Index].Mode.dmPosition.x,
           Displays[Index].Mode.dmPosition.y, Displays[Source].Name);
    }
    if (Before[Source].State & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
        ok(Displays[Source].Mode.dmPelsWidth == Before[Source].Mode.dmPelsWidth &&
           Displays[Source].Mode.dmPelsHeight == Before[Source].Mode.dmPelsHeight,
           "the duplicated display %ls changed from %lux%lu to %lux%lu\n", Displays[Source].Name,
           Before[Source].Mode.dmPelsWidth, Before[Source].Mode.dmPelsHeight, Displays[Source].Mode.dmPelsWidth,
           Displays[Source].Mode.dmPelsHeight);
}

static void
TestExtend(ULONG Count)
{
    DISPLAY Displays[MAX_DISPLAYS];
    RECT Rects[MAX_DISPLAYS], Overlap;
    ULONG Index, Other;

    ok(Arrange(L"extend") == ERROR_SUCCESS, "extending the displays failed\n");
    ok(ConnectedDisplays(Displays) == Count, "the connected displays changed\n");
    ok(GetSystemMetrics(SM_CMONITORS) == (int)Count, "%d monitors after extending %lu displays\n",
       GetSystemMetrics(SM_CMONITORS), Count);
    for (Index = 0; Index < Count; Index++)
    {
        ok(Displays[Index].State & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP, "%ls is not on the desktop\n", Displays[Index].Name);
        SetRect(&Rects[Index], Displays[Index].Mode.dmPosition.x, Displays[Index].Mode.dmPosition.y,
                Displays[Index].Mode.dmPosition.x + Displays[Index].Mode.dmPelsWidth,
                Displays[Index].Mode.dmPosition.y + Displays[Index].Mode.dmPelsHeight);
        if (Displays[Index].State & DISPLAY_DEVICE_PRIMARY_DEVICE)
            ok(Rects[Index].left == 0 && Rects[Index].top == 0, "the main display %ls is at %s\n", Displays[Index].Name,
               wine_dbgstr_rect(&Rects[Index]));
        for (Other = 0; Other < Index; Other++)
            ok(!IntersectRect(&Overlap, &Rects[Index], &Rects[Other]), "%ls at %s overlaps %ls\n", Displays[Index].Name,
               wine_dbgstr_rect(&Rects[Index]), Displays[Other].Name);
    }
}

static void
TestMakeMain(ULONG Count, ULONG Main)
{
    DISPLAY Displays[MAX_DISPLAYS];
    WCHAR Arguments[32];

    wsprintfW(Arguments, L"main %lu", Main + 1);
    ok(Arrange(Arguments) == ERROR_SUCCESS, "making display %lu the main one failed\n", Main + 1);
    ok(ConnectedDisplays(Displays) == Count, "the connected displays changed\n");
    ok(Displays[Main].State & DISPLAY_DEVICE_PRIMARY_DEVICE, "%ls is not the main display\n", Displays[Main].Name);
    ok(Displays[Main].Mode.dmPosition.x == 0 && Displays[Main].Mode.dmPosition.y == 0,
       "the main display %ls is at (%ld,%ld)\n", Displays[Main].Name, Displays[Main].Mode.dmPosition.x,
       Displays[Main].Mode.dmPosition.y);
    ok(GetSystemMetrics(SM_CMONITORS) == (int)Count, "%d monitors after changing the main display\n",
       GetSystemMetrics(SM_CMONITORS));
}

static void
TestShowOnly(ULONG Count, ULONG Only)
{
    DISPLAY Displays[MAX_DISPLAYS];
    WCHAR Arguments[32];
    ULONG Index;

    wsprintfW(Arguments, L"only %lu", Only + 1);
    ok(Arrange(Arguments) == ERROR_SUCCESS, "showing only on display %lu failed\n", Only + 1);
    ok(ConnectedDisplays(Displays) == Count, "the connected displays changed\n");
    ok(GetSystemMetrics(SM_CMONITORS) == 1, "%d monitors after showing only on one display\n",
       GetSystemMetrics(SM_CMONITORS));
    for (Index = 0; Index < Count; Index++)
    {
        if (Index == Only)
            ok((Displays[Index].State & (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE)) ==
               (DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE),
               "%ls is not the only display: state %#lx\n", Displays[Index].Name, Displays[Index].State);
        else
            ok(!(Displays[Index].State & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP), "%ls is still on the desktop\n",
               Displays[Index].Name);
    }
}

START_TEST(DisplayArrangement)
{
    DISPLAY Displays[MAX_DISPLAYS];
    ULONG Count, Index, Main = 0, Attached = 0;

    Count = ConnectedDisplays(Displays);
    if (Count < 2)
    {
        skip("%lu connected display\n", Count);
        return;
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (Displays[Index].State & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
            Attached++;
        if (Displays[Index].State & DISPLAY_DEVICE_PRIMARY_DEVICE)
            Main = Index;
    }

    TestDuplicate(Count);
    TestExtend(Count);
    TestDuplicateFrom(Count, Main == 0 ? 1 : 0);
    TestExtend(Count);
    TestDuplicateFrom(Count, Main);
    TestExtend(Count);
    TestMakeMain(Count, Main == 0 ? 1 : 0);
    TestMakeMain(Count, Main);
    TestShowOnly(Count, Main);
    if (Attached == Count)
        ok(Arrange(L"extend") == ERROR_SUCCESS, "restoring the extended desktop failed\n");
}
