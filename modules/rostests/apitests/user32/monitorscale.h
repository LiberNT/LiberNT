/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sets the scale of one monitor through the display configuration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

static const UINT MonitorScaleSteps[] = { 96, 120, 144, 168, 192, 216, 240, 288, 336, 384, 432, 480 };
static BOOL MonitorScaleTold;

static __inline LRESULT CALLBACK
MonitorScaleWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_DISPLAYCHANGE)
    {
        MonitorScaleTold = TRUE;
        PostMessageW(hWnd, WM_NULL, 0, 0);
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

/* The scale steps of a monitor count from the recommended scale, and the smallest one is always 100 % */
static __inline LONG
GetMonitorScaleSteps(HMONITOR Monitor, DISPLAYCONFIG_GET_SOURCE_DPI_SCALE *Get)
{
    DISPLAYCONFIG_SOURCE_DEVICE_NAME Name = { { 0 } };
    DISPLAYCONFIG_PATH_INFO Paths[16];
    DISPLAYCONFIG_MODE_INFO Modes[48];
    UINT32 PathCount = _countof(Paths), ModeCount = _countof(Modes), Index;
    MONITORINFOEXW Info = { sizeof(Info) };
    LONG Error;

    if (!GetMonitorInfoW(Monitor, (MONITORINFO *)&Info))
        return ERROR_INVALID_MONITOR_HANDLE;
    Error = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &PathCount, Paths, &ModeCount, Modes, NULL);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (Index = 0; Index < PathCount; Index++)
    {
        Name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        Name.header.size = sizeof(Name);
        Name.header.adapterId = Paths[Index].sourceInfo.adapterId;
        Name.header.id = Paths[Index].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&Name.header) != ERROR_SUCCESS || lstrcmpiW(Name.viewGdiDeviceName, Info.szDevice))
            continue;
        ZeroMemory(Get, sizeof(*Get));
        Get->header = Name.header;
        Get->header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_DPI_SCALE;
        Get->header.size = sizeof(*Get);
        return DisplayConfigGetDeviceInfo(&Get->header);
    }
    return ERROR_NOT_FOUND;
}

/* The windows hear of a scale after the call returned. WM_DISPLAYCHANGE is the last message of each change, also when
 * the scale stays the same, so the messages are dispatched until it arrives.
 * GetMessage does not return for a sent message, so the listener posts one */
static __inline LONG
SetMonitorScaleStep(const DISPLAYCONFIG_GET_SOURCE_DPI_SCALE *Get, INT Step)
{
    DISPLAYCONFIG_SET_SOURCE_DPI_SCALE Set = { { 0 } };
    WNDCLASSW Class = { 0 };
    HWND Listener;
    LONG Error;
    MSG Msg;

    Class.lpfnWndProc = MonitorScaleWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MonitorScaleListener";
    RegisterClassW(&Class);
    Listener = CreateWindowExW(0, Class.lpszClassName, NULL, WS_POPUP, 0, 0, 1, 1, NULL, NULL, Class.hInstance, NULL);
    if (Listener == NULL)
        return GetLastError();
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
    MonitorScaleTold = FALSE;
    Set.header = Get->header;
    Set.header.type = DISPLAYCONFIG_DEVICE_INFO_SET_SOURCE_DPI_SCALE;
    Set.header.size = sizeof(Set);
    Set.relativeScaleStep = Step;
    Error = DisplayConfigSetDeviceInfo(&Set.header);
    while (Error == ERROR_SUCCESS && !MonitorScaleTold && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    DestroyWindow(Listener);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    return Error;
}

static __inline UINT
LargestMonitorScale(HMONITOR Monitor)
{
    DISPLAYCONFIG_GET_SOURCE_DPI_SCALE Get;

    if (GetMonitorScaleSteps(Monitor, &Get) != ERROR_SUCCESS ||
        Get.maxRelativeScaleStep - Get.minRelativeScaleStep >= (INT)_countof(MonitorScaleSteps))
    {
        return 0;
    }
    return MonitorScaleSteps[Get.maxRelativeScaleStep - Get.minRelativeScaleStep];
}

static __inline BOOL
SetMonitorScale(HMONITOR Monitor, UINT Dpi)
{
    DISPLAYCONFIG_GET_SOURCE_DPI_SCALE Get;
    INT Step;

    if (GetMonitorScaleSteps(Monitor, &Get) != ERROR_SUCCESS)
        return FALSE;
    for (Step = 0; Get.minRelativeScaleStep + Step <= Get.maxRelativeScaleStep; Step++)
    {
        if (Step < (INT)_countof(MonitorScaleSteps) && MonitorScaleSteps[Step] == Dpi)
            return SetMonitorScaleStep(&Get, Get.minRelativeScaleStep + Step) == ERROR_SUCCESS;
    }
    return FALSE;
}
