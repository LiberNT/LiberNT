/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Share display and desktop observations with the session API test.
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#pragma once

#define SESSION_REPORT_NONCE_LENGTH 32

typedef struct _SESSION_CHILD_REPORT
{
    DWORD SessionId;
    DWORD ConsoleId;
    DWORD ProcessId;
    DWORD Sequence;
    DWORD DeviceCount;
    DWORD RemoteCount;
    int Width;
    int Height;
    DWORD ModeWidth;
    DWORD ModeHeight;
    BOOL DesktopReady;
    DWORD DesktopError;
    BOOL ScreenReady;
    BOOL Drawn;
    WCHAR DeviceKey[128];
    DWORD StationHandle;
    DWORD DesktopHandle;
} SESSION_CHILD_REPORT;

static BOOL
ChildReportPath(WCHAR Path[MAX_PATH], PCWSTR Nonce)
{
    UINT Index, DirectoryLength;

    if (!Nonce || wcslen(Nonce) != SESSION_REPORT_NONCE_LENGTH)
        return FALSE;

    for (Index = 0; Index < SESSION_REPORT_NONCE_LENGTH; ++Index)
    {
        WCHAR Digit = Nonce[Index];

        if ((Digit < L'0' || Digit > L'9') && (Digit < L'a' || Digit > L'f'))
            return FALSE;
    }

    DirectoryLength = GetSystemWindowsDirectoryW(Path, MAX_PATH);
    if (!DirectoryLength || DirectoryLength >= MAX_PATH)
        return FALSE;

    return _snwprintf(Path + DirectoryLength,
                      MAX_PATH - DirectoryLength,
                      L"\\Temp\\session_child_%ls.bin",
                      Nonce) >= 0;
}
