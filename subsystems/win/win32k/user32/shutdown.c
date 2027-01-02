/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Ending a session and ending an application
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include <ndk/umfuncs.h>
#include <csr/csr.h>
#include <win/winmsg.h>

#define END_TASK_TIMEOUT 5000

/* TODO: the reason is not recorded in the event log */
BOOL
WINAPI
ExitWindowsEx(
    _In_ UINT Flags,
    _In_ DWORD Reason)
{
    USER_API_MESSAGE Message;
    PUSER_EXIT_REACTOS Request = &Message.Data.ExitReactOSRequest;

    UNREFERENCED_PARAMETER(Reason);

    Request->LastError = ERROR_SUCCESS;
    Request->Flags = Flags;
    Request->Success = FALSE;
    CsrClientCallServer((PCSR_API_MESSAGE)&Message, NULL,
                        CSR_CREATE_API_NUMBER(USERSRV_SERVERDLL_INDEX, UserpExitWindowsEx), sizeof(*Request));
    if (Request->Success)
        return TRUE;
    if (Request->LastError == ERROR_SUCCESS)
        Request->LastError = RtlNtStatusToDosError(Message.Status);
    SetLastError(Request->LastError);
    return FALSE;
}

/* FIXME: Windows asks the user about a window that does not close and Force is FALSE */
BOOL
WINAPI
EndTask(
    _In_ HWND Window,
    _In_ BOOL ShutDown,
    _In_ BOOL Force)
{
    DWORD_PTR Result;
    DWORD ProcessId = 0;
    HANDLE Process;
    BOOL Ended;

    UNREFERENCED_PARAMETER(ShutDown);

    if (GetWindowThreadProcessId(Window, &ProcessId) == 0)
        return FALSE;
    SendMessageTimeoutW(Window, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG, END_TASK_TIMEOUT, &Result);
    if (!IsWindow(Window))
        return TRUE;
    if (!Force)
        return FALSE;
    Process = OpenProcess(PROCESS_TERMINATE, FALSE, ProcessId);
    if (Process == NULL)
        return FALSE;
    Ended = TerminateProcess(Process, 1);
    CloseHandle(Process);
    return Ended;
}
