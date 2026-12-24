/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that the session's desktop compositor is started again after it exits
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <tlhelp32.h>

#define DWM_EXIT_WAIT_MS 2000
#define DWM_RESTART_WAIT_MS 3000

typedef HRESULT (WINAPI *PFN_DWM_IS_COMPOSITION_ENABLED)(BOOL *);
typedef HRESULT (WINAPI *PFN_DWM_FLUSH)(VOID);

static BOOL
IsComposed(_In_ PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled)
{
    BOOL Enabled = FALSE;

    return SUCCEEDED(IsCompositionEnabled(&Enabled)) && Enabled;
}

static DWORD
FindCompositor(_In_ DWORD SessionId, _In_ DWORD ExcludedId)
{
    PROCESSENTRY32W Entry;
    HANDLE Snapshot;
    DWORD Found = 0;
    DWORD ProcessSession;
    BOOL More;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    Entry.dwSize = sizeof(Entry);
    for (More = Process32FirstW(Snapshot, &Entry); More && Found == 0; More = Process32NextW(Snapshot, &Entry))
    {
        if (_wcsicmp(Entry.szExeFile, L"dwm.exe") == 0 &&
            Entry.th32ProcessID != ExcludedId &&
            ProcessIdToSessionId(Entry.th32ProcessID, &ProcessSession) &&
            ProcessSession == SessionId)
        {
            Found = Entry.th32ProcessID;
        }
    }
    CloseHandle(Snapshot);
    return Found;
}

START_TEST(dwm_restart)
{
    DWORD SessionId;
    DWORD Old;
    DWORD New = 0;
    DWORD Start;
    HANDLE Process;
    HMODULE DwmApi;
    PFN_DWM_IS_COMPOSITION_ENABLED IsCompositionEnabled;
    PFN_DWM_FLUSH Flush;
    BOOL Composed = FALSE;

    ok(ProcessIdToSessionId(GetCurrentProcessId(), &SessionId), "ProcessIdToSessionId failed with %lu\n", GetLastError());
    Old = FindCompositor(SessionId, 0);
    if (Old == 0)
    {
        skip("no dwm.exe in session %lu\n", SessionId);
        return;
    }
    Process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, Old);
    if (Process == NULL)
    {
        skip("dwm.exe %lu cannot be terminated (error %lu)\n", Old, GetLastError());
        return;
    }
    DwmApi = LoadLibraryW(L"dwmapi.dll");
    IsCompositionEnabled = DwmApi != NULL ? (PFN_DWM_IS_COMPOSITION_ENABLED)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    ok(IsCompositionEnabled != NULL, "no DwmIsCompositionEnabled\n");
    Flush = DwmApi != NULL ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    ok(Flush != NULL, "no DwmFlush\n");
    if (IsCompositionEnabled != NULL)
        ok(IsComposed(IsCompositionEnabled), "the desktop is not composed before dwm.exe %lu exits\n", Old);
    ok(TerminateProcess(Process, 1), "TerminateProcess failed with %lu\n", GetLastError());
    ok(WaitForSingleObject(Process, DWM_EXIT_WAIT_MS) == WAIT_OBJECT_0, "dwm.exe %lu did not exit\n", Old);
    CloseHandle(Process);

    Start = GetTickCount();
    New = FindCompositor(SessionId, Old);
    while (New == 0 && GetTickCount() - Start < DWM_RESTART_WAIT_MS)
    {
        Sleep(50);
        New = FindCompositor(SessionId, Old);
    }
    ok(New != 0, "no dwm.exe in session %lu %lu ms after %lu exited\n", SessionId, GetTickCount() - Start, Old);
    if (New != 0)
        trace("dwm.exe %lu replaced %lu after %lu ms\n", New, Old, GetTickCount() - Start);
    Process = New != 0 ? OpenProcess(SYNCHRONIZE, FALSE, New) : NULL;
    if (New != 0)
        ok(Process != NULL, "OpenProcess failed with %lu\n", GetLastError());
    if (IsCompositionEnabled != NULL && Process != NULL)
    {
        /* The compositor creates its Direct3D device first, for as long as the adapter needs */
        Composed = IsComposed(IsCompositionEnabled);
        while (!Composed && WaitForSingleObject(Process, 50) == WAIT_TIMEOUT)
            Composed = IsComposed(IsCompositionEnabled);
        ok(Composed, "dwm.exe %lu exited without composing the desktop\n", New);
        if (Composed && Flush != NULL)
            ok_hr(Flush(), S_OK);
    }
    if (Process != NULL)
        CloseHandle(Process);
    if (DwmApi != NULL)
        FreeLibrary(DwmApi);
}
