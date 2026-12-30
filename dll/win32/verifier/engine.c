/*
 * PROJECT:     Application verifier
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Verifier engine initialization and heap table
 * COPYRIGHT:   Copyright 2025 LiberNT contributors
 */

#include "dph.h"

/* Forward declaration of the provider descriptor in verifier.c */
extern RTL_VERIFIER_PROVIDER_DESCRIPTOR AVrfpProvider;

/* DPH global flags live in dph.c */
extern ULONG RtlpDphGlobalFlags;

VOID NTAPI AVrfpInitializeChecks(VOID);

/*
 * Engine state captured from the helper table. The engine must be able to
 * run before the process heap exists, so all of this is static storage.
 */
HANDLE AVrfpImageFileOptionsKey;
PVOID AVrfpNtdllBase;
RTL_VERIFIER_NTDLLHEAPFREE_CALLBACK AVrfpHelperHeapFreeNotification;

#ifndef REG_DWORD
#define REG_DWORD 4
#endif

typedef NTSTATUS (NTAPI *AVRF_QUERY_IMAGE_FILE_EXECUTION_OPTIONS_EX)(
    PUNICODE_STRING ImageFile,
    PCWSTR ValueName,
    ULONG Type,
    PVOID Buffer,
    ULONG BufferSize,
    PULONG ReturnedLength,
    BOOLEAN Wow64);

static AVRF_QUERY_IMAGE_FILE_EXECUTION_OPTIONS_EX AVrfpQueryImageFileExecutionOptions;
static PUNICODE_STRING AVrfpImagePathName;
static BOOLEAN AVrfpVerifierHeapEnabled;
static BOOLEAN AVrfpUseFullPageHeap;

VOID
NTAPI
VerifierStopMessage(
    _In_ ULONG_PTR Code,
    _In_ PCSTR Message,
    _In_ PVOID Value1,
    _In_ PCSTR Description1,
    _In_ PVOID Value2,
    _In_ PCSTR Description2,
    _In_ PVOID Value3,
    _In_ PCSTR Description3,
    _In_ PVOID Value4,
    _In_ PCSTR Description4)
{
    NTSTATUS Status;

    DbgPrint("\n\n===========================================================\n");
    DbgPrint("VERIFIER STOP %p: pid 0x%x: %s \n\n\t%p : %s\n\t%p : %s\n\t%p : %s\n\t%p : %s\n",
             (PVOID)(Code & 0x0fffffff),
             HandleToUlong(NtCurrentTeb()->ClientId.UniqueProcess),
             Message,
             Value1, Description1,
             Value2, Description2,
             Value3, Description3,
             Value4, Description4);
    DbgPrint("===========================================================\n%s\n===========================================================\n\n",
             (Code & APPLICATION_VERIFIER_CONTINUABLE_BREAK) ?
             "This verifier stop is continuable. \nAfter debugging it use `go' to continue." :
             "This verifier stop is not continuable. Process will be terminated \nwhen you use the `go' debugger command.");

    if (!(Code & APPLICATION_VERIFIER_NO_BREAK) && NtCurrentPeb()->BeingDebugged)
        DbgBreakPoint();

    if (!(Code & APPLICATION_VERIFIER_CONTINUABLE_BREAK))
    {
        DbgPrint("AVRF: Noncontinuable verifier stop %Ix encountered. Terminating process ... \n",
                 Code & 0x0fffffff);
        Status = NtTerminateProcess(NtCurrentProcess(), STATUS_VERIFIER_STOP);
        if (!NT_SUCCESS(Status))
        {
            DbgPrint("AVRF: Terminate process after verifier stop failed with %X \n", Status);
        }
    }
}

/*
 * Heap table entries that the engine does not implement. Windows shares a
 * single stub between the Extend and Zero entries; a failing stub is the
 * correct behavior for entries with no meaning for page heaps.
 */
static
PVOID
NTAPI
AVrfpHeapEntryNotImplemented(VOID)
{
    return NULL;
}

static
BOOLEAN
NTAPI
AVrfpHeapEntryFalse(VOID)
{
    return FALSE;
}

/*
 * The heap table ntdll copies into its own static storage after the engine
 * initialization. Entry order is part of the engine contract:
 * Allocate, ReAllocate, Free, Create, Destroy, Extend, GetProcessHeaps,
 * Walk, Lock, Unlock, IsHeapLocked, Validate, SetUserValue, GetUserInfo,
 * SetUserFlags, Serialize, Size, Compact, Zero, QueryVerifierOptions,
 * SetVerifierOptions.
 */
RTL_VERIFIER_HEAP_TABLE AVrfpHeapTable =
{
    sizeof(AVrfpHeapTable),
    AVrfDebugPageHeapAllocate,
    AVrfDebugPageHeapReAllocate,
    AVrfDebugPageHeapFree,
    AVrfDebugPageHeapCreate,
    AVrfDebugPageHeapDestroy,
    AVrfpHeapEntryNotImplemented,   /* ExtendHeap */
    AVrfpHeapEntryNotImplemented,   /* GetProcessHeaps */
    AVrfpHeapEntryNotImplemented,   /* WalkHeap */
    AVrfDebugPageHeapLock,
    AVrfDebugPageHeapUnlock,
    AVrfpHeapEntryFalse,            /* IsHeapLocked */
    AVrfDebugPageHeapValidate,
    AVrfDebugPageHeapSetUserValue,
    AVrfDebugPageHeapGetUserInfo,
    AVrfDebugPageHeapSetUserFlags,
    AVrfpHeapEntryNotImplemented,   /* SerializeHeap */
    AVrfDebugPageHeapSizeOfHeap,
    AVrfpHeapEntryNotImplemented,   /* CompactHeap */
    AVrfpHeapEntryNotImplemented,   /* ZeroHeap */
    AVrfpHeapEntryNotImplemented,   /* QueryVerifierOptions */
    AVrfpHeapEntryNotImplemented    /* SetVerifierOptions */
};

/*
 * Whether a heap being created should become a full page heap. Application
 * verifier uses its normal heap checks unless the full page heap verifier
 * flag is present; the page heap bit alone selects full page heap only when
 * application verifier is not active.
 */
static
BOOLEAN
AVrfpQueryImageFileDword(PCWSTR ValueName, PULONG Value)
{
    NTSTATUS Status;

    if (!AVrfpQueryImageFileExecutionOptions || !AVrfpImagePathName)
        return FALSE;

    Status = AVrfpQueryImageFileExecutionOptions(AVrfpImagePathName,
                                                 ValueName,
                                                 REG_DWORD,
                                                 Value,
                                                 sizeof(*Value),
                                                 NULL,
                                                 FALSE);
    return NT_SUCCESS(Status);
}

static
VOID
AVrfpResolveHeapPolicy(VOID)
{
    ULONG ImageGlobalFlags = 0;
    ULONG RawVerifierFlags = 0;
    ULONG PageHeapFlags = 0;
    BOOLEAN HasImageGlobalFlags;
    BOOLEAN HasPageHeapFlags;
    BOOLEAN ImageFilePageHeap;
    BOOLEAN SystemWidePageHeap;

    HasImageGlobalFlags = AVrfpQueryImageFileDword(L"GlobalFlag", &ImageGlobalFlags);
    AVrfpQueryImageFileDword(L"VerifierFlags", &RawVerifierFlags);
    HasPageHeapFlags = AVrfpQueryImageFileDword(L"PageHeapFlags", &PageHeapFlags);
    if (HasPageHeapFlags)
        RtlpDphGlobalFlags = PageHeapFlags;

    ImageFilePageHeap = HasImageGlobalFlags &&
                        (ImageGlobalFlags & FLG_HEAP_PAGE_ALLOCS) != 0;
    SystemWidePageHeap = !ImageFilePageHeap &&
                         (NtCurrentPeb()->NtGlobalFlag & FLG_HEAP_PAGE_ALLOCS) != 0;

    if (NtCurrentPeb()->NtGlobalFlag & FLG_APPLICATION_VERIFIER)
    {
        if (RawVerifierFlags)
        {
            if (RawVerifierFlags & RTL_VRF_FLG_FAST_FILL_HEAP)
            {
                AVrfpVerifierHeapEnabled = TRUE;
            }
            else if (RawVerifierFlags & RTL_VRF_FLG_FULL_PAGE_HEAP)
            {
                AVrfpVerifierHeapEnabled = TRUE;
                AVrfpUseFullPageHeap = TRUE;
            }
            else if (ImageFilePageHeap)
            {
                AVrfpVerifierHeapEnabled = TRUE;
                AVrfpUseFullPageHeap = TRUE;
            }
        }
        else
        {
            AVrfpVerifierHeapEnabled = TRUE;
        }
    }
    else if (ImageFilePageHeap)
    {
        AVrfpVerifierHeapEnabled = TRUE;
        AVrfpUseFullPageHeap = !(RawVerifierFlags & RTL_VRF_FLG_FAST_FILL_HEAP);
    }
    else if (SystemWidePageHeap)
    {
        AVrfpVerifierHeapEnabled = TRUE;
        AVrfpUseFullPageHeap = TRUE;
    }
}

BOOLEAN
NTAPI
AVrfpVerifierHeapEnabledForProcess(VOID)
{
    return AVrfpVerifierHeapEnabled;
}

BOOLEAN
NTAPI
AVrfpShouldUsePageHeap(VOID)
{
    return AVrfpUseFullPageHeap;
}

/*
 * Engine initialization for DLL_PROCESS_VERIFIER_TABLE. ntdll passes the
 * address of a pointer to the helper table as the context. The engine
 * validates the table, captures what it needs and publishes its own
 * objects back through it. This runs before the process heap exists, so
 * it must not allocate memory or use the CRT.
 *
 * The helper-table-in/heap-table-out handshake is published in open
 * sources (Alex Ionescu, "Hooking Nirvana", RECON 2015 — full references
 * in sdk/include/libernt/verifier.h); the population details were
 * established by black-box observation of Windows 11 behavior.
 */
BOOL
NTAPI
AVrfpInitializeEngine(_Inout_ PRTL_VERIFIER_HELPER_TABLE *HelperTablePointer)
{
    PRTL_VERIFIER_HELPER_TABLE HelperTable;

    if (!HelperTablePointer)
        return FALSE;

    HelperTable = *HelperTablePointer;
    if (!HelperTable || HelperTable->Length != sizeof(RTL_VERIFIER_HELPER_TABLE))
        return FALSE;

    /* Capture what the engine needs from ntdll */
    AVrfpImageFileOptionsKey = HelperTable->ImageFileOptionsKey;
    AVrfpNtdllBase = HelperTable->NtdllBase;
    AVrfpImagePathName = HelperTable->ImagePathName;
    AVrfpQueryImageFileExecutionOptions =
        (AVRF_QUERY_IMAGE_FILE_EXECUTION_OPTIONS_EX)HelperTable->RtlQueryImageFileExecutionOptions;
    AVrfpHelperHeapFreeNotification = HelperTable->AvrfInternalHeapFreeNotification;

    AVrfpInitializeChecks();
    AVrfpResolveHeapPolicy();

    /* Publish the engine objects back to ntdll */
    HelperTable->PageHeapFlags = &RtlpDphGlobalFlags;
    HelperTable->HeapTable = &AVrfpHeapTable;
    HelperTable->ProviderDescriptor = &AVrfpProvider;

    return TRUE;
}
