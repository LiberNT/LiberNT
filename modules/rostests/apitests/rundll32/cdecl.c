/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     rundll32 survives an entry point that leaves its arguments on the stack
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

#define TEST_KEY L"Software\\LiberNT Tests\\rundll32"
#define NOT_EXITED 0xffffffff

static DWORD
QueryTestValue(
    _In_ PCWSTR Name)
{
    DWORD Data = 0, Size = sizeof(Data);
    HKEY Key;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, TEST_KEY, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExW(Key, Name, NULL, NULL, (BYTE *)&Data, &Size) != ERROR_SUCCESS)
        Data = 0;
    RegCloseKey(Key);
    return Data;
}

START_TEST(cdecl)
{
    WCHAR System[MAX_PATH], Rundll32[MAX_PATH], Dll[MAX_PATH], Command[3 * MAX_PATH];
    PROCESS_INFORMATION Info;
    STARTUPINFOW Startup = { sizeof(Startup) };
    DWORD Code = NOT_EXITED;
    PWSTR Slash;

    GetSystemDirectoryW(System, ARRAYSIZE(System));
    StringCbPrintfW(Rundll32, sizeof(Rundll32), L"%ls\\rundll32.exe", System);
    GetModuleFileNameW(NULL, Dll, ARRAYSIZE(Dll));
    Slash = wcsrchr(Dll, L'\\');
    ok(Slash != NULL, "no directory in %ls\n", Dll);
    if (!Slash)
        return;
    StringCchCopyW(Slash + 1, ARRAYSIZE(Dll) - (Slash + 1 - Dll), L"rundll32_cdecl.dll");
    if (GetFileAttributesW(Dll) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%ls is missing\n", Dll);
        return;
    }

    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
    StringCbPrintfW(Command, sizeof(Command), L"\"%ls\" \"%ls\",CdeclEntry argument", Rundll32, Dll);
    if (!CreateProcessW(Rundll32, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(0, "CreateProcessW(%ls) failed: %lu\n", Command, GetLastError());
        return;
    }
    if (WaitForSingleObject(Info.hProcess, 15000) == WAIT_OBJECT_0)
        GetExitCodeProcess(Info.hProcess, &Code);
    else
        TerminateProcess(Info.hProcess, 1);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);

    ok(Code == 0, "exit code 0x%lx\n", Code);
    ok(QueryTestValue(L"Cdecl") == 1, "the entry point did not run\n");
    ok(QueryTestValue(L"Detach") == 1, "the DLL was unloaded with %lu instead of by FreeLibrary\n", QueryTestValue(L"Detach"));
    RegDeleteKeyW(HKEY_CURRENT_USER, TEST_KEY);
}
