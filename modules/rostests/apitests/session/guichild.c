/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Report whether a GUI process got a window station, a desktop and a window
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <windows.h>
#include <stdio.h>
#include "station_report.h"

int WINAPI wWinMain(HINSTANCE Instance, HINSTANCE Previous, LPWSTR CommandLine, int Show)
{
    STATION_REPORT Report = { 0 };
    WCHAR Nonce[STATION_NONCE_LENGTH + 1], Path[MAX_PATH], *End;
    ULONG_PTR Handle;
    DWORD Written;
    HANDLE File;
    HWND Window;
    BOOL Success;

    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(Show);
    UNREFERENCED_PARAMETER(StationEventName);
    if (!CommandLine || wcslen(CommandLine) < STATION_NONCE_LENGTH + 4 || CommandLine[STATION_NONCE_LENGTH] != L' ')
        return 1;
    lstrcpynW(Nonce, CommandLine, ARRAYSIZE(Nonce));
    Handle = (ULONG_PTR)_wcstoui64(CommandLine + STATION_NONCE_LENGTH + 1, &End, 16);
    if (*End != L' ')
        return 1;
    Report.Value[SV_INHERIT_TOKEN] = wcstoul(End + 1, &End, 16);
    if (End[0] != L' ' || !End[1] || End[2] != 0 || !StationReportPath(Path, Nonce, End[1]))
        return 1;

    Report.ProcessId = GetCurrentProcessId();
    Report.Value[SV_INHERIT_HANDLE] = (DWORD)Handle;
    Report.Value[SV_CHILD_STATION] = GetProcessWindowStation() != NULL;
    Report.Value[SV_CHILD_DESKTOP] = GetThreadDesktop(GetCurrentThreadId()) != NULL;
    Window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, NULL, NULL);
    Report.Value[SV_CHILD_WINDOW] = Window != NULL;
    if (Window)
        DestroyWindow(Window);
    Report.Stage = 1;
    Report.Sequence = 1;
    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return 1;
    Success = WriteFile(File, &Report, sizeof(Report), &Written, NULL) && Written == sizeof(Report);
    CloseHandle(File);
    return Success ? 0 : 1;
}
