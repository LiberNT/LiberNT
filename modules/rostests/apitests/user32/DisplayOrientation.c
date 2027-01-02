/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a display orientation change is applied and reset
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <d3dkmthk.h>

#define MAX_DISPLAYS 8

typedef struct _TEST_DISPLAY
{
    WCHAR DeviceName[32];
    DEVMODEW Start;
    ULONG Orientations;
} TEST_DISPLAY;

static TEST_DISPLAY Displays[MAX_DISPLAYS];
static ULONG DisplayCount;
static HRESULT (WINAPI *pDwmFlush)(void);
static const COLORREF CornerColors[4] = { RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 0) };

static DWORD
CurrentOrientation(PCWSTR DeviceName)
{
    DEVMODEW Mode = { 0 };

    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsExW(DeviceName, ENUM_CURRENT_SETTINGS, &Mode, EDS_ROTATEDMODE),
       "EnumDisplaySettingsExW failed\n");
    ok(Mode.dmFields & DM_DISPLAYORIENTATION, "Current mode fields 0x%lx\n", Mode.dmFields);
    return Mode.dmDisplayOrientation;
}

static ULONG
CheckListedOrientations(PCWSTR DeviceName, DWORD Current)
{
    DEVMODEW Mode;
    DWORD Index;
    ULONG Listed = 0;

    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsExW(DeviceName, Index, &Mode, 0))
            break;
        ok(Mode.dmDisplayOrientation == Current, "Mode %lu orientation %lu, current %lu\n",
           Index, Mode.dmDisplayOrientation, Current);
    }
    ok(Index != 0, "No mode listed\n");

    for (Index = 0; ; Index++)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsExW(DeviceName, Index, &Mode, EDS_ROTATEDMODE))
            break;
        if (Mode.dmDisplayOrientation <= DMDO_270)
            Listed |= 1u << Mode.dmDisplayOrientation;
    }
    return Listed;
}

static BOOL
DriverOrientation(PCWSTR DeviceName, D3DDDI_ROTATION *Rotation)
{
    NTSTATUS (APIENTRY *pOpenAdapter)(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *);
    NTSTATUS (APIENTRY *pQueryAdapterInfo)(const D3DKMT_QUERYADAPTERINFO *);
    NTSTATUS (APIENTRY *pCloseAdapter)(const D3DKMT_CLOSEADAPTER *);
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open;
    D3DKMT_CURRENTDISPLAYMODE Current;
    D3DKMT_QUERYADAPTERINFO Query;
    D3DKMT_CLOSEADAPTER Close;
    HMODULE Gdi32 = GetModuleHandleW(L"gdi32.dll");
    NTSTATUS Status;

    pOpenAdapter = (void *)GetProcAddress(Gdi32, "D3DKMTOpenAdapterFromGdiDisplayName");
    pQueryAdapterInfo = (void *)GetProcAddress(Gdi32, "D3DKMTQueryAdapterInfo");
    pCloseAdapter = (void *)GetProcAddress(Gdi32, "D3DKMTCloseAdapter");
    if (!pOpenAdapter || !pQueryAdapterInfo || !pCloseAdapter)
        return FALSE;
    ZeroMemory(&Open, sizeof(Open));
    lstrcpynW(Open.DeviceName, DeviceName, ARRAYSIZE(Open.DeviceName));
    if (pOpenAdapter(&Open) < 0)
        return FALSE;
    ZeroMemory(&Current, sizeof(Current));
    Current.VidPnSourceId = Open.VidPnSourceId;
    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_CURRENTDISPLAYMODE;
    Query.pPrivateDriverData = &Current;
    Query.PrivateDriverDataSize = sizeof(Current);
    Status = pQueryAdapterInfo(&Query);
    *Rotation = Current.DisplayMode.DisplayOrientation;
    Close.hAdapter = Open.hAdapter;
    pCloseAdapter(&Close);
    return Status >= 0;
}

/* Every display of the desktop is driven in its own orientation */
static void
CheckDriverOrientations(void)
{
    D3DDDI_ROTATION Rotation, Expected;
    ULONG i;

    for (i = 0; i < DisplayCount; i++)
    {
        if (!DriverOrientation(Displays[i].DeviceName, &Rotation))
        {
            skip("%ls: no mode of the graphics driver\n", Displays[i].DeviceName);
            continue;
        }
        Expected = (D3DDDI_ROTATION)(D3DDDI_ROTATION_IDENTITY + CurrentOrientation(Displays[i].DeviceName));
        ok(Rotation == Expected, "%ls is driven in rotation %d, expected %d\n", Displays[i].DeviceName, Rotation, Expected);
    }
}

static BOOL
DisplayRect(PCWSTR DeviceName, RECT *Rect)
{
    DEVMODEW Mode = { 0 };
    MONITORINFOEXW Info = { 0 };
    HMONITOR Monitor;
    POINT Origin;

    Mode.dmSize = sizeof(Mode);
    if (!EnumDisplaySettingsExW(DeviceName, ENUM_CURRENT_SETTINGS, &Mode, 0))
        return FALSE;
    Origin.x = Mode.dmPosition.x;
    Origin.y = Mode.dmPosition.y;
    SetRect(Rect, Origin.x, Origin.y, Origin.x + Mode.dmPelsWidth, Origin.y + Mode.dmPelsHeight);
    Monitor = MonitorFromPoint(Origin, MONITOR_DEFAULTTONULL);
    Info.cbSize = sizeof(Info);
    ok(Monitor != NULL && GetMonitorInfoW(Monitor, (MONITORINFO *)&Info), "%ls: no monitor at its position\n", DeviceName);
    ok(EqualRect(&Info.rcMonitor, Rect), "%ls: monitor %s, mode %s\n", DeviceName, wine_dbgstr_rect(&Info.rcMonitor), wine_dbgstr_rect(Rect));
    return TRUE;
}

static void
CheckArrangement(void)
{
    RECT Rects[MAX_DISPLAYS], Shared;
    ULONG i, k;

    for (i = 0; i < DisplayCount; i++)
    {
        if (!DisplayRect(Displays[i].DeviceName, &Rects[i]))
            return;
        for (k = 0; k < i; k++)
            ok(!IntersectRect(&Shared, &Rects[i], &Rects[k]), "%ls and %ls overlap\n", Displays[i].DeviceName, Displays[k].DeviceName);
    }
}

static LRESULT CALLBACK
CornerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT Paint;
    RECT Client, Corner;
    HBRUSH Brush;
    HDC Dc;
    int i;

    if (Message != WM_PAINT)
        return DefWindowProcW(Window, Message, wParam, lParam);
    Dc = BeginPaint(Window, &Paint);
    GetClientRect(Window, &Client);
    for (i = 0; i < 4; i++)
    {
        SetRect(&Corner, i % 2 ? Client.right / 2 : 0, i / 2 ? Client.bottom / 2 : 0,
                i % 2 ? Client.right : Client.right / 2, i / 2 ? Client.bottom : Client.bottom / 2);
        Brush = CreateSolidBrush(CornerColors[i]);
        FillRect(Dc, &Corner, Brush);
        DeleteObject(Brush);
    }
    EndPaint(Window, &Paint);
    return 0;
}

/* The whole turned display can be drawn on, but for the row of the taskbar, which may cover any window */
static void
CheckCorners(PCWSTR DeviceName)
{
    HWND Window;
    COLORREF Color;
    RECT Rect;
    HDC Screen;
    int i, x, y;

    if (!DisplayRect(DeviceName, &Rect))
        return;
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"OrientationCorners", NULL, WS_POPUP | WS_VISIBLE, Rect.left, Rect.top,
                             Rect.right - Rect.left, Rect.bottom - Rect.top, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "No window\n");
    if (Window == NULL)
        return;
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    GdiFlush();
    if (pDwmFlush)
        pDwmFlush();
    Screen = GetDC(NULL);
    for (i = 0; i < 4; i++)
    {
        x = i % 2 ? Rect.right - 1 : Rect.left;
        y = i / 2 ? Rect.top + (Rect.bottom - Rect.top) * 3 / 4 : Rect.top;
        Color = GetPixel(Screen, x, y);
        ok(Color == CornerColors[i], "%ls: pixel %d,%d is 0x%06lx, expected 0x%06lx\n", DeviceName, x, y, Color, CornerColors[i]);
    }
    ReleaseDC(NULL, Screen);
    DestroyWindow(Window);
}

/* The path names the rotation, and the source mode and the signal keep the unrotated size */
static void
CheckDisplayConfig(const TEST_DISPLAY *Display, DWORD Orientation, BOOL Turn)
{
    const PCWSTR DeviceName = Display->DeviceName;
    const DWORD Width = Display->Start.dmPelsWidth, Height = Display->Start.dmPelsHeight;
    DISPLAYCONFIG_PATH_INFO Paths[MAX_DISPLAYS];
    DISPLAYCONFIG_MODE_INFO Modes[MAX_DISPLAYS * 3];
    DISPLAYCONFIG_SOURCE_DEVICE_NAME Name;
    const DISPLAYCONFIG_SOURCE_MODE *Source;
    const DISPLAYCONFIG_VIDEO_SIGNAL_INFO *Signal;
    UINT32 PathCount = ARRAYSIZE(Paths), ModeCount = ARRAYSIZE(Modes), i;
    LONG Result;

    Result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL);
    ok(Result == ERROR_SUCCESS, "QueryDisplayConfig returned %ld\n", Result);
    if (Result != ERROR_SUCCESS)
        return;
    for (i = 0; i < PathCount; i++)
    {
        ZeroMemory(&Name, sizeof(Name));
        Name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        Name.header.size = sizeof(Name);
        Name.header.adapterId = Paths[i].sourceInfo.adapterId;
        Name.header.id = Paths[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&Name.header) != ERROR_SUCCESS || wcscmp(Name.viewGdiDeviceName, DeviceName) != 0)
            continue;
        if (Turn)
        {
            Paths[i].targetInfo.rotation = (DISPLAYCONFIG_ROTATION)(DISPLAYCONFIG_ROTATION_IDENTITY + Orientation);
            Result = SetDisplayConfig(PathCount, Paths, ModeCount, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
            ok(Result == ERROR_SUCCESS, "%ls: SetDisplayConfig to orientation %lu returned %ld\n", DeviceName, Orientation, Result);
            return;
        }
        ok(Paths[i].targetInfo.rotation == (DISPLAYCONFIG_ROTATION)(DISPLAYCONFIG_ROTATION_IDENTITY + Orientation),
           "%ls: path rotation %d at orientation %lu\n", DeviceName, Paths[i].targetInfo.rotation, Orientation);
        ok(Paths[i].sourceInfo.modeInfoIdx < ModeCount && Paths[i].targetInfo.modeInfoIdx < ModeCount, "%ls: no modes\n", DeviceName);
        if (Paths[i].sourceInfo.modeInfoIdx >= ModeCount || Paths[i].targetInfo.modeInfoIdx >= ModeCount)
            return;
        Source = &Modes[Paths[i].sourceInfo.modeInfoIdx].sourceMode;
        Signal = &Modes[Paths[i].targetInfo.modeInfoIdx].targetMode.targetVideoSignalInfo;
        ok(Source->width == Width && Source->height == Height, "%ls: source mode %ux%u at orientation %lu, expected %lux%lu\n", DeviceName,
           Source->width, Source->height, Orientation, Width, Height);
        /* A driver can leave the size of its signal unspecified */
        ok((Signal->activeSize.cx == Width && Signal->activeSize.cy == Height) ||
               (Signal->activeSize.cx == MAXUINT32 && Signal->activeSize.cy == MAXUINT32), "%ls: signal %ux%u at orientation %lu, expected %lux%lu\n",
           DeviceName, Signal->activeSize.cx, Signal->activeSize.cy, Orientation, Width, Height);
        return;
    }
    ok(FALSE, "%ls: no path\n", DeviceName);
}

static void
CheckOthers(ULONG Turned)
{
    DWORD Orientation;
    ULONG i;

    for (i = 0; i < DisplayCount; i++)
    {
        if (i == Turned)
            continue;
        Orientation = CurrentOrientation(Displays[i].DeviceName);
        ok(Orientation == Displays[i].Start.dmDisplayOrientation, "%ls went to orientation %lu with %ls\n", Displays[i].DeviceName,
           Orientation, Displays[Turned].DeviceName);
    }
}

static void
TestTurn(ULONG Index, DWORD Orientation, BOOL Config)
{
    const TEST_DISPLAY *Display = &Displays[Index];
    const DWORD Width = Orientation % 2 ? Display->Start.dmPelsHeight : Display->Start.dmPelsWidth;
    const DWORD Height = Orientation % 2 ? Display->Start.dmPelsWidth : Display->Start.dmPelsHeight;
    DEVMODEW Mode = Display->Start;
    DWORD Current;
    ULONG Listed;
    LONG Result;

    Mode.dmFields = DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
    Mode.dmDisplayOrientation = Orientation;
    Mode.dmPelsWidth = Width;
    Mode.dmPelsHeight = Height;
    Result = ChangeDisplaySettingsExW(Display->DeviceName, &Mode, NULL, CDS_TEST, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%ls: test of orientation %lu returned %ld\n", Display->DeviceName, Orientation, Result);
    if (Config)
        CheckDisplayConfig(Display, Orientation, TRUE);
    else
        Result = ChangeDisplaySettingsExW(Display->DeviceName, &Mode, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%ls: change to orientation %lu returned %ld\n", Display->DeviceName, Orientation, Result);
    Current = CurrentOrientation(Display->DeviceName);
    ok(Current == Orientation, "%ls: orientation %lu after the change to %lu\n", Display->DeviceName, Current, Orientation);
    if (Current == Orientation)
    {
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        ok(EnumDisplaySettingsExW(Display->DeviceName, ENUM_CURRENT_SETTINGS, &Mode, 0), "EnumDisplaySettingsExW failed\n");
        ok(Mode.dmPelsWidth == Width && Mode.dmPelsHeight == Height, "%ls: mode %lux%lu at orientation %lu, expected %lux%lu\n",
           Display->DeviceName, Mode.dmPelsWidth, Mode.dmPelsHeight, Orientation, Width, Height);
        Listed = CheckListedOrientations(Display->DeviceName, Orientation);
        ok(Listed == Display->Orientations, "%ls: orientations 0x%lx listed at orientation %lu, 0x%lx before\n", Display->DeviceName,
           Listed, Orientation, Display->Orientations);
        CheckDriverOrientations();
        CheckArrangement();
        CheckOthers(Index);
        CheckDisplayConfig(Display, Orientation, FALSE);
        CheckCorners(Display->DeviceName);
    }

    Result = ChangeDisplaySettingsExW(Display->DeviceName, NULL, NULL, 0, NULL);
    ok(Result == DISP_CHANGE_SUCCESSFUL, "%ls: returning to the registry mode returned %ld\n", Display->DeviceName, Result);
    Current = CurrentOrientation(Display->DeviceName);
    ok(Current == DMDO_DEFAULT, "%ls: orientation after the return %lu\n", Display->DeviceName, Current);
    CheckDriverOrientations();
    CheckArrangement();
}

START_TEST(DisplayOrientation)
{
    WNDCLASSW Class = { 0 };
    DISPLAY_DEVICEW Device;
    DWORD Index, Orientation;
    ULONG i;

    pDwmFlush = (void *)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    Class.lpfnWndProc = CornerProc;
    Class.lpszClassName = L"OrientationCorners";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed\n");
    for (Index = 0; DisplayCount < MAX_DISPLAYS; Index++)
    {
        TEST_DISPLAY *Display = &Displays[DisplayCount];

        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        lstrcpynW(Display->DeviceName, Device.DeviceName, ARRAYSIZE(Display->DeviceName));
        Display->Start.dmSize = sizeof(Display->Start);
        ok(EnumDisplaySettingsExW(Display->DeviceName, ENUM_CURRENT_SETTINGS, &Display->Start, EDS_ROTATEDMODE),
           "%ls: no current mode\n", Display->DeviceName);
        ok(Display->Start.dmDisplayOrientation == DMDO_DEFAULT, "%ls: start orientation %lu\n", Display->DeviceName,
           Display->Start.dmDisplayOrientation);
        DisplayCount++;
    }
    ok(DisplayCount != 0, "No display\n");
    trace("%lu displays\n", DisplayCount);
    CheckDriverOrientations();
    for (i = 0; i < DisplayCount; i++)
    {
        Displays[i].Orientations = CheckListedOrientations(Displays[i].DeviceName, DMDO_DEFAULT);
        ok(Displays[i].Orientations & (1u << DMDO_DEFAULT), "%ls: no unrotated mode\n", Displays[i].DeviceName);
        ok(Displays[i].Orientations & (1u << DMDO_90), "%ls: no mode turned by 90 degrees\n", Displays[i].DeviceName);
        for (Orientation = DMDO_90; Orientation <= DMDO_270; Orientation++)
        {
            if (Orientation != DMDO_90 && !(Displays[i].Orientations & (1u << Orientation)))
            {
                skip("%ls: the driver does not support orientation %lu\n", Displays[i].DeviceName, Orientation);
                continue;
            }
            TestTurn(i, Orientation, FALSE);
            TestTurn(i, Orientation, TRUE);
        }
    }
    UnregisterClassW(L"OrientationCorners", NULL);
}
