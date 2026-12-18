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

#define MDT_EFFECTIVE_DPI 0

static HRESULT (WINAPI *pGetDpiForMonitor)(HMONITOR, int, UINT *, UINT *);

static void
TestAdvancedColor(IDisplayInformation *Info)
{
    IDisplayInformation5 *Info5 = NULL;
    IAdvancedColorInfo *Color = NULL;
    AdvancedColorKind Kind = -1;
    boolean Available;
    HSTRING Name = NULL;
    FLOAT Nits = -1;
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
        hr = IAdvancedColorInfo_GetRuntimeClassName(Color, &Name);
        ok(hr == S_OK, "AdvancedColorInfo GetRuntimeClassName returned %#lx\n", hr);
        if (hr == S_OK)
            ok_hstring(Name, L"Windows.Graphics.Display.AdvancedColorInfo");

        hr = IAdvancedColorInfo_get_CurrentAdvancedColorKind(Color, &Kind);
        ok(hr == S_OK, "get_CurrentAdvancedColorKind returned %#lx\n", hr);
        ok(Kind == AdvancedColorKind_StandardDynamicRange, "CurrentAdvancedColorKind is %d\n", Kind);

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
        ok(Nits == 80.0f, "SdrWhiteLevelInNits is %f\n", Nits);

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
    DEVMODEW Mode;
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
    ok(GetMonitorInfoW(Monitor, (MONITORINFO *)&MonitorInfo), "GetMonitorInfoW failed, error %lu\n", GetLastError());
    ZeroMemory(&Mode, sizeof(Mode));
    Mode.dmSize = sizeof(Mode);
    ok(EnumDisplaySettingsW(MonitorInfo.szDevice, ENUM_CURRENT_SETTINGS, &Mode), "EnumDisplaySettingsW failed\n");

    hr = IDisplayInformation_QueryInterface(Info, &IID_IDisplayInformation4, (void **)&Info4);
    ok(hr == S_OK, "QueryInterface IDisplayInformation4 returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDisplayInformation4_get_ScreenWidthInRawPixels(Info4, &Width);
        ok(hr == S_OK, "get_ScreenWidthInRawPixels returned %#lx\n", hr);
        hr = IDisplayInformation4_get_ScreenHeightInRawPixels(Info4, &Height);
        ok(hr == S_OK, "get_ScreenHeightInRawPixels returned %#lx\n", hr);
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

    hr = IDisplayInformation_get_CurrentOrientation(Info, &Orientation);
    ok(hr == S_OK, "get_CurrentOrientation returned %#lx\n", hr);
    if (Mode.dmDisplayOrientation == DMDO_DEFAULT && Mode.dmPelsWidth >= Mode.dmPelsHeight)
        ok(Orientation == DisplayOrientations_Landscape, "CurrentOrientation %d\n", Orientation);
    hr = IDisplayInformation_get_NativeOrientation(Info, &Orientation);
    ok(hr == S_OK, "get_NativeOrientation returned %#lx\n", hr);
    if (Mode.dmDisplayOrientation == DMDO_DEFAULT && Mode.dmPelsWidth >= Mode.dmPelsHeight)
        ok(Orientation == DisplayOrientations_Landscape, "NativeOrientation %d\n", Orientation);

    hr = IDisplayInformation_get_StereoEnabled(Info, &Stereo);
    trace("get_StereoEnabled returned %#lx, %d\n", hr, Stereo);

    TestAdvancedColor(Info);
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
        WindowInfo = NULL;
        hr = IDisplayInformationStaticsInterop_GetForWindow(Interop, hWnd, &IID_IDisplayInformation, (void **)&WindowInfo);
        ok(hr == E_NOTIMPL, "GetForWindow without a dispatcher queue returned %#lx\n", hr);
        ok(WindowInfo == NULL, "GetForWindow without a dispatcher queue returned %p\n", WindowInfo);
        if (WindowInfo)
            IDisplayInformation_Release(WindowInfo);

        Controller = CreateThreadQueue();
        if (Controller)
        {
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

    WindowInfo = (IDisplayInformation *)(ULONG_PTR)0xdeadbeef;
    hr = IDisplayInformationStaticsInterop_GetForWindow(Interop, NULL, &IID_IDisplayInformation, (void **)&WindowInfo);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE), "GetForWindow NULL returned %#lx\n", hr);
    ok(WindowInfo == (IDisplayInformation *)(ULONG_PTR)0xdeadbeef, "GetForWindow NULL wrote %p\n", WindowInfo);
    WindowInfo = (IDisplayInformation *)(ULONG_PTR)0xdeadbeef;
    hr = IDisplayInformationStaticsInterop_GetForWindow(Interop, (HWND)(ULONG_PTR)0xdead0, &IID_IDisplayInformation,
                                                       (void **)&WindowInfo);
    ok(hr == HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE), "GetForWindow invalid returned %#lx\n", hr);
    ok(WindowInfo == (IDisplayInformation *)(ULONG_PTR)0xdeadbeef, "GetForWindow invalid wrote %p\n", WindowInfo);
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
