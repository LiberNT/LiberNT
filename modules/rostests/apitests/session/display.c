/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Report what each desktop of a remote display session sees when the display is resized
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <windows.h>
#include <stdio.h>
#include "child_report.h"
#include "display_report.h"

BOOL WINAPI RegisterLogonProcess(DWORD dwProcessId, BOOL bRegister);

typedef struct _DESKTOP_WINDOW
{
    HDESK Desktop;
    HANDLE Ready;
    HANDLE Query;
    HANDLE Thread;
    HWND Window;
    DISPLAY_DESKTOP_REPORT *Report;
} DESKTOP_WINDOW;

static HANDLE StopEvent;
static DISPLAY_REPORT Report;
static WCHAR ReportPath[MAX_PATH];

static LRESULT CALLBACK
DisplayProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    DESKTOP_WINDOW *Context = (DESKTOP_WINDOW *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (Message == WM_DISPLAYCHANGE && Context)
    {
        Context->Report->Bits = (DWORD)wParam;
        Context->Report->Size = (DWORD)lParam;
        GetWindowRect(GetDesktopWindow(), &Context->Report->MessageRect);
        InterlockedIncrement(&Context->Report->Received);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
DisplayThread(PVOID Parameter)
{
    DESKTOP_WINDOW *Context = Parameter;
    HANDLE Events[2] = { StopEvent, Context->Query };
    MSG Message;
    DWORD Wait;

    if (!SetThreadDesktop(Context->Desktop))
    {
        SetEvent(Context->Ready);
        return 1;
    }
    Context->Window = CreateWindowW(L"SessionDisplayChange", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    if (Context->Window)
        SetWindowLongPtrW(Context->Window, GWLP_USERDATA, (LONG_PTR)Context);
    Context->Report->Window = Context->Window != NULL;
    SetEvent(Context->Ready);
    if (!Context->Window)
        return 1;
    for (;;)
    {
        Wait = MsgWaitForMultipleObjects(2, Events, FALSE, INFINITE, QS_ALLINPUT);
        if (Wait == WAIT_OBJECT_0 + 1)
        {
            GetWindowRect(GetDesktopWindow(), &Context->Report->QueriedRect);
            SetEvent(Context->Ready);
            continue;
        }
        if (Wait != WAIT_OBJECT_0 + 2)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    DestroyWindow(Context->Window);
    return 0;
}

static BOOL
StartDesktopWindow(DESKTOP_WINDOW *Context, DISPLAY_DESKTOP_REPORT *DesktopReport)
{
    Context->Report = DesktopReport;
    Context->Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context->Query = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!Context->Ready || !Context->Query)
        return FALSE;
    Context->Thread = CreateThread(NULL, 0, DisplayThread, Context, 0, NULL);
    if (!Context->Thread)
        return FALSE;
    WaitForSingleObject(Context->Ready, 5000);
    return Context->Window != NULL;
}

static VOID
QueryDesktop(DESKTOP_WINDOW *Context)
{
    if (!Context->Window)
        return;
    SetRectEmpty(&Context->Report->QueriedRect);
    SetEvent(Context->Query);
    WaitForSingleObject(Context->Ready, 5000);
}

static VOID
WaitForMessages(DESKTOP_WINDOW *Context, LONG Expected)
{
    DWORD Start = GetTickCount();

    while (Context->Window && Context->Report->Received < Expected && GetTickCount() - Start < 5000)
        Sleep(20);
    Sleep(1000);
}

static VOID
ObserveMode(VOID)
{
    DISPLAY_DEVICEW Device = { sizeof(Device) };
    DEVMODEW Mode = { 0 };
    DWORD Index;

    Report.RemoteCount = 0;
    for (Index = 0; EnumDisplayDevicesW(NULL, Index, &Device, 0); Index++)
    {
        if (wcsstr(Device.DeviceString, L"Remote Display"))
            Report.RemoteCount++;
        Device.cb = sizeof(Device);
    }
    Mode.dmSize = sizeof(Mode);
    if (!EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Mode))
        Mode.dmPelsWidth = Mode.dmPelsHeight = Mode.dmBitsPerPel = 0;
    Report.ModeWidth = Mode.dmPelsWidth;
    Report.ModeHeight = Mode.dmPelsHeight;
    Report.ModeBits = Mode.dmBitsPerPel;
    Mode.dmSize = sizeof(Mode);
    for (Index = 0; EnumDisplaySettingsW(NULL, Index, &Mode); Index++)
        Mode.dmSize = sizeof(Mode);
    Report.ModeCount = Index;
}

static VOID
WriteReport(DWORD Stage)
{
    HANDLE File;
    DWORD Written;

    Report.Stage = Stage;
    File = CreateFileW(ReportPath, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, &Report, sizeof(Report), &Written, NULL);
    CloseHandle(File);
}

static HANDLE
OpenStepEvent(VOID)
{
    WCHAR Name[64];
    HANDLE Event;
    DWORD Wait;

    DisplayStepEventName(Name, Report.SessionId);
    for (Wait = 0; Wait < 300; Wait++)
    {
        Event = OpenEventW(SYNCHRONIZE, FALSE, Name);
        if (Event)
            return Event;
        Sleep(100);
    }
    return NULL;
}

int WINAPI wWinMain(HINSTANCE Instance, HINSTANCE Previous, LPWSTR CommandLine, int Show)
{
    DESKTOP_WINDOW Desktops[DISPLAY_DESKTOPS] = { { 0 } };
    WNDCLASSW Class = { 0 };
    HWINSTA Station, OtherStation;
    HANDLE Step;
    DWORD Stage, Index;

    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(Show);
    Report.ProcessId = GetCurrentProcessId();
    if (!ProcessIdToSessionId(Report.ProcessId, &Report.SessionId) || !ChildReportPath(ReportPath, CommandLine))
        return 1;

    RegisterLogonProcess(Report.ProcessId, TRUE);
    StopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    if (!Station || !SetProcessWindowStation(Station))
        goto fail;
    Desktops[DISPLAY_INPUT].Desktop = CreateDesktopW(L"Default", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!Desktops[DISPLAY_INPUT].Desktop || !SetThreadDesktop(Desktops[DISPLAY_INPUT].Desktop) ||
        !SwitchDesktop(Desktops[DISPLAY_INPUT].Desktop))
        goto fail;
    Class.lpfnWndProc = DisplayProc;
    Class.lpszClassName = L"SessionDisplayChange";
    if (!RegisterClassW(&Class))
        goto fail;
    Desktops[DISPLAY_SECOND].Desktop = CreateDesktopW(L"SessionDisplayChange", NULL, NULL, 0, GENERIC_ALL, NULL);
    OtherStation = CreateWindowStationW(L"SessionDisplayChange", 0, WINSTA_ALL_ACCESS, NULL);
    if (!Desktops[DISPLAY_SECOND].Desktop || !OtherStation || !SetProcessWindowStation(OtherStation))
        goto fail;
    Desktops[DISPLAY_OTHER].Desktop = CreateDesktopW(L"SessionDisplayChange", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (!SetProcessWindowStation(Station) || !Desktops[DISPLAY_OTHER].Desktop)
        goto fail;
    for (Index = 0; Index < DISPLAY_DESKTOPS; Index++)
    {
        if (!StartDesktopWindow(&Desktops[Index], &Report.Desktop[Index]))
            goto fail;
    }
    Step = OpenStepEvent();
    if (!Step)
        goto fail;

    for (Stage = 1; Stage <= 5; Stage++)
    {
        switch (Stage)
        {
            case 2:
                WaitForMessages(&Desktops[DISPLAY_INPUT], 1);
                break;
            case 3:
                Report.Switched = SwitchDesktop(Desktops[DISPLAY_SECOND].Desktop);
                WaitForMessages(&Desktops[DISPLAY_SECOND], 1);
                break;
            case 4:
                WaitForMessages(&Desktops[DISPLAY_SECOND], 2);
                break;
            case 5:
                Report.Switched = SwitchDesktop(Desktops[DISPLAY_INPUT].Desktop);
                WaitForMessages(&Desktops[DISPLAY_INPUT], 2);
                Report.Switched = Report.Switched && SwitchDesktop(Desktops[DISPLAY_SECOND].Desktop);
                Sleep(1000);
                Report.Switched = Report.Switched && SwitchDesktop(Desktops[DISPLAY_INPUT].Desktop);
                Sleep(1000);
                break;
        }
        for (Index = 0; Index < DISPLAY_DESKTOPS; Index++)
            QueryDesktop(&Desktops[Index]);
        ObserveMode();
        WriteReport(Stage);
        if (WaitForSingleObject(Step, 60000) != WAIT_OBJECT_0)
            break;
    }
    SetEvent(StopEvent);
    for (;;)
        Sleep(1000);

fail:
    Report.Error = GetLastError();
    ObserveMode();
    WriteReport(MAXDWORD);
    for (;;)
        Sleep(1000);
}
