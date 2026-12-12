/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for RmGetList
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <restartmanager.h>
#include <strsafe.h>

static DWORD GetFileUsers(LPCWSTR Path, UINT *Needed, RM_PROCESS_INFO *Info, UINT *Count)
{
    WCHAR Key[CCH_RM_SESSION_KEY + 1];
    DWORD Session, Reasons = 0, Error;

    Error = RmStartSession(&Session, 0, Key);
    ok(Error == ERROR_SUCCESS, "RmStartSession returned %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RmRegisterResources(Session, 1, &Path, 0, NULL, 0, NULL);
    ok(Error == ERROR_SUCCESS, "RmRegisterResources returned %lu\n", Error);
    if (Error == ERROR_SUCCESS)
        Error = RmGetList(Session, Needed, Count, Info, &Reasons);
    RmEndSession(Session);
    return Error;
}

START_TEST(RmGetList)
{
    WCHAR Path[MAX_PATH];
    PWSTR Slash;
    RM_PROCESS_INFO Info[8];
    UINT Needed, Count;
    HANDLE hFile;
    DWORD Error;

    if (!GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path)) || !(Slash = wcsrchr(Path, L'\\')))
    {
        skip("No module path\n");
        return;
    }
    StringCchCopyW(Slash + 1, ARRAYSIZE(Path) - (Slash + 1 - Path), L"RmGetList.tmp");

    hFile = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, CREATE_ALWAYS, 0, NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (hFile == INVALID_HANDLE_VALUE)
        return;

    /* A process holding the registered file open is affected */
    Needed = 0xdead;
    Count = 0;
    Error = GetFileUsers(Path, &Needed, NULL, &Count);
    ok(Error == ERROR_MORE_DATA, "RmGetList returned %lu\n", Error);
    ok(Needed == 1, "Needed = %u\n", Needed);

    Needed = 0xdead;
    Count = ARRAYSIZE(Info);
    Error = GetFileUsers(Path, &Needed, Info, &Count);
    ok(Error == ERROR_SUCCESS, "RmGetList returned %lu\n", Error);
    ok(Needed == 1, "Needed = %u\n", Needed);
    ok(Count == 1, "Count = %u\n", Count);
    if (Count >= 1)
        ok(Info[0].Process.dwProcessId == GetCurrentProcessId(), "Process %lu, expected %lu\n",
           Info[0].Process.dwProcessId, GetCurrentProcessId());

    /* Once the file is closed, nothing holds it */
    CloseHandle(hFile);
    Needed = 0xdead;
    Count = ARRAYSIZE(Info);
    Error = GetFileUsers(Path, &Needed, Info, &Count);
    ok(Error == ERROR_SUCCESS, "RmGetList returned %lu\n", Error);
    ok(Needed == 0, "Needed = %u\n", Needed);
    ok(Count == 0, "Count = %u\n", Count);

    DeleteFileW(Path);
}
