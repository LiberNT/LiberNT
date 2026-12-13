/*
 * PROJECT:     Application verifier
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Main entrypoint
 * COPYRIGHT:   Copyright 2018 Mark Jansen (mark.jansen@reactos.org)
 */

#include <ndk/rtlfuncs.h>
#include <libernt/verifier.h>

BOOL
NTAPI
AVrfpInitializeEngine(_Inout_ PRTL_VERIFIER_HELPER_TABLE *HelperTablePointer);

#if 0
#define PROVIDER_PREFIX "AVRF"
#else
#define PROVIDER_PREFIX "RVRF"
#endif


VOID NTAPI AVrfpDllLoadCallback(PWSTR DllName, PVOID DllBase, SIZE_T DllSize, PVOID Reserved);
VOID NTAPI AVrfpDllUnloadCallback(PWSTR DllName, PVOID DllBase, SIZE_T DllSize, PVOID Reserved);
typedef DWORD (WINAPI *AVRF_WIN32_THREAD_START_ROUTINE)(PVOID);

VOID NTAPI AVrfpNtdllHeapFreeCallback(PVOID AllocationBase, SIZE_T AllocationSize);

NTSTATUS NTAPI AVrfpRtlInitializeCriticalSection(PRTL_CRITICAL_SECTION CriticalSection);
NTSTATUS NTAPI AVrfpRtlInitializeCriticalSectionAndSpinCount(PRTL_CRITICAL_SECTION CriticalSection, ULONG SpinCount);
NTSTATUS NTAPI AVrfpRtlInitializeCriticalSectionEx(PRTL_CRITICAL_SECTION CriticalSection, ULONG SpinCount, ULONG Flags);
NTSTATUS NTAPI AVrfpRtlDeleteCriticalSection(PRTL_CRITICAL_SECTION CriticalSection);
NTSTATUS NTAPI AVrfpRtlEnterCriticalSection(PRTL_CRITICAL_SECTION CriticalSection);
LOGICAL NTAPI AVrfpRtlTryEnterCriticalSection(PRTL_CRITICAL_SECTION CriticalSection);
NTSTATUS NTAPI AVrfpRtlLeaveCriticalSection(PRTL_CRITICAL_SECTION CriticalSection);
LOGICAL NTAPI AVrfpRtlFreeHeap(HANDLE HeapHandle, ULONG Flags, PVOID BaseAddress);
HANDLE WINAPI AVrfpCreateThread(PVOID ThreadAttributes, SIZE_T StackSize, AVRF_WIN32_THREAD_START_ROUTINE StartAddress, PVOID Parameter, DWORD CreationFlags, PDWORD ThreadId);
VOID WINAPI AVrfpExitThread(DWORD ExitCode);
BOOL WINAPI AVrfpCloseHandle(HANDLE Handle);
DWORD WINAPI AVrfpWaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL WaitAll, DWORD Milliseconds);
DWORD WINAPI AVrfpWaitForMultipleObjectsEx(DWORD Count, const HANDLE *Handles, BOOL WaitAll, DWORD Milliseconds, BOOL Alertable);
BOOL WINAPI AVrfpSetEvent(HANDLE Handle);
BOOL WINAPI AVrfpTerminateThread(HANDLE Thread, DWORD ExitCode);
BOOL WINAPI AVrfpVirtualFree(PVOID BaseAddress, SIZE_T Size, DWORD FreeType);
VOID NTAPI AVrfpCheckDllUnload(PWSTR DllName, PVOID DllBase, SIZE_T DllSize);

// DPFLTR_VERIFIER_ID


NTSTATUS
NTAPI
AVrfpLdrGetProcedureAddress(
    _In_ PVOID BaseAddress,
    _In_opt_ _When_(Ordinal == 0, _Notnull_) PANSI_STRING Name,
    _In_opt_ _When_(Name == NULL, _In_range_(>, 0)) ULONG Ordinal,
    _Out_ PVOID *ProcedureAddress);

static RTL_VERIFIER_THUNK_DESCRIPTOR AVrfpNtdllThunks[] =
{
    { "LdrGetProcedureAddress", NULL, AVrfpLdrGetProcedureAddress },
    { "RtlInitializeCriticalSection", NULL, AVrfpRtlInitializeCriticalSection },
    { "RtlInitializeCriticalSectionAndSpinCount", NULL, AVrfpRtlInitializeCriticalSectionAndSpinCount },
    { "RtlInitializeCriticalSectionEx", NULL, AVrfpRtlInitializeCriticalSectionEx },
    { "RtlDeleteCriticalSection", NULL, AVrfpRtlDeleteCriticalSection },
    { "RtlEnterCriticalSection", NULL, AVrfpRtlEnterCriticalSection },
    { "RtlTryEnterCriticalSection", NULL, AVrfpRtlTryEnterCriticalSection },
    { "RtlLeaveCriticalSection", NULL, AVrfpRtlLeaveCriticalSection },
    { "RtlFreeHeap", NULL, AVrfpRtlFreeHeap },
    { NULL }
};

FARPROC WINAPI AVrfpGetProcAddress(IN HMODULE hModule, IN LPCSTR lpProcName);

static RTL_VERIFIER_THUNK_DESCRIPTOR AVrfpKernel32Thunks[] =
{
    { "GetProcAddress", NULL, AVrfpGetProcAddress },
    { "CreateThread", NULL, AVrfpCreateThread },
    { "ExitThread", NULL, AVrfpExitThread },
    { "CloseHandle", NULL, AVrfpCloseHandle },
    { "WaitForMultipleObjects", NULL, AVrfpWaitForMultipleObjects },
    { "WaitForMultipleObjectsEx", NULL, AVrfpWaitForMultipleObjectsEx },
    { "SetEvent", NULL, AVrfpSetEvent },
    { "TerminateThread", NULL, AVrfpTerminateThread },
    { "VirtualFree", NULL, AVrfpVirtualFree },
    { NULL }
};

static RTL_VERIFIER_DLL_DESCRIPTOR AVrfpDllDescriptors[] =
{
    { L"ntdll.dll", 0, NULL, AVrfpNtdllThunks },
    { L"kernel32.dll", 0, NULL, AVrfpKernel32Thunks },
    { NULL }
};

RTL_VERIFIER_PROVIDER_DESCRIPTOR AVrfpProvider =
{
    /*.Length =*/ sizeof(AVrfpProvider),
    /*.ProviderDlls =*/ AVrfpDllDescriptors,
    /*.ProviderDllLoadCallback =*/ AVrfpDllLoadCallback,
    /*.ProviderDllUnloadCallback =*/ AVrfpDllUnloadCallback,
    /*.VerifierImage =*/ NULL,
    /*.VerifierFlags =*/ 0,
    /*.VerifierDebug =*/ 0,
    /*.RtlpGetStackTraceAddress =*/ NULL,
    /*.RtlpDebugPageHeapCreate =*/ NULL,
    /*.RtlpDebugPageHeapDestroy =*/ NULL,
    /*.ProviderNtdllHeapFreeCallback =*/ AVrfpNtdllHeapFreeCallback
};



BOOL WINAPI DllMain(HANDLE hInstance, DWORD dwReason, LPVOID lpReserved)
{
    switch (dwReason)
    {
    case DLL_PROCESS_ATTACH:
    case DLL_PROCESS_DETACH:
    case DLL_THREAD_ATTACH:
    case DLL_THREAD_DETACH:
        break;
    case DLL_PROCESS_VERIFIER:
        *(PRTL_VERIFIER_PROVIDER_DESCRIPTOR*)lpReserved = &AVrfpProvider;
        break;
    case DLL_PROCESS_VERIFIER_TABLE:
        /* The loader mini-loaded the engine before the process heap exists;
           exchange the helper table contents without any memory allocation */
        return AVrfpInitializeEngine((PRTL_VERIFIER_HELPER_TABLE*)lpReserved);
    }
    return TRUE;
}

VOID NTAPI AVrfpDllLoadCallback(PWSTR DllName, PVOID DllBase, SIZE_T DllSize, PVOID Reserved)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry = (PLDR_DATA_TABLE_ENTRY)Reserved;
    DbgPrint(PROVIDER_PREFIX ": loading %ws @ %p: ep: %p\n", DllName, DllBase, LdrEntry->EntryPoint);
    /* TODO: Hook entrypoint */
}


VOID NTAPI AVrfpDllUnloadCallback(PWSTR DllName, PVOID DllBase, SIZE_T DllSize, PVOID Reserved)
{
    DbgPrint(PROVIDER_PREFIX ": unloading %ws\n", DllName);
    AVrfpCheckDllUnload(DllName, DllBase, DllSize);
}

VOID NTAPI AVrfpNtdllHeapFreeCallback(PVOID AllocationBase, SIZE_T AllocationSize)
{
    DbgPrint(PROVIDER_PREFIX ": Heap free 0x%x @ %p\n", AllocationSize, AllocationBase);
    /* TODO: Sanity checks */
}

static
BOOLEAN
AVrfpAsciiStringsEqual(PCSTR Left, PCSTR Right)
{
    while (*Left && *Left == *Right)
    {
        Left++;
        Right++;
    }
    return *Left == *Right;
}

PVOID
NTAPI
AVrfpGetOriginalThunk(PCSTR ThunkName)
{
    PRTL_VERIFIER_DLL_DESCRIPTOR DllDescriptor;
    PRTL_VERIFIER_THUNK_DESCRIPTOR ThunkDescriptor;

    for (DllDescriptor = AVrfpDllDescriptors; DllDescriptor->DllName; ++DllDescriptor)
    {
        for (ThunkDescriptor = DllDescriptor->DllThunks; ThunkDescriptor->ThunkName; ++ThunkDescriptor)
        {
            if (AVrfpAsciiStringsEqual(ThunkDescriptor->ThunkName, ThunkName))
                return ThunkDescriptor->ThunkOldAddress;
        }
    }
    return NULL;
}

PVOID AVrfpFindReplacementThunk(PVOID Proc)
{
    PRTL_VERIFIER_DLL_DESCRIPTOR DllDescriptor;
    PRTL_VERIFIER_THUNK_DESCRIPTOR ThunkDescriptor;

    for (DllDescriptor = AVrfpDllDescriptors; DllDescriptor->DllName; ++DllDescriptor)
    {
        for (ThunkDescriptor = DllDescriptor->DllThunks; ThunkDescriptor->ThunkName; ++ThunkDescriptor)
        {
            if (ThunkDescriptor->ThunkOldAddress == Proc)
            {
                return ThunkDescriptor->ThunkNewAddress;
            }
        }
    }
    return Proc;
}


NTSTATUS NTAPI
AVrfpLdrGetProcedureAddress(
    _In_ PVOID BaseAddress,
    _In_opt_ _When_(Ordinal == 0, _Notnull_) PANSI_STRING Name,
    _In_opt_ _When_(Name == NULL, _In_range_(>, 0)) ULONG Ordinal,
    _Out_ PVOID *ProcedureAddress)
{
    NTSTATUS(NTAPI *oLdrGetProcedureAddress)(
        _In_ PVOID BaseAddress,
        _In_opt_ _When_(Ordinal == 0, _Notnull_) PANSI_STRING Name,
        _In_opt_ _When_(Name == NULL, _In_range_(>, 0)) ULONG Ordinal,
        _Out_ PVOID *ProcedureAddress);
    NTSTATUS Status;
    PVOID Replacement;

    oLdrGetProcedureAddress = AVrfpNtdllThunks[0].ThunkOldAddress;

    Status = oLdrGetProcedureAddress(BaseAddress, Name, Ordinal, ProcedureAddress);
    if (!NT_SUCCESS(Status))
        return Status;

    Replacement = AVrfpFindReplacementThunk(*ProcedureAddress);
    if (Replacement != *ProcedureAddress)
    {
        *ProcedureAddress = Replacement;
        if (AVrfpProvider.VerifierDebug & RTL_VRF_DBG_VERIFIER_SHOWDYNTHUNKS)
            DbgPrint(PROVIDER_PREFIX ": AVrfpLdrGetProcedureAddress (%p, %Z) -> thunk address %p\n", BaseAddress, Name, *ProcedureAddress);
    }

    return Status;
}

FARPROC WINAPI AVrfpGetProcAddress(IN HMODULE hModule, IN LPCSTR lpProcName)
{
    FARPROC (WINAPI* oGetProcAddress)(IN HMODULE hModule, IN LPCSTR lpProcName);
    FARPROC Proc, Replacement;

    if (AVrfpProvider.VerifierDebug & RTL_VRF_DBG_VERIFIER_LOGCALLS)
        DbgPrint(PROVIDER_PREFIX ": AVrfpGetProcAddress (%p, %s)\n", hModule, lpProcName);

    oGetProcAddress = AVrfpKernel32Thunks[0].ThunkOldAddress;
    Proc = oGetProcAddress(hModule, lpProcName);
    if (!Proc)
        return Proc;

    Replacement = AVrfpFindReplacementThunk(Proc);
    if (Replacement != Proc)
    {
        Proc = Replacement;
        if (AVrfpProvider.VerifierDebug & RTL_VRF_DBG_VERIFIER_SHOWDYNTHUNKS)
            DbgPrint(PROVIDER_PREFIX ": AVrfpGetProcAddress (%p, %s) -> thunk address %p\n", hModule, lpProcName, Proc);
    }

    return Proc;
}

