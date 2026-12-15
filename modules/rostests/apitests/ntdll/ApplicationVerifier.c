/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Application Verifier activation and heap-stop behavior tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <windows.h>
#include <wine/test.h>
#include <stdio.h>
#include <string.h>

#ifndef STATUS_ACCESS_VIOLATION
#define STATUS_ACCESS_VIOLATION ((DWORD)0xC0000005)
#endif
#ifndef STATUS_VERIFIER_STOP
#define STATUS_VERIFIER_STOP ((DWORD)0xC0000421)
#endif
#ifndef STATUS_DLL_INIT_FAILED
#define STATUS_DLL_INIT_FAILED ((DWORD)0xC0000142)
#endif
#ifndef STATUS_HEAP_CORRUPTION
#define STATUS_HEAP_CORRUPTION ((DWORD)0xC0000374)
#endif

#define AV_IFEO L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\"
#define AV_MODULE_PRESENT 10
#define AV_MODULE_ABSENT  11
#define AV_OVERFLOW_SURVIVED 30
#define AV_HPA_BIT_SET 40
#define AV_HPA_BIT_MISSING 41
#define AV_UNEXPECTED_STOP_DISPATCH 42
#define AV_MODULE_PATH_SYSTEM32 50
#define AV_MODULE_PATH_SYSWOW64 51
#define AV_MODULE_PATH_OTHER 52
#define AV_MODULE_PATH_QUERY_FAILED 53
#define AV_CONFIGURE_STRING_GLOBALFLAG 2
#define AV_CONFIGURE_NO_GLOBALFLAG 4
#define AV_FLG_HEAP_PAGE_ALLOCS 0x02000000
#define AV_SYSTEM_FLAGS_INFORMATION 9
#ifndef SE_DEBUG_PRIVILEGE
#define SE_DEBUG_PRIVILEGE 20
#endif
#define AV_TIMEOUT_RESULT ((DWORD)0xDEAD0001)

ULONG NTAPI RtlGetNtGlobalFlags(VOID);
LONG NTAPI NtQuerySystemInformation(ULONG SystemInformationClass, PVOID SystemInformation, ULONG SystemInformationLength, PULONG ReturnLength);
LONG NTAPI NtSetSystemInformation(ULONG SystemInformationClass, PVOID SystemInformation, ULONG SystemInformationLength);
BOOL extract_resource(const WCHAR *Filename, LPCWSTR ResourceName);
LONG NTAPI RtlAdjustPrivilege(ULONG Privilege, BOOLEAN Enable, BOOLEAN CurrentThread, PBOOLEAN Enabled);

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

static BOOL
AvPathEqualsNoCase(PCWSTR LeftPath, PCWSTR RightPath)
{
    SIZE_T Length = wcslen(LeftPath);
    SIZE_T Index;

    if (Length != wcslen(RightPath))
        return FALSE;

    for (Index = 0; Index < Length; Index++)
    {
        WCHAR Left = LeftPath[Index];
        WCHAR Right = RightPath[Index];

        if (Left >= L'A' && Left <= L'Z')
            Left += L'a' - L'A';
        if (Right >= L'A' && Right <= L'Z')
            Right += L'a' - L'A';
        if (Left != Right)
            return FALSE;
    }

    return TRUE;
}

static void
AvChildModulePath(void)
{
    WCHAR ModulePath[MAX_PATH];
    WCHAR ExpectedPath[MAX_PATH];
    HMODULE Module = GetModuleHandleW(L"verifier.dll");
    BOOL Wow64 = FALSE;

    if (!Module)
        ExitProcess(AV_MODULE_ABSENT);
    if (!GetModuleFileNameW(Module, ModulePath, ARRAYSIZE(ModulePath)))
        ExitProcess(AV_MODULE_PATH_QUERY_FAILED);
    if (!IsWow64Process(GetCurrentProcess(), &Wow64))
        Wow64 = FALSE;
    if ((Wow64 && !GetSystemWow64DirectoryW(ExpectedPath, ARRAYSIZE(ExpectedPath))) ||
        (!Wow64 && !GetSystemDirectoryW(ExpectedPath, ARRAYSIZE(ExpectedPath))) ||
        wcslen(ExpectedPath) + wcslen(L"\\verifier.dll") >= ARRAYSIZE(ExpectedPath))
    {
        ExitProcess(AV_MODULE_PATH_QUERY_FAILED);
    }
    wcscat(ExpectedPath, L"\\verifier.dll");
    if (!AvPathEqualsNoCase(ModulePath, ExpectedPath))
        ExitProcess(AV_MODULE_PATH_OTHER);
    ExitProcess(Wow64 ? AV_MODULE_PATH_SYSWOW64 : AV_MODULE_PATH_SYSTEM32);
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

static BOOL
AvQueryKernelGlobalFlags(ULONG *Flags)
{
    ULONG ReturnLength = 0;

    *Flags = 0;
    return NtQuerySystemInformation(AV_SYSTEM_FLAGS_INFORMATION,
                                    Flags,
                                    sizeof(*Flags),
                                    &ReturnLength) >= 0 &&
           ReturnLength == sizeof(*Flags);
}

static BOOL
AvSetKernelGlobalFlags(ULONG Flags)
{
    ULONG Input = Flags;
    ULONG Actual = 0;

    if (NtSetSystemInformation(AV_SYSTEM_FLAGS_INFORMATION, &Input, sizeof(Input)) < 0)
        return FALSE;

    return AvQueryKernelGlobalFlags(&Actual) &&
           ((Actual ^ Flags) & AV_FLG_HEAP_PAGE_ALLOCS) == 0;
}

static BOOL
AvEnableDebugPrivilege(VOID)
{
    BOOLEAN Enabled = FALSE;

    return RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &Enabled) >= 0;
}

static DWORD
AvRunChild(PCWSTR ImagePath, PCWSTR Mode, DWORD Configure, DWORD GlobalFlag, const DWORD *VerifierFlags, PCWSTR VerifierDlls)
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

        if (Configure & AV_CONFIGURE_STRING_GLOBALFLAG)
        {
            WCHAR GlobalFlagText[16];

            swprintf(GlobalFlagText, ARRAYSIZE(GlobalFlagText), L"0x%08lx", GlobalFlag);
            if (RegSetValueExW(Key, L"GlobalFlag", 0, REG_SZ,
                               (const BYTE *)GlobalFlagText,
                               (DWORD)(wcslen(GlobalFlagText) + 1) * sizeof(WCHAR)) != ERROR_SUCCESS)
            {
                RegCloseKey(Key);
                RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
                skip("Cannot write string IFEO GlobalFlag for %ls\n", ImageName);
                return AV_TIMEOUT_RESULT;
            }
        }
        else if (!(Configure & AV_CONFIGURE_NO_GLOBALFLAG) &&
                 !AvWriteDword(Key, L"GlobalFlag", GlobalFlag))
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

        if (VerifierDlls &&
            RegSetValueExW(Key, L"VerifierDlls", 0, REG_SZ,
                           (const BYTE *)VerifierDlls,
                           (DWORD)(wcslen(VerifierDlls) + 1) * sizeof(WCHAR)) != ERROR_SUCCESS)
        {
            RegCloseKey(Key);
            RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
            skip("Cannot write IFEO VerifierDlls for %ls\n", ImageName);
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

static DWORD WINAPI
AvProviderMarkerThread(PVOID Parameter)
{
    (void)Parameter;
    return 0;
}

static void
AvChildProvider(BOOL CreateMarkerThread)
{
    HANDLE Thread;

    if (!CreateMarkerThread)
        ExitProcess(0);

    Thread = CreateThread(NULL, 0, AvProviderMarkerThread, NULL, 0, NULL);
    if (!Thread)
        ExitProcess(2);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ExitProcess(0);
}

static BOOL
AvReadProviderLog(PSTR Buffer, DWORD Capacity, DWORD *Length)
{
    HANDLE File;
    DWORD ReadLength = 0;
    BOOL Success = FALSE;

    *Length = 0;
    Buffer[0] = 0;
    File = CreateFileA("C:\\avrf-provider-test.log", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    if (ReadFile(File, Buffer, Capacity - 1, &ReadLength, NULL))
    {
        Buffer[ReadLength] = 0;
        *Length = ReadLength;
        Success = TRUE;
    }

    CloseHandle(File);
    return Success;
}

static BOOL
AvExtractProviderDll(PCWSTR SystemDirectory, PCWSTR FileName, ULONG ResourceId)
{
    WCHAR FilePath[MAX_PATH];

    if (wcslen(SystemDirectory) + 1 + wcslen(FileName) >= ARRAYSIZE(FilePath))
        return FALSE;

    wcscpy(FilePath, SystemDirectory);
    wcscat(FilePath, L"\\");
    wcscat(FilePath, FileName);
    DeleteFileW(FilePath);
    return extract_resource(FilePath, (LPCWSTR)(ULONG_PTR)ResourceId);
}

static BOOL
AvExtractProviderDlls(VOID)
{
    WCHAR SystemDirectory[MAX_PATH];
    BOOL Wow64 = FALSE;
    UINT Length;

    if (IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64)
        Length = GetSystemWow64DirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory));
    else
        Length = GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory));

    if (!Length || Length >= ARRAYSIZE(SystemDirectory))
    {
        skip("cannot query the system directory, error %lu\n", GetLastError());
        return FALSE;
    }

    if (!AvExtractProviderDll(SystemDirectory, L"avrfap1.dll", 106) ||
        !AvExtractProviderDll(SystemDirectory, L"avrfap2.dll", 107) ||
        !AvExtractProviderDll(SystemDirectory, L"avrfaf4.dll", 108) ||
        !AvExtractProviderDll(SystemDirectory, L"avrfa1.dll", 109))
    {
        skip("cannot extract verifier-provider test DLLs\n");
        return FALSE;
    }

    return TRUE;
}

static VOID
AvDeleteProviderDlls(VOID)
{
    WCHAR SystemDirectory[MAX_PATH];
    WCHAR FilePath[MAX_PATH];
    static PCWSTR Names[] = { L"avrfap1.dll", L"avrfap2.dll", L"avrfaf4.dll", L"avrfa1.dll" };
    BOOL Wow64 = FALSE;
    UINT Length;
    ULONG Index;

    if (IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64)
        Length = GetSystemWow64DirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory));
    else
        Length = GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory));
    if (!Length || Length >= ARRAYSIZE(SystemDirectory))
        return;

    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        if (wcslen(SystemDirectory) + 1 + wcslen(Names[Index]) >= ARRAYSIZE(FilePath))
            continue;
        wcscpy(FilePath, SystemDirectory);
        wcscat(FilePath, L"\\");
        wcscat(FilePath, Names[Index]);
        DeleteFileW(FilePath);
    }
}

static void
AvExpectProviderCase(PCWSTR ImagePath,
                     PCWSTR Mode,
                     DWORD GlobalFlag,
                     PCWSTR VerifierDlls,
                     DWORD ExpectedExit,
                     PCSTR ExpectedLog,
                     PCSTR CaseName)
{
    CHAR Log[512];
    DWORD LogLength = 0;
    DWORD ExitCode;

    DeleteFileA("C:\\avrf-provider-test.log");
    ExitCode = AvRunChild(ImagePath, Mode, TRUE, GlobalFlag, NULL, VerifierDlls);
    if (ExitCode == AV_TIMEOUT_RESULT)
    {
        skip("case %s could not run\n", CaseName);
        DeleteFileA("C:\\avrf-provider-test.log");
        return;
    }
    ok(ExitCode == ExpectedExit,
       "case %s mode %ls exit 0x%08lx, expected 0x%08lx\n",
       CaseName, Mode, ExitCode, ExpectedExit);

    if (!AvReadProviderLog(Log, sizeof(Log), &LogLength))
    {
        Log[0] = 0;
        LogLength = 0;
    }
    DeleteFileA("C:\\avrf-provider-test.log");

    ok(strcmp(Log, ExpectedLog) == 0,
       "case %s provider log length %lu is \"%s\", expected \"%s\"\n",
       CaseName, LogLength, Log, ExpectedLog);
}

static void
AvRunProviderCases(PCWSTR ImagePath)
{
    WCHAR SystemDirectory[MAX_PATH];
    WCHAR FullProviderPath[MAX_PATH];
    BOOL Wow64 = FALSE;
    UINT Length;

    if (!AvExtractProviderDlls())
        return;

    if (IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64)
        Length = GetSystemWow64DirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory));
    else
        Length = GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory));
    if (!Length || Length >= ARRAYSIZE(SystemDirectory))
    {
        skip("cannot query the provider system directory, error %lu\n", GetLastError());
        AvDeleteProviderDlls();
        return;
    }
    swprintf(FullProviderPath, ARRAYSIZE(FullProviderPath), L"%ls\\avrfap1.dll", SystemDirectory);

    AvExpectProviderCase(ImagePath, L"provider", 0x100, L"avrfap1.dll", 0,
                         "1V\n1A\n1D\n", "provider-single-attach");
    AvExpectProviderCase(ImagePath, L"providerthread", 0x100, L"avrfap1.dll", 0,
                         "1V\n1A\n1T\n1t\n1D\n", "provider-thread-notifications");
    AvExpectProviderCase(ImagePath, L"provider", 0x100, L"avrfap1", 0,
                         "1V\n1A\n1D\n", "provider-no-extension");
    AvExpectProviderCase(ImagePath, L"provider", 0x100, FullProviderPath, STATUS_DLL_INIT_FAILED,
                         "", "provider-full-path-rejected");
    AvExpectProviderCase(ImagePath, L"provider", 0x100, L"avrfap1.dll avrfap2.dll", 0,
                         "1V\n2V\n1A\n2A\n2D\n1D\n", "provider-two-phase-order");
    AvExpectProviderCase(ImagePath, L"provider", 0x100, L"avrfap2.dll avrfap1.dll", 0,
                         "2V\n1V\n2A\n1A\n1D\n2D\n", "provider-two-phase-reverse");
    AvExpectProviderCase(ImagePath, L"provider", 0x100, L"avrfap1.dll avrf-missing-provider.dll", STATUS_DLL_INIT_FAILED,
                         "1V\n", "provider-missing-last-no-attach");
    AvExpectProviderCase(ImagePath, L"provider", 0x100, L"avrfap1.dll avrfaf4.dll", STATUS_DLL_INIT_FAILED,
                         "1V\nFV\n", "provider-fail4-last-no-attach");
    AvExpectProviderCase(ImagePath, L"provider", 0x100, L"avrfap1.dll avrfa1.dll", STATUS_DLL_INIT_FAILED,
                         "1V\nAV\n1A\nAA\n", "provider-attachfail-last");
    AvExpectProviderCase(ImagePath, L"provider", 0x100, L"avrfa1.dll avrfap1.dll", STATUS_DLL_INIT_FAILED,
                         "AV\n1V\nAA\n", "provider-attachfail-first");
    AvExpectProviderCase(ImagePath, L"provider", 0x02000000, L"avrfap1.dll", 0,
                         "", "provider-hpa-only-ignored");

    AvDeleteProviderDlls();
}

static void
AvExpectCase(PCWSTR ImagePath,
             PCWSTR Mode,
             DWORD Configure,
             DWORD GlobalFlag,
             const DWORD *VerifierFlags,
             PCWSTR VerifierDlls,
             DWORD Expected,
             PCSTR CaseName)
{
    DWORD ExitCode = AvRunChild(ImagePath, Mode, Configure, GlobalFlag, VerifierFlags, VerifierDlls);

    if (ExitCode == AV_TIMEOUT_RESULT)
    {
        skip("case %s could not run\n", CaseName);
        return;
    }

    ok(ExitCode == Expected,
       "case %s mode %ls exit 0x%08lx, expected 0x%08lx\n",
       CaseName, Mode, ExitCode, Expected);
}

static void
AvExpectOrdinaryOverflowCase(PCWSTR ImagePath,
                             DWORD Configure,
                             DWORD GlobalFlag,
                             const DWORD *VerifierFlags,
                             PCSTR CaseName)
{
    DWORD ExitCode = AvRunChild(ImagePath, L"overflow", Configure, GlobalFlag, VerifierFlags, NULL);

    if (ExitCode == AV_TIMEOUT_RESULT)
    {
        skip("case %s could not run\n", CaseName);
        return;
    }

    /* One byte past the allocation has no layout contract; survival and heap corruption are both ordinary outcomes. */
    ok(ExitCode == AV_OVERFLOW_SURVIVED || ExitCode == STATUS_HEAP_CORRUPTION,
       "case %s ordinary overflow exit 0x%08lx, expected 0x%08lx or 0x%08lx\n",
       CaseName, ExitCode, (DWORD)AV_OVERFLOW_SURVIVED, (DWORD)STATUS_HEAP_CORRUPTION);
}

static void
AvRunSystemWideCases(PCWSTR ImagePath)
{
    ULONG OriginalFlags = 0;
    DWORD Two = 2;
    DWORD FastFill = 0x8000;

    if (!AvQueryKernelGlobalFlags(&OriginalFlags) || !AvEnableDebugPrivilege())
    {
        skip("system-wide hpa cases need kernel global-flag access and SeDebugPrivilege\n");
        return;
    }

    if (!AvSetKernelGlobalFlags(OriginalFlags | AV_FLG_HEAP_PAGE_ALLOCS))
    {
        skip("cannot enable system-wide hpa for the current session\n");
        return;
    }

    AvExpectCase(ImagePath, L"overflow", FALSE, 0, NULL, NULL, STATUS_ACCESS_VIOLATION, "syshpa-nokey-overflow");
    AvExpectCase(ImagePath, L"overflow", TRUE | AV_CONFIGURE_NO_GLOBALFLAG, 0, &FastFill, NULL, STATUS_ACCESS_VIOLATION, "syshpa-vf8000-overflow");
    AvExpectOrdinaryOverflowCase(ImagePath, TRUE, 0, NULL, "syshpa-gf0-overflow");
    AvExpectOrdinaryOverflowCase(ImagePath, TRUE, 0x100, &Two, "syshpa-vrf-vf2-overflow");

    ok(AvSetKernelGlobalFlags(OriginalFlags), "failed to restore kernel global flags\n");
    AvExpectOrdinaryOverflowCase(ImagePath, FALSE, 0, NULL, "syshpa-restored-overflow");
}

START_TEST(ApplicationVerifier)
{
    WCHAR ImagePath[MAX_PATH];
    char **Argv;
    DWORD Zero = 0;
    DWORD One = 1;
    DWORD Two = 2;
    DWORD FastFill = 0x8000;
    DWORD BothHeapModes = 0x8001;
    BOOL Wow64 = FALSE;
    DWORD ExpectedModulePath = AV_MODULE_PATH_SYSTEM32;

    if (IsWow64Process(GetCurrentProcess(), &Wow64) && Wow64)
        ExpectedModulePath = AV_MODULE_PATH_SYSWOW64;

    if (winetest_get_mainargs(&Argv) >= 3)
    {
        if (!strcmp(Argv[2], "overflow"))
            AvChildOverflow();
        if (!strcmp(Argv[2], "clean"))
            AvChildClean();
        if (!strcmp(Argv[2], "module"))
            AvChildModule();
        if (!strcmp(Argv[2], "modulepath"))
            AvChildModulePath();
        if (!strcmp(Argv[2], "globalflags"))
            AvChildGlobalFlags();
        if (!strcmp(Argv[2], "stopdispatch"))
            AvChildStopDispatch();
        if (!strcmp(Argv[2], "provider"))
            AvChildProvider(FALSE);
        if (!strcmp(Argv[2], "providerthread"))
            AvChildProvider(TRUE);
    }

    if (!GetModuleFileNameW(NULL, ImagePath, ARRAYSIZE(ImagePath)))
    {
        skip("GetModuleFileNameW failed, error %lu\n", GetLastError());
        return;
    }

    /* Negative controls. */
    AvExpectCase(ImagePath, L"module", FALSE, 0, NULL, NULL, AV_MODULE_ABSENT, "baseline-module");
    AvExpectOrdinaryOverflowCase(ImagePath, FALSE, 0, NULL, "baseline-overflow");

    /* FLG_APPLICATION_VERIFIER: engine present, normal verifier heap reports corruption. */
    AvExpectCase(ImagePath, L"module", TRUE, 0x100, NULL, NULL, AV_MODULE_PRESENT, "av-module");
    AvExpectCase(ImagePath, L"modulepath", TRUE, 0x100, NULL, NULL, ExpectedModulePath, "av-modulepath");
    AvExpectCase(ImagePath, L"globalflags", TRUE, 0x100, NULL, NULL, AV_HPA_BIT_SET, "av-globalflags");
    AvExpectCase(ImagePath, L"clean", TRUE, 0x100, NULL, NULL, 0, "av-clean");
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x100, NULL, NULL, STATUS_VERIFIER_STOP, "av-overflow");
    AvExpectCase(ImagePath, L"overflow", TRUE | AV_CONFIGURE_STRING_GLOBALFLAG, 0x100, NULL, NULL, STATUS_VERIFIER_STOP, "av-string-globalflag-overflow");
    AvExpectCase(ImagePath, L"stopdispatch", TRUE, 0x100, NULL, NULL, STATUS_VERIFIER_STOP, "av-stop-no-exception-dispatch");

    /* VerifierFlags=1 requests full page heap even without the global page-heap bit. */
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x100, &One, NULL, STATUS_ACCESS_VIOLATION, "av-full-pageheap-overflow");

    /* FLG_HEAP_PAGE_ALLOCS alone activates the engine and uses full page heap. */
    AvExpectCase(ImagePath, L"module", TRUE, 0x02000000, NULL, NULL, AV_MODULE_PRESENT, "hpa-module");
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x02000000, NULL, NULL, STATUS_ACCESS_VIOLATION, "hpa-overflow");
    AvExpectCase(ImagePath, L"overflow", TRUE | AV_CONFIGURE_STRING_GLOBALFLAG, 0x02000000, NULL, NULL, STATUS_ACCESS_VIOLATION, "hpa-string-globalflag-overflow");

    /* With both bits and default verifier flags, Windows arbitrates to the
     * verifier-normal heap: the overwrite succeeds and HeapFree raises the verifier stop. */
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x02000100, NULL, NULL, STATUS_VERIFIER_STOP, "av-hpa-arbitration-overflow");

    AvExpectCase(ImagePath, L"module", TRUE, 0x100, &Two, NULL, AV_MODULE_PRESENT, "av-vf2-module");
    AvExpectOrdinaryOverflowCase(ImagePath, TRUE, 0x100, &Two, "av-vf2-overflow");
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x02000000, &Two, NULL, STATUS_ACCESS_VIOLATION, "hpa-vf2-overflow");
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x02000100, &Two, NULL, STATUS_ACCESS_VIOLATION, "av-hpa-vf2-overflow");

    AvExpectCase(ImagePath, L"overflow", TRUE, 0x02000000, &Zero, NULL, STATUS_ACCESS_VIOLATION, "hpa-vf0-overflow");
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x02000000, &FastFill, NULL, STATUS_VERIFIER_STOP, "hpa-fastfill-overflow");
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x100, &BothHeapModes, NULL, STATUS_VERIFIER_STOP, "av-both-heap-modes-overflow");

    AvExpectCase(ImagePath, L"module", TRUE, 0x02000000, NULL, L"avrf-missing-provider.dll", AV_MODULE_PRESENT, "hpa-missing-provider-module");
    AvExpectCase(ImagePath, L"overflow", TRUE, 0x02000000, NULL, L"avrf-missing-provider.dll", STATUS_ACCESS_VIOLATION, "hpa-missing-provider-overflow");
    AvExpectCase(ImagePath, L"module", TRUE, 0x100, NULL, L"avrf-missing-provider.dll", STATUS_DLL_INIT_FAILED, "av-missing-provider-initfail");

    AvRunProviderCases(ImagePath);
    AvRunSystemWideCases(ImagePath);
}
