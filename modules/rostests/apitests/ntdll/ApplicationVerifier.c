/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Application Verifier activation and heap-stop behavior tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <windows.h>
#include <wine/test.h>
#include <stdio.h>

#ifndef STATUS_ACCESS_VIOLATION
#define STATUS_ACCESS_VIOLATION ((DWORD)0xC0000005)
#endif
#ifndef STATUS_VERIFIER_STOP
#define STATUS_VERIFIER_STOP ((DWORD)0xC0000421)
#endif

#define AV_IFEO L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\"
#define AV_MODULE_PRESENT 10
#define AV_MODULE_ABSENT  11
#define AV_OVERFLOW_SURVIVED 30
#define AV_HPA_BIT_SET 40
#define AV_HPA_BIT_MISSING 41
#define AV_UNEXPECTED_STOP_DISPATCH 42
#define AV_FLG_HEAP_PAGE_ALLOCS 0x02000000
#define AV_TIMEOUT_RESULT ((DWORD)0xDEAD0001)

ULONG NTAPI RtlGetNtGlobalFlags(VOID);

static void
AvChildOverflow(void)
{
    HANDLE Heap = GetProcessHeap();
    volatile BYTE *Block;
    ULONG i;

    Block = (volatile BYTE *)HeapAlloc(Heap, 0, 16);
    if (!Block)
        ExitProcess(2);

    for (i = 0; i < 16; i++)
        Block[i] = (BYTE)i;

    /* A verifier-normal heap survives this write and stops on HeapFree;
     * a full page heap faults here with STATUS_ACCESS_VIOLATION. */
    Block[16] = 42;
    HeapFree(Heap, 0, (PVOID)Block);
    ExitProcess(AV_OVERFLOW_SURVIVED);
}

static void
AvChildClean(void)
{
    HANDLE Heap = GetProcessHeap();
    PVOID Block = HeapAlloc(Heap, 0, 32);

    if (Block)
    {
        memset(Block, 0x5a, 32);
        HeapFree(Heap, 0, Block);
    }
    ExitProcess(Block ? 0 : 2);
}

static void
AvChildModule(void)
{
    ExitProcess(GetModuleHandleW(L"verifier.dll") ? AV_MODULE_PRESENT : AV_MODULE_ABSENT);
}

static void
AvChildGlobalFlags(void)
{
    ExitProcess((RtlGetNtGlobalFlags() & AV_FLG_HEAP_PAGE_ALLOCS) ? AV_HPA_BIT_SET : AV_HPA_BIT_MISSING);
}

static LONG CALLBACK
AvVerifierStopVeh(EXCEPTION_POINTERS *ExceptionInfo)
{
    if (ExceptionInfo->ExceptionRecord->ExceptionCode == STATUS_VERIFIER_STOP)
        TerminateProcess(GetCurrentProcess(), AV_UNEXPECTED_STOP_DISPATCH);

    return EXCEPTION_CONTINUE_SEARCH;
}

static void
AvChildStopDispatch(void)
{
    AddVectoredExceptionHandler(1, AvVerifierStopVeh);
    AvChildOverflow();
}

static BOOL
AvWriteDword(HKEY Key, PCWSTR Name, DWORD Value)
{
    return RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value)) == ERROR_SUCCESS;
}

static DWORD
AvRunChild(PCWSTR ImagePath, PCWSTR Mode, BOOL Configure, DWORD GlobalFlag, const DWORD *VerifierFlags)
{
    WCHAR KeyName[MAX_PATH + 128];
    WCHAR CommandLine[MAX_PATH + 128];
    const WCHAR *ImageName;
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process = { 0 };
    HKEY Key = NULL;
    LONG Error;
    DWORD ExitCode = AV_TIMEOUT_RESULT;
    DWORD Wait;

    ImageName = wcsrchr(ImagePath, L'\\') ? wcsrchr(ImagePath, L'\\') + 1 : ImagePath;
    wcscpy(KeyName, AV_IFEO);
    wcscat(KeyName, ImageName);

    RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);

    if (Configure)
    {
        Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
        if (Error != ERROR_SUCCESS)
        {
            skip("Cannot configure IFEO for %ls, error %ld\n", ImageName, Error);
            return AV_TIMEOUT_RESULT;
        }

        if (!AvWriteDword(Key, L"GlobalFlag", GlobalFlag))
        {
            RegCloseKey(Key);
            RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
            skip("Cannot write IFEO GlobalFlag for %ls\n", ImageName);
            return AV_TIMEOUT_RESULT;
        }

        if (VerifierFlags && !AvWriteDword(Key, L"VerifierFlags", *VerifierFlags))
        {
            RegCloseKey(Key);
            RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
            skip("Cannot write IFEO VerifierFlags for %ls\n", ImageName);
            return AV_TIMEOUT_RESULT;
        }

        RegCloseKey(Key);
    }

    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" ApplicationVerifier %ls", ImagePath, Mode);
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcessW(%ls) failed, error %lu\n", CommandLine, GetLastError());
        if (Configure)
            RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
        return AV_TIMEOUT_RESULT;
    }

    Wait = WaitForSingleObject(Process.hProcess, 15000);
    if (Wait == WAIT_OBJECT_0)
    {
        if (!GetExitCodeProcess(Process.hProcess, &ExitCode))
        {
            ok(0, "GetExitCodeProcess failed, error %lu\n", GetLastError());
            ExitCode = AV_TIMEOUT_RESULT;
        }
    }
    else
    {
        ok(0, "child mode %ls did not exit, wait result 0x%lx\n", Mode, Wait);
        TerminateProcess(Process.hProcess, AV_TIMEOUT_RESULT);
    }

    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    if (Configure)
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);

    return ExitCode;
}

static void
AvExpectCase(PCWSTR ImagePath,
             PCWSTR Mode,
             BOOL Configure,
             DWORD GlobalFlag,
             const DWORD *VerifierFlags,
             DWORD Expected,
             PCSTR CaseName)
{
    DWORD ExitCode = AvRunChild(ImagePath, Mode, Configure, GlobalFlag, VerifierFlags);

    if (ExitCode == AV_TIMEOUT_RESULT)
    {
        skip("case %s could not run\n", CaseName);
        return;
    }

    ok(ExitCode == Expected,
       "case %s mode %ls exit 0x%08lx, expected 0x%08lx\n",
       CaseName, Mode, ExitCode, Expected);
}

START_TEST(ApplicationVerifier)
{
    WCHAR ImagePath[MAX_PATH];
    char **Argv;
    DWORD One = 1;

    if (winetest_get_mainargs(&Argv) >= 3)
    {
        if (!strcmp(Argv[2], "overflow"))
            AvChildOverflow();
        if (!strcmp(Argv[2], "clean"))
            AvChildClean();
        if (!strcmp(Argv[2], "module"))
            AvChildModule();
        if (!strcmp(Argv[2], "globalflags"))
            AvChildGlobalFlags();
        if (!strcmp(Argv[2], "stopdispatch"))
            AvChildStopDispatch();
    }

    if (!GetModuleFileNameW(NULL, ImagePath, ARRAYSIZE(ImagePath)))
    {
        skip("GetModuleFileNameW failed, error %lu\n", GetLastError());
        return;
    }

    /* Negative controls. */
    AvExpectCase(ImagePath, L"module", FALSE, 0, NULL, AV_MODULE_ABSENT, "baseline-module");
    AvExpectCase(ImagePath, L"overflow", FALSE, 0, NULL, AV_OVERFLOW_SURVIVED, "baseline-overflow");

    /* FLG_APPLICATION_VERIFIER: engine present, normal verifier heap reports corruption. */
    AvExpectCase(ImagePath, L"module", TRUE, 0x100, NULL, AV_MODULE_PRESENT, "av-module");
    AvExpectCase(ImagePath, L"globalflags", TRUE, 0x100, NULL, AV_HPA_BIT_SET, "av-globalflags");
    AvExpectCase(ImagePath, L"clean", TRUE, 0x100, NULL, 0, "av-clean");
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x100, NULL, STATUS_VERIFIER_STOP, "av-overflow");
    AvExpectCase(ImagePath, L"stopdispatch", TRUE, 0x100, NULL, STATUS_VERIFIER_STOP, "av-stop-no-exception-dispatch");

    /* VerifierFlags=1 requests full page heap even without the global page-heap bit. */
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x100, &One, STATUS_ACCESS_VIOLATION, "av-full-pageheap-overflow");

    /* FLG_HEAP_PAGE_ALLOCS alone activates the engine and uses full page heap. */
    AvExpectCase(ImagePath, L"module", TRUE, 0x02000000, NULL, AV_MODULE_PRESENT, "hpa-module");
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x02000000, NULL, STATUS_ACCESS_VIOLATION, "hpa-overflow");

    /* With both bits and default verifier flags, Windows arbitrates to the
     * verifier-normal heap: the overwrite succeeds and HeapFree raises the verifier stop. */
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x02000100, NULL, STATUS_VERIFIER_STOP, "av-hpa-arbitration-overflow");
}
