/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a process tells about itself and what can be set for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "include/process.h"

#define NDEBUG
#include <debug.h>

#define BASEP_AFFINITY_UPDATE_MODE_PERMANENT 0x00000002

/* The I/O and page priorities of a process in background mode and out of it */
#define BASEP_IO_PRIORITY_VERY_LOW 0
#define BASEP_IO_PRIORITY_NORMAL 2
#define BASEP_PAGE_PRIORITY_VERY_LOW 1
#define BASEP_PAGE_PRIORITY_NORMAL 5

static const struct
{
    DWORD Win32Class;
    UCHAR NtClass;
} BasepPriorityClasses[] =
{
    { IDLE_PRIORITY_CLASS, PROCESS_PRIORITY_CLASS_IDLE },
    { BELOW_NORMAL_PRIORITY_CLASS, PROCESS_PRIORITY_CLASS_BELOW_NORMAL },
    { NORMAL_PRIORITY_CLASS, PROCESS_PRIORITY_CLASS_NORMAL },
    { ABOVE_NORMAL_PRIORITY_CLASS, PROCESS_PRIORITY_CLASS_ABOVE_NORMAL },
    { HIGH_PRIORITY_CLASS, PROCESS_PRIORITY_CLASS_HIGH },
    { REALTIME_PRIORITY_CLASS, PROCESS_PRIORITY_CLASS_REALTIME }
};

static BOOL
BasepQueryProcess(
    _In_ HANDLE Process,
    _In_ PROCESSINFOCLASS Class,
    _Out_writes_bytes_(Size) PVOID Information,
    _In_ ULONG Size)
{
    NTSTATUS Status = NtQueryInformationProcess(Process, Class, Information, Size, NULL);

    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

static BOOL
BasepSetProcess(
    _In_ HANDLE Process,
    _In_ PROCESSINFOCLASS Class,
    _In_reads_bytes_(Size) PVOID Information,
    _In_ ULONG Size)
{
    NTSTATUS Status = NtSetInformationProcess(Process, Class, Information, Size);

    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

HANDLE
WINAPI
GetCurrentProcess(VOID)
{
    return NtCurrentProcess();
}

HANDLE
WINAPI
GetCurrentThread(VOID)
{
    return NtCurrentThread();
}

DWORD
WINAPI
GetCurrentProcessId(VOID)
{
    return HandleToUlong(NtCurrentTeb()->ClientId.UniqueProcess);
}

HANDLE
WINAPI
OpenProcess(
    DWORD dwDesiredAccess,
    BOOL bInheritHandle,
    DWORD dwProcessId)
{
    OBJECT_ATTRIBUTES Attributes;
    CLIENT_ID ClientId;
    NTSTATUS Status;
    HANDLE Process;

    ClientId.UniqueProcess = UlongToHandle(dwProcessId);
    ClientId.UniqueThread = NULL;
    InitializeObjectAttributes(&Attributes, NULL, bInheritHandle ? OBJ_INHERIT : 0, NULL, NULL);
    Status = NtOpenProcess(&Process, dwDesiredAccess, &Attributes, &ClientId);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return NULL;
    }
    return Process;
}

BOOL
WINAPI
TerminateProcess(
    HANDLE hProcess,
    UINT uExitCode)
{
    NTSTATUS Status;

    /* Here no handle does not mean the process itself, as it does for the system call */
    if (!hProcess)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    RtlReportSilentProcessExit(hProcess, uExitCode);
    Status = NtTerminateProcess(hProcess, uExitCode);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
GetExitCodeProcess(
    HANDLE hProcess,
    LPDWORD lpExitCode)
{
    PROCESS_BASIC_INFORMATION Information;

    if (!BasepQueryProcess(hProcess, ProcessBasicInformation, &Information, sizeof(Information)))
        return FALSE;
    *lpExitCode = Information.ExitStatus;
    return TRUE;
}

DWORD
WINAPI
GetProcessId(
    HANDLE Process)
{
    PROCESS_BASIC_INFORMATION Information;

    if (!BasepQueryProcess(Process, ProcessBasicInformation, &Information, sizeof(Information)))
        return 0;
    return (DWORD)Information.UniqueProcessId;
}

BOOL
WINAPI
GetProcessTimes(
    HANDLE hProcess,
    LPFILETIME lpCreationTime,
    LPFILETIME lpExitTime,
    LPFILETIME lpKernelTime,
    LPFILETIME lpUserTime)
{
    KERNEL_USER_TIMES Times;

    if (!BasepQueryProcess(hProcess, ProcessTimes, &Times, sizeof(Times)))
        return FALSE;
    *lpCreationTime = *(PFILETIME)&Times.CreateTime;
    *lpExitTime = *(PFILETIME)&Times.ExitTime;
    *lpKernelTime = *(PFILETIME)&Times.KernelTime;
    *lpUserTime = *(PFILETIME)&Times.UserTime;
    return TRUE;
}

BOOL
WINAPI
GetProcessIoCounters(
    HANDLE hProcess,
    PIO_COUNTERS lpIoCounters)
{
    return BasepQueryProcess(hProcess, ProcessIoCounters, lpIoCounters, sizeof(*lpIoCounters));
}

BOOL
WINAPI
GetProcessHandleCount(
    HANDLE hProcess,
    PDWORD pdwHandleCount)
{
    DWORD Count;

    if (!BasepQueryProcess(hProcess, ProcessHandleCount, &Count, sizeof(Count)))
        return FALSE;
    *pdwHandleCount = Count;
    return TRUE;
}

BOOL
WINAPI
IsProcessCritical(
    HANDLE hProcess,
    PBOOL Critical)
{
    ULONG BreakOnTermination;

    if (!BasepQueryProcess(hProcess, ProcessBreakOnTermination, &BreakOnTermination, sizeof(BreakOnTermination)))
        return FALSE;
    *Critical = BreakOnTermination != 0;
    return TRUE;
}

BOOL
WINAPI
GetProcessAffinityMask(
    HANDLE hProcess,
    PDWORD_PTR lpProcessAffinityMask,
    PDWORD_PTR lpSystemAffinityMask)
{
    PROCESS_BASIC_INFORMATION Information;
    SYSTEM_BASIC_INFORMATION System;
    NTSTATUS Status;

    if (!BasepQueryProcess(hProcess, ProcessBasicInformation, &Information, sizeof(Information)))
        return FALSE;
    Status = NtQuerySystemInformation(SystemBasicInformation, &System, sizeof(System), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    *lpProcessAffinityMask = Information.AffinityMask;
    *lpSystemAffinityMask = System.ActiveProcessorsAffinityMask;
    return TRUE;
}

BOOL
WINAPI
SetProcessAffinityMask(
    HANDLE hProcess,
    DWORD_PTR dwProcessAffinityMask)
{
    return BasepSetProcess(hProcess, ProcessAffinityMask, &dwProcessAffinityMask, sizeof(dwProcessAffinityMask));
}

BOOL
WINAPI
QueryProcessAffinityUpdateMode(
    HANDLE hProcess,
    LPDWORD lpdwFlags)
{
    ULONG Mode;

    if (!BasepQueryProcess(hProcess, ProcessAffinityUpdateMode, &Mode, sizeof(Mode)))
        return FALSE;
    if (lpdwFlags)
        *lpdwFlags = Mode & PROCESS_AFFINITY_ENABLE_AUTO_UPDATE;
    return TRUE;
}

BOOL
WINAPI
SetProcessAffinityUpdateMode(
    HANDLE hProcess,
    DWORD dwFlags)
{
    ULONG Mode = dwFlags ? PROCESS_AFFINITY_ENABLE_AUTO_UPDATE : BASEP_AFFINITY_UPDATE_MODE_PERMANENT;

    if (hProcess != NtCurrentProcess() || (dwFlags & ~PROCESS_AFFINITY_ENABLE_AUTO_UPDATE))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return BasepSetProcess(hProcess, ProcessAffinityUpdateMode, &Mode, sizeof(Mode));
}

BOOL
WINAPI
GetProcessPriorityBoost(
    HANDLE hProcess,
    PBOOL pDisablePriorityBoost)
{
    ULONG Disabled;

    if (!BasepQueryProcess(hProcess, ProcessPriorityBoost, &Disabled, sizeof(Disabled)))
        return FALSE;
    *pDisablePriorityBoost = Disabled;
    return TRUE;
}

BOOL
WINAPI
SetProcessPriorityBoost(
    HANDLE hProcess,
    BOOL bDisablePriorityBoost)
{
    ULONG Disabled = bDisablePriorityBoost != FALSE;

    return BasepSetProcess(hProcess, ProcessPriorityBoost, &Disabled, sizeof(Disabled));
}

BOOL
WINAPI
GetProcessWorkingSetSizeEx(
    HANDLE hProcess,
    PSIZE_T lpMinimumWorkingSetSize,
    PSIZE_T lpMaximumWorkingSetSize,
    PDWORD Flags)
{
    QUOTA_LIMITS_EX Limits;

    if (!BasepQueryProcess(hProcess, ProcessQuotaLimits, &Limits, sizeof(Limits)))
        return FALSE;
    *lpMinimumWorkingSetSize = Limits.MinimumWorkingSetSize;
    *lpMaximumWorkingSetSize = Limits.MaximumWorkingSetSize;
    *Flags = Limits.Flags;
    return TRUE;
}

BOOL
WINAPI
GetProcessWorkingSetSize(
    HANDLE hProcess,
    PSIZE_T lpMinimumWorkingSetSize,
    PSIZE_T lpMaximumWorkingSetSize)
{
    DWORD Flags;

    return GetProcessWorkingSetSizeEx(hProcess, lpMinimumWorkingSetSize, lpMaximumWorkingSetSize, &Flags);
}

BOOL
WINAPI
SetProcessWorkingSetSizeEx(
    HANDLE hProcess,
    SIZE_T dwMinimumWorkingSetSize,
    SIZE_T dwMaximumWorkingSetSize,
    DWORD Flags)
{
    QUOTA_LIMITS_EX Limits = { 0 };

    /* No size leaves the limits as they are for the kernel, but is a mistake here */
    if (!dwMinimumWorkingSetSize || !dwMaximumWorkingSetSize)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Limits.MinimumWorkingSetSize = dwMinimumWorkingSetSize;
    Limits.MaximumWorkingSetSize = dwMaximumWorkingSetSize;
    Limits.Flags = Flags;
    return BasepSetProcess(hProcess, ProcessQuotaLimits, &Limits, sizeof(Limits));
}

BOOL
WINAPI
SetProcessWorkingSetSize(
    HANDLE hProcess,
    SIZE_T dwMinimumWorkingSetSize,
    SIZE_T dwMaximumWorkingSetSize)
{
    return SetProcessWorkingSetSizeEx(hProcess, dwMinimumWorkingSetSize, dwMaximumWorkingSetSize, 0);
}

DWORD
WINAPI
GetPriorityClass(
    HANDLE hProcess)
{
    PROCESS_PRIORITY_CLASS Priority;
    ULONG i;

    if (!BasepQueryProcess(hProcess, ProcessPriorityClass, &Priority, sizeof(Priority)))
        return 0;
    for (i = 0; i < RTL_NUMBER_OF(BasepPriorityClasses); i++)
    {
        if (BasepPriorityClasses[i].NtClass == Priority.PriorityClass)
            return BasepPriorityClasses[i].Win32Class;
    }
    return NORMAL_PRIORITY_CLASS;
}

static BOOL
BasepSetPriorityClass(
    _In_ HANDLE Process,
    _In_ UCHAR Class)
{
    PROCESS_PRIORITY_CLASS Priority = { FALSE, Class };

    return BasepSetProcess(Process, ProcessPriorityClass, &Priority, sizeof(Priority));
}

/* Background mode is a state of the process itself. It gives back the priorities it found when it began */
static BOOL
BasepSetBackgroundMode(
    _In_ HANDLE Process,
    _In_ BOOL Begin)
{
    static RTL_SRWLOCK Lock = RTL_SRWLOCK_INIT;
    static BOOL Active;
    static ULONG IoPriority = BASEP_IO_PRIORITY_NORMAL, PagePriority = BASEP_PAGE_PRIORITY_NORMAL;
    ULONG LowIo = BASEP_IO_PRIORITY_VERY_LOW, LowPage = BASEP_PAGE_PRIORITY_VERY_LOW;
    PROCESS_BASIC_INFORMATION Information;
    BOOL Result = FALSE;

    if (Process != NtCurrentProcess() &&
        (!NT_SUCCESS(NtQueryInformationProcess(Process, ProcessBasicInformation, &Information, sizeof(Information), NULL)) ||
         Information.UniqueProcessId != HandleToUlong(NtCurrentTeb()->ClientId.UniqueProcess)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    RtlAcquireSRWLockExclusive(&Lock);
    if (Begin == Active)
    {
        SetLastError(Begin ? ERROR_PROCESS_MODE_ALREADY_BACKGROUND : ERROR_PROCESS_MODE_NOT_BACKGROUND);
    }
    else if (Begin)
    {
        Result = BasepQueryProcess(Process, ProcessIoPriority, &IoPriority, sizeof(IoPriority)) &&
                 BasepQueryProcess(Process, ProcessPagePriority, &PagePriority, sizeof(PagePriority)) &&
                 BasepSetPriorityClass(Process, PROCESS_PRIORITY_CLASS_INVALID) &&
                 BasepSetProcess(Process, ProcessIoPriority, &LowIo, sizeof(LowIo)) &&
                 BasepSetProcess(Process, ProcessPagePriority, &LowPage, sizeof(LowPage));
    }
    else
    {
        Result = BasepSetPriorityClass(Process, PROCESS_PRIORITY_CLASS_INVALID) &&
                 BasepSetProcess(Process, ProcessIoPriority, &IoPriority, sizeof(IoPriority)) &&
                 BasepSetProcess(Process, ProcessPagePriority, &PagePriority, sizeof(PagePriority));
    }
    if (Result)
        Active = Begin;
    RtlReleaseSRWLockExclusive(&Lock);
    return Result;
}

/* The kernel class creation flags ask for, or the invalid one. The caller releases Privilege after it set the class */
UCHAR
BasepTakePriorityClass(
    _In_ DWORD Flags,
    _Out_ PVOID *Privilege)
{
    ULONG Needed = SE_INC_BASE_PRIORITY_PRIVILEGE, i;

    *Privilege = NULL;

    /* The first class counts when there are several */
    for (i = 0; i < RTL_NUMBER_OF(BasepPriorityClasses); i++)
    {
        if (Flags & BasepPriorityClasses[i].Win32Class)
            break;
    }
    if (i == RTL_NUMBER_OF(BasepPriorityClasses))
        return PROCESS_PRIORITY_CLASS_INVALID;

    /* Without the privilege for it, realtime becomes the class below */
    if (BasepPriorityClasses[i].NtClass == PROCESS_PRIORITY_CLASS_REALTIME &&
        !NT_SUCCESS(RtlAcquirePrivilege(&Needed, 1, 0, Privilege)))
    {
        *Privilege = NULL;
        return PROCESS_PRIORITY_CLASS_HIGH;
    }
    return BasepPriorityClasses[i].NtClass;
}

BOOL
WINAPI
SetPriorityClass(
    HANDLE hProcess,
    DWORD dwPriorityClass)
{
    PVOID Privilege;
    UCHAR Class = BasepTakePriorityClass(dwPriorityClass, &Privilege);
    BOOL Result;

    if (Class == PROCESS_PRIORITY_CLASS_INVALID)
    {
        if (dwPriorityClass == PROCESS_MODE_BACKGROUND_BEGIN || dwPriorityClass == PROCESS_MODE_BACKGROUND_END)
            return BasepSetBackgroundMode(hProcess, dwPriorityClass == PROCESS_MODE_BACKGROUND_BEGIN);
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Result = BasepSetPriorityClass(hProcess, Class);
    if (Privilege)
        RtlReleasePrivilege(Privilege);
    return Result;
}

BOOL
WINAPI
GetProcessShutdownParameters(
    LPDWORD lpdwLevel,
    LPDWORD lpdwFlags)
{
    BASE_API_MESSAGE Message;
    PBASE_GETSET_PROCESS_SHUTDOWN_PARAMS Request = &Message.Data.ShutdownParametersRequest;

    CsrClientCallServer((PCSR_API_MESSAGE)&Message, NULL,
                        CSR_CREATE_API_NUMBER(BASESRV_SERVERDLL_INDEX, BasepGetProcessShutdownParam), sizeof(*Request));
    if (!NT_SUCCESS(Message.Status))
    {
        BaseSetLastNTError(Message.Status);
        return FALSE;
    }
    *lpdwLevel = Request->ShutdownLevel;
    *lpdwFlags = Request->ShutdownFlags;
    return TRUE;
}

BOOL
WINAPI
SetProcessShutdownParameters(
    DWORD dwLevel,
    DWORD dwFlags)
{
    BASE_API_MESSAGE Message;
    PBASE_GETSET_PROCESS_SHUTDOWN_PARAMS Request = &Message.Data.ShutdownParametersRequest;

    if (dwFlags & ~SHUTDOWN_NORETRY)
    {
        SetLastError(ERROR_SYSTEM_SHUTDOWN);
        return FALSE;
    }
    Request->ShutdownLevel = dwLevel;
    Request->ShutdownFlags = dwFlags;
    CsrClientCallServer((PCSR_API_MESSAGE)&Message, NULL,
                        CSR_CREATE_API_NUMBER(BASESRV_SERVERDLL_INDEX, BasepSetProcessShutdownParam), sizeof(*Request));
    if (!NT_SUCCESS(Message.Status))
    {
        BaseSetLastNTError(Message.Status);
        return FALSE;
    }
    return TRUE;
}

static BOOL
BasepQueryProcessById(
    _In_ DWORD ProcessId,
    _In_ ACCESS_MASK Access,
    _In_ PROCESSINFOCLASS Class,
    _Out_writes_bytes_(Size) PVOID Information,
    _In_ ULONG Size)
{
    HANDLE Process = OpenProcess(Access, FALSE, ProcessId);
    BOOL Result;

    if (!Process)
        return FALSE;
    Result = BasepQueryProcess(Process, Class, Information, Size);
    NtClose(Process);
    return Result;
}

DWORD
WINAPI
GetProcessVersion(
    DWORD ProcessId)
{
    PIMAGE_NT_HEADERS Header;
    SECTION_IMAGE_INFORMATION Image;

    if (!ProcessId || ProcessId == GetCurrentProcessId())
    {
        Header = RtlImageNtHeader(NtCurrentPeb()->ImageBaseAddress);
        return MAKELONG(Header->OptionalHeader.MinorSubsystemVersion, Header->OptionalHeader.MajorSubsystemVersion);
    }
    if (!BasepQueryProcessById(ProcessId, PROCESS_QUERY_INFORMATION, ProcessImageInformation, &Image, sizeof(Image)))
        return 0;
    return MAKELONG(Image.SubSystemMinorVersion, Image.SubSystemMajorVersion);
}

BOOL
WINAPI
ProcessIdToSessionId(
    DWORD dwProcessId,
    PDWORD pSessionId)
{
    PROCESS_SESSION_INFORMATION Session;

    if (!pSessionId)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!BasepQueryProcessById(dwProcessId, PROCESS_QUERY_LIMITED_INFORMATION, ProcessSessionInformation, &Session, sizeof(Session)))
        return FALSE;
    *pSessionId = Session.SessionId;
    return TRUE;
}

BOOL
WINAPI
IsWow64Process(
    HANDLE hProcess,
    PBOOL Wow64Process)
{
    ULONG_PTR Peb32;

    /* No process at all is not a 32-bit one */
    if (!hProcess)
    {
        *Wow64Process = FALSE;
        return TRUE;
    }
    if (!BasepQueryProcess(hProcess, ProcessWow64Information, &Peb32, sizeof(Peb32)))
        return FALSE;
    *Wow64Process = Peb32 != 0;
    return TRUE;
}

BOOL
WINAPI
IsWow64Process2(
    HANDLE hProcess,
    PUSHORT pProcessMachine,
    PUSHORT pNativeMachine)
{
    NTSTATUS Status = RtlWow64GetProcessMachines(hProcess, pProcessMachine, pNativeMachine);

    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/* Finds what the system can do with a machine. A machine it does not know has no record */
static NTSTATUS
BasepQuerySupportedMachine(
    _In_ USHORT Machine,
    _Out_ SYSTEM_SUPPORTED_PROCESSOR_ARCHITECTURES_INFORMATION *Found)
{
    SYSTEM_SUPPORTED_PROCESSOR_ARCHITECTURES_INFORMATION Machines[8] = { 0 };
    HANDLE Process = NULL;
    NTSTATUS Status;
    ULONG i;

    RtlZeroMemory(Found, sizeof(*Found));
    Status = NtQuerySystemInformationEx(SystemSupportedProcessorArchitectures2, &Process, sizeof(Process), Machines,
                                        sizeof(Machines) - sizeof(Machines[0]), NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    for (i = 0; i < RTL_NUMBER_OF(Machines) && Machines[i].Machine; i++)
    {
        if (Machines[i].Machine == Machine)
        {
            *Found = Machines[i];
            break;
        }
    }
    return STATUS_SUCCESS;
}

BOOLEAN
BasepIsSupportedMachine(
    _In_ USHORT Machine)
{
    SYSTEM_SUPPORTED_PROCESSOR_ARCHITECTURES_INFORMATION Found;

    return NT_SUCCESS(BasepQuerySupportedMachine(Machine, &Found)) && Found.UserMode;
}

BOOL
BasepIsEmulatedMachine(
    _In_ USHORT Machine)
{
    SYSTEM_SUPPORTED_PROCESSOR_ARCHITECTURES_INFORMATION Found;

    return NT_SUCCESS(BasepQuerySupportedMachine(Machine, &Found)) && Found.UserMode && !Found.WoW64Container;
}

HRESULT
WINAPI
GetMachineTypeAttributes(
    USHORT Machine,
    MACHINE_ATTRIBUTES *MachineTypeAttributes)
{
    SYSTEM_SUPPORTED_PROCESSOR_ARCHITECTURES_INFORMATION Found;
    NTSTATUS Status = BasepQuerySupportedMachine(Machine, &Found);

    if (!NT_SUCCESS(Status))
        return HRESULT_FROM_NT(Status);
    *MachineTypeAttributes = (MACHINE_ATTRIBUTES)((Found.UserMode ? UserEnabled : 0) | (Found.KernelMode ? KernelEnabled : 0) |
                                                  (Found.WoW64Container ? Wow64Container : 0));
    return S_OK;
}

HRESULT
WINAPI
IsWow64GuestMachineSupported(
    USHORT WowGuestMachine,
    PBOOL MachineIsSupported)
{
    SYSTEM_SUPPORTED_PROCESSOR_ARCHITECTURES_INFORMATION Found;
    NTSTATUS Status = BasepQuerySupportedMachine(WowGuestMachine, &Found);

    if (!NT_SUCCESS(Status))
        return HRESULT_FROM_NT(Status);
    *MachineIsSupported = Found.WoW64Container != 0;
    return S_OK;
}
