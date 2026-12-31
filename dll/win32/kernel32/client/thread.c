/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/client/thread.c
 * PURPOSE:         Thread functions
 * PROGRAMMERS:     Alex Ionescu (alex.ionescu@reactos.org)
 *                  Ariadne (ariadne@xs4all.nl)
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

NTSTATUS
WINAPI
BasepNotifyCsrOfThread(
    _In_ HANDLE ThreadHandle,
    _In_ PCLIENT_ID ClientId)
{
    BASE_API_MESSAGE Message;

    ASSERT(ThreadHandle != NULL);
    ASSERT(ClientId->UniqueThread != NULL);

    Message.Data.CreateThreadRequest.ThreadHandle = ThreadHandle;
    Message.Data.CreateThreadRequest.ClientId = *ClientId;
    return CsrClientCallServer((PCSR_API_MESSAGE)&Message, NULL,
                               CSR_CREATE_API_NUMBER(BASESRV_SERVERDLL_INDEX, BasepCreateThread),
                               sizeof(Message.Data.CreateThreadRequest));
}

/* Hooking code on x86 expects the Windows hot-patch entry here */
VOID
FASTCALL
DECLSPEC_HOTPATCH
BaseThreadInitThunk(
    _In_ DWORD Unknown,
    _In_ LPTHREAD_START_ROUTINE lpStartAddress,
    _In_ LPVOID lpParameter)
{
    UNREFERENCED_PARAMETER(Unknown);

    NtSetInformationThread(NtCurrentThread(), ThreadQuerySetWin32StartAddress, &lpStartAddress, sizeof(lpStartAddress));
    if (NtCurrentTeb()->NtTib.Version == (30 << 8) && !BaseRunningInServerProcess)
        CsrNewThread();
    ExitThread(lpStartAddress(lpParameter));
}

DECLSPEC_NORETURN
VOID
WINAPI
BaseThreadStartup(
    _In_ LPTHREAD_START_ROUTINE lpStartAddress,
    _In_ LPVOID lpParameter)
{
    _SEH2_TRY
    {
        BaseThreadInitThunk(0, lpStartAddress, lpParameter);
    }
    _SEH2_EXCEPT(UnhandledExceptionFilter(_SEH2_GetExceptionInformation()))
    {
        ExitProcess(_SEH2_GetExceptionCode());
    }
    _SEH2_END;
    UNREACHABLE;
}

static NTSTATUS
BasepGiveThreadActivationContext(
    _In_ PTEB Teb)
{
    PACTIVATION_CONTEXT Context = NULL;
    ULONG_PTR Cookie;
    NTSTATUS Status;

    Status = RtlGetActiveActivationContext(&Context);
    if (!NT_SUCCESS(Status) || !Context)
        return Status;

    Status = RtlAllocateActivationContextStack(&Teb->ActivationContextStackPointer);
    if (NT_SUCCESS(Status))
        Status = RtlActivateActivationContextEx(RTL_ACTIVATE_ACTIVATION_CONTEXT_EX_FLAG_RELEASE_ON_STACK_DEALLOCATION,
                                                Teb, Context, &Cookie);
    RtlReleaseActivationContext(Context);
    return Status;
}

HANDLE
WINAPI
DECLSPEC_HOTPATCH
CreateRemoteThreadEx(HANDLE hProcess, LPSECURITY_ATTRIBUTES lpThreadAttributes, SIZE_T dwStackSize,
                     LPTHREAD_START_ROUTINE lpStartAddress, LPVOID lpParameter, DWORD dwCreationFlags,
                     LPPROC_THREAD_ATTRIBUTE_LIST lpAttributeList, LPDWORD lpThreadId)
{
    ULONG_PTR Buffer[(FIELD_OFFSET(PS_ATTRIBUTE_LIST, Attributes) + 2 * sizeof(PS_ATTRIBUTE)) / sizeof(ULONG_PTR)];
    PPS_ATTRIBUTE_LIST List = (PPS_ATTRIBUTE_LIST)Buffer;
    OBJECT_ATTRIBUTES LocalAttributes;
    BOOLEAN Reservation = (dwCreationFlags & STACK_SIZE_PARAM_IS_A_RESERVATION) != 0;
    CLIENT_ID ClientId = { NULL, NULL };
    HANDLE Thread = NULL;
    PTEB Teb = NULL;
    NTSTATUS Status;

    C_ASSERT(sizeof(Buffer) == FIELD_OFFSET(PS_ATTRIBUTE_LIST, Attributes) + 2 * sizeof(PS_ATTRIBUTE));

    Status = BasepValidateThreadAttributeList(lpAttributeList);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return NULL;
    }

    RtlZeroMemory(Buffer, sizeof(Buffer));
    List->TotalLength = sizeof(Buffer);
    List->Attributes[0].Attribute = PS_ATTRIBUTE_CLIENT_ID;
    List->Attributes[0].Size = sizeof(ClientId);
    List->Attributes[0].ValuePtr = &ClientId;
    List->Attributes[1].Attribute = PS_ATTRIBUTE_TEB_ADDRESS;
    List->Attributes[1].Size = sizeof(Teb);
    List->Attributes[1].ValuePtr = &Teb;

    Status = NtCreateThreadEx(&Thread, THREAD_ALL_ACCESS,
                              BaseFormatObjectAttributes(&LocalAttributes, lpThreadAttributes),
                              hProcess, (PVOID)lpStartAddress, lpParameter, THREAD_CREATE_FLAGS_CREATE_SUSPENDED, 0,
                              Reservation ? 0 : dwStackSize, Reservation ? dwStackSize : 0, List);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return NULL;
    }

    ASSERT(Thread != NULL);
    ASSERT(Teb != NULL);
    ASSERT(ClientId.UniqueThread != NULL);

    if (ClientId.UniqueProcess == NtCurrentTeb()->ClientId.UniqueProcess)
        Status = BasepGiveThreadActivationContext(Teb);
    if (NT_SUCCESS(Status) && !BaseRunningInServerProcess)
        Status = BasepNotifyCsrOfThread(Thread, &ClientId);
    if (NT_SUCCESS(Status) && lpAttributeList)
        Status = BasepApplyThreadAttributeList(lpAttributeList, Thread);
    if (NT_SUCCESS(Status) && !(dwCreationFlags & CREATE_SUSPENDED))
        Status = NtResumeThread(Thread, NULL);
    if (!NT_SUCCESS(Status))
    {
        NtTerminateThread(Thread, Status);
        NtClose(Thread);
        BaseSetLastNTError(Status);
        return NULL;
    }

    if (lpThreadId)
        *lpThreadId = HandleToUlong(ClientId.UniqueThread);
    return Thread;
}

HANDLE
WINAPI
DECLSPEC_HOTPATCH
CreateRemoteThread(HANDLE hProcess, LPSECURITY_ATTRIBUTES lpThreadAttributes, SIZE_T dwStackSize,
                   LPTHREAD_START_ROUTINE lpStartAddress, LPVOID lpParameter, DWORD dwCreationFlags, LPDWORD lpThreadId)
{
    return CreateRemoteThreadEx(hProcess, lpThreadAttributes, dwStackSize, lpStartAddress, lpParameter, dwCreationFlags,
                                NULL, lpThreadId);
}

HANDLE
WINAPI
DECLSPEC_HOTPATCH
CreateThread(LPSECURITY_ATTRIBUTES lpThreadAttributes, SIZE_T dwStackSize, LPTHREAD_START_ROUTINE lpStartAddress,
             LPVOID lpParameter, DWORD dwCreationFlags, LPDWORD lpThreadId)
{
    return CreateRemoteThreadEx(NtCurrentProcess(), lpThreadAttributes, dwStackSize, lpStartAddress, lpParameter,
                                dwCreationFlags, NULL, lpThreadId);
}

VOID
WINAPI
DECLSPEC_HOTPATCH
ExitThread(DWORD dwExitCode)
{
    ULONG Last = FALSE;

    if (NT_SUCCESS(NtQueryInformationThread(NtCurrentThread(), ThreadAmILastThread, &Last, sizeof(Last), NULL)) && Last)
        ExitProcess(dwExitCode);
    RtlExitUserThread(dwExitCode);
    UNREACHABLE;
}

DWORD
WINAPI
GetCurrentThreadId(VOID)
{
    return HandleToUlong(NtCurrentTeb()->ClientId.UniqueThread);
}

DWORD
WINAPI
Wow64SuspendThread(HANDLE hThread)
{
    ULONG Previous;
    NTSTATUS Status = BasepSuspendWow64Thread(hThread, &Previous);

    if (NT_SUCCESS(Status))
        return Previous;
    if (Status == STATUS_NOT_IMPLEMENTED)
        SetLastError(ERROR_NOT_SUPPORTED);
    else
        BaseSetLastNTError(Status);
    return (DWORD)-1;
}

/* The kernel counts a saturated priority one step past what the API names */
C_ASSERT(THREAD_PRIORITY_TIME_CRITICAL == THREAD_BASE_PRIORITY_LOWRT);
C_ASSERT(THREAD_PRIORITY_IDLE == THREAD_BASE_PRIORITY_IDLE);

int
WINAPI
DECLSPEC_HOTPATCH
GetThreadPriority(HANDLE hThread)
{
    THREAD_BASIC_INFORMATION Information;
    NTSTATUS Status;

    Status = NtQueryInformationThread(hThread, ThreadBasicInformation, &Information, sizeof(Information), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return THREAD_PRIORITY_ERROR_RETURN;
    }

    if (Information.BasePriority == THREAD_BASE_PRIORITY_LOWRT + 1)
        return THREAD_PRIORITY_TIME_CRITICAL;
    if (Information.BasePriority == THREAD_BASE_PRIORITY_IDLE - 1)
        return THREAD_PRIORITY_IDLE;
    return Information.BasePriority;
}

/* What a thread had before it went into the background, kept in TEB.SavedPriorityState */
typedef union _BASEP_SAVED_PRIORITY
{
    struct
    {
        ULONG InBackground : 1;
        ULONG IoPriority : 3;
        ULONG PagePriority : 4;
        LONG BasePriority : 8;
    };
    PVOID State;
} BASEP_SAVED_PRIORITY;

C_ASSERT(sizeof(BASEP_SAVED_PRIORITY) == sizeof(PVOID));

#define BACKGROUND_THREAD_PRIORITY 4
#define BACKGROUND_IO_PRIORITY 0

static NTSTATUS
BasepSetThreadPriorities(
    _In_ HANDLE Thread,
    _In_ THREADINFOCLASS PriorityClass,
    _In_ LONG Priority,
    _In_ ULONG IoPriority,
    _In_ ULONG PagePriority)
{
    NTSTATUS Status;

    Status = NtSetInformationThread(Thread, PriorityClass, &Priority, sizeof(Priority));
    if (NT_SUCCESS(Status))
        Status = NtSetInformationThread(NtCurrentThread(), ThreadIoPriority, &IoPriority, sizeof(IoPriority));
    if (NT_SUCCESS(Status))
        Status = NtSetInformationThread(NtCurrentThread(), ThreadPagePriority, &PagePriority, sizeof(PagePriority));
    return Status;
}

static BOOL
BasepSetThreadBackgroundMode(
    _In_ HANDLE Thread,
    _In_ BOOLEAN Begin)
{
    PTEB Teb = NtCurrentTeb();
    BASEP_SAVED_PRIORITY Saved = { .State = Teb->SavedPriorityState }, New = { .State = NULL };
    THREAD_BASIC_INFORMATION Information;
    ULONG IoPriority = 0, PagePriority = 0;
    NTSTATUS Status;

    Status = NtQueryInformationThread(Thread, ThreadBasicInformation, &Information, sizeof(Information), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    if (Information.ClientId.UniqueThread != Teb->ClientId.UniqueThread)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Begin == Saved.InBackground)
    {
        SetLastError(Begin ? ERROR_THREAD_MODE_ALREADY_BACKGROUND : ERROR_THREAD_MODE_NOT_BACKGROUND);
        return FALSE;
    }

    if (Begin)
    {
        Status = NtQueryInformationThread(NtCurrentThread(), ThreadIoPriority, &IoPriority, sizeof(IoPriority), NULL);
        if (NT_SUCCESS(Status))
            Status = NtQueryInformationThread(NtCurrentThread(), ThreadPagePriority, &PagePriority, sizeof(PagePriority), NULL);
        if (NT_SUCCESS(Status))
        {
            New.InBackground = TRUE;
            New.IoPriority = IoPriority;
            New.PagePriority = PagePriority;
            New.BasePriority = Information.BasePriority;
            ASSERT(New.IoPriority == IoPriority);
            ASSERT(New.PagePriority == PagePriority);
            ASSERT(New.BasePriority == Information.BasePriority);
            Status = BasepSetThreadPriorities(Thread, ThreadActualBasePriority, BACKGROUND_THREAD_PRIORITY,
                                              BACKGROUND_IO_PRIORITY, MEMORY_PRIORITY_VERY_LOW);
        }
    }
    else
    {
        Status = BasepSetThreadPriorities(Thread, ThreadBasePriority, Saved.BasePriority, Saved.IoPriority, Saved.PagePriority);
    }
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    Teb->SavedPriorityState = New.State;
    return TRUE;
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
SetThreadPriority(HANDLE hThread, int nPriority)
{
    LONG Priority = nPriority;
    NTSTATUS Status;

    if (nPriority == THREAD_MODE_BACKGROUND_BEGIN || nPriority == THREAD_MODE_BACKGROUND_END)
        return BasepSetThreadBackgroundMode(hThread, nPriority == THREAD_MODE_BACKGROUND_BEGIN);

    if (nPriority == THREAD_PRIORITY_TIME_CRITICAL)
        Priority = THREAD_BASE_PRIORITY_LOWRT + 1;
    else if (nPriority == THREAD_PRIORITY_IDLE)
        Priority = THREAD_BASE_PRIORITY_IDLE - 1;

    Status = NtSetInformationThread(hThread, ThreadBasePriority, &Priority, sizeof(Priority));
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

DWORD_PTR
WINAPI
SetThreadAffinityMask(HANDLE hThread, DWORD_PTR dwThreadAffinityMask)
{
    THREAD_BASIC_INFORMATION Information;
    KAFFINITY Mask = dwThreadAffinityMask;
    NTSTATUS Status;

    Status = NtQueryInformationThread(hThread, ThreadBasicInformation, &Information, sizeof(Information), NULL);
    if (NT_SUCCESS(Status))
        Status = NtSetInformationThread(hThread, ThreadAffinityMask, &Mask, sizeof(Mask));
    if (NT_SUCCESS(Status))
        return Information.AffinityMask;
    BaseSetLastNTError(Status);
    return 0;
}

BOOL
WINAPI
SetThreadIdealProcessorEx(HANDLE hThread, PPROCESSOR_NUMBER lpIdealProcessor, PPROCESSOR_NUMBER lpPreviousIdealProcessor)
{
    PROCESSOR_NUMBER Processor = *lpIdealProcessor;
    NTSTATUS Status;

    /* This information class returns the previous processor in the same buffer */
    Status = NtSetInformationThread(hThread, ThreadIdealProcessorEx, &Processor, sizeof(Processor));
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    if (lpPreviousIdealProcessor)
        *lpPreviousIdealProcessor = Processor;
    return TRUE;
}

BOOL
WINAPI
SetThreadStackGuarantee(PULONG StackSizeInBytes)
{
    PTEB Teb = NtCurrentTeb();
    ULONG Requested = *StackSizeInBytes, Current = Teb->GuaranteedStackBytes, Minimum;
    SIZE_T Size, Room;
    PVOID Base;
    NTSTATUS Status;

    *StackSizeInBytes = Current;
    if (Requested == 0)
        return TRUE;

    Minimum = sizeof(PVOID) == sizeof(ULONG64) ? 2 * PAGE_SIZE : PAGE_SIZE;
    if (Requested > MAXULONG - (PAGE_SIZE - 1) ||
        ROUND_TO_PAGES(Requested) >= (ULONG_PTR)Teb->NtTib.StackBase - (ULONG_PTR)Teb->DeallocationStack)
    {
        BaseSetLastNTError(STATUS_INVALID_PARAMETER);
        return FALSE;
    }
    Requested = max(ROUND_TO_PAGES(Requested), Minimum);
    if (Requested <= Current)
        return TRUE;

    /* The whole guarantee becomes guard pages now, so that no large frame steps over it unseen */
    Size = (SIZE_T)Requested + PAGE_SIZE;
    Room = (ULONG_PTR)Teb->NtTib.StackLimit - (ULONG_PTR)Teb->DeallocationStack;
    if (Size >= Room)
    {
        BaseSetLastNTError(STATUS_INVALID_PARAMETER);
        return FALSE;
    }
    Base = (PVOID)((ULONG_PTR)Teb->NtTib.StackLimit - Size);
    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size, MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    ASSERT(Base >= Teb->DeallocationStack);
    Teb->GuaranteedStackBytes = Requested;
    return TRUE;
}

LANGID
WINAPI
SetThreadUILanguage(LANGID LangId)
{
    static const LCID Placeholder[] = { LOCALE_SYSTEM_DEFAULT, LOCALE_USER_DEFAULT, LOCALE_CUSTOM_DEFAULT,
                                        LOCALE_CUSTOM_UI_DEFAULT, LOCALE_CUSTOM_UNSPECIFIED, LANG_INVARIANT };
    WCHAR List[LOCALE_NAME_MAX_LENGTH + 1];
    UNICODE_STRING Name;
    DWORD Error = ERROR_SUCCESS;
    NTSTATUS Status;
    ULONG Count, i;

    for (i = 0; i < RTL_NUMBER_OF(Placeholder); i++)
    {
        if (LangId == LANGIDFROMLCID(Placeholder[i]))
            Error = ERROR_NOT_SUPPORTED;
    }

    /* The language list ends with two terminators */
    RtlInitEmptyUnicodeString(&Name, List, sizeof(List) - 2 * sizeof(UNICODE_NULL));
    if (!LangId)
    {
        RtlSetThreadPreferredUILanguages(MUI_CONSOLE_FILTER, NULL, NULL);
    }
    else if (Error == ERROR_SUCCESS &&
             !NT_SUCCESS(RtlLcidToLocaleName(MAKELCID(LangId, SORT_DEFAULT), &Name, RTL_LOCALE_ALLOW_NEUTRAL_NAMES, FALSE)))
    {
        Error = ERROR_FILE_NOT_FOUND;
    }
    else if (Error == ERROR_SUCCESS)
    {
        ASSERT(Name.Length <= sizeof(List) - 2 * sizeof(UNICODE_NULL));
        List[Name.Length / sizeof(WCHAR)] = UNICODE_NULL;
        List[Name.Length / sizeof(WCHAR) + 1] = UNICODE_NULL;
        Status = RtlSetThreadPreferredUILanguages(MUI_LANGUAGE_NAME, List, &Count);
        if (!NT_SUCCESS(Status))
            Error = RtlNtStatusToDosError(Status);
    }

    SetLastError(Error);
    return LangId && Error == ERROR_SUCCESS ? LangId : GetThreadUILanguage();
}

static VOID
CALLBACK
BasepRunApc(ULONG_PTR Routine, ULONG_PTR Data, ULONG_PTR Context)
{
    ULONG_PTR Cookie = 0;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    if (Context)
        Status = RtlActivateActivationContext(0, (HANDLE)Context, &Cookie);
    _SEH2_TRY
    {
        ((PAPCFUNC)Routine)(Data);
    }
    _SEH2_FINALLY
    {
        if (NT_SUCCESS(Status))
            RtlDeactivateActivationContext(0, Cookie);
        if (Context)
            RtlReleaseActivationContext((PACTIVATION_CONTEXT)Context);
    }
    _SEH2_END;
}

DWORD
WINAPI
QueueUserAPC(PAPCFUNC pfnAPC, HANDLE hThread, ULONG_PTR dwData)
{
    THREAD_BASIC_INFORMATION Information;
    PACTIVATION_CONTEXT Context = NULL;
    NTSTATUS Status;

    /* An activation context only means something inside its own process */
    if (NT_SUCCESS(NtQueryInformationThread(hThread, ThreadBasicInformation, &Information, sizeof(Information), NULL)) &&
        Information.ClientId.UniqueProcess == NtCurrentTeb()->ClientId.UniqueProcess &&
        !NT_SUCCESS(RtlGetActiveActivationContext(&Context)))
    {
        Context = NULL;
    }

    Status = NtQueueApcThread(hThread, (PKNORMAL_ROUTINE)BasepRunApc, (PVOID)pfnAPC, (PVOID)dwData, Context);
    if (NT_SUCCESS(Status))
        return TRUE;
    if (Context)
        RtlReleaseActivationContext(Context);
    BaseSetLastNTError(Status);
    return FALSE;
}

BOOL
WINAPI
GetThreadSelectorEntry(HANDLE hThread, DWORD dwSelector, LPLDT_ENTRY lpSelectorEntry)
{
    struct
    {
        ULONG Selector;
        LDT_ENTRY Descriptor;
    } Table = { .Selector = dwSelector };
    NTSTATUS Status;

    /* A 64-bit thread has no descriptor table to look the selector up in, whatever the handle is */
    if (sizeof(PVOID) != sizeof(ULONG))
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }

    Status = NtQueryInformationThread(hThread, ThreadDescriptorTableEntry, &Table, sizeof(Table), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    *lpSelectorEntry = Table.Descriptor;
    return TRUE;
}

/* EOF */
