/*
 * PROJECT:     Application verifier
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Non-heap verification checks
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "dph.h"


extern RTL_VERIFIER_PROVIDER_DESCRIPTOR AVrfpProvider;

PVOID NTAPI AVrfpGetOriginalThunk(PCSTR ThunkName);
VOID NTAPI VerifierStopMessage(ULONG_PTR Code, PCSTR Message,
                               PVOID Value1, PCSTR Description1,
                               PVOID Value2, PCSTR Description2,
                               PVOID Value3, PCSTR Description3,
                               PVOID Value4, PCSTR Description4);

typedef DWORD (WINAPI *AVRF_WIN32_THREAD_START_ROUTINE)(PVOID);

typedef struct _AVRF_CS_ENTRY
{
    LIST_ENTRY ListEntry;
    PRTL_CRITICAL_SECTION CriticalSection;
    HANDLE OwnerThread;
    LONG RecursionCount;
} AVRF_CS_ENTRY, *PAVRF_CS_ENTRY;

typedef struct _AVRF_THREAD_START_CONTEXT
{
    LIST_ENTRY ListEntry;
    AVRF_WIN32_THREAD_START_ROUTINE StartRoutine;
    PVOID StartParameter;
    HANDLE OwnerThread;
} AVRF_THREAD_START_CONTEXT, *PAVRF_THREAD_START_CONTEXT;

typedef NTSTATUS (NTAPI *RTL_INITIALIZE_CS_FN)(PRTL_CRITICAL_SECTION);
typedef NTSTATUS (NTAPI *RTL_INITIALIZE_CS_SPIN_FN)(PRTL_CRITICAL_SECTION, ULONG);
typedef NTSTATUS (NTAPI *RTL_INITIALIZE_CS_EX_FN)(PRTL_CRITICAL_SECTION, ULONG, ULONG);
typedef NTSTATUS (NTAPI *RTL_DELETE_CS_FN)(PRTL_CRITICAL_SECTION);
typedef NTSTATUS (NTAPI *RTL_ENTER_CS_FN)(PRTL_CRITICAL_SECTION);
typedef LOGICAL (NTAPI *RTL_TRY_ENTER_CS_FN)(PRTL_CRITICAL_SECTION);
typedef NTSTATUS (NTAPI *RTL_LEAVE_CS_FN)(PRTL_CRITICAL_SECTION);
typedef LOGICAL (NTAPI *RTL_FREE_HEAP_FN)(HANDLE, ULONG, PVOID);
typedef HANDLE (WINAPI *CREATE_THREAD_FN)(PVOID, SIZE_T, AVRF_WIN32_THREAD_START_ROUTINE, PVOID, DWORD, PDWORD);
typedef VOID (WINAPI *EXIT_THREAD_FN)(DWORD);
typedef BOOL (WINAPI *CLOSE_HANDLE_FN)(HANDLE);
typedef DWORD (WINAPI *WAIT_MULTIPLE_FN)(DWORD, const HANDLE *, BOOL, DWORD);
typedef DWORD (WINAPI *WAIT_MULTIPLE_EX_FN)(DWORD, const HANDLE *, BOOL, DWORD, BOOL);
typedef BOOL (WINAPI *SET_EVENT_FN)(HANDLE);
typedef BOOL (WINAPI *TERMINATE_THREAD_FN)(HANDLE, DWORD);
typedef BOOL (WINAPI *VIRTUAL_FREE_FN)(PVOID, SIZE_T, DWORD);

static RTL_CRITICAL_SECTION AVrfpCsListLock;
static LIST_ENTRY AVrfpCsList = { &AVrfpCsList, &AVrfpCsList };
static LIST_ENTRY AVrfpThreadContextList = { &AVrfpThreadContextList, &AVrfpThreadContextList };
static BOOLEAN AVrfpCsListReady;

static
BOOLEAN
AVrfpLockChecksEnabled(VOID)
{
    return (AVrfpProvider.VerifierFlags & RTL_VRF_FLG_LOCK_CHECKS) != 0;
}

static
BOOLEAN
AVrfpHandleChecksEnabled(VOID)
{
    return (AVrfpProvider.VerifierFlags & RTL_VRF_FLG_HANDLE_CHECKS) != 0;
}

static
BOOLEAN
AVrfpDangerousChecksEnabled(VOID)
{
    return (AVrfpProvider.VerifierFlags & RTL_VRF_FLG_DANGEROUS_APIS) != 0;
}

VOID
NTAPI
AVrfpInitializeChecks(VOID)
{
    if (!AVrfpCsListReady)
    {
        RtlInitializeCriticalSection(&AVrfpCsListLock);
        AVrfpCsListReady = TRUE;
    }
}

static
PVOID
AVrfpAllocateZeroed(SIZE_T Size)
{
    if (!NtCurrentPeb()->ProcessHeap)
        return NULL;
    return RtlAllocateHeap(NtCurrentPeb()->ProcessHeap, HEAP_ZERO_MEMORY, Size);
}

static
VOID
AVrfpFreeMemory(PVOID Ptr)
{
    if (Ptr && NtCurrentPeb()->ProcessHeap)
        RtlFreeHeap(NtCurrentPeb()->ProcessHeap, 0, Ptr);
}

static
PAVRF_CS_ENTRY
AVrfpFindCsEntryLocked(PRTL_CRITICAL_SECTION CriticalSection)
{
    PLIST_ENTRY Entry;

    for (Entry = AVrfpCsList.Flink; Entry != &AVrfpCsList; Entry = Entry->Flink)
    {
        PAVRF_CS_ENTRY CsEntry = CONTAINING_RECORD(Entry, AVRF_CS_ENTRY, ListEntry);
        if (CsEntry->CriticalSection == CriticalSection)
            return CsEntry;
    }
    return NULL;
}

static
BOOLEAN
AVrfpCsLooksInitialized(PRTL_CRITICAL_SECTION CriticalSection)
{
    LONG LockCount = 0;
    LONG RecursionCount = 0;
    HANDLE OwnerThread = NULL;
    BOOLEAN Readable = FALSE;

    if (!CriticalSection)
        return FALSE;

    /*
     * The verifier starts after ntdll and the initially loaded system DLLs
     * have already initialized their private locks.  Those locks cannot be
     * present in the verifier's own list, but their object state is still a
     * valid initialized critical-section state.  Treat that state as
     * initialized and add it to the verifier list lazily on first use.  A
     * zeroed or deleted object is not a valid state: lock count zero means
     * one acquisition, yet there is no owner and no recursion.
     */
    _SEH2_TRY
    {
        LockCount = CriticalSection->LockCount;
        RecursionCount = CriticalSection->RecursionCount;
        OwnerThread = CriticalSection->OwningThread;
        Readable = TRUE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Readable = FALSE;
    }
    _SEH2_END;

    if (!Readable)
        return FALSE;

    if (LockCount == -1)
        return RecursionCount == 0 && OwnerThread == NULL;

    /* In the NT bit-packed lock count, bit zero is set while the lock is free. */
    if (!(LockCount & 1))
        return RecursionCount > 0 && OwnerThread != NULL;

    return FALSE;
}

static
ULONG
AVrfpCountOwnedCsLocked(HANDLE ThreadId)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = AVrfpCsList.Flink; Entry != &AVrfpCsList; Entry = Entry->Flink)
    {
        PAVRF_CS_ENTRY CsEntry = CONTAINING_RECORD(Entry, AVRF_CS_ENTRY, ListEntry);
        if (CsEntry->OwnerThread == ThreadId && CsEntry->RecursionCount > 0)
            Count++;
    }
    return Count;
}

static
VOID
AVrfpAddCsEntry(PRTL_CRITICAL_SECTION CriticalSection)
{
    PAVRF_CS_ENTRY CsEntry;
    BOOLEAN Inserted = FALSE;

    if (!AVrfpCsListReady)
        return;

    CsEntry = AVrfpAllocateZeroed(sizeof(*CsEntry));
    if (!CsEntry)
        return;
    CsEntry->CriticalSection = CriticalSection;

    RtlEnterCriticalSection(&AVrfpCsListLock);
    if (!AVrfpFindCsEntryLocked(CriticalSection))
    {
        InsertTailList(&AVrfpCsList, &CsEntry->ListEntry);
        Inserted = TRUE;
    }
    RtlLeaveCriticalSection(&AVrfpCsListLock);

    if (!Inserted)
        AVrfpFreeMemory(CsEntry);
}

static
VOID
AVrfpBeforeCsInitialize(PRTL_CRITICAL_SECTION CriticalSection)
{
    BOOLEAN AlreadyInitialized;

    if (!AVrfpLockChecksEnabled() || !AVrfpCsListReady)
        return;

    RtlEnterCriticalSection(&AVrfpCsListLock);
    AlreadyInitialized = AVrfpFindCsEntryLocked(CriticalSection) != NULL;
    RtlLeaveCriticalSection(&AVrfpCsListLock);

    if (AlreadyInitialized)
    {
        VerifierStopMessage(APPLICATION_VERIFIER_LOCK_ALREADY_INITIALIZED |
                            APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                            "Critical section is already initialized.",
                            CriticalSection, "Critical section address.",
                            NULL, "Critical section debug info address.",
                            NULL, "First initialization stack trace.",
                            NULL, "Not used.");
    }
}

static
VOID
AVrfpAfterCsInitialize(PRTL_CRITICAL_SECTION CriticalSection, NTSTATUS Status)
{
    if (NT_SUCCESS(Status) && AVrfpLockChecksEnabled())
        AVrfpAddCsEntry(CriticalSection);
}

static
VOID
AVrfpNoteCsAcquired(PRTL_CRITICAL_SECTION CriticalSection)
{
    HANDLE CurrentThread = NtCurrentTeb()->ClientId.UniqueThread;
    PAVRF_CS_ENTRY CsEntry;

    if (!AVrfpLockChecksEnabled() || !AVrfpCsListReady)
        return;

    RtlEnterCriticalSection(&AVrfpCsListLock);
    CsEntry = AVrfpFindCsEntryLocked(CriticalSection);
    if (CsEntry)
    {
        if (CsEntry->OwnerThread == CurrentThread)
            CsEntry->RecursionCount++;
        else
        {
            CsEntry->OwnerThread = CurrentThread;
            CsEntry->RecursionCount = 1;
        }
    }
    RtlLeaveCriticalSection(&AVrfpCsListLock);

    if (!CsEntry)
    {
        AVrfpAddCsEntry(CriticalSection);
        RtlEnterCriticalSection(&AVrfpCsListLock);
        CsEntry = AVrfpFindCsEntryLocked(CriticalSection);
        if (CsEntry)
        {
            CsEntry->OwnerThread = CurrentThread;
            CsEntry->RecursionCount = 1;
        }
        RtlLeaveCriticalSection(&AVrfpCsListLock);
    }
}

static
BOOLEAN
AVrfpBeforeCsUse(PRTL_CRITICAL_SECTION CriticalSection)
{
    BOOLEAN Initialized = FALSE;

    if (!AVrfpLockChecksEnabled() || !AVrfpCsListReady)
        return TRUE;

    RtlEnterCriticalSection(&AVrfpCsListLock);
    Initialized = AVrfpFindCsEntryLocked(CriticalSection) != NULL;
    RtlLeaveCriticalSection(&AVrfpCsListLock);

    if (!Initialized)
        Initialized = AVrfpCsLooksInitialized(CriticalSection);

    if (!Initialized)
    {
        VerifierStopMessage(APPLICATION_VERIFIER_LOCK_NOT_INITIALIZED |
                            APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                            "Critical section not initialized.",
                            CriticalSection, "Critical section address.",
                            NULL, "Critical section debug info address.",
                            NULL, "Not used.",
                            NULL, "Not used.");
    }
    return TRUE;
}

static
VOID
AVrfpCheckThreadOwnsLocks(VOID)
{
    HANDLE CurrentThread = NtCurrentTeb()->ClientId.UniqueThread;
    PRTL_CRITICAL_SECTION CriticalSection = NULL;
    PLIST_ENTRY Entry;

    if (!AVrfpLockChecksEnabled() || !AVrfpCsListReady)
        return;

    RtlEnterCriticalSection(&AVrfpCsListLock);
    for (Entry = AVrfpCsList.Flink; Entry != &AVrfpCsList; Entry = Entry->Flink)
    {
        PAVRF_CS_ENTRY CsEntry = CONTAINING_RECORD(Entry, AVRF_CS_ENTRY, ListEntry);
        if (CsEntry->OwnerThread == CurrentThread && CsEntry->RecursionCount > 0)
        {
            CriticalSection = CsEntry->CriticalSection;
            break;
        }
    }
    RtlLeaveCriticalSection(&AVrfpCsListLock);

    if (CriticalSection)
    {
        VerifierStopMessage(APPLICATION_VERIFIER_EXIT_THREAD_OWNS_LOCK,
                            "Thread is in a state in which it cannot own a critical section.",
                            CurrentThread, "Thread identifier.",
                            CriticalSection, "Critical section address.",
                            NULL, "Critical section debug information address.",
                            NULL, "Critical section initialization stack trace.");
    }
}

static
PAVRF_CS_ENTRY
AVrfpFindCsInRangeLocked(PVOID BaseAddress, SIZE_T Size)
{
    PLIST_ENTRY Entry;
    ULONG_PTR Start = (ULONG_PTR)BaseAddress;
    ULONG_PTR End = Start + Size;

    if (End < Start)
        End = ~(ULONG_PTR)0;

    for (Entry = AVrfpCsList.Flink; Entry != &AVrfpCsList; Entry = Entry->Flink)
    {
        PAVRF_CS_ENTRY CsEntry = CONTAINING_RECORD(Entry, AVRF_CS_ENTRY, ListEntry);
        ULONG_PTR Address = (ULONG_PTR)CsEntry->CriticalSection;
        if (Address >= Start && Address < End)
            return CsEntry;
    }
    return NULL;
}

static
VOID
AVrfpForgetCsInRange(PVOID BaseAddress, SIZE_T Size)
{
    PAVRF_CS_ENTRY CsEntry;

    for (;;)
    {
        RtlEnterCriticalSection(&AVrfpCsListLock);
        CsEntry = AVrfpFindCsInRangeLocked(BaseAddress, Size);
        if (CsEntry)
            RemoveEntryList(&CsEntry->ListEntry);
        RtlLeaveCriticalSection(&AVrfpCsListLock);

        if (!CsEntry)
            break;
        AVrfpFreeMemory(CsEntry);
    }
}

VOID
NTAPI
AVrfpCheckDllUnload(PWSTR DllName, PVOID DllBase, SIZE_T DllSize)
{
    PAVRF_CS_ENTRY CsEntry;
    PVOID DllLockAddress = NULL;

    if (!AVrfpLockChecksEnabled() || !AVrfpCsListReady)
        return;

    RtlEnterCriticalSection(&AVrfpCsListLock);
    CsEntry = AVrfpFindCsInRangeLocked(DllBase, DllSize);
    if (CsEntry)
        DllLockAddress = CsEntry->CriticalSection;
    RtlLeaveCriticalSection(&AVrfpCsListLock);

    if (DllLockAddress)
    {
        VerifierStopMessage(APPLICATION_VERIFIER_LOCK_IN_UNLOADED_DLL |
                            APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                            "Unloading DLL containing an active critical section.",
                            DllLockAddress, "Critical section address.",
                            NULL, "Critical section initialization stack trace.",
                            DllName, "DLL name address.",
                            DllBase, "DLL base address.");
        AVrfpForgetCsInRange(DllBase, DllSize);
    }
}

NTSTATUS
NTAPI
AVrfpRtlInitializeCriticalSection(PRTL_CRITICAL_SECTION CriticalSection)
{
    RTL_INITIALIZE_CS_FN Original =
        (RTL_INITIALIZE_CS_FN)AVrfpGetOriginalThunk("RtlInitializeCriticalSection");
    NTSTATUS Status;

    AVrfpBeforeCsInitialize(CriticalSection);
    Status = Original(CriticalSection);
    AVrfpAfterCsInitialize(CriticalSection, Status);
    return Status;
}

NTSTATUS
NTAPI
AVrfpRtlInitializeCriticalSectionAndSpinCount(PRTL_CRITICAL_SECTION CriticalSection,
                                               ULONG SpinCount)
{
    RTL_INITIALIZE_CS_SPIN_FN Original =
        (RTL_INITIALIZE_CS_SPIN_FN)AVrfpGetOriginalThunk("RtlInitializeCriticalSectionAndSpinCount");
    NTSTATUS Status;

    AVrfpBeforeCsInitialize(CriticalSection);
    Status = Original(CriticalSection, SpinCount);
    AVrfpAfterCsInitialize(CriticalSection, Status);
    return Status;
}

NTSTATUS
NTAPI
AVrfpRtlInitializeCriticalSectionEx(PRTL_CRITICAL_SECTION CriticalSection,
                                     ULONG SpinCount,
                                     ULONG Flags)
{
    RTL_INITIALIZE_CS_EX_FN Original =
        (RTL_INITIALIZE_CS_EX_FN)AVrfpGetOriginalThunk("RtlInitializeCriticalSectionEx");
    NTSTATUS Status;

    AVrfpBeforeCsInitialize(CriticalSection);
    Status = Original(CriticalSection, SpinCount, Flags);
    AVrfpAfterCsInitialize(CriticalSection, Status);
    return Status;
}

NTSTATUS
NTAPI
AVrfpRtlDeleteCriticalSection(PRTL_CRITICAL_SECTION CriticalSection)
{
    RTL_DELETE_CS_FN Original =
        (RTL_DELETE_CS_FN)AVrfpGetOriginalThunk("RtlDeleteCriticalSection");
    PAVRF_CS_ENTRY CsEntry = NULL;
    NTSTATUS Status;

    if (AVrfpLockChecksEnabled() && AVrfpCsListReady)
    {
        RtlEnterCriticalSection(&AVrfpCsListLock);
        CsEntry = AVrfpFindCsEntryLocked(CriticalSection);
        if (CsEntry)
            RemoveEntryList(&CsEntry->ListEntry);
        RtlLeaveCriticalSection(&AVrfpCsListLock);

        if (!CsEntry && !AVrfpCsLooksInitialized(CriticalSection))
        {
            VerifierStopMessage(APPLICATION_VERIFIER_LOCK_NOT_INITIALIZED |
                                APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                                "Critical section not initialized.",
                                CriticalSection, "Critical section address.",
                                NULL, "Critical section debug info address.",
                                NULL, "Not used.",
                                NULL, "Not used.");
        }
    }

    Status = Original(CriticalSection);
    if (CsEntry)
    {
        if (!NT_SUCCESS(Status))
        {
            RtlEnterCriticalSection(&AVrfpCsListLock);
            InsertTailList(&AVrfpCsList, &CsEntry->ListEntry);
            RtlLeaveCriticalSection(&AVrfpCsListLock);
        }
        else
        {
            AVrfpFreeMemory(CsEntry);
        }
    }
    return Status;
}

NTSTATUS
NTAPI
AVrfpRtlEnterCriticalSection(PRTL_CRITICAL_SECTION CriticalSection)
{
    RTL_ENTER_CS_FN Original =
        (RTL_ENTER_CS_FN)AVrfpGetOriginalThunk("RtlEnterCriticalSection");
    NTSTATUS Status;

    AVrfpBeforeCsUse(CriticalSection);
    Status = Original(CriticalSection);
    if (NT_SUCCESS(Status))
        AVrfpNoteCsAcquired(CriticalSection);
    return Status;
}

LOGICAL
NTAPI
AVrfpRtlTryEnterCriticalSection(PRTL_CRITICAL_SECTION CriticalSection)
{
    RTL_TRY_ENTER_CS_FN Original =
        (RTL_TRY_ENTER_CS_FN)AVrfpGetOriginalThunk("RtlTryEnterCriticalSection");
    LOGICAL Result;

    AVrfpBeforeCsUse(CriticalSection);
    Result = Original(CriticalSection);
    if (Result)
        AVrfpNoteCsAcquired(CriticalSection);
    return Result;
}

NTSTATUS
NTAPI
AVrfpRtlLeaveCriticalSection(PRTL_CRITICAL_SECTION CriticalSection)
{
    RTL_LEAVE_CS_FN Original =
        (RTL_LEAVE_CS_FN)AVrfpGetOriginalThunk("RtlLeaveCriticalSection");
    HANDLE CurrentThread = NtCurrentTeb()->ClientId.UniqueThread;
    HANDLE OwnerThread = NULL;
    BOOLEAN EntryExists = FALSE;
    NTSTATUS Status;

    if (AVrfpLockChecksEnabled() && AVrfpCsListReady)
    {
        PAVRF_CS_ENTRY CsEntry;

        RtlEnterCriticalSection(&AVrfpCsListLock);
        CsEntry = AVrfpFindCsEntryLocked(CriticalSection);
        if (CsEntry)
        {
            EntryExists = TRUE;
            OwnerThread = CsEntry->OwnerThread;
        }
        RtlLeaveCriticalSection(&AVrfpCsListLock);

        if (!EntryExists && !AVrfpCsLooksInitialized(CriticalSection))
        {
            VerifierStopMessage(APPLICATION_VERIFIER_LOCK_NOT_INITIALIZED |
                                APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                                "Critical section not initialized.",
                                CriticalSection, "Critical section address.",
                                NULL, "Critical section debug info address.",
                                NULL, "Not used.",
                                NULL, "Not used.");
        }
        else if (EntryExists && !OwnerThread)
        {
            VerifierStopMessage(APPLICATION_VERIFIER_LOCK_OVER_RELEASED |
                                APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                                "Critical section over-released or corrupted.",
                                CriticalSection, "Critical section address.",
                                (PVOID)(ULONG_PTR)-1, "Lock count.",
                                NULL, "Expected least significant bit.",
                                NULL, "Critical section debug info address.");
        }
        else if (EntryExists && OwnerThread != CurrentThread)
        {
            VerifierStopMessage(APPLICATION_VERIFIER_LOCK_INVALID_OWNER,
                                "Invalid critical section owner thread.",
                                CriticalSection, "Critical section address.",
                                OwnerThread, "Owning thread.",
                                CurrentThread, "Expected owning thread.",
                                NULL, "Critical section debug info address.");
        }
    }

    Status = Original(CriticalSection);

    if (EntryExists && OwnerThread == CurrentThread)
    {
        PAVRF_CS_ENTRY CsEntry;

        RtlEnterCriticalSection(&AVrfpCsListLock);
        CsEntry = AVrfpFindCsEntryLocked(CriticalSection);
        if (CsEntry && CsEntry->OwnerThread == CurrentThread)
        {
            if (CsEntry->RecursionCount > 0)
                CsEntry->RecursionCount--;
            if (!CsEntry->RecursionCount)
                CsEntry->OwnerThread = NULL;
        }
        RtlLeaveCriticalSection(&AVrfpCsListLock);
    }
    return Status;
}

LOGICAL
NTAPI
AVrfpRtlFreeHeap(HANDLE HeapHandle, ULONG Flags, PVOID BaseAddress)
{
    RTL_FREE_HEAP_FN Original =
        (RTL_FREE_HEAP_FN)AVrfpGetOriginalThunk("RtlFreeHeap");
    SIZE_T BlockSize = 0;
    PAVRF_CS_ENTRY CsEntry = NULL;
    PVOID HeapLockAddress = NULL;

    if (BaseAddress && AVrfpLockChecksEnabled() && AVrfpCsListReady)
    {
        _SEH2_TRY
        {
            BlockSize = RtlSizeHeap(HeapHandle, Flags, BaseAddress);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            BlockSize = 0;
        }
        _SEH2_END;

        if (BlockSize && BlockSize != (SIZE_T)-1)
        {
            RtlEnterCriticalSection(&AVrfpCsListLock);
            CsEntry = AVrfpFindCsInRangeLocked(BaseAddress, BlockSize);
            if (CsEntry)
                HeapLockAddress = CsEntry->CriticalSection;
            RtlLeaveCriticalSection(&AVrfpCsListLock);
            if (HeapLockAddress)
            {
                VerifierStopMessage(APPLICATION_VERIFIER_LOCK_IN_FREED_HEAP |
                                    APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                                    "Freeing heap block containing an active critical section.",
                                    HeapLockAddress, "Critical section address.",
                                    NULL, "Critical section initialization stack trace.",
                                    BaseAddress, "Heap block address.",
                                    (PVOID)(ULONG_PTR)BlockSize, "Heap block size.");
            }
        }
    }

    if (Original(HeapHandle, Flags, BaseAddress))
    {
        if (HeapLockAddress)
            AVrfpForgetCsInRange(BaseAddress, BlockSize);
        return TRUE;
    }
    return FALSE;
}

static
PAVRF_THREAD_START_CONTEXT
AVrfpDetachCurrentThreadContext(VOID)
{
    HANDLE CurrentThread = NtCurrentTeb()->ClientId.UniqueThread;
    PAVRF_THREAD_START_CONTEXT Result = NULL;
    PLIST_ENTRY Entry;

    if (!AVrfpCsListReady)
        return NULL;

    RtlEnterCriticalSection(&AVrfpCsListLock);
    for (Entry = AVrfpThreadContextList.Flink;
         Entry != &AVrfpThreadContextList;
         Entry = Entry->Flink)
    {
        PAVRF_THREAD_START_CONTEXT Context =
            CONTAINING_RECORD(Entry, AVRF_THREAD_START_CONTEXT, ListEntry);
        if (Context->OwnerThread == CurrentThread)
        {
            RemoveEntryList(&Context->ListEntry);
            Result = Context;
            break;
        }
    }
    RtlLeaveCriticalSection(&AVrfpCsListLock);
    return Result;
}

static
DWORD
WINAPI
AVrfpThreadStartup(PVOID Parameter)
{
    PAVRF_THREAD_START_CONTEXT Context = Parameter;
    AVRF_WIN32_THREAD_START_ROUTINE StartRoutine = Context->StartRoutine;
    PVOID StartParameter = Context->StartParameter;
    PAVRF_THREAD_START_CONTEXT Detached;
    DWORD Result;

    Context->OwnerThread = NtCurrentTeb()->ClientId.UniqueThread;
    RtlEnterCriticalSection(&AVrfpCsListLock);
    InsertTailList(&AVrfpThreadContextList, &Context->ListEntry);
    RtlLeaveCriticalSection(&AVrfpCsListLock);

    Result = StartRoutine(StartParameter);
    AVrfpCheckThreadOwnsLocks();
    Detached = AVrfpDetachCurrentThreadContext();
    if (Detached)
        AVrfpFreeMemory(Detached);
    return Result;
}

HANDLE
WINAPI
AVrfpCreateThread(PVOID ThreadAttributes,
                  SIZE_T StackSize,
                  AVRF_WIN32_THREAD_START_ROUTINE StartAddress,
                  PVOID Parameter,
                  DWORD CreationFlags,
                  PDWORD ThreadId)
{
    CREATE_THREAD_FN Original =
        (CREATE_THREAD_FN)AVrfpGetOriginalThunk("CreateThread");
    PAVRF_THREAD_START_CONTEXT Context = NULL;
    HANDLE Thread;

    if (AVrfpLockChecksEnabled())
    {
        Context = AVrfpAllocateZeroed(sizeof(*Context));
        if (Context)
        {
            Context->StartRoutine = StartAddress;
            Context->StartParameter = Parameter;
        }
    }

    if (Context)
        Thread = Original(ThreadAttributes, StackSize, AVrfpThreadStartup, Context, CreationFlags, ThreadId);
    else
        Thread = Original(ThreadAttributes, StackSize, StartAddress, Parameter, CreationFlags, ThreadId);

    if (!Thread && Context)
        AVrfpFreeMemory(Context);
    return Thread;
}

VOID
WINAPI
AVrfpExitThread(DWORD ExitCode)
{
    EXIT_THREAD_FN Original =
        (EXIT_THREAD_FN)AVrfpGetOriginalThunk("ExitThread");
    PAVRF_THREAD_START_CONTEXT Context;

    AVrfpCheckThreadOwnsLocks();
    Context = AVrfpDetachCurrentThreadContext();
    if (Context)
        AVrfpFreeMemory(Context);
    Original(ExitCode);
}

BOOL
WINAPI
AVrfpCloseHandle(HANDLE Handle)
{
    CLOSE_HANDLE_FN Original =
        (CLOSE_HANDLE_FN)AVrfpGetOriginalThunk("CloseHandle");

    if (Handle && AVrfpHandleChecksEnabled())
    {
        OBJECT_BASIC_INFORMATION BasicInformation;
        NTSTATUS Status;

        Status = NtQueryObject(Handle,
                               ObjectBasicInformation,
                               &BasicInformation,
                               sizeof(BasicInformation),
                               NULL);
        if (!NT_SUCCESS(Status))
        {
            VerifierStopMessage(APPLICATION_VERIFIER_INVALID_HANDLE |
                                APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                                "Invalid handle exception for current stack trace.",
                                NULL, "Not used.",
                                NULL, "Not used.",
                                NULL, "Not used.",
                                NULL, "Not used.");
        }
    }

    return Original(Handle);
}

static
DWORD
WINAPI
AVrfpWaitForMultipleObjectsCommon(DWORD Count,
                                  const HANDLE *Handles,
                                  BOOL WaitAll,
                                  DWORD Milliseconds,
                                  BOOL Alertable,
                                  BOOLEAN Extended)
{
    WAIT_MULTIPLE_EX_FN OriginalEx;
    WAIT_MULTIPLE_FN Original;

    if ((!Count || !Handles) && AVrfpHandleChecksEnabled())
    {
        VerifierStopMessage(APPLICATION_VERIFIER_INCORRECT_WAIT_CALL |
                            APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                            "Invalid parameters for WaitForMultipleObjects call.",
                            (PVOID)Handles, "Address of object handles vector.",
                            (PVOID)(ULONG_PTR)Count, "Number of handles.",
                            NULL, "Not used.",
                            NULL, "Not used.");
    }

    if (Extended)
    {
        OriginalEx = (WAIT_MULTIPLE_EX_FN)AVrfpGetOriginalThunk("WaitForMultipleObjectsEx");
        return OriginalEx(Count, Handles, WaitAll, Milliseconds, Alertable);
    }

    Original = (WAIT_MULTIPLE_FN)AVrfpGetOriginalThunk("WaitForMultipleObjects");
    return Original(Count, Handles, WaitAll, Milliseconds);
}

DWORD
WINAPI
AVrfpWaitForMultipleObjects(DWORD Count, const HANDLE *Handles, BOOL WaitAll, DWORD Milliseconds)
{
    return AVrfpWaitForMultipleObjectsCommon(Count, Handles, WaitAll, Milliseconds, FALSE, FALSE);
}

DWORD
WINAPI
AVrfpWaitForMultipleObjectsEx(DWORD Count, const HANDLE *Handles, BOOL WaitAll, DWORD Milliseconds, BOOL Alertable)
{
    return AVrfpWaitForMultipleObjectsCommon(Count, Handles, WaitAll, Milliseconds, Alertable, TRUE);
}

static
BOOLEAN
AVrfpUnicodeStringIs(PCWSTR String, PCWSTR Expected)
{
    if (!String || !Expected)
        return FALSE;
    while (*String && *Expected)
    {
        if (*String != *Expected)
            return FALSE;
        String++;
        Expected++;
    }
    return *String == *Expected;
}

BOOL
WINAPI
AVrfpSetEvent(HANDLE Handle)
{
    SET_EVENT_FN Original =
        (SET_EVENT_FN)AVrfpGetOriginalThunk("SetEvent");

    if (AVrfpHandleChecksEnabled())
    {
        union
        {
            OBJECT_TYPE_INFORMATION TypeInformation;
            UCHAR Storage[256];
        } ObjectType;
        NTSTATUS Status;

        RtlZeroMemory(&ObjectType, sizeof(ObjectType));
        Status = NtQueryObject(Handle,
                               ObjectTypeInformation,
                               &ObjectType,
                               sizeof(ObjectType),
                               NULL);
        if (!NT_SUCCESS(Status))
        {
            VerifierStopMessage(APPLICATION_VERIFIER_INVALID_HANDLE |
                                APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                                "Invalid handle exception for current stack trace.",
                                NULL, "Not used.",
                                NULL, "Not used.",
                                NULL, "Not used.",
                                NULL, "Not used.");
        }
        else if (!AVrfpUnicodeStringIs(ObjectType.TypeInformation.TypeName.Buffer, L"Event"))
        {
            VerifierStopMessage(APPLICATION_VERIFIER_INCORRECT_OBJECT_TYPE |
                                APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                                "Incorrect object type for handle.",
                                Handle, "Handle value.",
                                ObjectType.TypeInformation.TypeName.Buffer, "Object type name.",
                                L"Event", "Expected object type name.",
                                NULL, "Not used.");
        }
    }

    return Original(Handle);
}

BOOL
WINAPI
AVrfpTerminateThread(HANDLE Thread, DWORD ExitCode)
{
    TERMINATE_THREAD_FN Original =
        (TERMINATE_THREAD_FN)AVrfpGetOriginalThunk("TerminateThread");

    if (AVrfpDangerousChecksEnabled())
    {
        VerifierStopMessage(APPLICATION_VERIFIER_TERMINATE_THREAD_CALL |
                            APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                            "Dangerous call to TerminateThread.",
                            NtCurrentTeb()->ClientId.UniqueThread, "Thread ID for the caller of TerminateThread.",
                            NULL, "Not used.",
                            NULL, "Not used.",
                            NULL, "Not used.");
    }

    return Original(Thread, ExitCode);
}

BOOL
WINAPI
AVrfpVirtualFree(PVOID BaseAddress, SIZE_T Size, DWORD FreeType)
{
    VIRTUAL_FREE_FN Original =
        (VIRTUAL_FREE_FN)AVrfpGetOriginalThunk("VirtualFree");
    PVOID MemoryLockAddress = NULL;
    MEMORY_BASIC_INFORMATION MemoryInfo = { 0 };

    if (BaseAddress && (FreeType & MEM_RELEASE) && AVrfpLockChecksEnabled() && AVrfpCsListReady)
    {
        NTSTATUS Status;

        Status = NtQueryVirtualMemory(NtCurrentProcess(),
                                      BaseAddress,
                                      MemoryBasicInformation,
                                      &MemoryInfo,
                                      sizeof(MemoryInfo),
                                      NULL);
        if (NT_SUCCESS(Status))
        {
            PAVRF_CS_ENTRY CsEntry;

            RtlEnterCriticalSection(&AVrfpCsListLock);
            CsEntry = AVrfpFindCsInRangeLocked(MemoryInfo.BaseAddress, MemoryInfo.RegionSize);
            if (CsEntry)
                MemoryLockAddress = CsEntry->CriticalSection;
            RtlLeaveCriticalSection(&AVrfpCsListLock);
            if (MemoryLockAddress)
            {
                VerifierStopMessage(APPLICATION_VERIFIER_LOCK_IN_FREED_VMEM |
                                    APPLICATION_VERIFIER_CONTINUABLE_BREAK,
                                    "Freeing virtual memory containing an active critical section.",
                                    MemoryLockAddress, "Critical section address.",
                                    NULL, "Critical section initialization stack trace.",
                                    MemoryInfo.BaseAddress, "Memory block address.",
                                    (PVOID)(ULONG_PTR)MemoryInfo.RegionSize, "Memory block size.");
            }
        }
    }

    if (Original(BaseAddress, Size, FreeType))
    {
        if (MemoryLockAddress)
            AVrfpForgetCsInRange(MemoryInfo.BaseAddress, MemoryInfo.RegionSize);
        return TRUE;
    }
    return FALSE;
}

BOOL
NTAPI
VerifierIsCurrentThreadHoldingLocks(VOID)
{
    HANDLE CurrentThread = NtCurrentTeb()->ClientId.UniqueThread;
    BOOLEAN Holding;

    if (!AVrfpLockChecksEnabled() || !AVrfpCsListReady)
        return FALSE;

    RtlEnterCriticalSection(&AVrfpCsListLock);
    Holding = AVrfpCountOwnedCsLocked(CurrentThread) != 0;
    RtlLeaveCriticalSection(&AVrfpCsListLock);
    return Holding;
}

BOOL
NTAPI
VerifierIsPerUserSettingsEnabled(VOID)
{
    return (SharedUserData->ImageFileExecutionOptions & 1) != 0;
}
