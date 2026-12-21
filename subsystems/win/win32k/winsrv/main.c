/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The csrss server of the graphical subsystem
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#define NTOS_MODE_USER
#include <ndk/ldrtypes.h>
#include <ndk/rtltypes.h>
#include <ndk/umfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/exfuncs.h>
#include <ndk/rtlfuncs.h>
#include <csr/csrsrv.h>

#include <w32kshared.h>

NTSTATUS NTAPI NtUserInitialize(_In_ HANDLE PowerRequestEvent, _In_ HANDLE MediaChangeEvent);
NTSTATUS NTAPI NtUserCreateSystemThreads(VOID);
BOOL NTAPI NtUserUserPowerCalloutWorker(VOID);
BOOL WINAPI ClientThreadSetup(VOID);

static HANDLE UserPowerRequestEvent;
static HANDLE UserMediaChangeEvent;
/* TODO: the ExitWindowsEx, EndTask, cancel-shutdown and logon APIs of the user server; until then no logoff or shutdown request reaches Winlogon */
static PCSR_API_ROUTINE UserServerApiDispatchTable[1];
static BOOLEAN UserServerApiValidTable[1];

#ifdef CSR_DBG
static PCHAR UserServerApiNameTable[1];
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

CSR_SERVER_DLL_INIT(UserServerDllInitialization)
{
    NTSTATUS Status;

    /* TODO: the user server APIs: shutdown, logon notification, hard errors, end task */
    LoadedServerDll->ApiBase = 0;
    LoadedServerDll->HighestApiSupported = 0;
    LoadedServerDll->DispatchTable = UserServerApiDispatchTable;
    LoadedServerDll->ValidTable = UserServerApiValidTable;
#ifdef CSR_DBG
    LoadedServerDll->NameTable = UserServerApiNameTable;
#endif
    LoadedServerDll->SizeOfProcessData = 0;
    LoadedServerDll->ConnectCallback = NULL;
    LoadedServerDll->DisconnectCallback = NULL;
    LoadedServerDll->HardErrorCallback = NULL;
    LoadedServerDll->ShutdownProcessCallback = NULL;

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
        UserStartSystemThreads();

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
        LdrDisableThreadCalloutsForDll(Instance);

    return TRUE;
}
