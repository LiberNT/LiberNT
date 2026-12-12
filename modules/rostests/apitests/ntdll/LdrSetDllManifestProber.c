/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the x86 ABI of LdrSetDllManifestProber
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

#ifdef _M_IX86

static volatile ULONG_PTR EspBeforeCall;
static volatile ULONG_PTR EspAfterCall;

/* Repair esp because the broken one-word ABI leaves two argument words behind. */
static LONG_PTR
ProbeStdcall12(PVOID Function)
{
    EspBeforeCall = 0;
    EspAfterCall = 0;

#if defined(__GNUC__) || defined(__clang__)
    __asm__ volatile(
        "movl %%esp, %0\n\t"
        "pushl $0\n\t"
        "pushl $0\n\t"
        "pushl $0\n\t"
        "call *%2\n\t"
        "movl %%esp, %1\n\t"
        "movl %0, %%eax\n\t"
        "subl %1, %%eax\n\t"
        "addl %%eax, %%esp\n\t"
        : "+m"(EspBeforeCall), "+m"(EspAfterCall)
        : "r"(Function)
        : "eax", "cc", "memory");
#elif defined(_MSC_VER)
    __asm
    {
        mov ecx, Function
        mov EspBeforeCall, esp
        push 0
        push 0
        push 0
        call ecx
        mov EspAfterCall, esp
        mov eax, EspBeforeCall
        sub eax, EspAfterCall
        add esp, eax
    }
#else
#error Unsupported x86 compiler
#endif

    return (LONG_PTR)EspAfterCall - (LONG_PTR)EspBeforeCall;
}

static DWORD
RunProbeChild(VOID)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    FARPROC Function;
    LONG_PTR Delta;

    if (!Ntdll)
        return 2;

    Function = GetProcAddress(Ntdll, "LdrSetDllManifestProber");
    if (!Function)
        return 3;

    Delta = ProbeStdcall12((PVOID)Function);
    return Delta == 0 ? 0 : 8;
}

static VOID
RunParentTest(VOID)
{
    WCHAR Self[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo = { 0 };
    DWORD WaitResult, ExitCode = STILL_ACTIVE;
    HRESULT Result;

    ok(GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self)) != 0,
       "GetModuleFileNameW failed: %lu\n", GetLastError());
    Result = StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine),
                              L"\"%s\" LdrSetDllManifestProber probe", Self);
    ok(SUCCEEDED(Result), "the child command line is too long: 0x%lx\n", Result);
    if (FAILED(Result))
        return;

    ok(CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                      NULL, NULL, &StartupInfo, &ProcessInfo),
       "CreateProcessW failed: %lu\n", GetLastError());
    if (!ProcessInfo.hProcess)
        return;

    WaitResult = WaitForSingleObject(ProcessInfo.hProcess, 30000);
    ok(WaitResult == WAIT_OBJECT_0, "waiting for the probe child returned %lu\n", WaitResult);
    if (WaitResult == WAIT_OBJECT_0)
    {
        ok(GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode),
           "GetExitCodeProcess failed: %lu\n", GetLastError());
        ok(ExitCode == 0,
           "LdrSetDllManifestProber left esp unbalanced after a 12-byte call frame (child exit %lu)\n",
           ExitCode);
    }
    else
    {
        TerminateProcess(ProcessInfo.hProcess, 1);
        WaitForSingleObject(ProcessInfo.hProcess, 5000);
    }

    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

#endif /* _M_IX86 */

START_TEST(LdrSetDllManifestProber)
{
#ifdef _M_IX86
    int argc;
    char **argv;

    argc = winetest_get_mainargs(&argv);
    if (argc >= 3 && !strcmp(argv[2], "probe"))
    {
        DWORD ExitCode = RunProbeChild();

        NtTerminateProcess(NtCurrentProcess(), ExitCode);
        return;
    }

    RunParentTest();
#else
    skip("The argument-count ABI is observable only in an x86 build\n");
#endif
}
