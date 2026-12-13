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
#define AV_EXPORTS_OK 60
#define AV_EXPORTS_BAD 61
#define AV_HOLDING_OK 62
#define AV_HOLDING_BAD 63
#define AV_HOLDING_MISSING 64
#define AV_MISUSE_SURVIVED 70
#define AV_MISUSE_SETUP_FAILED 71

ULONG NTAPI RtlGetNtGlobalFlags(VOID);
LONG NTAPI NtQuerySystemInformation(ULONG SystemInformationClass, PVOID SystemInformation, ULONG SystemInformationLength, PULONG ReturnLength);
LONG NTAPI NtSetSystemInformation(ULONG SystemInformationClass, PVOID SystemInformation, ULONG SystemInformationLength);
BOOL extract_resource(const WCHAR *Filename, LPCWSTR ResourceName);
ULONG DbgPrint(PCSTR Format, ...);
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

static void
AvChildExports(void)
{
    static const char * const ExpectedNames[] =
    {
        "AVrfAPILookupCallback",
        "VerifierAddFreeMemoryCallback",
        "VerifierCheckPageHeapAllocation",
        "VerifierCreateRpcPageHeap",
        "VerifierDeleteFreeMemoryCallback",
        "VerifierDestroyRpcPageHeap",
        "VerifierDisableFaultInjectionExclusionRange",
        "VerifierDisableFaultInjectionTargetRange",
        "VerifierEnableFaultInjectionExclusionRange",
        "VerifierEnableFaultInjectionTargetRange",
        "VerifierEnumerateResource",
        "VerifierForceNormalHeap",
        "VerifierGetInfoForException",
        "VerifierGetMemoryForDump",
        "VerifierGetPropertyValueByName",
        "VerifierGetProviderHelper",
        "VerifierIsAddressInAnyPageHeap",
        "VerifierIsCurrentThreadHoldingLocks",
        "VerifierIsDllEntryActive",
        "VerifierIsPerUserSettingsEnabled",
        "VerifierQueryRuntimeFlags",
        "VerifierRedirectStopFunctions",
        "VerifierSetFaultInjectionProbability",
        "VerifierSetFlags",
        "VerifierSetRuntimeFlags",
        "VerifierStopMessage"
    };
    HMODULE Module = GetModuleHandleW(L"verifier.dll");
    ULONG Index;
    BOOL Valid = Module != NULL;

    if (!Module)
        ExitProcess(AV_EXPORTS_BAD);

    for (Index = 0; Index < ARRAYSIZE(ExpectedNames); Index++)
    {
        if (!GetProcAddress(Module, ExpectedNames[Index]) ||
            !GetProcAddress(Module, MAKEINTRESOURCEA(Index + 1)))
        {
            Valid = FALSE;
        }
    }

    if (GetProcAddress(Module, MAKEINTRESOURCEA(ARRAYSIZE(ExpectedNames) + 1)) ||
        GetProcAddress(Module, "VerifierLogMessage"))
    {
        Valid = FALSE;
    }

    ExitProcess(Valid ? AV_EXPORTS_OK : AV_EXPORTS_BAD);
}

typedef BOOL (WINAPI *AVRF_HOLDING_LOCKS_FN)(VOID);

static void
AvChildHoldingLocks(void)
{
    HMODULE Module = GetModuleHandleW(L"verifier.dll");
    AVRF_HOLDING_LOCKS_FN IsHoldingLocks;
    CRITICAL_SECTION CriticalSection;
    BOOL Initial;
    BOOL Inside;
    BOOL After;

    if (!Module)
        ExitProcess(AV_HOLDING_MISSING);
    IsHoldingLocks = (AVRF_HOLDING_LOCKS_FN)GetProcAddress(Module, "VerifierIsCurrentThreadHoldingLocks");
    if (!IsHoldingLocks)
        ExitProcess(AV_HOLDING_MISSING);

    Initial = IsHoldingLocks();
    InitializeCriticalSection(&CriticalSection);
    EnterCriticalSection(&CriticalSection);
    Inside = IsHoldingLocks();
    LeaveCriticalSection(&CriticalSection);
    After = IsHoldingLocks();
    DeleteCriticalSection(&CriticalSection);

    ExitProcess(!Initial && Inside && !After ? AV_HOLDING_OK : AV_HOLDING_BAD);
}

static CRITICAL_SECTION AvMisuseCriticalSection;

static DWORD WINAPI
AvOwnedReturnThread(PVOID Parameter)
{
    (void)Parameter;
    EnterCriticalSection(&AvMisuseCriticalSection);
    return 0;
}

static DWORD WINAPI
AvOwnedExitThread(PVOID Parameter)
{
    (void)Parameter;
    EnterCriticalSection(&AvMisuseCriticalSection);
    ExitThread(0);
    return 0;
}

static DWORD WINAPI
AvForeignLeaveThread(PVOID Parameter)
{
    (void)Parameter;
    LeaveCriticalSection(&AvMisuseCriticalSection);
    return 0;
}

static void
AvChildThreadOwnsLock(BOOL UseExitThread)
{
    HANDLE Thread;

    InitializeCriticalSection(&AvMisuseCriticalSection);
    Thread = CreateThread(NULL,
                          0,
                          UseExitThread ? AvOwnedExitThread : AvOwnedReturnThread,
                          NULL,
                          0,
                          NULL);
    if (!Thread)
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    WaitForSingleObject(Thread, 5000);
    CloseHandle(Thread);
    ExitProcess(AV_MISUSE_SURVIVED);
}

static void
AvChildForeignLeave(void)
{
    HANDLE Thread;

    InitializeCriticalSection(&AvMisuseCriticalSection);
    EnterCriticalSection(&AvMisuseCriticalSection);
    Thread = CreateThread(NULL, 0, AvForeignLeaveThread, NULL, 0, NULL);
    if (!Thread)
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    WaitForSingleObject(Thread, 5000);
    CloseHandle(Thread);
    ExitProcess(AV_MISUSE_SURVIVED);
}

static void
AvChildCsDoubleInit(void)
{
    InitializeCriticalSection(&AvMisuseCriticalSection);
    InitializeCriticalSection(&AvMisuseCriticalSection);
    DeleteCriticalSection(&AvMisuseCriticalSection);
    ExitProcess(AV_MISUSE_SURVIVED);
}

static void
AvChildCsHeapFree(void)
{
    PVOID Block = HeapAlloc(GetProcessHeap(), 0, sizeof(CRITICAL_SECTION) * 2);

    if (!Block)
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    InitializeCriticalSection((PCRITICAL_SECTION)Block);
    HeapFree(GetProcessHeap(), 0, Block);
    ExitProcess(AV_MISUSE_SURVIVED);
}

static void
AvChildCsVmemFree(void)
{
    PVOID Block = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

    if (!Block)
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    InitializeCriticalSection((PCRITICAL_SECTION)Block);
    VirtualFree(Block, 0, MEM_RELEASE);
    ExitProcess(AV_MISUSE_SURVIVED);
}

static void
AvChildCsLeaveUnentered(void)
{
    InitializeCriticalSection(&AvMisuseCriticalSection);
    LeaveCriticalSection(&AvMisuseCriticalSection);
    DeleteCriticalSection(&AvMisuseCriticalSection);
    ExitProcess(AV_MISUSE_SURVIVED);
}

static void
AvChildCsDeleteUninit(void)
{
    memset(&AvMisuseCriticalSection, 0, sizeof(AvMisuseCriticalSection));
    DeleteCriticalSection(&AvMisuseCriticalSection);
    ExitProcess(AV_MISUSE_SURVIVED);
}

static DWORD WINAPI
AvWaiterThread(PVOID Parameter)
{
    WaitForSingleObject((HANDLE)Parameter, INFINITE);
    return 0;
}

static void
AvChildTerminateThread(void)
{
    HANDLE Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE Thread;

    if (!Event)
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    Thread = CreateThread(NULL, 0, AvWaiterThread, Event, CREATE_SUSPENDED, NULL);
    if (!Thread)
    {
        CloseHandle(Event);
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    }
    if (!TerminateThread(Thread, 0x55))
    {
        CloseHandle(Thread);
        CloseHandle(Event);
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    }
    WaitForSingleObject(Thread, 5000);
    CloseHandle(Thread);
    CloseHandle(Event);
    ExitProcess(AV_MISUSE_SURVIVED);
}

static void
AvChildWaitZero(void)
{
    WaitForMultipleObjects(0, NULL, FALSE, 0);
    ExitProcess(AV_MISUSE_SURVIVED);
}

static void
AvChildTypeMismatch(void)
{
    HANDLE Mutex = CreateMutexW(NULL, FALSE, NULL);
    BOOL Result;

    if (!Mutex)
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    Result = SetEvent(Mutex);
    CloseHandle(Mutex);
    ExitProcess(Result ? AV_MISUSE_SETUP_FAILED : AV_MISUSE_SURVIVED);
}

static void
AvChildDebugPrint(void)
{
    OutputDebugStringA("AVTEST_OUTPUT_DEBUG_STRING\n");
    DbgPrint("AVTEST_DBGPRINT\n");
    ExitProcess(AV_MISUSE_SURVIVED);
}

static void
AvChildCsDllUnload(void)
{
    static const WCHAR DllPath[] = L"C:\\avrfcsdll.dll";
    typedef VOID (NTAPI *AVRF_CS_ARM_FN)(VOID);
    HMODULE Module;
    AVRF_CS_ARM_FN Arm;

    DeleteFileW(DllPath);
    if (!extract_resource(DllPath, (LPCWSTR)(ULONG_PTR)110))
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    Module = LoadLibraryW(DllPath);
    if (!Module)
    {
        DeleteFileW(DllPath);
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    }
    Arm = (AVRF_CS_ARM_FN)GetProcAddress(Module, "AvrfCsArm");
    if (!Arm)
    {
        FreeLibrary(Module);
        DeleteFileW(DllPath);
        ExitProcess(AV_MISUSE_SETUP_FAILED);
    }
    Arm();
    FreeLibrary(Module);
    DeleteFileW(DllPath);
    ExitProcess(AV_MISUSE_SURVIVED);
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

static VOID
AvAppendDebugString(HANDLE Process,
                    const OUTPUT_DEBUG_STRING_INFO *Info,
                    PSTR Capture,
                    DWORD Capacity,
                    DWORD *Length)
{
    union
    {
        CHAR Ansi[128];
        WCHAR Unicode[128];
    } Buffer;
    DWORD CharSize = Info->fUnicode ? sizeof(WCHAR) : sizeof(CHAR);
    DWORD TotalChars = Info->nDebugStringLength;
    DWORD Offset = 0;

    if (TotalChars > 65536)
        TotalChars = 65536;

    while (Offset < TotalChars && *Length + 1 < Capacity)
    {
        DWORD Chars = TotalChars - Offset;
        SIZE_T BytesRead = 0;
        DWORD Index;

        if (Chars > ARRAYSIZE(Buffer.Ansi))
            Chars = ARRAYSIZE(Buffer.Ansi);
        if (!ReadProcessMemory(Process,
                               (const UCHAR *)Info->lpDebugStringData + Offset * CharSize,
                               &Buffer,
                               Chars * CharSize,
                               &BytesRead))
        {
            break;
        }

        for (Index = 0; Index < Chars && *Length + 1 < Capacity; Index++)
        {
            WCHAR Wide = Info->fUnicode ? Buffer.Unicode[Index] : (UCHAR)Buffer.Ansi[Index];

            if (!Wide)
                continue;
            if (Wide == '\r' || Wide == '\n' || Wide == '\t' || (Wide >= 0x20 && Wide < 0x7f))
                Capture[(*Length)++] = (CHAR)Wide;
            else
                Capture[(*Length)++] = '?';
        }
        Capture[*Length] = 0;
        Offset += Chars;
        if (BytesRead < Chars * CharSize)
            break;
    }
}

static DWORD
AvRunChildEx(PCWSTR ImagePath,
             PCWSTR Mode,
             DWORD Configure,
             DWORD GlobalFlag,
             const DWORD *VerifierFlags,
             PCWSTR VerifierDlls,
             BOOLEAN Debug,
             PSTR DebugCapture,
             DWORD DebugCaptureCapacity,
             DWORD *DebugCaptureLength,
             ULONG *BreakpointCount)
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

    if (DebugCaptureLength)
        *DebugCaptureLength = 0;
    if (DebugCapture && DebugCaptureCapacity)
        DebugCapture[0] = 0;
    if (BreakpointCount)
        *BreakpointCount = 0;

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
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE,
                        Debug ? DEBUG_ONLY_THIS_PROCESS : 0,
                        NULL, NULL, &Startup, &Process))
    {
        ok(0, "CreateProcessW(%ls) failed, error %lu\n", CommandLine, GetLastError());
        if (Configure)
            RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
        return AV_TIMEOUT_RESULT;
    }

    if (!Debug)
    {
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
    }
    else
    {
        DEBUG_EVENT DebugEvent;
        BOOLEAN Exited = FALSE;

        while (!Exited)
        {
            DWORD ContinueStatus = DBG_EXCEPTION_NOT_HANDLED;

            if (!WaitForDebugEvent(&DebugEvent, 15000))
            {
                ok(0, "child debug mode %ls did not report an event, error %lu\n", Mode, GetLastError());
                TerminateProcess(Process.hProcess, AV_TIMEOUT_RESULT);
                break;
            }

            if (DebugEvent.dwDebugEventCode == OUTPUT_DEBUG_STRING_EVENT && DebugCapture && DebugCaptureCapacity)
            {
                AvAppendDebugString(Process.hProcess,
                                    &DebugEvent.u.DebugString,
                                    DebugCapture,
                                    DebugCaptureCapacity,
                                    DebugCaptureLength);
            }
            else if (DebugEvent.dwDebugEventCode == EXCEPTION_DEBUG_EVENT)
            {
                if (DebugEvent.u.Exception.ExceptionRecord.ExceptionCode == STATUS_BREAKPOINT)
                {
                    if (BreakpointCount)
                        (*BreakpointCount)++;
                    ContinueStatus = DBG_CONTINUE;
                }
            }
            else if (DebugEvent.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT)
            {
                ExitCode = DebugEvent.u.ExitProcess.dwExitCode;
                Exited = TRUE;
            }

            if (!ContinueDebugEvent(DebugEvent.dwProcessId, DebugEvent.dwThreadId, ContinueStatus))
            {
                ok(0, "ContinueDebugEvent failed, error %lu\n", GetLastError());
                break;
            }
        }
    }

    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

    if (Configure)
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);

    return ExitCode;
}

static DWORD
AvRunChild(PCWSTR ImagePath, PCWSTR Mode, DWORD Configure, DWORD GlobalFlag, const DWORD *VerifierFlags, PCWSTR VerifierDlls)
{
    return AvRunChildEx(ImagePath, Mode, Configure, GlobalFlag, VerifierFlags, VerifierDlls,
                        FALSE, NULL, 0, NULL, NULL);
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

static BOOL
AvCaptureHasVerifierStop(PCSTR Capture, ULONG ExpectedCode)
{
    PCSTR Hit = strstr(Capture, "VERIFIER STOP ");
    ULONG Code = 0;
    CHAR Digit;

    if (!Hit)
        return FALSE;
    Hit += strlen("VERIFIER STOP ");
    while ((Digit = *Hit) != 0)
    {
        ULONG Value;

        if (Digit >= '0' && Digit <= '9')
            Value = Digit - '0';
        else if (Digit >= 'a' && Digit <= 'f')
            Value = Digit - 'a' + 10;
        else if (Digit >= 'A' && Digit <= 'F')
            Value = Digit - 'A' + 10;
        else
            break;
        Code = (Code << 4) | Value;
        Hit++;
    }
    return *Hit == ':' && Code == ExpectedCode;
}

static BOOLEAN AvDebugControlValid;
static ULONG AvDebugControlBreakpoints;

static BOOL
AvEnsureDebugControl(PCWSTR ImagePath)
{
    CHAR Capture[512];
    DWORD CaptureLength = 0;
    DWORD ExitCode;

    if (AvDebugControlValid)
        return TRUE;

    ExitCode = AvRunChildEx(ImagePath, L"csdoubleinit", FALSE, 0, NULL, NULL,
                            TRUE, Capture, sizeof(Capture), &CaptureLength, &AvDebugControlBreakpoints);
    ok(ExitCode == AV_MISUSE_SURVIVED,
       "debug control exit 0x%08lx, expected 0x%08lx\n",
       ExitCode, (DWORD)AV_MISUSE_SURVIVED);
    AvDebugControlValid = ExitCode == AV_MISUSE_SURVIVED;
    return AvDebugControlValid;
}

static void
AvExpectDebugStop(PCWSTR ImagePath,
                  PCWSTR Mode,
                  DWORD VerifierFlags,
                  DWORD ExpectedExit,
                  ULONG ExpectedStop,
                  PCSTR CaseName)
{
    CHAR Capture[32768];
    DWORD CaptureLength = 0;
    ULONG Breakpoints = 0;
    DWORD ExitCode;

    if (!AvEnsureDebugControl(ImagePath))
    {
        skip("debug control for %s could not run\n", CaseName);
        return;
    }

    CaptureLength = 0;
    Capture[0] = 0;
    ExitCode = AvRunChildEx(ImagePath, Mode, TRUE, 0x100, &VerifierFlags, NULL,
                            TRUE, Capture, sizeof(Capture), &CaptureLength, &Breakpoints);
    ok(ExitCode == ExpectedExit,
       "case %s exit 0x%08lx, expected 0x%08lx\n",
       CaseName, ExitCode, ExpectedExit);
    ok(Breakpoints > AvDebugControlBreakpoints,
       "case %s breakpoints %lu, control %lu\n",
       CaseName, Breakpoints, AvDebugControlBreakpoints);
    if (ExpectedStop)
    {
        ok(AvCaptureHasVerifierStop(Capture, ExpectedStop),
           "case %s first verifier stop in debug output is not 0x%lx\n",
           CaseName, ExpectedStop);
    }
}

static void
AvExpectDebugPrintCapture(PCWSTR ImagePath)
{
    CHAR Capture[32768];
    DWORD CaptureLength = 0;
    ULONG Breakpoints = 0;
    DWORD ExitCode;

    Capture[0] = 0;
    ExitCode = AvRunChildEx(ImagePath, L"debugprint", FALSE, 0, NULL, NULL,
                            TRUE, Capture, sizeof(Capture), &CaptureLength, &Breakpoints);
    ok(ExitCode == AV_MISUSE_SURVIVED,
       "debugprint exit 0x%08lx, expected 0x%08lx\n",
       ExitCode, (DWORD)AV_MISUSE_SURVIVED);
    ok(strstr(Capture, "AVTEST_OUTPUT_DEBUG_STRING") != NULL,
       "OutputDebugString capture missing\n");
    ok(strstr(Capture, "AVTEST_DBGPRINT") != NULL,
       "DbgPrint capture missing\n");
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
    DWORD LockChecks = 0x40000;
    DWORD HandleChecks = 0x4;
    DWORD DangerousChecks = 0x200;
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
        if (!strcmp(Argv[2], "exports"))
            AvChildExports();
        if (!strcmp(Argv[2], "holdinglocks"))
            AvChildHoldingLocks();
        if (!strcmp(Argv[2], "csthreadreturn"))
            AvChildThreadOwnsLock(FALSE);
        if (!strcmp(Argv[2], "csthreadexit"))
            AvChildThreadOwnsLock(TRUE);
        if (!strcmp(Argv[2], "csforeignleave"))
            AvChildForeignLeave();
        if (!strcmp(Argv[2], "csdoubleinit"))
            AvChildCsDoubleInit();
        if (!strcmp(Argv[2], "csheapfree"))
            AvChildCsHeapFree();
        if (!strcmp(Argv[2], "csvmemfree"))
            AvChildCsVmemFree();
        if (!strcmp(Argv[2], "csleaveunentered"))
            AvChildCsLeaveUnentered();
        if (!strcmp(Argv[2], "csdeleteuninit"))
            AvChildCsDeleteUninit();
        if (!strcmp(Argv[2], "termthread"))
            AvChildTerminateThread();
        if (!strcmp(Argv[2], "waitzero"))
            AvChildWaitZero();
        if (!strcmp(Argv[2], "typemismatch"))
            AvChildTypeMismatch();
        if (!strcmp(Argv[2], "csdllunload"))
            AvChildCsDllUnload();
        if (!strcmp(Argv[2], "debugprint"))
            AvChildDebugPrint();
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

    AvExpectCase(ImagePath, L"exports", TRUE, 0x100, NULL, NULL, AV_EXPORTS_OK, "av-exports26");
    AvExpectCase(ImagePath, L"holdinglocks", TRUE, 0x100, &LockChecks, NULL, AV_HOLDING_OK, "av-holdinglocks");
    AvExpectCase(ImagePath, L"csthreadreturn", FALSE, 0, NULL, NULL, AV_MISUSE_SURVIVED, "baseline-csthreadreturn");
    AvExpectCase(ImagePath, L"csthreadexit", FALSE, 0, NULL, NULL, AV_MISUSE_SURVIVED, "baseline-csthreadexit");
    AvExpectCase(ImagePath, L"csforeignleave", FALSE, 0, NULL, NULL, AV_MISUSE_SURVIVED, "baseline-csforeignleave");
    AvExpectDebugStop(ImagePath, L"csthreadreturn", LockChecks, STATUS_VERIFIER_STOP, 0x200, "av-csthreadreturn-stop");
    AvExpectDebugStop(ImagePath, L"csthreadexit", LockChecks, STATUS_VERIFIER_STOP, 0x200, "av-csthreadexit-stop");
    AvExpectDebugStop(ImagePath, L"csforeignleave", LockChecks, STATUS_VERIFIER_STOP, 0x206, "av-csforeignleave-stop");
    AvExpectDebugStop(ImagePath, L"csdoubleinit", LockChecks, AV_MISUSE_SURVIVED, 0x211, "av-csdoubleinit-stop");
    AvExpectDebugStop(ImagePath, L"csheapfree", LockChecks, AV_MISUSE_SURVIVED, 0, "av-csheapfree-stop");
    AvExpectDebugStop(ImagePath, L"csvmemfree", LockChecks, AV_MISUSE_SURVIVED, 0, "av-csvmemfree-stop");
    AvExpectDebugStop(ImagePath, L"csleaveunentered", LockChecks, AV_MISUSE_SURVIVED, 0, "av-csleaveunentered-stop");
    AvExpectDebugStop(ImagePath, L"csdeleteuninit", LockChecks, AV_MISUSE_SURVIVED, 0, "av-csdeleteuninit-stop");
    AvExpectDebugStop(ImagePath, L"csdllunload", LockChecks, AV_MISUSE_SURVIVED, 0x201, "av-csdllunload-stop");
    AvExpectDebugStop(ImagePath, L"termthread", DangerousChecks, AV_MISUSE_SURVIVED, 0, "av-termthread-stop");
    AvExpectDebugStop(ImagePath, L"waitzero", HandleChecks, AV_MISUSE_SURVIVED, 0, "av-waitzero-stop");
    AvExpectDebugStop(ImagePath, L"typemismatch", HandleChecks, AV_MISUSE_SURVIVED, 0, "av-typemismatch-stop");

    AvExpectDebugPrintCapture(ImagePath);

}
