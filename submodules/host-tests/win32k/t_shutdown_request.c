/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Who may ask for a logoff or shutdown, and what the logon process is told of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/logon.c"
#include <hostrt.h>
#include "session.h"

#define THREAD_HANDLE ((HANDLE)(ULONG_PTR)0x44)
#define LOGON_PID 20
#define APP_PID 40

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kLogonSessionPart };
static SE_EXPORTS HostExports = { .SeShutdownPrivilege = { SE_SHUTDOWN_PRIVILEGE, 0 } };
PSE_EXPORTS SeExports = &HostExports;
POBJECT_TYPE ThreadType;
POBJECT_TYPE *PsThreadType = &ThreadType;

static int LogonObject, AppObject, ClientObject, InteractiveObject, ServiceObject;
#define LogonProcess ((PEPROCESS)&LogonObject)
#define AppProcess ((PEPROCESS)&AppObject)
#define InteractiveStation ((PW32K_WINSTA)&InteractiveObject)
#define ServiceStation ((PW32K_WINSTA)&ServiceObject)

static PEPROCESS CurrentProcess, ClientProcess;
static W32K_PROCESS Caller, Client;
static W32K_DESKTOP InputDesktop = { .WindowStation = InteractiveStation };
static W32K_WINDOW Notify;
static W32K_QUEUE NotifyQueue;
static BOOLEAN HasPrivilege, HasNotify, Locked;
static LONG References;
static ULONG Posts;
static WPARAM PostedRequest;
static LPARAM PostedParameter;

BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return Locked; }
VOID NTAPI W32kEnterUserExclusive(VOID) { HOST_CHECK(!Locked); Locked = TRUE; }
VOID NTAPI W32kLeaveUser(VOID) { HOST_CHECK(Locked); Locked = FALSE; }
VOID NTAPI W32kSetLastError(DWORD Error) { (VOID)Error; }
VOID NTAPI W32kSetLastNtError(NTSTATUS Status) { (VOID)Status; }
PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID) { return &Caller; }
PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID) { return &InputDesktop; }
PW32K_WINDOW W32kFindLogonNotifyWindow(VOID) { HOST_CHECK(Locked); return HasNotify ? &Notify : NULL; }
PW32K_QUEUE W32kWindowQueue(PW32K_WINDOW Window) { return &NotifyQueue; }
HWND W32kWindowHandle(PW32K_WINDOW Window) { return (HWND)(ULONG_PTR)0x100; }
PEPROCESS NTAPI PsGetCurrentProcess(VOID) { return CurrentProcess; }
HANDLE NTAPI PsGetCurrentProcessId(VOID) { return PsGetProcessId(CurrentProcess); }
HANDLE NTAPI PsGetProcessId(PEPROCESS Process) { return (HANDLE)(ULONG_PTR)(Process == LogonProcess ? LOGON_PID : APP_PID); }
PEPROCESS NTAPI PsGetThreadProcess(PETHREAD Thread) { HOST_CHECK(References == 1); return ClientProcess; }
PVOID NTAPI PsGetProcessWin32Process(PEPROCESS Process) { HOST_CHECK(Locked && Process == ClientProcess); return &Client; }

BOOLEAN NTAPI SeSinglePrivilegeCheck(LUID Privilege, KPROCESSOR_MODE Mode)
{
    HOST_CHECK(Privilege.LowPart == SE_SHUTDOWN_PRIVILEGE && Mode == UserMode);
    return HasPrivilege;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                                         PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    HOST_CHECK(Mode == UserMode);
    if (Handle != THREAD_HANDLE)
        return STATUS_INVALID_HANDLE;
    References++;
    *Object = &ClientObject;
    return STATUS_SUCCESS;
}

#undef ObDereferenceObject
VOID NTAPI ObDereferenceObject(PVOID Object) { References--; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return --References; }

BOOLEAN W32kPostMessage(PW32K_QUEUE Queue, HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    HOST_CHECK(Queue == &NotifyQueue && Message == W32K_WM_LOGONNOTIFY);
    Posts++;
    PostedRequest = WParam;
    PostedParameter = LParam;
    return TRUE;
}

static NTSTATUS Send(PEPROCESS From, DWORD Class, ULONG Value)
{
    NTSTATUS Status;

    ClientProcess = From;
    Posts = 0;
    Status = NtUserSetInformationThread(THREAD_HANDLE, Class, &Value, sizeof(Value));
    HOST_CHECK_MSG(References == 0 && !Locked, "a reference or the lock is kept");
    return Status;
}

static VOID Reset(VOID)
{
    Caller.Flags = W32K_PROCESS_CSRSS;
    Client.WindowStation = InteractiveStation;
    Client.WindowStationAccess = WINSTA_ALL_ACCESS;
    HasPrivilege = HasNotify = TRUE;
}

int main(void)
{
    ULONG Value = EWX_LOGOFF;

    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    CurrentProcess = LogonProcess;
    HOST_CHECK(NtUserRegisterLogonProcess(LOGON_PID, TRUE));
    CurrentProcess = AppProcess;

    Reset();
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_LOGOFF) == STATUS_PENDING);
    HOST_CHECK(Posts == 1 && PostedRequest == W32K_LN_LOGOFF && PostedParameter == EWX_LOGOFF);
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_SHUTDOWN | EWX_REBOOT | (W32K_EWX_INTERNAL & ~W32K_EWX_CALLER_WINLOGON)) == STATUS_PENDING);
    HOST_CHECK_MSG(PostedParameter == (EWX_SHUTDOWN | EWX_REBOOT), "internal flags reach the logon process: 0x%lx", (unsigned long)PostedParameter);

    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, W32K_EWX_CALLER_WINLOGON) == STATUS_ACCESS_DENIED && Posts == 0);
    HOST_CHECK(Send(LogonProcess, W32K_THREAD_INITIATE_SHUTDOWN, W32K_EWX_CALLER_WINLOGON) == STATUS_SUCCESS && Posts == 0);

    HasPrivilege = FALSE;
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_SHUTDOWN) == STATUS_PRIVILEGE_NOT_HELD && Posts == 0);
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_LOGOFF) == STATUS_PENDING);
    HOST_CHECK(Send(LogonProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_SHUTDOWN) == STATUS_PENDING && Posts == 1);

    Reset();
    Client.WindowStationAccess &= ~WINSTA_EXITWINDOWS;
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_LOGOFF) == STATUS_ACCESS_DENIED && Posts == 0);
    Reset();
    Client.WindowStation = NULL;
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_LOGOFF) == STATUS_INVALID_HANDLE && Posts == 0);
    Client.WindowStation = ServiceStation;
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_LOGOFF) == STATUS_INVALID_DEVICE_REQUEST && Posts == 0);
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_SHUTDOWN) == STATUS_PENDING && Posts == 1);

    Reset();
    HOST_CHECK(Send(LogonProcess, W32K_THREAD_SHUTDOWN_CANCELED, (ULONG)STATUS_CANCELLED) == STATUS_SUCCESS);
    HOST_CHECK(Posts == 1 && PostedRequest == W32K_LN_LOGOFF_CANCELED && (NTSTATUS)PostedParameter == STATUS_CANCELLED);
    HOST_CHECK(Send(AppProcess, W32K_THREAD_SHUTDOWN_CANCELED, (ULONG)STATUS_CANCELLED) == STATUS_ACCESS_DENIED && Posts == 0);
    HOST_CHECK(Send(LogonProcess, W32K_THREAD_SHUTDOWN_CANCELED, STATUS_SUCCESS) == STATUS_INVALID_PARAMETER && Posts == 0);

    HasNotify = FALSE;
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_LOGOFF) == STATUS_NOT_FOUND);
    HOST_CHECK(!NtUserLockWorkStation());
    HasNotify = TRUE;
    HOST_CHECK(NtUserLockWorkStation() && PostedRequest == W32K_LN_LOCK_WORKSTATION);

    HOST_CHECK(Send(AppProcess, 99, 0) == STATUS_INVALID_INFO_CLASS);
    HOST_CHECK(NtUserSetInformationThread(THREAD_HANDLE, W32K_THREAD_INITIATE_SHUTDOWN, &Value, 2) == STATUS_INFO_LENGTH_MISMATCH);
    HOST_CHECK(NtUserSetInformationThread(NULL, W32K_THREAD_INITIATE_SHUTDOWN, &Value, sizeof(Value)) == STATUS_INVALID_HANDLE);
    Caller.Flags = 0;
    HOST_CHECK(Send(AppProcess, W32K_THREAD_INITIATE_SHUTDOWN, EWX_LOGOFF) == STATUS_ACCESS_DENIED && Posts == 0);
    return HOST_CHECK_DONE();
}
