/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a program and a service, whose desktop is on no screen, learn of their display
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"
#include <winsvc.h>

static WCHAR ServiceName[] = L"LiberNTServiceDisplay";
static const WCHAR ResultName[] = L"Global\\LiberNTServiceDisplayResult";

static const struct
{
    const char *Name;
    LPCWSTR Id;
} Cursors[] =
{
    { "arrow", (LPCWSTR)IDC_ARROW },
    { "I-beam", (LPCWSTR)IDC_IBEAM },
    { "wait", (LPCWSTR)IDC_WAIT },
    { "cross", (LPCWSTR)IDC_CROSS },
    { "up", (LPCWSTR)IDC_UPARROW },
    { "no", (LPCWSTR)IDC_NO },
    { "app starting", (LPCWSTR)IDC_APPSTARTING },
    { "help", (LPCWSTR)IDC_HELP },
    { "hand", (LPCWSTR)IDC_HAND },
};

static const struct
{
    INT Id;
    const char *Name;
    INT Service;
} Metrics[] =
{
    { SM_CXSCREEN, "SM_CXSCREEN", 1024 },
    { SM_CYSCREEN, "SM_CYSCREEN", 768 },
    { SM_CMONITORS, "SM_CMONITORS", 1 },
    { SM_XVIRTUALSCREEN, "SM_XVIRTUALSCREEN", 0 },
    { SM_YVIRTUALSCREEN, "SM_YVIRTUALSCREEN", 0 },
    { SM_CXVIRTUALSCREEN, "SM_CXVIRTUALSCREEN", 1024 },
    { SM_CYVIRTUALSCREEN, "SM_CYVIRTUALSCREEN", 768 },
    { SM_CXFULLSCREEN, "SM_CXFULLSCREEN", 1024 },
    { SM_SAMEDISPLAYFORMAT, "SM_SAMEDISPLAYFORMAT", 1 },
    { SM_CXCURSOR, "SM_CXCURSOR", 32 },
    { SM_REMOTESESSION, "SM_REMOTESESSION", 0 },
    { SM_MOUSEPRESENT, "SM_MOUSEPRESENT", 0 },
    { SM_MOUSEWHEELPRESENT, "SM_MOUSEWHEELPRESENT", 0 },
    { SM_CMOUSEBUTTONS, "SM_CMOUSEBUTTONS", 0 },
};

static const struct
{
    INT Id;
    const char *Name;
    INT Service;
} Caps[] =
{
    { HORZRES, "HORZRES", 1024 },
    { VERTRES, "VERTRES", 768 },
    { DESKTOPHORZRES, "DESKTOPHORZRES", 1024 },
    { DESKTOPVERTRES, "DESKTOPVERTRES", 768 },
    { HORZSIZE, "HORZSIZE", 271 },
    { VERTSIZE, "VERTSIZE", 203 },
    { LOGPIXELSX, "LOGPIXELSX", 96 },
    { LOGPIXELSY, "LOGPIXELSY", 96 },
    { BITSPIXEL, "BITSPIXEL", 32 },
    { PLANES, "PLANES", 1 },
    { NUMCOLORS, "NUMCOLORS", -1 },
    { TECHNOLOGY, "TECHNOLOGY", DT_RASDISPLAY },
    { VREFRESH, "VREFRESH", 60 },
};

typedef struct _RESULT
{
    LONG Done;
    DWORD Session;
    INT Metrics[ARRAYSIZE(Metrics)];
    INT Caps[ARRAYSIZE(Caps)];
    INT RasterCaps[2], TextCaps[2];
    LONG Monitors;
    MONITORINFOEXW Monitor;
    BOOL Current, Listed, Named, Device;
    DEVMODEW CurrentMode, ListedMode;
    ULONG ModeCount;
    DEVMODEW Modes[32];
    LONG Change, NoReset;
    LONG PathResult;
    UINT32 PathCount, PathModes;
    COLORREF Set, Read, Copied;
    BOOL SetPosition, GetPosition;
    CURSORINFO Pointer;
    BOOL Bitmap, Icon, Class, Window;
    BITMAP BitmapInfo;
    struct
    {
        BOOL Loaded, Info;
        LONG MaskWidth, MaskHeight;
    } Cursors[ARRAYSIZE(Cursors)];
} RESULT;

static RESULT *Shared;
static SERVICE_STATUS_HANDLE StatusHandle;

static BOOL CALLBACK CountMonitor(HMONITOR Monitor, HDC Dc, RECT *Rect, LPARAM Data)
{
    RESULT *Result = (RESULT *)Data;

    Result->Monitors++;
    Result->Monitor.cbSize = sizeof(Result->Monitor);
    GetMonitorInfoW(Monitor, (MONITORINFO *)&Result->Monitor);
    return TRUE;
}

static void CollectDisplay(RESULT *Result)
{
    DISPLAY_DEVICEW Device = { sizeof(Device) };
    DEVMODEW Mode = { 0 };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Metrics); i++)
        Result->Metrics[i] = GetSystemMetrics(Metrics[i].Id);
    EnumDisplayMonitors(NULL, NULL, CountMonitor, (LPARAM)Result);
    Mode.dmSize = Result->CurrentMode.dmSize = Result->ListedMode.dmSize = sizeof(Mode);
    Result->Current = EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Result->CurrentMode);
    Result->Listed = EnumDisplaySettingsW(NULL, 0, &Result->ListedMode);
    for (i = 0; i < ARRAYSIZE(Result->Modes); i++)
    {
        Result->Modes[i].dmSize = sizeof(Mode);
        if (!EnumDisplaySettingsW(NULL, i, &Result->Modes[i]))
            break;
    }
    Result->ModeCount = i;
    Result->Named = EnumDisplaySettingsW(Result->Monitor.szDevice, ENUM_CURRENT_SETTINGS, &Mode);
    Result->Device = EnumDisplayDevicesW(NULL, 0, &Device, 0);
    Result->Change = ChangeDisplaySettingsW(&Result->CurrentMode, CDS_TEST);
    Result->NoReset = ChangeDisplaySettingsW(&Result->CurrentMode, CDS_TEST | CDS_NORESET);
    Result->PathCount = Result->PathModes = MAXUINT32;
    Result->PathResult = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &Result->PathCount, &Result->PathModes);
    Result->SetPosition = SetCursorPos(50, 60);
    Result->GetPosition = GetCursorPos(&Result->Pointer.ptScreenPos);
    Result->Pointer.cbSize = sizeof(Result->Pointer);
    GetCursorInfo(&Result->Pointer);
}

static void CollectDrawing(RESULT *Result)
{
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 8, 8);
    COLORREF Before;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Caps); i++)
        Result->Caps[i] = GetDeviceCaps(Screen, Caps[i].Id);
    for (i = 0; i < 2; i++)
    {
        Result->RasterCaps[i] = GetDeviceCaps(i == 0 ? Screen : Memory, RASTERCAPS);
        Result->TextCaps[i] = GetDeviceCaps(i == 0 ? Screen : Memory, TEXTCAPS);
    }
    Result->Bitmap = Bitmap != NULL;
    GetObjectW(Bitmap, sizeof(Result->BitmapInfo), &Result->BitmapInfo);
    Before = GetPixel(Screen, 40, 40);
    Result->Set = SetPixel(Screen, 40, 40, RGB(10, 200, 30));
    Result->Read = GetPixel(Screen, 40, 40);
    SelectObject(Memory, Bitmap);
    BitBlt(Memory, 0, 0, 8, 8, Screen, 40, 40, SRCCOPY);
    Result->Copied = GetPixel(Memory, 0, 0);
    SetPixel(Screen, 40, 40, Before);
    DeleteDC(Memory);
    DeleteObject(Bitmap);
    ReleaseDC(NULL, Screen);
}

static void CollectObjects(RESULT *Result)
{
    WNDCLASSW Class = { 0 };
    ICONINFO Info;
    HCURSOR Cursor;
    BITMAP Mask;
    HWND Window;
    ULONG i;

    Result->Icon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION) != NULL;
    for (i = 0; i < ARRAYSIZE(Cursors); i++)
    {
        Cursor = LoadCursorW(NULL, Cursors[i].Id);
        Result->Cursors[i].Loaded = Cursor != NULL;
        if (!GetIconInfo(Cursor, &Info))
            continue;
        Result->Cursors[i].Info = TRUE;
        if (GetObjectW(Info.hbmMask, sizeof(Mask), &Mask))
        {
            Result->Cursors[i].MaskWidth = Mask.bmWidth;
            Result->Cursors[i].MaskHeight = Mask.bmHeight;
        }
        DeleteObject(Info.hbmMask);
        DeleteObject(Info.hbmColor);
    }
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = ServiceName;
    Result->Class = RegisterClassW(&Class) != 0;
    Window = CreateWindowW(ServiceName, L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 100, 100, NULL, NULL, Class.hInstance, NULL);
    Result->Window = Window != NULL;
    DestroyWindow(Window);
    UnregisterClassW(ServiceName, Class.hInstance);
}

static void Collect(RESULT *Result)
{
    ProcessIdToSessionId(GetCurrentProcessId(), &Result->Session);
    CollectDisplay(Result);
    CollectDrawing(Result);
    CollectObjects(Result);
}

static DWORD WINAPI Handler(DWORD Control, DWORD Type, void *Data, void *Context)
{
    return NO_ERROR;
}

static void WINAPI ServiceMain(DWORD Count, WCHAR **Arguments)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, SERVICE_RUNNING };

    StatusHandle = RegisterServiceCtrlHandlerExW(ServiceName, Handler, NULL);
    SetServiceStatus(StatusHandle, &Status);
    Collect(Shared);
    InterlockedExchange(&Shared->Done, TRUE);
    Status.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(StatusHandle, &Status);
}

static void RunService(void)
{
    SERVICE_TABLE_ENTRYW Table[] = { { ServiceName, ServiceMain }, { NULL, NULL } };
    HANDLE Mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, ResultName);

    Shared = MapViewOfFile(Mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*Shared));
    if (Shared != NULL)
        StartServiceCtrlDispatcherW(Table);
}

static void Check(const char *Where, const RESULT *Result)
{
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        ok(Result->RasterCaps[i] == 0x7E99, "%s: raster caps %#x of DC %lu\n", Where, Result->RasterCaps[i], i);
        ok(Result->TextCaps[i] == 0x7807, "%s: text caps %#x of DC %lu\n", Where, Result->TextCaps[i], i);
    }
    ok(Result->Monitors >= 1, "%s: %ld monitors\n", Where, Result->Monitors);
    ok(Result->Current, "%s: no current mode\n", Where);
    ok(Result->CurrentMode.dmPelsWidth == Result->Metrics[0] && Result->CurrentMode.dmPelsHeight == Result->Metrics[1],
       "%s: mode of %lu x %lu, screen of %d x %d\n", Where, Result->CurrentMode.dmPelsWidth, Result->CurrentMode.dmPelsHeight,
       Result->Metrics[0], Result->Metrics[1]);
    ok(Result->CurrentMode.dmLogPixels != 0, "%s: the mode has no DPI\n", Where);
    ok(Result->Listed, "%s: no mode in the list\n", Where);
    ok(Result->ListedMode.dmFields == (DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFLAGS | DM_DISPLAYFREQUENCY |
       DM_DISPLAYORIENTATION), "%s: fields %#lx of a listed mode\n", Where, Result->ListedMode.dmFields);
    ok(Result->Named, "%s: no mode of the display %ls\n", Where, Result->Monitor.szDevice);
    ok(Result->NoReset == DISP_CHANGE_BADFLAGS, "%s: CDS_NORESET alone gives %ld\n", Where, Result->NoReset);
    ok(Result->PathResult == ERROR_SUCCESS, "%s: the display paths failed: %ld\n", Where, Result->PathResult);
    ok(Result->Bitmap && Result->BitmapInfo.bmBitsPixel == 32, "%s: bitmap %d of %d bits\n", Where, Result->Bitmap,
       Result->BitmapInfo.bmBitsPixel);
    ok(Result->Icon, "%s: no icon\n", Where);
    ok(Result->Class, "%s: no class\n", Where);
    ok(Result->Window, "%s: no window\n", Where);
    for (i = 0; i < ARRAYSIZE(Cursors); i++)
    {
        ok(Result->Cursors[i].Loaded, "%s: no %s cursor\n", Where, Cursors[i].Name);
        ok(Result->Cursors[i].Info, "%s: no picture of the %s cursor\n", Where, Cursors[i].Name);
        ok(Result->Cursors[i].MaskWidth > 0 && Result->Cursors[i].MaskHeight > 0, "%s: %s cursor of %ld x %ld\n", Where,
           Cursors[i].Name, Result->Cursors[i].MaskWidth, Result->Cursors[i].MaskHeight);
    }
}

static void CheckService(const RESULT *Result)
{
    static const SIZE Sizes[] =
    {
        { 1024, 768 }, { 640, 480 }, { 800, 600 }, { 1152, 864 }, { 1280, 768 }, { 1280, 800 }, { 1280, 1024 }, { 1440, 900 },
        { 1600, 1200 }, { 1680, 1050 }, { 1856, 1392 }, { 1920, 1200 }, { 2560, 1600 }, { 1600, 768 }, { 1600, 900 },
        { 1920, 1080 }, { 1024, 600 }, { 1366, 768 }
    };
    const RECT Screen = { 0, 0, 1024, 768 };
    ULONG i;

    ok(Result->Session == 0, "the service runs in session %lu\n", Result->Session);
    for (i = 0; i < ARRAYSIZE(Metrics); i++)
        ok(Result->Metrics[i] == Metrics[i].Service, "service: %s is %d\n", Metrics[i].Name, Result->Metrics[i]);
    for (i = 0; i < ARRAYSIZE(Caps); i++)
        ok(Result->Caps[i] == Caps[i].Service, "service: %s is %d\n", Caps[i].Name, Result->Caps[i]);
    ok(Result->Monitors == 1, "service: %ld monitors\n", Result->Monitors);
    ok(!lstrcmpW(Result->Monitor.szDevice, L"WinDisc"), "service: monitor %ls\n", Result->Monitor.szDevice);
    ok(EqualRect(&Result->Monitor.rcMonitor, &Screen), "service: monitor at %s\n", wine_dbgstr_rect(&Result->Monitor.rcMonitor));
    ok(EqualRect(&Result->Monitor.rcWork, &Screen), "service: work area %s\n", wine_dbgstr_rect(&Result->Monitor.rcWork));
    ok(Result->Monitor.dwFlags == MONITORINFOF_PRIMARY, "service: monitor flags %#lx\n", Result->Monitor.dwFlags);
    ok(!lstrcmpW(Result->CurrentMode.dmDeviceName, L"StubDisp"), "service: mode of %ls\n", Result->CurrentMode.dmDeviceName);
    ok(Result->CurrentMode.dmFields == (DM_POSITION | DM_DISPLAYORIENTATION | DM_LOGPIXELS | DM_BITSPERPEL | DM_PELSWIDTH |
       DM_PELSHEIGHT | DM_DISPLAYFLAGS | DM_DISPLAYFREQUENCY), "service: fields %#lx\n", Result->CurrentMode.dmFields);
    ok(Result->CurrentMode.dmLogPixels == 96, "service: mode of %d DPI\n", Result->CurrentMode.dmLogPixels);
    ok(Result->CurrentMode.dmBitsPerPel == 32 && Result->CurrentMode.dmDisplayFrequency == 60, "service: %lu bits, %lu Hz\n",
       Result->CurrentMode.dmBitsPerPel, Result->CurrentMode.dmDisplayFrequency);
    ok(Result->ModeCount == ARRAYSIZE(Sizes), "service: %lu modes\n", Result->ModeCount);
    for (i = 0; i < ARRAYSIZE(Sizes); i++)
        ok(Result->Modes[i].dmPelsWidth == Sizes[i].cx && Result->Modes[i].dmPelsHeight == Sizes[i].cy &&
           Result->Modes[i].dmBitsPerPel == 32 && Result->Modes[i].dmDisplayFrequency == 60,
           "service: mode %lu is %lu x %lu, %lu bits, %lu Hz\n", i, Result->Modes[i].dmPelsWidth, Result->Modes[i].dmPelsHeight,
           Result->Modes[i].dmBitsPerPel, Result->Modes[i].dmDisplayFrequency);
    ok(!Result->Device, "service: a display device\n");
    ok(Result->Change == DISP_CHANGE_FAILED, "service: changing the mode gives %ld\n", Result->Change);
    ok(Result->PathCount == 0 && Result->PathModes == 0, "service: %u paths, %u modes\n", Result->PathCount, Result->PathModes);
    ok(Result->Set == CLR_INVALID && Result->Read == CLR_INVALID, "service: the screen has pixels: %#lx %#lx\n", Result->Set,
       Result->Read);
    ok(Result->Copied == 0, "service: copied %#lx from the screen\n", Result->Copied);
    ok(!Result->SetPosition && !Result->GetPosition, "service: moved %d and read %d the pointer\n", Result->SetPosition,
       Result->GetPosition);
    ok(Result->Pointer.flags == 0 && Result->Pointer.hCursor == NULL, "service: pointer flags %#lx, cursor %p\n",
       Result->Pointer.flags, Result->Pointer.hCursor);
}

START_TEST(ServiceDisplay)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 40];
    SERVICE_STATUS_PROCESS Status = { 0 };
    SC_HANDLE Manager, Service;
    RESULT Own = { 0 };
    HANDLE Mapping;
    DWORD Size;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        RunService();
        return;
    }
    Collect(&Own);
    Check("program", &Own);
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (Manager == NULL)
    {
        skip("no access to the services: %lu\n", GetLastError());
        return;
    }
    Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Shared), ResultName);
    Shared = MapViewOfFile(Mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(*Shared));
    ok(Shared != NULL, "no memory for the result: %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%s\" ServiceDisplay service", Path);
    Service = CreateServiceW(Manager, ServiceName, ServiceName, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Command, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW failed: %lu\n", GetLastError());
    if (Service != NULL && Shared != NULL)
    {
        ok(StartServiceW(Service, 0, NULL), "StartServiceW failed: %lu\n", GetLastError());
        while (QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (BYTE *)&Status, sizeof(Status), &Size) &&
               Status.dwCurrentState != SERVICE_STOPPED)
        {
            SwitchToThread();
        }
        ok(Shared->Done, "the service ended early: %lu\n", Status.dwWin32ExitCode);
        if (Shared->Done)
        {
            Check("service", Shared);
            CheckService(Shared);
        }
    }
    if (Service != NULL)
    {
        DeleteService(Service);
        CloseServiceHandle(Service);
    }
    UnmapViewOfFile(Shared);
    CloseHandle(Mapping);
    CloseServiceHandle(Manager);
}
