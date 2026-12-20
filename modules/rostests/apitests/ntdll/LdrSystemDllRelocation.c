/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test loading user32 when its usual address is already in use
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CHILD_USER32_PRELOADED  0x100
#define CHILD_RESERVE_FAILED    0x101
#define CHILD_SAME_BASE         0x102
#define CHILD_NO_WINDOW_STATION 0x103

static
DWORD
RunChild(
    _In_ PVOID Base,
    _In_ SIZE_T Size)
{
    HMODULE User32;
    PVOID Reserved;
    HWINSTA (WINAPI *pGetProcessWindowStation)(VOID);

    if (GetModuleHandleW(L"user32.dll"))
        return CHILD_USER32_PRELOADED;

    Reserved = VirtualAlloc(Base, Size, MEM_RESERVE, PAGE_NOACCESS);
    if (Reserved != Base)
        return CHILD_RESERVE_FAILED;

    User32 = LoadLibraryW(L"user32.dll");
    if (!User32)
        return GetLastError();
    if ((PVOID)User32 == Base)
        return CHILD_SAME_BASE;

    pGetProcessWindowStation = (PVOID)GetProcAddress(User32, "GetProcessWindowStation");
    if (!pGetProcessWindowStation || !pGetProcessWindowStation())
        return CHILD_NO_WINDOW_STATION;

    return ERROR_SUCCESS;
}

START_TEST(LdrSystemDllRelocation)
{
    CHAR Path[MAX_PATH], CommandLine[MAX_PATH + 96];
    STARTUPINFOA StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    PIMAGE_NT_HEADERS NtHeaders;
    HMODULE User32;
    DWORD ExitCode = 0xFFFFFFFF;
    char **Arguments;
    int ArgumentCount;

    ArgumentCount = winetest_get_mainargs(&Arguments);
    if (ArgumentCount >= 5 && !strcmp(Arguments[2], "child"))
    {
        ExitProcess(RunChild((PVOID)(ULONG_PTR)_strtoui64(Arguments[3], NULL, 16),
                             (SIZE_T)_strtoui64(Arguments[4], NULL, 16)));
    }

    User32 = LoadLibraryW(L"user32.dll");
    ok(User32 != NULL, "user32.dll not loaded: %lu\n", GetLastError());
    if (!User32)
        return;
    NtHeaders = RtlImageNtHeader(User32);
    ok(NtHeaders != NULL, "user32.dll has no NT headers\n");
    if (!NtHeaders || !GetModuleFileNameA(NULL, Path, sizeof(Path)))
        return;

    StringCbPrintfA(CommandLine, sizeof(CommandLine), "\"%s\" LdrSystemDllRelocation child %Ix %lx", Path,
                    (ULONG_PTR)User32, NtHeaders->OptionalHeader.SizeOfImage);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(0, "CreateProcess failed: %lu\n", GetLastError());
        return;
    }
    CloseHandle(ProcessInfo.hThread);
    ok(WaitForSingleObject(ProcessInfo.hProcess, 30000) == WAIT_OBJECT_0, "child did not exit\n");
    GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode);
    CloseHandle(ProcessInfo.hProcess);

    if (ExitCode == CHILD_USER32_PRELOADED || ExitCode == CHILD_RESERVE_FAILED)
    {
        skip("child could not set up the conflict: 0x%lx\n", ExitCode);
        return;
    }
    ok(ExitCode == ERROR_SUCCESS, "loading user32 over a reserved range gave 0x%lx\n", ExitCode);
}
