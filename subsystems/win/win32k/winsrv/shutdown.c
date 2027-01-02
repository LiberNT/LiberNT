/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ExitWindowsEx in csrss: hands requests to the logon process and closes the applications when it asks for that
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usersrv.h"

#include <stdlib.h>

#define USER_HUNG_APP_TIMEOUT 5000
#define USER_WAIT_TO_KILL_APP_TIMEOUT 20000

typedef enum _USER_ANSWER
{
    UserAnswerYes,
    UserAnswerNo,
    UserAnswerNone,
    UserAnswerExited
} USER_ANSWER;

typedef struct _USER_APP_WINDOW
{
    HWND Window;
    DWORD ThreadId;
} USER_APP_WINDOW, *PUSER_APP_WINDOW;

typedef struct _USER_APP_WINDOWS
{
    DWORD ProcessId;
    ULONG Count;
    ULONG Size;
    BOOL Failed;
    PUSER_APP_WINDOW Windows;
} USER_APP_WINDOWS, *PUSER_APP_WINDOWS;

static PUSER_SHUTDOWN_WALK volatile UserShutdownWalk;
static volatile LONG UserPendingAction;

static
VOID
CALLBACK
UserReceiveAnswer(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ ULONG_PTR Question,
    _In_ LRESULT Result)
{
    PUSER_SHUTDOWN_WALK Walk = UserShutdownWalk;

    UNREFERENCED_PARAMETER(Message);

    if (Walk == NULL || Walk->Question != Question || Walk->Answered)
        return;
    Walk->Answer = (Result != 0 || !IsWindow(Window));
    Walk->Answered = TRUE;
}

/* Returns WAIT_OBJECT_0 when the process ended, WAIT_OBJECT_0 + 1 after messages and WAIT_TIMEOUT */
DWORD
UserPumpMessages(
    _In_opt_ HWND Dialog,
    _In_ HANDLE Process,
    _In_ DWORD Timeout)
{
    DWORD Wait;
    MSG Message;

    Wait = MsgWaitForMultipleObjectsEx(1, &Process, Timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    if (Wait != WAIT_OBJECT_0 + 1)
        return Wait;
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
    {
        if (Dialog != NULL && IsDialogMessageW(Dialog, &Message))
            continue;
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    return Wait;
}

static
USER_ANSWER
UserAskWindow(
    _Inout_ PUSER_SHUTDOWN_WALK Walk,
    _In_ HANDLE Process,
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ ULONG Timeout)
{
    ULONGLONG Start = GetTickCount64();
    ULONGLONG Passed;
    DWORD Wait;

    ASSERT(Walk == UserShutdownWalk);

    Walk->Question++;
    Walk->Answered = FALSE;
    if (!SendMessageCallbackW(Window, Message, WParam, LParam, UserReceiveAnswer, Walk->Question))
        return UserAnswerYes;
    while (!Walk->Answered)
    {
        Passed = GetTickCount64() - Start;
        if (Passed >= Timeout)
            return UserAnswerNone;
        Wait = UserPumpMessages(NULL, Process, (DWORD)(Timeout - Passed));
        if (Wait == WAIT_OBJECT_0)
            return UserAnswerExited;
        if (Wait == WAIT_FAILED)
            return UserAnswerNone;
    }
    return Walk->Answer ? UserAnswerYes : UserAnswerNo;
}

static
BOOL
CALLBACK
UserCollectAppWindow(
    _In_ HWND Window,
    _In_ LPARAM Parameter)
{
    PUSER_APP_WINDOWS List = (PUSER_APP_WINDOWS)Parameter;
    PUSER_APP_WINDOW Windows;
    DWORD ProcessId = 0;
    DWORD ThreadId;
    ULONG Size;

    ThreadId = GetWindowThreadProcessId(Window, &ProcessId);
    if (ThreadId == 0 || ProcessId != List->ProcessId)
        return TRUE;
    if (List->Count == List->Size)
    {
        Size = List->Size + 32;
        Windows = HeapAlloc(GetProcessHeap(), 0, Size * sizeof(*Windows));
        if (Windows == NULL)
        {
            List->Failed = TRUE;
            return FALSE;
        }
        if (List->Windows != NULL)
        {
            RtlCopyMemory(Windows, List->Windows, List->Count * sizeof(*Windows));
            HeapFree(GetProcessHeap(), 0, List->Windows);
        }
        List->Windows = Windows;
        List->Size = Size;
    }
    ASSERT(List->Count < List->Size);
    List->Windows[List->Count].Window = Window;
    List->Windows[List->Count].ThreadId = ThreadId;
    List->Count++;
    return TRUE;
}

/* A thread that never answered WM_QUERYENDSESSION gets no WM_ENDSESSION */
static
BOOL
UserTellWindows(
    _Inout_ PUSER_SHUTDOWN_WALK Walk,
    _In_ HANDLE Process,
    _In_ const USER_APP_WINDOWS *List,
    _In_ ULONG Count,
    _In_ BOOL Ending,
    _In_ LPARAM LParam,
    _In_ DWORD SilentThread,
    _In_ ULONG Timeout)
{
    USER_ANSWER Answer;
    ULONG Index;

    ASSERT(Count <= List->Count);

    for (Index = 0; Index < Count; Index++)
    {
        if (List->Windows[Index].ThreadId == SilentThread)
            continue;
        Answer = UserAskWindow(Walk, Process, List->Windows[Index].Window, WM_ENDSESSION, Ending, LParam, Timeout);
        if (Answer == UserAnswerExited)
            return FALSE;
        if (Answer == UserAnswerNone)
            SilentThread = List->Windows[Index].ThreadId;
    }
    return TRUE;
}

/* CsrShutdownCsrProcess: the process may end now. CsrShutdownNonCsrProcess: it has no window to ask */
static
SHUTDOWN_RESULT
UserEndProcessSession(
    _Inout_ PUSER_SHUTDOWN_WALK Walk,
    _In_ HANDLE Process,
    _In_ DWORD ProcessId,
    _In_ BOOL MayRefuse)
{
    USER_APP_WINDOWS List = { ProcessId };
    SHUTDOWN_RESULT Result = CsrShutdownCsrProcess;
    LPARAM LParam = (Walk->Action & EWX_SHUTDOWN) ? 0 : ENDSESSION_LOGOFF;
    USER_BLOCK_RESULT Block;
    USER_ANSWER Answer;
    DWORD SilentThread = 0;
    HWND Window;
    ULONG Index;

    if (Walk->AutoEndTasks)
        MayRefuse = FALSE;

    EnumWindows(UserCollectAppWindow, (LPARAM)&List);
    if (List.Count == 0)
        return List.Failed ? CsrShutdownCancelled : CsrShutdownNonCsrProcess;

    for (Index = 0; Index < List.Count; Index++)
    {
        Window = List.Windows[Index].Window;
        if (List.Windows[Index].ThreadId == SilentThread)
            continue;
        if ((Walk->Flags & EWX_FORCEIFHUNG) && IsHungAppWindow(Window))
            Answer = UserAnswerNone;
        else
            Answer = UserAskWindow(Walk, Process, Window, WM_QUERYENDSESSION, 0, LParam, Walk->HungAppTimeout);
        if (Answer == UserAnswerExited)
            goto Done;
        if (Answer == UserAnswerNone)
            SilentThread = List.Windows[Index].ThreadId;
        if (Answer == UserAnswerYes || !MayRefuse || (Answer == UserAnswerNone && (Walk->Flags & EWX_FORCEIFHUNG)))
            continue;

        Block = UserAskAboutBlockingApp(Walk, Process, Window, Answer == UserAnswerNone);
        if (Walk->Answered)
            SilentThread = 0;
        if (Block == UserBlockExited)
            goto Done;
        if (Block == UserBlockForce)
            break;
        if (Block == UserBlockCancel)
        {
            UserTellWindows(Walk, Process, &List, Index + 1, FALSE, LParam, SilentThread, Walk->HungAppTimeout);
            Result = CsrShutdownCancelled;
            goto Done;
        }
    }
    UserTellWindows(Walk, Process, &List, List.Count, TRUE, LParam, SilentThread,
                    MayRefuse ? Walk->WaitToKillAppTimeout : Walk->HungAppTimeout);

Done:
    HeapFree(GetProcessHeap(), 0, List.Windows);
    return Result;
}

/* A result other than CsrShutdownNonCsrProcess takes over the caller's reference to the process */
ULONG
NTAPI
UserServerShutdownProcess(
    _In_ PCSR_PROCESS CsrProcess,
    _In_ ULONG Flags,
    _In_ BOOLEAN FirstPhase)
{
    PUSER_SHUTDOWN_WALK Walk = UserShutdownWalk;
    BOOL OtherContext = (CsrProcess->ShutdownFlags & (CsrShutdownSystem | CsrShutdownOther)) != 0;
    SHUTDOWN_RESULT Result = CsrShutdownCsrProcess;
    LARGE_INTEGER Timeout;

    ASSERT(Walk != NULL);
    ASSERT(Walk->Flags == Flags);

    if (!FirstPhase || (OtherContext && !(Flags & EWX_SHUTDOWN)))
        return CsrShutdownNonCsrProcess;

    if (CsrProcess->ClientId.UniqueProcess != Walk->Requester)
    {
        if (!(Flags & EWX_FORCE))
            Result = UserEndProcessSession(Walk, CsrProcess->ProcessHandle, HandleToULong(CsrProcess->ClientId.UniqueProcess), !OtherContext);
        if (Result == CsrShutdownNonCsrProcess)
            return Result;
        /* NtShutdownSystem ends the processes of the system */
        if (Result == CsrShutdownCsrProcess && !OtherContext)
        {
            NtTerminateProcess(CsrProcess->ProcessHandle, STATUS_SUCCESS);
            Timeout.QuadPart = -10000LL * Walk->HungAppTimeout;
            NtWaitForSingleObject(CsrProcess->ProcessHandle, FALSE, &Timeout);
        }
    }
    CsrDereferenceProcess(CsrProcess);
    return Result;
}

static
ULONG
UserReadNumber(
    _In_opt_ HANDLE Key,
    _In_ PCWSTR Name,
    _In_ ULONG Default)
{
    struct
    {
        KEY_VALUE_PARTIAL_INFORMATION Header;
        WCHAR Text[16];
    } Value;
    UNICODE_STRING ValueName;
    ULONG Length;
    PWSTR Text = (PWSTR)Value.Header.Data;
    NTSTATUS Status;

    if (Key == NULL)
        return Default;
    RtlInitUnicodeString(&ValueName, Name);
    Status = NtQueryValueKey(Key, &ValueName, KeyValuePartialInformation, &Value,
                             sizeof(Value) - sizeof(UNICODE_NULL), &Length);
    if (!NT_SUCCESS(Status) || Value.Header.Type != REG_SZ || Value.Header.DataLength < sizeof(WCHAR))
        return Default;
    Text[Value.Header.DataLength / sizeof(WCHAR)] = UNICODE_NULL;
    if (*Text < L'0' || *Text > L'9')
        return Default;
    return wcstoul(Text, NULL, 10);
}

/* Reads the settings of the impersonated user */
static
VOID
UserReadShutdownSettings(
    _Inout_ PUSER_SHUTDOWN_WALK Walk)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Control Panel\\Desktop");
    OBJECT_ATTRIBUTES Attributes;
    HANDLE User;
    HANDLE Key = NULL;

    if (NT_SUCCESS(RtlOpenCurrentUser(KEY_READ, &User)))
    {
        InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, User, NULL);
        if (!NT_SUCCESS(NtOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
            Key = NULL;
        NtClose(User);
    }
    Walk->HungAppTimeout = UserReadNumber(Key, L"HungAppTimeout", USER_HUNG_APP_TIMEOUT);
    Walk->WaitToKillAppTimeout = UserReadNumber(Key, L"WaitToKillAppTimeout", USER_WAIT_TO_KILL_APP_TIMEOUT);
    Walk->AutoEndTasks = UserReadNumber(Key, L"AutoEndTasks", 0) != 0;
    if (Key != NULL)
        NtClose(Key);
}

/* The walk has a thread of its own: its windows, desktop and late answers end with it */
static
DWORD
WINAPI
UserShutdownThread(
    _In_ PVOID Parameter)
{
    PUSER_SHUTDOWN_WALK Walk = Parameter;
    HDESK Desktop;

    ASSERT(Walk == UserShutdownWalk);

    Desktop = OpenInputDesktop(0, FALSE, MAXIMUM_ALLOWED);
    if (Desktop == NULL || !SetThreadDesktop(Desktop))
        DbgPrint("winsrv: the shutdown has no input desktop: %lu\n", GetLastError());
    Walk->Status = CsrShutdownProcesses(&Walk->CallerLuid, Walk->Flags);
    RtlExitUserThread(Walk->Status);
    return (DWORD)Walk->Status;
}

static
NTSTATUS
UserCloseApplications(
    _Inout_ PUSER_SHUTDOWN_WALK Walk)
{
    HANDLE Thread;
    NTSTATUS Status;

    if (InterlockedCompareExchangePointer((PVOID volatile *)&UserShutdownWalk, Walk, NULL) != NULL)
        return STATUS_DEVICE_BUSY;

    Walk->Action = Walk->Flags;
    if (!(Walk->Flags & EWX_SHUTDOWN))
        Walk->Action = (ULONG)InterlockedExchange(&UserPendingAction, 0);
    Walk->Status = STATUS_UNSUCCESSFUL;
    Status = RtlCreateUserThread(NtCurrentProcess(), NULL, FALSE, 0, 0, 0, UserShutdownThread, Walk, &Thread, NULL);
    if (NT_SUCCESS(Status))
    {
        NtWaitForSingleObject(Thread, FALSE, NULL);
        NtClose(Thread);
        Status = Walk->Status;
    }
    InterlockedExchangePointer((PVOID volatile *)&UserShutdownWalk, NULL);
    return Status;
}

CSR_API(UserServerExitWindowsEx)
{
    PUSER_EXIT_REACTOS Request = &((PUSER_API_MESSAGE)ApiMessage)->Data.ExitReactOSRequest;
    PCSR_THREAD Client = CsrGetClientThread();
    USER_SHUTDOWN_WALK Walk = { Request->Flags };
    NTSTATUS Status;
    NTSTATUS Cancel;

    UNREFERENCED_PARAMETER(ReplyCode);

    if (Walk.Flags & (EWX_POWEROFF | EWX_REBOOT))
        Walk.Flags |= EWX_SHUTDOWN;
#if DBG
    if (Walk.Flags & EWX_SHUTDOWN)
        Walk.Flags |= EWX_FORCEIFHUNG;
#endif
    Walk.Requester = Client->ClientId.UniqueProcess;

    if (!CsrImpersonateClient(NULL))
    {
        Status = STATUS_BAD_IMPERSONATION_LEVEL;
    }
    else
    {
        Status = CsrGetProcessLuid(NULL, &Walk.CallerLuid);
        UserReadShutdownSettings(&Walk);
        if (NT_SUCCESS(Status))
        {
            Status = NtUserSetInformationThread(Client->ThreadHandle, W32K_THREAD_INITIATE_SHUTDOWN,
                                                &Walk.Flags, sizeof(Walk.Flags));
        }
        CsrRevertToSelf();
    }

    if (Status == STATUS_PENDING)
    {
        InterlockedExchange(&UserPendingAction, (LONG)Walk.Flags);
    }
    else if (NT_SUCCESS(Status))
    {
        Status = UserCloseApplications(&Walk);
        if (!NT_SUCCESS(Status) && !(Walk.Flags & EWX_NONOTIFY))
        {
            Cancel = Status;
            NtUserSetInformationThread(Client->ThreadHandle, W32K_THREAD_SHUTDOWN_CANCELED, &Cancel, sizeof(Cancel));
        }
    }
    Request->Success = NT_SUCCESS(Status);
    Request->LastError = NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
    return Status;
}
