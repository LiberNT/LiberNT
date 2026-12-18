/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Multiple displays choice and Make this my main display of the Settings Display page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#include <windows.h>
#include "systemsettings/arrange.h"

#define MAX_DISPLAYS 16
#define EXTENDED_DISPLAYS_KEY L"Software\\LiberNT\\SystemSettings\\ExtendedDisplays"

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

/* Extend brings back the layout the displays had the last time they were extended, main display included */
static void
TestExtendRestoresLayout(ULONG Count, ULONG Main, ULONG Other)
{
    DISPLAY Extended[MAX_DISPLAYS], Displays[MAX_DISPLAYS];
    WCHAR Arguments[32];
    ULONG Index, Round;

    ok(Arrange(L"extend") == ERROR_SUCCESS, "extending the displays failed\n");
    wsprintfW(Arguments, L"main %lu", Other + 1);
    ok(Arrange(Arguments) == ERROR_SUCCESS, "making display %lu the main one failed\n", Other + 1);
    ok(ConnectedDisplays(Extended) == Count, "the connected displays changed\n");
    ok(Extended[Other].State & DISPLAY_DEVICE_PRIMARY_DEVICE, "%ls is not the main display\n", Extended[Other].Name);
    for (Round = 0; Round < 2; Round++)
    {
        wsprintfW(Arguments, Round == 0 ? L"duplicate %lu" : L"only %lu", Main + 1);
        ok(Arrange(Arguments) == ERROR_SUCCESS, "%ls failed\n", Arguments);
        ok(Arrange(L"extend") == ERROR_SUCCESS, "extending the displays after %ls failed\n", Arguments);
        ok(ConnectedDisplays(Displays) == Count, "the connected displays changed\n");
        for (Index = 0; Index < Count; Index++)
        {
            ok((Displays[Index].State & DISPLAY_DEVICE_PRIMARY_DEVICE) == (Extended[Index].State & DISPLAY_DEVICE_PRIMARY_DEVICE),
               "after %ls and extend, %ls is %sthe main display\n", Arguments, Displays[Index].Name,
               (Displays[Index].State & DISPLAY_DEVICE_PRIMARY_DEVICE) ? "" : "not ");
            ok(Displays[Index].Mode.dmPosition.x == Extended[Index].Mode.dmPosition.x &&
               Displays[Index].Mode.dmPosition.y == Extended[Index].Mode.dmPosition.y &&
               Displays[Index].Mode.dmPelsWidth == Extended[Index].Mode.dmPelsWidth &&
               Displays[Index].Mode.dmPelsHeight == Extended[Index].Mode.dmPelsHeight,
               "after %ls and extend, %ls shows %lux%lu at (%ld,%ld), not %lux%lu at (%ld,%ld)\n", Arguments,
               Displays[Index].Name, Displays[Index].Mode.dmPelsWidth, Displays[Index].Mode.dmPelsHeight,
               Displays[Index].Mode.dmPosition.x, Displays[Index].Mode.dmPosition.y, Extended[Index].Mode.dmPelsWidth,
               Extended[Index].Mode.dmPelsHeight, Extended[Index].Mode.dmPosition.x, Extended[Index].Mode.dmPosition.y);
        }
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

/* The displays on the desktop, numbered as the page numbers them */
static ULONG
DesktopDisplays(RECTL *Rects, ULONG *Numbers, ULONG *Main)
{
    DISPLAY Displays[MAX_DISPLAYS];
    ULONG Count = ConnectedDisplays(Displays), Index, Attached = 0;

    *Main = MAX_DISPLAYS;
    for (Index = 0; Index < Count; Index++)
    {
        if (!(Displays[Index].State & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        if (Displays[Index].State & DISPLAY_DEVICE_PRIMARY_DEVICE)
            *Main = Attached;
        Rects[Attached].left = Displays[Index].Mode.dmPosition.x;
        Rects[Attached].top = Displays[Index].Mode.dmPosition.y;
        Rects[Attached].right = Rects[Attached].left + (LONG)Displays[Index].Mode.dmPelsWidth;
        Rects[Attached].bottom = Rects[Attached].top + (LONG)Displays[Index].Mode.dmPelsHeight;
        Numbers[Attached++] = Index + 1;
    }
    return Attached;
}

/* Disconnect this display takes one display off the desktop, and the others keep their sizes without a gap */
static void
TestDisconnect(ULONG Count, ULONG Leaving)
{
    DISPLAY Displays[MAX_DISPLAYS];
    RECTL Before[MAX_DISPLAYS], Expected[MAX_DISPLAYS], After[MAX_DISPLAYS];
    ULONG Numbers[MAX_DISPLAYS], OldMain, Main, NewMain, Left, Attached, Index, Moved = MAX_DISPLAYS;
    ARRANGE_FIT Fit;
    WCHAR Arguments[32];

    ok(Arrange(L"extend") == ERROR_SUCCESS, "extending the displays failed\n");
    Attached = Left = DesktopDisplays(Expected, Numbers, &Main);
    ok(Attached == Count, "%lu of %lu displays are on the desktop\n", Attached, Count);
    for (Index = 0; Index < Attached; Index++)
    {
        if (Numbers[Index] == Leaving + 1)
            Moved = Index;
    }
    ok(Moved < Attached && Main < Attached, "display %lu or the main display is not on the desktop\n", Leaving + 1);
    if (Moved >= Attached || Main >= Attached)
        return;
    OldMain = Main;
    memcpy(Before, Expected, sizeof(Before));
    ArrangeFit(Expected, Attached, ARRANGE_PICTURE_WIDTH, ARRANGE_PICTURE_HEIGHT, ARRANGE_PICTURE_MARGIN, &Fit);
    ok(ArrangeRemove(Expected, &Left, Moved, &Main, ArrangeToDesktop(&Fit, ARRANGE_SNAP)),
       "there is no layout without display %lu\n", Leaving + 1);

    wsprintfW(Arguments, L"disconnect %lu", Leaving + 1);
    ok(Arrange(Arguments) == ERROR_SUCCESS, "disconnecting display %lu failed\n", Leaving + 1);
    ok(ConnectedDisplays(Displays) == Count, "the connected displays changed\n");
    ok(!(Displays[Leaving].State & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP), "%ls is still on the desktop\n", Displays[Leaving].Name);
    Attached = DesktopDisplays(After, Numbers, &NewMain);
    ok(Attached == Left, "%lu displays are on the desktop, expected %lu\n", Attached, Left);
    ok(GetSystemMetrics(SM_CMONITORS) == (int)Left, "%d monitors after disconnecting a display\n", GetSystemMetrics(SM_CMONITORS));
    if (Attached != Left)
        return;
    ok(NewMain == Main, "display %lu is the main one, expected %lu\n", Numbers[min(NewMain, Left - 1)], Numbers[Main]);
    for (Index = 0; Index < Left; Index++)
    {
        ok(MultiLayoutSame(&After[Index], &Expected[Index]),
           "display %lu is at (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", Numbers[Index], After[Index].left,
           After[Index].top, After[Index].right, After[Index].bottom, Expected[Index].left, Expected[Index].top,
           Expected[Index].right, Expected[Index].bottom);
    }
    ok(Arrange(Arguments) == ERROR_INVALID_PARAMETER, "display %lu was disconnected twice\n", Leaving + 1);
    if (Left == 1)
    {
        wsprintfW(Arguments, L"disconnect %lu", Numbers[0]);
        ok(Arrange(Arguments) == ERROR_INVALID_PARAMETER, "the only display was disconnected\n");
        ok(GetSystemMetrics(SM_CMONITORS) == 1, "%d monitors with one display left\n", GetSystemMetrics(SM_CMONITORS));
    }

    ok(Arrange(L"extend") == ERROR_SUCCESS, "extending the displays after a disconnect failed\n");
    Attached = DesktopDisplays(After, Numbers, &NewMain);
    ok(Attached == Count, "%lu of %lu displays came back\n", Attached, Count);
    ok(NewMain == OldMain, "display %lu is the main one after extending, expected %lu\n", NewMain + 1, OldMain + 1);
    for (Index = 0; Index < Attached && Attached == Count; Index++)
    {
        ok(MultiLayoutSame(&After[Index], &Before[Index]),
           "display %lu came back at (%ld,%ld)-(%ld,%ld), was at (%ld,%ld)-(%ld,%ld)\n", Index + 1, After[Index].left,
           After[Index].top, After[Index].right, After[Index].bottom, Before[Index].left, Before[Index].top,
           Before[Index].right, Before[Index].bottom);
    }
}

/* The page drops display Number with its top left corner at (X, Y) where the picture would put it */
static BOOL
Place(PCSTR Name, ULONG Number, LONG X, LONG Y, RECTL *After)
{
    RECTL Before[MAX_DISPLAYS], Expected[MAX_DISPLAYS];
    ULONG Numbers[MAX_DISPLAYS], Main, NewMain, Count, Index, Moved = MAX_DISPLAYS;
    ARRANGE_FIT Fit;
    WCHAR Arguments[64];
    DWORD Result;

    Count = DesktopDisplays(Before, Numbers, &Main);
    for (Index = 0; Index < Count; Index++)
    {
        if (Numbers[Index] == Number)
            Moved = Index;
        Expected[Index] = Before[Index];
    }
    ok(Moved < Count && Main < Count, "%s: display %lu or the main display is not on the desktop\n", Name, Number);
    if (Moved >= Count || Main >= Count)
        return FALSE;
    ArrangeFit(Expected, Count, ARRANGE_PICTURE_WIDTH, ARRANGE_PICTURE_HEIGHT, ARRANGE_PICTURE_MARGIN, &Fit);
    ok(ArrangePlace(Expected, Count, Moved, Main, X, Y, ArrangeToDesktop(&Fit, ARRANGE_SNAP)),
       "%s: the picture has no place for display %lu at (%ld,%ld)\n", Name, Number, X, Y);
    wsprintfW(Arguments, L"place %lu %ld %ld", Number, X, Y);
    Result = Arrange(Arguments);
    ok(Result == ERROR_SUCCESS, "%s: placing display %lu at (%ld,%ld) returned %lu\n", Name, Number, X, Y, Result);
    ok(DesktopDisplays(After, Numbers, &NewMain) == Count, "%s: the displays on the desktop changed\n", Name);
    ok(NewMain == Main, "%s: the main display changed from %lu to %lu\n", Name, Main, NewMain);
    for (Index = 0; Index < Count; Index++)
    {
        ok(MultiLayoutSame(&After[Index], &Expected[Index]),
           "%s: display %lu is at (%ld,%ld)-(%ld,%ld), the picture put it at (%ld,%ld)-(%ld,%ld)\n", Name,
           Numbers[Index], After[Index].left, After[Index].top, After[Index].right, After[Index].bottom,
           Expected[Index].left, Expected[Index].top, Expected[Index].right, Expected[Index].bottom);
    }
    return Result == ERROR_SUCCESS;
}

/* Dropping a display in the picture puts it beside the main display, lined up with an edge it was dropped near */
static void
TestPlace(void)
{
    RECTL Original[MAX_DISPLAYS], Rects[MAX_DISPLAYS];
    ULONG Numbers[MAX_DISPLAYS], Main, Other, Count;
    LONG MainWidth, MainHeight, OtherWidth, OtherHeight, Offset;
    WCHAR Arguments[64];

    ok(Arrange(L"extend") == ERROR_SUCCESS, "extending the displays failed\n");
    Count = DesktopDisplays(Original, Numbers, &Main);
    if (Count != 2 || Main >= Count)
    {
        skip("%lu displays on the desktop, the place checks arrange two\n", Count);
        return;
    }
    Other = Main == 0 ? 1 : 0;
    MainWidth = Original[Main].right - Original[Main].left;
    MainHeight = Original[Main].bottom - Original[Main].top;
    OtherWidth = Original[Other].right - Original[Other].left;
    OtherHeight = Original[Other].bottom - Original[Other].top;
    Offset = min(MainWidth, OtherWidth) / 3;

    if (Place("above", Numbers[Other], Offset, -OtherHeight, Rects))
        ok(Rects[Other].bottom == 0 && Rects[Other].left == Offset, "above: display %lu is at (%ld,%ld)\n",
           Numbers[Other], Rects[Other].left, Rects[Other].top);
    if (Place("left, bottoms lined up", Numbers[Other], -OtherWidth, MainHeight - OtherHeight + 5, Rects))
        ok(Rects[Other].right == 0 && Rects[Other].bottom == MainHeight, "left: display %lu is at (%ld,%ld)\n",
           Numbers[Other], Rects[Other].left, Rects[Other].top);
    if (Place("below, right edges lined up", Numbers[Other], MainWidth - OtherWidth - 5, MainHeight, Rects))
        ok(Rects[Other].top == MainHeight && Rects[Other].right == MainWidth, "below: display %lu is at (%ld,%ld)\n",
           Numbers[Other], Rects[Other].left, Rects[Other].top);
    if (Place("main display right of the other", Numbers[Main], Rects[Other].right, Rects[Other].top, Rects))
        ok(Rects[Main].left == 0 && Rects[Main].top == 0 && Rects[Other].right == 0 && Rects[Other].top == 0,
           "main moved: the main display is at (%ld,%ld), display %lu at (%ld,%ld)\n", Rects[Main].left,
           Rects[Main].top, Numbers[Other], Rects[Other].left, Rects[Other].top);
    wsprintfW(Arguments, L"place %lu 0 0", Numbers[Other] + MAX_DISPLAYS);
    ok(Arrange(Arguments) == ERROR_INVALID_PARAMETER, "a place for display %lu was accepted\n", Numbers[Other] + MAX_DISPLAYS);
    ok(Arrange(L"place 0 0 0") == ERROR_INVALID_PARAMETER, "a place for display 0 was accepted\n");

    if (Place("back where it was", Numbers[Other], Original[Other].left, Original[Other].top, Rects))
        ok(MultiLayoutSame(&Rects[Other], &Original[Other]) && MultiLayoutSame(&Rects[Main], &Original[Main]),
           "display %lu is at (%ld,%ld), not back at (%ld,%ld)\n", Numbers[Other], Rects[Other].left,
           Rects[Other].top, Original[Other].left, Original[Other].top);
}

static BOOL CALLBACK
FindMonitorProc(HMONITOR Monitor, HDC hdc, LPRECT Rect, LPARAM Param)
{
    MONITORINFOEXW Info;
    void **Search = (void **)Param;

    Info.cbSize = sizeof(Info);
    if (GetMonitorInfoW(Monitor, (MONITORINFO *)&Info) && !lstrcmpiW(Info.szDevice, (LPCWSTR)Search[0]))
    {
        Search[1] = Monitor;
        return FALSE;
    }
    return TRUE;
}

static UINT
DisplayDpi(LPCWSTR Name)
{
    void *Search[2] = { (void *)Name, NULL };
    DPI_AWARENESS_CONTEXT Old;
    UINT DpiX = 0, DpiY = 0;

    EnumDisplayMonitors(NULL, NULL, FindMonitorProc, (LPARAM)Search);
    if (Search[1] == NULL)
        return 0;
    Old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GetDpiForMonitorInternal((HMONITOR)Search[1], 0, &DpiX, &DpiY);
    SetThreadDpiAwarenessContext(Old);
    return DpiX;
}

static void
TestScale(ULONG Count, ULONG Index)
{
    DISPLAY Displays[MAX_DISPLAYS];
    WCHAR Arguments[32];
    UINT Saved, Other, Chosen;
    ULONG OtherIndex = Index == 0 ? 1 : 0;

    ok(ConnectedDisplays(Displays) == Count, "the displays changed\n");
    Saved = DisplayDpi(Displays[Index].Name);
    Other = DisplayDpi(Displays[OtherIndex].Name);
    ok(Saved != 0 && Other != 0, "display %lu or %lu has no monitor\n", Index + 1, OtherIndex + 1);
    if (Saved == 0 || Other == 0)
        return;
    Chosen = Saved == 144 ? 120 : 144;
    wsprintfW(Arguments, L"scale %lu %u", Index + 1, MulDiv(Chosen, 100, 96));
    ok(Arrange(Arguments) == ERROR_SUCCESS, "choosing %u%% for display %lu failed\n", MulDiv(Chosen, 100, 96), Index + 1);
    ok(DisplayDpi(Displays[Index].Name) == Chosen, "display %lu has %u DPI, chose %u\n",
       Index + 1, DisplayDpi(Displays[Index].Name), Chosen);
    ok(DisplayDpi(Displays[OtherIndex].Name) == Other, "display %lu changed to %u DPI with display %lu\n",
       OtherIndex + 1, DisplayDpi(Displays[OtherIndex].Name), Index + 1);
    ok(Arrange(L"scale 1 90") == ERROR_INVALID_PARAMETER, "a 90%% scale was accepted\n");
    wsprintfW(Arguments, L"scale %lu 100", Count + 1);
    ok(Arrange(Arguments) == ERROR_INVALID_PARAMETER, "a scale for display %lu was accepted\n", Count + 1);
    wsprintfW(Arguments, L"scale %lu %u", Index + 1, MulDiv(Saved, 100, 96));
    ok(Arrange(Arguments) == ERROR_SUCCESS, "restoring %u%% for display %lu failed\n", MulDiv(Saved, 100, 96), Index + 1);
    ok(DisplayDpi(Displays[Index].Name) == Saved, "display %lu kept %u DPI after restoring %u\n",
       Index + 1, DisplayDpi(Displays[Index].Name), Saved);
}

START_TEST(DisplayArrangement)
{
    DISPLAY Displays[MAX_DISPLAYS];
    ULONG Count, Index, Main = 0, Attached = 0;
    HKEY Key;
    BOOL Remembered;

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

    Remembered = RegOpenKeyExW(HKEY_CURRENT_USER, EXTENDED_DISPLAYS_KEY, 0, KEY_READ, &Key) == ERROR_SUCCESS;
    if (Remembered)
        RegCloseKey(Key);

    TestDuplicate(Count);
    TestExtend(Count);
    TestDuplicateFrom(Count, Main == 0 ? 1 : 0);
    TestExtend(Count);
    TestDuplicateFrom(Count, Main);
    TestExtend(Count);
    TestExtendRestoresLayout(Count, Main, Main == 0 ? 1 : 0);
    TestMakeMain(Count, Main == 0 ? 1 : 0);
    TestMakeMain(Count, Main);
    TestScale(Count, Main == 0 ? 1 : 0);
    TestScale(Count, Main);
    TestPlace();
    for (Index = 0; Index < Count; Index++)
        TestDisconnect(Count, Index);
    TestExtend(Count);
    TestMakeMain(Count, Main);
    TestShowOnly(Count, Main);
    if (Attached == Count)
        ok(Arrange(L"extend") == ERROR_SUCCESS, "restoring the extended desktop failed\n");
    if (!Remembered)
        RegDeleteKeyW(HKEY_CURRENT_USER, EXTENDED_DISPLAYS_KEY);
}
