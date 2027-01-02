/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The csrss server of the graphical subsystem
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usersrv.h"
#include <win/base.h>

NTSTATUS NTAPI NtUserInitialize(_In_ HANDLE PowerRequestEvent, _In_ HANDLE MediaChangeEvent);
NTSTATUS NTAPI NtUserCreateSystemThreads(VOID);
BOOL NTAPI NtUserUserPowerCalloutWorker(VOID);
BOOL NTAPI NtUserSoundSentry(VOID);
BOOL NTAPI NtUserNotifyProcessCreate(_In_ DWORD ProcessId, _In_ DWORD ParentThreadId, _In_ DWORD Data, _In_ DWORD Flags);
BOOL WINAPI ClientThreadSetup(VOID);

static HANDLE UserPowerRequestEvent;
static HANDLE UserMediaChangeEvent;
HINSTANCE UserServerInstance;

/* TODO: answers for UserpActivateDebugger, UserpGetThreadConsoleDesktop, UserpDeviceEvent and UserpRecordShutdownReason; user32 sends none of them */
static PCSR_API_ROUTINE UserServerApiDispatchTable[] = { UserServerExitWindowsEx };
static BOOLEAN UserServerApiValidTable[] = { FALSE };
C_ASSERT(UserpExitWindowsEx == USERSRV_FIRST_API_NUMBER);
C_ASSERT(RTL_NUMBER_OF(UserServerApiDispatchTable) == RTL_NUMBER_OF(UserServerApiValidTable));

#ifdef CSR_DBG
static PCHAR UserServerApiNameTable[] = { "ExitWindowsEx" };
#endif

static
DWORD
WINAPI
UserSystemThread(
    _In_ PVOID Parameter)
{
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Parameter);

    Status = NtUserCreateSystemThreads();
    if (!NT_SUCCESS(Status))
        DbgPrint("winsrv: the raw input thread did not start: 0x%08lx\n", Status);
    RtlExitUserThread(Status);
    return (DWORD)Status;
}

/* The window manager signals the power request event for each request it queues; the event is reset before the queue is read */
static
DWORD
WINAPI
UserPowerThread(
    _In_ PVOID Parameter)
{
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Parameter);

    for (;;)
    {
        Status = NtWaitForSingleObject(UserPowerRequestEvent, FALSE, NULL);
        if (!NT_SUCCESS(Status))
            break;
        NtResetEvent(UserPowerRequestEvent, NULL);
        if (!NtUserUserPowerCalloutWorker())
            DbgPrint("winsrv: the power requests were refused\n");
    }
    DbgPrint("winsrv: the power thread stops: 0x%08lx\n", Status);
    RtlExitUserThread(Status);
    return (DWORD)Status;
}

static
VOID
UserStartThread(
    _In_ PTHREAD_START_ROUTINE Routine,
    _In_ PCSTR Name)
{
    CLIENT_ID ClientId;
    HANDLE Thread;
    NTSTATUS Status;

    Status = RtlCreateUserThread(NtCurrentProcess(), NULL, FALSE, 0, 0, 0, Routine, NULL, &Thread, &ClientId);
    if (!NT_SUCCESS(Status))
    {
        DbgPrint("winsrv: no %s thread: 0x%08lx\n", Name, Status);
        return;
    }
    NtClose(Thread);
}

static
VOID
UserStartSystemThreads(VOID)
{
    UserStartThread(UserSystemThread, "raw input");
    UserStartThread(UserPowerThread, "power");
}

/* basesrv.dll calls it when a process beeps */
BOOL
NTAPI
_UserSoundSentry(VOID)
{
    return NtUserSoundSentry();
}

/* The right to the foreground that a new program inherits is the one its creator has now, not when the program first asks */
static
BOOL
NTAPI
UserServerProcessCreated(
    _In_ HANDLE ProcessId,
    _In_ HANDLE ParentThreadId,
    _In_ ULONG Data,
    _In_ ULONG Flags)
{
    return NtUserNotifyProcessCreate(HandleToUlong(ProcessId), HandleToUlong(ParentThreadId), Data, Flags);
}

CSR_SERVER_DLL_INIT(UserServerDllInitialization)
{
    NTSTATUS Status;

    LoadedServerDll->ApiBase = USERSRV_FIRST_API_NUMBER;
    LoadedServerDll->HighestApiSupported = RTL_NUMBER_OF(UserServerApiDispatchTable);
    LoadedServerDll->DispatchTable = UserServerApiDispatchTable;
    LoadedServerDll->ValidTable = UserServerApiValidTable;
#ifdef CSR_DBG
    LoadedServerDll->NameTable = UserServerApiNameTable;
#endif
    LoadedServerDll->SizeOfProcessData = 0;
    LoadedServerDll->ConnectCallback = NULL;
    LoadedServerDll->DisconnectCallback = NULL;
    LoadedServerDll->HardErrorCallback = UserServerHardError;
    LoadedServerDll->ShutdownProcessCallback = UserServerShutdownProcess;

    /* FIXME: the kind of the two events is not settled; both are notification events */
    Status = NtCreateEvent(&UserPowerRequestEvent, EVENT_ALL_ACCESS, NULL, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtCreateEvent(&UserMediaChangeEvent, EVENT_ALL_ACCESS, NULL, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtUserInitialize(UserPowerRequestEvent, UserMediaChangeEvent);
    if (!NT_SUCCESS(Status))
        DbgPrint("winsrv: the window manager did not start: 0x%08lx\n", Status);
    else if (!ClientThreadSetup())
        DbgPrint("winsrv: the server thread did not connect to the window manager\n");
    if (NT_SUCCESS(Status))
    {
        BaseSetProcessCreateNotify(UserServerProcessCreated);
        UserStartSystemThreads();
    }

    return Status;
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_ LPVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);

    if (Reason == DLL_PROCESS_ATTACH)
    {
        UserServerInstance = Instance;
        LdrDisableThreadCalloutsForDll(Instance);
    }

    return TRUE;
}
