/*
 * PROJECT:         ReactOS Win32 Base API
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            dll/win32/kernel32/client/debugger.c
 * PURPOSE:         Wrappers for the NT Debug Implementation
 * PROGRAMMERS:     Alex Ionescu (alex.ionescu@reactos.org)
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <k32.h>
#include <ndk/dbgkfuncs.h>

#define NDEBUG
#include <debug.h>

/* A debugger owns the handles its create events carry until it continues the matching exit event */
typedef struct _BASEP_DEBUG_HANDLES
{
    struct _BASEP_DEBUG_HANDLES *Next;
    CLIENT_ID ClientId;
    HANDLE Process;
    HANDLE Thread;
    BOOLEAN Exited;
} BASEP_DEBUG_HANDLES, *PBASEP_DEBUG_HANDLES;

static PBASEP_DEBUG_HANDLES *
BasepDebugHandleList(VOID)
{
    return (PBASEP_DEBUG_HANDLES *)&NtCurrentTeb()->DbgSsReserved[0];
}

static VOID
BasepRememberDebugHandles(
    _In_ PCLIENT_ID ClientId,
    _In_opt_ HANDLE Process,
    _In_ HANDLE Thread)
{
    PBASEP_DEBUG_HANDLES *List = BasepDebugHandleList();
    PBASEP_DEBUG_HANDLES Entry = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Entry));

    if (!Entry)
        return;
    Entry->ClientId = *ClientId;
    Entry->Process = Process;
    Entry->Thread = Thread;
    Entry->Exited = FALSE;
    Entry->Next = *List;
    *List = Entry;
}

static VOID
BasepMarkDebugHandles(
    _In_ PCLIENT_ID ClientId,
    _In_ BOOLEAN WholeProcess)
{
    PBASEP_DEBUG_HANDLES Entry;

    for (Entry = *BasepDebugHandleList(); Entry; Entry = Entry->Next)
    {
        if (Entry->ClientId.UniqueProcess == ClientId->UniqueProcess &&
            (WholeProcess || Entry->ClientId.UniqueThread == ClientId->UniqueThread))
        {
            Entry->Exited = TRUE;
        }
    }
}

static VOID
BasepCloseDebugHandles(
    _In_opt_ HANDLE UniqueProcess,
    _In_ BOOLEAN ExitedOnly)
{
    PBASEP_DEBUG_HANDLES *Link = BasepDebugHandleList();

    while (*Link)
    {
        PBASEP_DEBUG_HANDLES Entry = *Link;

        if (Entry->ClientId.UniqueProcess != UniqueProcess || (ExitedOnly && !Entry->Exited))
        {
            Link = &Entry->Next;
            continue;
        }
        *Link = Entry->Next;
        if (Entry->Thread)
            NtClose(Entry->Thread);
        if (Entry->Process)
            NtClose(Entry->Process);
        RtlFreeHeap(RtlGetProcessHeap(), 0, Entry);
    }
}

static BOOL
BasepDebugResult(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

static HANDLE
BasepOpenDebuggee(
    _In_ DWORD ProcessId)
{
    return OpenProcess(PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE |
                       PROCESS_QUERY_INFORMATION | PROCESS_SUSPEND_RESUME, FALSE, ProcessId);
}

BOOL
WINAPI
IsDebuggerPresent(VOID)
{
    return NtCurrentPeb()->BeingDebugged != FALSE;
}

BOOL
WINAPI
CheckRemoteDebuggerPresent(HANDLE hProcess, PBOOL pbDebuggerPresent)
{
    HANDLE Port;
    NTSTATUS Status;

    if (!hProcess || !pbDebuggerPresent)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = NtQueryInformationProcess(hProcess, ProcessDebugPort, &Port, sizeof(Port), NULL);
    if (NT_SUCCESS(Status))
        *pbDebuggerPresent = Port != NULL;
    return BasepDebugResult(Status);
}

BOOL
WINAPI
DebugActiveProcess(DWORD dwProcessId)
{
    HANDLE Process;
    NTSTATUS Status;

    if (!BasepDebugResult(DbgUiConnectToDbg()))
        return FALSE;
    Process = BasepOpenDebuggee(dwProcessId);
    if (!Process)
        return FALSE;
    Status = DbgUiDebugActiveProcess(Process);
    NtClose(Process);
    return BasepDebugResult(Status);
}

BOOL
WINAPI
DebugActiveProcessStop(DWORD dwProcessId)
{
    HANDLE Process = BasepOpenDebuggee(dwProcessId);
    NTSTATUS Status;

    if (!Process)
        return FALSE;
    BasepCloseDebugHandles(UlongToHandle(dwProcessId), FALSE);
    Status = DbgUiStopDebugging(Process);
    NtClose(Process);
    if (NT_SUCCESS(Status))
        return TRUE;
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

BOOL
WINAPI
DebugBreakProcess(HANDLE Process)
{
    return BasepDebugResult(DbgUiIssueRemoteBreakin(Process));
}

BOOL
WINAPI
DebugSetProcessKillOnExit(BOOL KillOnExit)
{
    HANDLE Object = DbgUiGetThreadDebugObject();
    ULONG Flags = KillOnExit ? DBGK_KILL_PROCESS_ON_EXIT : 0;

    if (!Object)
        return BasepDebugResult(STATUS_INVALID_HANDLE);
    return BasepDebugResult(NtSetInformationDebugObject(Object, DebugObjectKillProcessOnExitInformation, &Flags, sizeof(Flags), NULL));
}

BOOL
WINAPI
ContinueDebugEvent(DWORD dwProcessId, DWORD dwThreadId, DWORD dwContinueStatus)
{
    CLIENT_ID ClientId = { UlongToHandle(dwProcessId), UlongToHandle(dwThreadId) };
    NTSTATUS Status = DbgUiContinue(&ClientId, dwContinueStatus);

    if (NT_SUCCESS(Status))
        BasepCloseDebugHandles(ClientId.UniqueProcess, TRUE);
    return BasepDebugResult(Status);
}

static BOOLEAN
BasepIsWideDebugText(
    _In_ PDBGUI_WAIT_STATE_CHANGE Change)
{
    return Change->NewState == DbgExceptionStateChange &&
           Change->StateInfo.Exception.ExceptionRecord.ExceptionCode == DBG_PRINTEXCEPTION_WIDE_C &&
           Change->StateInfo.Exception.ExceptionRecord.NumberParameters >= 2;
}

static BOOL
BasepWaitForDebugEvent(
    _Out_ LPDEBUG_EVENT Event,
    _In_ DWORD Milliseconds,
    _In_ BOOLEAN WideText)
{
    DBGUI_WAIT_STATE_CHANGE Change;
    LARGE_INTEGER Timeout;
    PLARGE_INTEGER TimeoutPointer = BaseFormatTimeOut(&Timeout, Milliseconds);
    NTSTATUS Status;

    for (;;)
    {
        do
            Status = DbgUiWaitStateChange(&Change, TimeoutPointer);
        while (Status == STATUS_ALERTED || Status == STATUS_USER_APC);

        if (Status == STATUS_TIMEOUT)
        {
            SetLastError(ERROR_SEM_TIMEOUT);
            return FALSE;
        }
        if (!NT_SUCCESS(Status) || Status == DBG_UNABLE_TO_PROVIDE_HANDLE)
            return BasepDebugResult(Status);

        /* Unhandled, the wide text comes again as the narrow text this caller understands */
        if (WideText || !BasepIsWideDebugText(&Change))
            break;
        DbgUiContinue(&Change.AppClientId, DBG_EXCEPTION_NOT_HANDLED);
    }

    Status = DbgUiConvertStateChangeStructure(&Change, Event);
    if (!NT_SUCCESS(Status))
        return BasepDebugResult(Status);

    switch (Change.NewState)
    {
        case DbgCreateThreadStateChange:
            BasepRememberDebugHandles(&Change.AppClientId, NULL, Change.StateInfo.CreateThread.HandleToThread);
            break;

        case DbgCreateProcessStateChange:
            BasepRememberDebugHandles(&Change.AppClientId, Change.StateInfo.CreateProcessInfo.HandleToProcess,
                                      Change.StateInfo.CreateProcessInfo.HandleToThread);
            break;

        case DbgExitThreadStateChange:
            BasepMarkDebugHandles(&Change.AppClientId, FALSE);
            break;

        case DbgExitProcessStateChange:
            BasepMarkDebugHandles(&Change.AppClientId, TRUE);
            break;

        default:
            break;
    }
    return TRUE;
}

BOOL
WINAPI
WaitForDebugEvent(LPDEBUG_EVENT lpDebugEvent, DWORD dwMilliseconds)
{
    return BasepWaitForDebugEvent(lpDebugEvent, dwMilliseconds, FALSE);
}

BOOL
WINAPI
WaitForDebugEventEx(LPDEBUG_EVENT lpDebugEvent, DWORD dwMilliseconds)
{
    return BasepWaitForDebugEvent(lpDebugEvent, dwMilliseconds, TRUE);
}

/* The monitor protocol: a mutex keeps the senders apart, two events hand the shared page over and back */
#define BASEP_MONITOR_SIZE 4096

typedef struct _BASEP_MONITOR_PAGE
{
    DWORD ProcessId;
    CHAR Text[BASEP_MONITOR_SIZE - sizeof(DWORD)];
} BASEP_MONITOR_PAGE, *PBASEP_MONITOR_PAGE;

C_ASSERT(sizeof(BASEP_MONITOR_PAGE) == BASEP_MONITOR_SIZE);

static HANDLE BasepMonitorMutex;

static HANDLE
BasepOpenMonitorMutex(VOID)
{
    static SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY };
    static SID_IDENTIFIER_AUTHORITY WorldAuthority = { SECURITY_WORLD_SID_AUTHORITY };
    static const struct { UCHAR Count; ULONG Rid[2]; BOOLEAN World; ACCESS_MASK Access; } Rule[] =
    {
        { 1, { SECURITY_LOCAL_SYSTEM_RID }, FALSE, MUTEX_ALL_ACCESS },
        { 2, { SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS }, FALSE, MUTEX_ALL_ACCESS },
        { 1, { SECURITY_WORLD_RID }, TRUE, READ_CONTROL | SYNCHRONIZE | MUTEX_MODIFY_STATE },
    };
    ULONG_PTR AclBuffer[(sizeof(ACL) + 3 * (sizeof(ACCESS_ALLOWED_ACE) + SECURITY_MAX_SID_SIZE)) / sizeof(ULONG_PTR)];
    ULONG_PTR SidBuffer[SECURITY_MAX_SID_SIZE / sizeof(ULONG_PTR) + 1];
    SECURITY_DESCRIPTOR Descriptor;
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), &Descriptor, FALSE };
    HANDLE Mutex = ReadPointerAcquire(&BasepMonitorMutex), Existing;
    PACL Acl = (PACL)AclBuffer;
    NTSTATUS Status;
    ULONG i, j;

    if (Mutex)
        return Mutex;

    Status = RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlCreateAcl(Acl, sizeof(AclBuffer), ACL_REVISION);
    for (i = 0; NT_SUCCESS(Status) && i < RTL_NUMBER_OF(Rule); i++)
    {
        Status = RtlInitializeSid((PSID)SidBuffer, Rule[i].World ? &WorldAuthority : &NtAuthority, Rule[i].Count);
        for (j = 0; NT_SUCCESS(Status) && j < Rule[i].Count; j++)
            *RtlSubAuthoritySid((PSID)SidBuffer, j) = Rule[i].Rid[j];
        if (NT_SUCCESS(Status))
            Status = RtlAddAccessAllowedAce(Acl, ACL_REVISION, Rule[i].Access, (PSID)SidBuffer);
    }
    if (NT_SUCCESS(Status))
        Status = RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Acl, FALSE);
    if (!NT_SUCCESS(Status))
        return NULL;

    Mutex = OpenMutexW(SYNCHRONIZE, FALSE, L"DBWinMutex");
    if (!Mutex)
        Mutex = CreateMutexW(&Attributes, FALSE, L"DBWinMutex");
    if (!Mutex)
        return NULL;
    Existing = InterlockedCompareExchangePointer(&BasepMonitorMutex, Mutex, NULL);
    if (!Existing)
        return Mutex;
    NtClose(Mutex);
    return Existing;
}

static VOID
BasepSendToMonitor(
    _In_ PCSTR Text)
{
    HANDLE Mutex = BasepOpenMonitorMutex(), Section = NULL, Free = NULL, Ready = NULL;
    PBASEP_MONITOR_PAGE Page = NULL;
    SIZE_T Left = strlen(Text);

    if (Mutex)
    {
        WaitForSingleObject(Mutex, INFINITE);
        Section = OpenFileMappingW(FILE_MAP_WRITE, FALSE, L"DBWIN_BUFFER");
        if (Section)
        {
            Page = MapViewOfFile(Section, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0);
            Free = OpenEventW(SYNCHRONIZE, FALSE, L"DBWIN_BUFFER_READY");
            Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"DBWIN_DATA_READY");
        }
    }

    if (Page && Free && Ready)
    {
        do
        {
            SIZE_T Length = min(Left, sizeof(Page->Text) - 1);

            if (WaitForSingleObject(Free, 10000) != WAIT_OBJECT_0)
                break;
            Page->ProcessId = GetCurrentProcessId();
            RtlCopyMemory(Page->Text, Text, Length);
            Page->Text[Length] = ANSI_NULL;
            SetEvent(Ready);
            Text += Length;
            Left -= Length;
        } while (Left);
    }
    else
    {
        DbgPrint("%s", Text);
    }

    if (Page)
        UnmapViewOfFile(Page);
    if (Section)
        NtClose(Section);
    if (Free)
        NtClose(Free);
    if (Ready)
        NtClose(Ready);
    if (Mutex)
        ReleaseMutex(Mutex);
}

VOID
WINAPI
OutputDebugStringA(LPCSTR lpOutputString)
{
    PCSTR Text = lpOutputString ? lpOutputString : "";
    DWORD LastError = GetLastError();
    ULONG_PTR Arguments[2] = { strlen(Text) + 1, (ULONG_PTR)Text };

    _SEH2_TRY
    {
        RaiseException(DBG_PRINTEXCEPTION_C, 0, RTL_NUMBER_OF(Arguments), Arguments);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        BasepSendToMonitor(Text);
    }
    _SEH2_END;
    SetLastError(LastError);
}

VOID
WINAPI
OutputDebugStringW(LPCWSTR lpOutputString)
{
    PCWSTR Text = lpOutputString ? lpOutputString : L"";
    volatile BOOLEAN Taken = FALSE;
    DWORD LastError = GetLastError();
    ULONG_PTR Arguments[4];
    UNICODE_STRING Wide;
    ANSI_STRING Narrow;

    RtlInitUnicodeString(&Wide, Text);
    if (!NT_SUCCESS(RtlUnicodeStringToAnsiString(&Narrow, &Wide, TRUE)))
        return;

    Arguments[0] = wcslen(Text) + 1;
    Arguments[1] = (ULONG_PTR)Text;
    Arguments[2] = strlen(Narrow.Buffer) + 1;
    Arguments[3] = (ULONG_PTR)Narrow.Buffer;
    _SEH2_TRY
    {
        RaiseException(DBG_PRINTEXCEPTION_WIDE_C, 0, RTL_NUMBER_OF(Arguments), Arguments);
        Taken = TRUE;
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == DBG_PRINTEXCEPTION_WIDE_C ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        Taken = FALSE;
    }
    _SEH2_END;

    if (!Taken)
        OutputDebugStringA(Narrow.Buffer);
    RtlFreeAnsiString(&Narrow);
    SetLastError(LastError);
}

/* EOF */
