/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Report whether another session's global atom is visible and add one of this session
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <windows.h>
#include <stdio.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR commandLine, int show)
{
    WCHAR parentName[64], childName[64], doneName[80], eventName[96], report[MAX_PATH], text[192];
    DWORD session = MAXDWORD, written, findError, addError, stationError = 0;
    HWINSTA station;
    HANDLE file, done;
    ATOM child;
    int found, length;

    if (swscanf(commandLine, L"%63s %63s %63s %259s", parentName, childName, doneName, report) != 4)
        return 2;
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    station = OpenWindowStationW(L"WinSta0", FALSE, WINSTA_ACCESSGLOBALATOMS);
    if (!station || !SetProcessWindowStation(station))
        stationError = GetLastError();
    SetLastError(0);
    found = GlobalFindAtomW(parentName) != 0;
    findError = GetLastError();
    SetLastError(0);
    child = GlobalAddAtomW(childName);
    addError = GetLastError();
    length = _snwprintf(text, ARRAYSIZE(text), L"session %lu station %lu found %d error %lu added %d error %lu", session,
                        stationError, found, findError, child != 0, addError);
    file = CreateFileW(report, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return 3;
    WriteFile(file, text, length * sizeof(WCHAR), &written, NULL);
    CloseHandle(file);
    _snwprintf(eventName, ARRAYSIZE(eventName), L"Global\\%ls", doneName);
    eventName[ARRAYSIZE(eventName) - 1] = 0;
    done = OpenEventW(SYNCHRONIZE, FALSE, eventName);
    if (done)
    {
        WaitForSingleObject(done, 10000);
        CloseHandle(done);
    }
    if (child)
        GlobalDeleteAtom(child);
    return 0;
}
