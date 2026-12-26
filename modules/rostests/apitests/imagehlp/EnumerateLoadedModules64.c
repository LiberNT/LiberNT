/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     EnumerateLoadedModules64 accepts both process handles and legacy process IDs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIN32_NO_STATUS
#include <apitest.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <winver.h>
#include <winternl.h>
#include <dbghelp.h>
#include <strsafe.h>

typedef struct _ENUMERATION_RESULT
{
    BOOL Success;
    DWORD Error;
    DWORD Count;
    DWORD BadEntries;
} ENUMERATION_RESULT, *PENUMERATION_RESULT;

static BOOL CALLBACK CountModule(PCSTR ModuleName, DWORD64 BaseOfDll, ULONG SizeOfDll, PVOID UserContext)
{
    PENUMERATION_RESULT Result = UserContext;

    if (ModuleName == NULL || BaseOfDll == 0 || SizeOfDll == 0)
        Result->BadEntries++;
    Result->Count++;
    return TRUE;
}

static VOID CountFor(HANDLE Process, PENUMERATION_RESULT Result)
{
    ZeroMemory(Result, sizeof(*Result));
    SetLastError(0xdeadbeef);
    Result->Success = EnumerateLoadedModules64(Process, CountModule, Result);
    Result->Error = GetLastError();
}

static VOID ExpectGoodEnumeration(HANDLE Process, PCSTR Name, PENUMERATION_RESULT Result)
{
    CountFor(Process, Result);
    ok(Result->Success, "%s: enumeration failed with 0x%lx\n", Name, Result->Error);
    ok(Result->Count != 0, "%s: no modules\n", Name);
    ok(Result->BadEntries == 0, "%s: %lu malformed entries\n", Name, Result->BadEntries);
}

static VOID ExpectFailure(HANDLE Process, PCSTR Name, DWORD ExpectedError)
{
    ENUMERATION_RESULT Result;

    CountFor(Process, &Result);
    ok(!Result.Success, "%s: enumeration unexpectedly succeeded with %lu modules\n", Name, Result.Count);
    ok(Result.Count == 0, "%s: failure enumerated %lu modules\n", Name, Result.Count);
    ok(Result.Error == ExpectedError, "%s: error 0x%lx, expected 0x%lx\n", Name, Result.Error, ExpectedError);
}

static VOID TestInvalidInputs(VOID)
{
    ExpectFailure(NULL, "NULL", STATUS_INVALID_HANDLE);
    ExpectFailure((HANDLE)0, "zero", STATUS_INVALID_HANDLE);
    ExpectFailure(UlongToHandle(1), "process id one", STATUS_INVALID_CID);

    if (sizeof(HANDLE) > sizeof(DWORD))
    {
        ExpectFailure(UlongToHandle(MAXDWORD), "maximum dword on a wide handle", STATUS_INVALID_CID);
        ExpectFailure((HANDLE)((ULONG_PTR)MAXDWORD + 1), "first handle above the legacy id range", STATUS_INVALID_CID);
    }
}

static VOID TestCurrentProcess(VOID)
{
    DWORD Pid = GetCurrentProcessId();
    ENUMERATION_RESULT HandleResult;
    ENUMERATION_RESULT LegacyPidResult;
    ENUMERATION_RESULT PseudoResult;
    HANDLE Process;

    Process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, Pid);
    ok(Process != NULL, "OpenProcess error %lu\n", GetLastError());
    if (!Process)
        return;

    ExpectGoodEnumeration(Process, "process handle", &HandleResult);
    CloseHandle(Process);

    ExpectGoodEnumeration(UlongToHandle(Pid), "legacy process id", &LegacyPidResult);
    ExpectGoodEnumeration(GetCurrentProcess(), "current-process pseudo-handle", &PseudoResult);

    ok(LegacyPidResult.Count == HandleResult.Count,
       "counts differ: handle %lu, process id %lu\n", HandleResult.Count, LegacyPidResult.Count);
    ok(PseudoResult.Count == HandleResult.Count,
       "counts differ: handle %lu, pseudo-handle %lu\n", HandleResult.Count, PseudoResult.Count);

    if (sizeof(HANDLE) == sizeof(DWORD))
    {
        ENUMERATION_RESULT MaximumResult;

        ExpectGoodEnumeration(UlongToHandle(MAXDWORD), "maximum dword pseudo-handle", &MaximumResult);
        ok(MaximumResult.Count == HandleResult.Count,
           "counts differ: handle %lu, maximum dword pseudo-handle %lu\n", HandleResult.Count, MaximumResult.Count);
    }
}

static VOID TestWow64Child(VOID)
{
    WCHAR Path[MAX_PATH];
    WCHAR CommandLine[MAX_PATH + 32];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    ENUMERATION_RESULT HandleResult;
    ENUMERATION_RESULT LegacyPidResult;
    DWORD Options;
    DWORD Wait;
    DWORD Retry;
    UINT Length;
    BOOL Wow64 = FALSE;

    if (sizeof(HANDLE) < 8)
    {
        skip("Only a native 64-bit process creates this WoW64 child\n");
        return;
    }

    Length = GetSystemWow64DirectoryW(Path, ARRAYSIZE(Path));
    if (Length == 0 || Length >= ARRAYSIZE(Path) - 16)
    {
        skip("No SysWOW64 directory (%lu)\n", GetLastError());
        return;
    }
    StringCchCatW(Path, ARRAYSIZE(Path), L"\\cmd.exe");
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("No 32-bit cmd.exe\n");
        return;
    }
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\" /c pause", Path);

    if (!CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, CREATE_SUSPENDED,
                        NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
        return;
    }

    ok(IsWow64Process(ProcessInfo.hProcess, &Wow64), "IsWow64Process failed with %lu\n", GetLastError());
    ok(Wow64 == TRUE, "Wow64 = %d\n", Wow64);

    ResumeThread(ProcessInfo.hThread);

    Options = SymGetOptions();
    SymSetOptions(Options | SYMOPT_INCLUDE_32BIT_MODULES);
    for (Retry = 0; Retry < 100; Retry++)
    {
        CountFor(ProcessInfo.hProcess, &HandleResult);
        CountFor(UlongToHandle(ProcessInfo.dwProcessId), &LegacyPidResult);
        if (HandleResult.Success && LegacyPidResult.Success)
            break;
        Sleep(50);
    }
    SymSetOptions(Options);

    ok(HandleResult.Success, "WoW64 child process handle: enumeration failed with 0x%lx\n", HandleResult.Error);
    ok(HandleResult.Count != 0, "WoW64 child process handle: no modules\n");
    ok(HandleResult.BadEntries == 0, "WoW64 child process handle: %lu malformed entries\n", HandleResult.BadEntries);
    ok(LegacyPidResult.Success, "WoW64 child legacy process id: enumeration failed with 0x%lx\n", LegacyPidResult.Error);
    ok(LegacyPidResult.Count != 0, "WoW64 child legacy process id: no modules\n");
    ok(LegacyPidResult.BadEntries == 0, "WoW64 child legacy process id: %lu malformed entries\n", LegacyPidResult.BadEntries);
    ok(LegacyPidResult.Count == HandleResult.Count,
       "WoW64 counts differ: handle %lu, process id %lu\n", HandleResult.Count, LegacyPidResult.Count);

    TerminateProcess(ProcessInfo.hProcess, 1);
    Wait = WaitForSingleObject(ProcessInfo.hProcess, 10000);
    ok(Wait == WAIT_OBJECT_0, "WoW64 child wait returned %lu\n", Wait);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

START_TEST(EnumerateLoadedModules64)
{
    TestCurrentProcess();
    TestInvalidInputs();
    TestWow64Child();
}
