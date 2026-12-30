/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the desktop interop of Windows.Graphics.Display.DisplayInformation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_Graphics_Display
#include <windows.graphics.display.h>
#include <windows.graphics.display.interop.h>
#define WIDL_using_Windows_System
#include <windows.system.h>
#include <dispatcherqueue.h>
#include <math.h>
#include <stdlib.h>

#define MDT_EFFECTIVE_DPI 0

static HRESULT (WINAPI *pGetDpiForMonitor)(HMONITOR, int, UINT *, UINT *);

static BOOL
GetDisplayTarget(const WCHAR *Device, DISPLAYCONFIG_PATH_TARGET_INFO *Target)
{
    DISPLAYCONFIG_SOURCE_DEVICE_NAME Source = {{DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(Source)}};
    DISPLAYCONFIG_PATH_INFO *Paths;
    DISPLAYCONFIG_MODE_INFO *Modes;
    UINT32 PathCount, ModeCount, i;
    BOOL Found = FALSE;
    LONG Status;

    do
    {
        Status = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &PathCount, &ModeCount);
        if (Status != ERROR_SUCCESS || !PathCount || !ModeCount)
            return FALSE;
        Paths = calloc(PathCount, sizeof(*Paths));
        Modes = calloc(ModeCount, sizeof(*Modes));
        if (!Paths || !Modes)
        {
            free(Paths);
            free(Modes);
            return FALSE;
        }
        Status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL);
        free(Modes);
        if (Status != ERROR_SUCCESS)
            free(Paths);
    } while (Status == ERROR_INSUFFICIENT_BUFFER);
    if (Status != ERROR_SUCCESS)
        return FALSE;

    for (i = 0; i < PathCount; ++i)
    {
        Source.header.adapterId = Paths[i].sourceInfo.adapterId;
        Source.header.id = Paths[i].sourceInfo.id;
        Status = DisplayConfigGetDeviceInfo(&Source.header);
        if (Status == ERROR_SUCCESS && lstrcmpiW(Source.viewGdiDeviceName, Device))
            continue;
        if (Status != ERROR_SUCCESS || Found)
        {
            Found = FALSE;
            break;
        }
        *Target = Paths[i].targetInfo;
        Found = TRUE;
    }
    free(Paths);
    return Found;
}

static BOOL
GetActiveColorMode(const DISPLAYCONFIG_PATH_TARGET_INFO *Target, DISPLAYCONFIG_ADVANCED_COLOR_MODE *Mode)
{
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 Info2 = {{DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2, sizeof(Info2)}};
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO Info = {{DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, sizeof(Info)}};

    Info2.header.adapterId = Target->adapterId;
    Info2.header.id = Target->id;
    if (DisplayConfigGetDeviceInfo(&Info2.header) == ERROR_SUCCESS)
    {
        *Mode = Info2.activeColorMode;
        return TRUE;
    }

    Info.header.adapterId = Target->adapterId;
    Info.header.id = Target->id;
    if (DisplayConfigGetDeviceInfo(&Info.header) != ERROR_SUCCESS || Info.advancedColorEnabled || Info.wideColorEnforced)
        return FALSE;
    *Mode = DISPLAYCONFIG_ADVANCED_COLOR_MODE_SDR;
    return TRUE;
}

static void
TestAdvancedColor(IDisplayInformation *Info, const WCHAR *Device)
{
    DISPLAYCONFIG_SDR_WHITE_LEVEL White = {{DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof(White)}};
    DISPLAYCONFIG_ADVANCED_COLOR_MODE Mode;
    DISPLAYCONFIG_PATH_TARGET_INFO Target;
    IDisplayInformation5 *Info5 = NULL;
    IAdvancedColorInfo *Color = NULL;
    AdvancedColorKind Kind = -1;
    boolean Available;
    HSTRING Name = NULL;
    FLOAT Nits = -1;
    BOOL HaveTarget;
    Point Point;
    HRESULT hr;

    hr = IDisplayInformation_QueryInterface(Info, &IID_IDisplayInformation5, (void **)&Info5);
    ok(hr == S_OK, "QueryInterface IDisplayInformation5 returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDisplayInformation5_GetAdvancedColorInfo(Info5, &Color);
    ok(hr == S_OK, "GetAdvancedColorInfo returned %#lx\n", hr);
    ok(Color != NULL, "GetAdvancedColorInfo returned no object\n");
    if (Color)
    {
        HaveTarget = Device && GetDisplayTarget(Device, &Target);
        hr = IAdvancedColorInfo_GetRuntimeClassName(Color, &Name);
        ok(hr == S_OK, "AdvancedColorInfo GetRuntimeClassName returned %#lx\n", hr);
        if (hr == S_OK)
            ok_hstring(Name, L"Windows.Graphics.Display.AdvancedColorInfo");

        hr = IAdvancedColorInfo_get_CurrentAdvancedColorKind(Color, &Kind);
        ok(hr == S_OK, "get_CurrentAdvancedColorKind returned %#lx\n", hr);
        if (HaveTarget && GetActiveColorMode(&Target, &Mode))
        {
            trace("Active color mode %d\n", Mode);
            ok((Mode == DISPLAYCONFIG_ADVANCED_COLOR_MODE_SDR && Kind == AdvancedColorKind_StandardDynamicRange) ||
               (Mode == DISPLAYCONFIG_ADVANCED_COLOR_MODE_WCG && Kind == AdvancedColorKind_WideColorGamut) ||
               (Mode == DISPLAYCONFIG_ADVANCED_COLOR_MODE_HDR && Kind == AdvancedColorKind_HighDynamicRange),
               "CurrentAdvancedColorKind is %d, active color mode %d\n", Kind, Mode);
        }
        else
            ok(Kind == AdvancedColorKind_StandardDynamicRange || Kind == AdvancedColorKind_WideColorGamut ||
               Kind == AdvancedColorKind_HighDynamicRange, "CurrentAdvancedColorKind is %d\n", Kind);

        Available = FALSE;
        hr = IAdvancedColorInfo_IsAdvancedColorKindAvailable(Color, AdvancedColorKind_StandardDynamicRange, &Available);
        ok(hr == S_OK, "IsAdvancedColorKindAvailable returned %#lx\n", hr);
        ok(Available == TRUE, "standard dynamic range is not available\n");

        Available = TRUE;
        hr = IAdvancedColorInfo_IsAdvancedColorKindAvailable(Color, AdvancedColorKind_HighDynamicRange, &Available);
        ok(hr == S_OK, "IsAdvancedColorKindAvailable returned %#lx\n", hr);
        trace("high dynamic range available %d\n", Available);

        hr = IAdvancedColorInfo_get_SdrWhiteLevelInNits(Color, &Nits);
        ok(hr == S_OK, "get_SdrWhiteLevelInNits returned %#lx\n", hr);
        if (HaveTarget)
        {
            White.header.adapterId = Target.adapterId;
            White.header.id = Target.id;
        }
        if (HaveTarget && DisplayConfigGetDeviceInfo(&White.header) == ERROR_SUCCESS && White.SDRWhiteLevel)
        {
            FLOAT Expected = (FLOAT)White.SDRWhiteLevel / 1000 * 80;
            trace("Configured SDR white level %f nits\n", Expected);
            ok(fabsf(Nits - Expected) < 80.0f / 1000, "SdrWhiteLevelInNits is %f, expected %f\n", Nits, Expected);
        }
        else
            ok(Nits > 0, "SdrWhiteLevelInNits is %f\n", Nits);

        hr = IAdvancedColorInfo_get_MaxLuminanceInNits(Color, &Nits);
        ok(hr == S_OK, "get_MaxLuminanceInNits returned %#lx\n", hr);
        trace("MaxLuminanceInNits %f\n", Nits);
        hr = IAdvancedColorInfo_get_MinLuminanceInNits(Color, &Nits);
        ok(hr == S_OK, "get_MinLuminanceInNits returned %#lx\n", hr);
        trace("MinLuminanceInNits %f\n", Nits);
        hr = IAdvancedColorInfo_get_MaxAverageFullFrameLuminanceInNits(Color, &Nits);
        ok(hr == S_OK, "get_MaxAverageFullFrameLuminanceInNits returned %#lx\n", hr);
        trace("MaxAverageFullFrameLuminanceInNits %f\n", Nits);
        hr = IAdvancedColorInfo_get_RedPrimary(Color, &Point);
        ok(hr == S_OK, "get_RedPrimary returned %#lx\n", hr);
        trace("RedPrimary %f %f\n", Point.X, Point.Y);
        hr = IAdvancedColorInfo_get_WhitePoint(Color, &Point);
        ok(hr == S_OK, "get_WhitePoint returned %#lx\n", hr);
        trace("WhitePoint %f %f\n", Point.X, Point.Y);

        IAdvancedColorInfo_Release(Color);
    }
    IDisplayInformation5_Release(Info5);
}

static void
TestInfo(IDisplayInformation *Info, HMONITOR Monitor)
{
    IDisplayInformation2 *Info2 = NULL;
    IDisplayInformation4 *Info4 = NULL;
    MONITORINFOEXW MonitorInfo;
    DisplayOrientations Orientation = DisplayOrientations_None;
    ResolutionScale Scale = ResolutionScale_Invalid;
    DEVMODEW Mode = {0};
    BOOL HaveMonitor, HaveMode = FALSE, Landscape;
    UINT32 Width = 0, Height = 0;
    UINT DpiX = 0, DpiY = 0;
    HSTRING Name = NULL;
    boolean Stereo = TRUE;
    DOUBLE PerView = 0;
    FLOAT Dpi = 0;
    HRESULT hr;

    hr = IDisplayInformation_GetRuntimeClassName(Info, &Name);
    ok(hr == S_OK, "GetRuntimeClassName returned %#lx\n", hr);
    if (hr == S_OK)
        ok_hstring(Name, L"Windows.Graphics.Display.DisplayInformation");

    MonitorInfo.cbSize = sizeof(MonitorInfo);
    HaveMonitor = GetMonitorInfoW(Monitor, (MONITORINFO *)&MonitorInfo);
    ok(HaveMonitor, "GetMonitorInfoW failed, error %lu\n", GetLastError());
    if (HaveMonitor)
    {
        Mode.dmSize = sizeof(Mode);
        HaveMode = EnumDisplaySettingsW(MonitorInfo.szDevice, ENUM_CURRENT_SETTINGS, &Mode);
        ok(HaveMode, "EnumDisplaySettingsW failed\n");
    }

    hr = IDisplayInformation_QueryInterface(Info, &IID_IDisplayInformation4, (void **)&Info4);
    ok(hr == S_OK, "QueryInterface IDisplayInformation4 returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDisplayInformation4_get_ScreenWidthInRawPixels(Info4, &Width);
        ok(hr == S_OK, "get_ScreenWidthInRawPixels returned %#lx\n", hr);
        hr = IDisplayInformation4_get_ScreenHeightInRawPixels(Info4, &Height);
        ok(hr == S_OK, "get_ScreenHeightInRawPixels returned %#lx\n", hr);
        if (HaveMode)
            ok(Width == Mode.dmPelsWidth && Height == Mode.dmPelsHeight, "raw size %ux%u, mode %lux%lu\n",
               Width, Height, Mode.dmPelsWidth, Mode.dmPelsHeight);
        IDisplayInformation4_Release(Info4);
    }

    if (pGetDpiForMonitor)
        ok(pGetDpiForMonitor(Monitor, MDT_EFFECTIVE_DPI, &DpiX, &DpiY) == S_OK, "GetDpiForMonitor failed\n");
    hr = IDisplayInformation_get_LogicalDpi(Info, &Dpi);
    ok(hr == S_OK, "get_LogicalDpi returned %#lx\n", hr);
    if (pGetDpiForMonitor)
        ok(Dpi == (FLOAT)DpiX, "LogicalDpi %f, effective monitor DPI %u\n", Dpi, DpiX);

    hr = IDisplayInformation_QueryInterface(Info, &IID_IDisplayInformation2, (void **)&Info2);
    ok(hr == S_OK, "QueryInterface IDisplayInformation2 returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDisplayInformation2_get_RawPixelsPerViewPixel(Info2, &PerView);
        ok(hr == S_OK, "get_RawPixelsPerViewPixel returned %#lx\n", hr);
        if (pGetDpiForMonitor)
            ok(PerView == DpiX / 96.0, "RawPixelsPerViewPixel %f, effective monitor DPI %u\n", PerView, DpiX);
        IDisplayInformation2_Release(Info2);
    }

    hr = IDisplayInformation_get_ResolutionScale(Info, &Scale);
    ok(hr == S_OK, "get_ResolutionScale returned %#lx\n", hr);
    if (pGetDpiForMonitor && DpiX == 96)
        ok(Scale == ResolutionScale_Scale100Percent, "ResolutionScale %d at 96 DPI\n", Scale);

    Landscape = HaveMode && Mode.dmDisplayOrientation == DMDO_DEFAULT && Mode.dmPelsWidth >= Mode.dmPelsHeight;
    hr = IDisplayInformation_get_CurrentOrientation(Info, &Orientation);
    ok(hr == S_OK, "get_CurrentOrientation returned %#lx\n", hr);
    if (Landscape)
        ok(Orientation == DisplayOrientations_Landscape, "CurrentOrientation %d\n", Orientation);
    hr = IDisplayInformation_get_NativeOrientation(Info, &Orientation);
    ok(hr == S_OK, "get_NativeOrientation returned %#lx\n", hr);
    if (Landscape)
        ok(Orientation == DisplayOrientations_Landscape, "NativeOrientation %d\n", Orientation);

    hr = IDisplayInformation_get_StereoEnabled(Info, &Stereo);
    trace("get_StereoEnabled returned %#lx, %d\n", hr, Stereo);

    TestAdvancedColor(Info, HaveMonitor ? MonitorInfo.szDevice : NULL);
}

static IDispatcherQueueController *
CreateThreadQueue(VOID)
{
    HRESULT (WINAPI *pCreateDispatcherQueueController)(DispatcherQueueOptions, PDISPATCHERQUEUECONTROLLER *);
    IDispatcherQueueController *Controller = NULL;
    DispatcherQueueOptions Options;
    HRESULT hr;

    pCreateDispatcherQueueController = (void *)GetProcAddress(LoadLibraryW(L"CoreMessaging.dll"),
                                                              "CreateDispatcherQueueController");
    if (!pCreateDispatcherQueueController)
    {
        skip("CreateDispatcherQueueController is not available\n");
        return NULL;
    }
    Options.dwSize = sizeof(Options);
    Options.threadType = DQTYPE_THREAD_CURRENT;
    Options.apartmentType = DQTAT_COM_NONE;
    hr = pCreateDispatcherQueueController(Options, &Controller);
    ok(hr == S_OK, "CreateDispatcherQueueController returned %#lx\n", hr);
    return SUCCEEDED(hr) ? Controller : NULL;
}

static void
CheckWindowError(IDisplayInformationStaticsInterop *Interop, HWND Window, HRESULT Expected, const char *Case)
{
    IDisplayInformation *Sentinel = (IDisplayInformation *)(ULONG_PTR)0xdeadbeef;
    IDisplayInformation *Info = Sentinel;
    HRESULT hr;

    hr = IDisplayInformationStaticsInterop_GetForWindow(Interop, Window, &IID_IDisplayInformation, (void **)&Info);
    ok(hr == Expected, "GetForWindow %s returned %#lx, expected %#lx\n", Case, hr, Expected);
    ok(Info == Sentinel, "GetForWindow %s wrote %p\n", Case, Info);
    if (SUCCEEDED(hr) && Info && Info != Sentinel)
        IDisplayInformation_Release(Info);
}

struct window_test
{
    IDisplayInformationStaticsInterop *Interop;
    HWND Parent;
    HWND Child;
};

static DWORD WINAPI
TestOtherThread(void *Param)
{
    const struct window_test *Test = Param;
    IDispatcherQueueController *Controller;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "RoInitialize on the other thread returned %#lx\n", hr);
    if (FAILED(hr))
        return 0;

    CheckWindowError(Test->Interop, Test->Parent, HRESULT_FROM_WIN32(ERROR_WINDOW_OF_OTHER_THREAD), "other thread without a queue");
    Controller = CreateThreadQueue();
    if (Controller)
    {
        CheckWindowError(Test->Interop, Test->Parent, HRESULT_FROM_WIN32(ERROR_WINDOW_OF_OTHER_THREAD), "other thread");
        if (Test->Child)
            CheckWindowError(Test->Interop, Test->Child, HRESULT_FROM_WIN32(ERROR_WINDOW_OF_OTHER_THREAD), "other thread's child");
        IDispatcherQueueController_Release(Controller);
    }
    RoUninitialize();
    return 0;
}

START_TEST(DisplayInformationInterop)
{
    IDisplayInformationStaticsInterop *Interop = NULL;
    IDisplayInformationStatics *Statics = NULL;
    IDisplayInformation *Info = NULL, *WindowInfo = NULL, *Current = NULL;
    IInspectable *Inspectable = NULL;
    IDispatcherQueueController *Controller;
    HMONITOR Monitor;
    HSTRING Class;
    HWND hWnd;
    HRESULT hr;
    POINT Origin = { 0, 0 };

    pGetDpiForMonitor = (void *)GetProcAddress(LoadLibraryW(L"shcore.dll"), "GetDpiForMonitor");

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(hr == S_OK, "RoInitialize returned %#lx\n", hr);

    Class = CreateHString(L"Windows.Graphics.Display.DisplayInformation");
    hr = RoGetActivationFactory(Class, &IID_IDisplayInformationStaticsInterop, (void **)&Interop);
    ok(hr == S_OK, "RoGetActivationFactory IDisplayInformationStaticsInterop returned %#lx\n", hr);
    if (FAILED(hr))
    {
        WindowsDeleteString(Class);
        RoUninitialize();
        return;
    }

    hr = IDisplayInformationStaticsInterop_QueryInterface(Interop, &IID_IDisplayInformationStatics, (void **)&Statics);
    ok(hr == S_OK, "QueryInterface IDisplayInformationStatics returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDisplayInformationStatics_GetForCurrentView(Statics, &Current);
        trace("GetForCurrentView on a desktop thread returned %#lx, %p\n", hr, Current);
        if (Current)
            IDisplayInformation_Release(Current);
        IDisplayInformationStatics_Release(Statics);
    }

    Monitor = MonitorFromPoint(Origin, MONITOR_DEFAULTTOPRIMARY);
    hr = IDisplayInformationStaticsInterop_GetForMonitor(Interop, Monitor, &IID_IDisplayInformation, (void **)&Info);
    ok(hr == S_OK, "GetForMonitor returned %#lx\n", hr);
    ok(Info != NULL, "GetForMonitor returned no object\n");
    if (Info)
        TestInfo(Info, Monitor);

    hr = IDisplayInformationStaticsInterop_GetForMonitor(Interop, Monitor, &IID_IInspectable, (void **)&Inspectable);
    ok(hr == S_OK, "GetForMonitor IInspectable returned %#lx\n", hr);
    ok(Inspectable != NULL && (void *)Inspectable != (void *)Info, "second GetForMonitor returned %p, first %p\n",
       Inspectable, Info);
    if (Inspectable)
        IInspectable_Release(Inspectable);

    hWnd = CreateWindowExW(0, L"static", L"DisplayInformationInterop", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100,
                           NULL, NULL, NULL, NULL);
    ok(hWnd != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (hWnd)
    {
        struct window_test Test = {Interop, hWnd, NULL};
        HANDLE Thread;

        Test.Child = CreateWindowExW(0, L"static", NULL, WS_CHILD, 0, 0, 100, 50, hWnd, NULL, NULL, NULL);
        ok(Test.Child != NULL, "Creating a child window failed, error %lu\n", GetLastError());
        CheckWindowError(Interop, hWnd, E_NOTIMPL, "without a queue");
        if (Test.Child)
            CheckWindowError(Interop, Test.Child, HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_STYLE), "child without a queue");

        Thread = CreateThread(NULL, 0, TestOtherThread, &Test, 0, NULL);
        ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
        if (Thread)
        {
            WaitForSingleObject(Thread, INFINITE);
            CloseHandle(Thread);
        }

        Controller = CreateThreadQueue();
        if (Controller)
        {
            if (Test.Child)
                CheckWindowError(Interop, Test.Child, HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_STYLE), "child");
            WindowInfo = NULL;
            hr = IDisplayInformationStaticsInterop_GetForWindow(Interop, hWnd, &IID_IDisplayInformation, (void **)&WindowInfo);
            ok(hr == S_OK, "GetForWindow returned %#lx\n", hr);
            ok(WindowInfo != NULL, "GetForWindow returned no object\n");
            if (WindowInfo)
            {
                TestInfo(WindowInfo, MonitorFromWindow(hWnd, MONITOR_DEFAULTTONEAREST));
                IDisplayInformation_Release(WindowInfo);
            }
            IDispatcherQueueController_Release(Controller);
        }
        DestroyWindow(hWnd);
    }

    CheckWindowError(Interop, NULL, HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE), "NULL");
    CheckWindowError(Interop, (HWND)(ULONG_PTR)0xdead0, HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE), "invalid");
    Current = (IDisplayInformation *)(ULONG_PTR)0xdeadbeef;
    hr = IDisplayInformationStaticsInterop_GetForMonitor(Interop, NULL, &IID_IDisplayInformation, (void **)&Current);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_MONITOR_HANDLE), "GetForMonitor NULL returned %#lx\n", hr);
    ok(Current == (IDisplayInformation *)(ULONG_PTR)0xdeadbeef, "GetForMonitor NULL wrote %p\n", Current);
    Current = (IDisplayInformation *)(ULONG_PTR)0xdeadbeef;
    hr = IDisplayInformationStaticsInterop_GetForMonitor(Interop, (HMONITOR)(ULONG_PTR)0xdead0, &IID_IDisplayInformation,
                                                        (void **)&Current);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_MONITOR_HANDLE), "GetForMonitor invalid returned %#lx\n", hr);
    ok(Current == (IDisplayInformation *)(ULONG_PTR)0xdeadbeef, "GetForMonitor invalid wrote %p\n", Current);

    if (Info)
        IDisplayInformation_Release(Info);
    IDisplayInformationStaticsInterop_Release(Interop);
    WindowsDeleteString(Class);
    RoUninitialize();
}
