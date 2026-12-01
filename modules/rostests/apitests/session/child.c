/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Report what a newly started session sees as its display and console
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <windows.h>
#include <stdio.h>
#include "child_report.h"

BOOL WINAPI RegisterLogonProcess(DWORD dwProcessId, BOOL bRegister);

static void ObserveDisplay(SESSION_CHILD_REPORT *report)
{
    DISPLAY_DEVICEW device = { sizeof(device) };
    DEVMODEW mode = { 0 };
    HDC screen = GetDC(NULL);
    DWORD index;

    report->ScreenReady = screen != NULL;
    report->Drawn = screen != NULL && SetPixel(screen, 1, 1, RGB(1, 2, 3)) != CLR_INVALID &&
                    GetPixel(screen, 1, 1) == RGB(1, 2, 3);
    report->DeviceCount = 0;
    report->RemoteCount = 0;
    report->DeviceKey[0] = 0;
    for (index = 0; EnumDisplayDevicesW(NULL, index, &device, 0); index++)
    {
        report->DeviceCount++;
        if (wcsstr(device.DeviceString, L"Remote Display"))
        {
            report->RemoteCount++;
            lstrcpynW(report->DeviceKey, device.DeviceKey, ARRAYSIZE(report->DeviceKey));
        }
        device.cb = sizeof(device);
    }
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode)) mode.dmPelsWidth = mode.dmPelsHeight = 0;
    report->ModeWidth = mode.dmPelsWidth;
    report->ModeHeight = mode.dmPelsHeight;
    report->Width = GetSystemMetrics(SM_CXSCREEN);
    report->Height = GetSystemMetrics(SM_CYSCREEN);
    report->ConsoleId = WTSGetActiveConsoleSessionId();
    if (screen) ReleaseDC(NULL, screen);
}

static VOID WriteReport(PCWSTR name, HDESK desktop, DWORD desktopError)
{
    DISPLAY_DEVICEW device = { sizeof(device) };
    WCHAR path[MAX_PATH], text[256];
    DEVMODEW mode = { 0 };
    HDC screen;
    DWORD session = 0, written, index;
    int devices = 0, remote = 0, disconnected = 0, length;
    HANDLE file;

    screen = GetDC(NULL);
    for (index = 0; EnumDisplayDevicesW(NULL, index, &device, 0); index++)
    {
        devices++;
        if (wcsstr(device.DeviceString, L"Remote Display")) remote++;
        if (wcsstr(device.DeviceString, L"Disconnected Display")) disconnected++;
        device.cb = sizeof(device);
    }
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode)) mode.dmPelsWidth = mode.dmPelsHeight = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    length = _snwprintf(text, ARRAYSIZE(text),
                        L"session %lu console %lu devices %d remote %d screen %dx%d mode %lux%lu desktop %d error %lu disconnected %d",
                        session, WTSGetActiveConsoleSessionId(), devices, remote,
                        GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                        mode.dmPelsWidth, mode.dmPelsHeight, desktop != NULL, desktopError, disconnected);
    if (screen) ReleaseDC(NULL, screen);
    GetWindowsDirectoryW(path, MAX_PATH);
    lstrcatW(path, name);
    file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    if (file != INVALID_HANDLE_VALUE)
    {
        WriteFile(file, text, length * sizeof(WCHAR), &written, NULL);
        CloseHandle(file);
    }
}

static DWORD WINAPI HoldExitDesktop(LPVOID parameter)
{
    HANDLE created = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Global\\LntDeskExitCreated");
    HANDLE close = OpenEventW(SYNCHRONIZE, FALSE, L"Global\\LntDeskExitClose");
    HDESK desktop;

    UNREFERENCED_PARAMETER(parameter);
    if (!created || !close) return 1;
    desktop = CreateDesktopW(L"LntRetirePauseExit", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!desktop) return 1;
    SetEvent(created);
    WaitForSingleObject(close, 60000);
    CloseDesktop(desktop);
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR commandLine, int show)
{
    SESSION_CHILD_REPORT report = { 0 };
    WCHAR path[MAX_PATH];
    HWINSTA station;
    HDESK desktop = NULL;
    HANDLE again, file;
    DWORD written;
    BOOL structured;

    report.ProcessId = GetCurrentProcessId();
    structured = ChildReportPath(path, commandLine);
    if (structured && !ProcessIdToSessionId(report.ProcessId, &report.SessionId))
        return 1;

    RegisterLogonProcess(report.ProcessId, TRUE);
    station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    if (station && SetProcessWindowStation(station))
        desktop = CreateDesktopW(L"Default", NULL, NULL, 0, GENERIC_ALL, NULL);
    report.DesktopReady = desktop && SetThreadDesktop(desktop) && SwitchDesktop(desktop);
    report.StationHandle = HandleToUlong(station);
    report.DesktopHandle = HandleToUlong(desktop);
    report.DesktopError = report.DesktopReady ? ERROR_SUCCESS : GetLastError();

    if (structured)
    {
        if ((file = OpenEventW(SYNCHRONIZE, FALSE, L"Global\\LntDeskExitHold")) != NULL)
        {
            CloseHandle(file);
            file = CreateThread(NULL, 0, HoldExitDesktop, NULL, 0, NULL);
            if (file) CloseHandle(file);
        }
        for (;;)
        {
            ObserveDisplay(&report);
            report.Sequence++;
            file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
            if (file != INVALID_HANDLE_VALUE)
            {
                WriteFile(file, &report, sizeof(report), &written, NULL);
                CloseHandle(file);
            }
            Sleep(250);
        }
    }

    again = OpenEventW(SYNCHRONIZE, FALSE, L"Global\\SessionChildAgain");
    WriteReport(L"\\Temp\\session_child.txt", desktop, report.DesktopError);
    if (again && WaitForSingleObject(again, 60000) == WAIT_OBJECT_0)
        WriteReport(L"\\Temp\\session_child2.txt", desktop, report.DesktopError);
    Sleep(INFINITE);
    return 0;
}
