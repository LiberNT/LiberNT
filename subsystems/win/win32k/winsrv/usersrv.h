/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Declarations shared by the files of the csrss user server
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <winuser.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#define NTOS_MODE_USER
#include <ndk/cmfuncs.h>
#include <ndk/exfuncs.h>
#include <ndk/ldrtypes.h>
#include <ndk/obfuncs.h>
#include <ndk/psfuncs.h>
#include <ndk/rtlfuncs.h>
#include <ndk/rtltypes.h>
#include <ndk/umfuncs.h>
#include <csr/csrsrv.h>
#include <win/winmsg.h>
#include <libernt/undocuser.h>

#include <w32kshared.h>

typedef struct _USER_SHUTDOWN_WALK
{
    /* The EWX_ flags of the walk, and those of the request it serves: a restart closes the applications with a logoff */
    ULONG Flags;
    ULONG Action;
    LUID CallerLuid;
    HANDLE Requester;
    ULONG HungAppTimeout;
    ULONG WaitToKillAppTimeout;
    BOOL AutoEndTasks;
    NTSTATUS Status;
    /* The message being answered; the answer to an older one is dropped by its number */
    ULONG_PTR Question;
    BOOL Answered;
    LRESULT Answer;
} USER_SHUTDOWN_WALK, *PUSER_SHUTDOWN_WALK;

typedef enum _USER_BLOCK_RESULT
{
    UserBlockCancel,
    UserBlockForce,
    UserBlockAnswered,
    UserBlockExited
} USER_BLOCK_RESULT;

extern HINSTANCE UserServerInstance;

NTSTATUS NTAPI NtUserSetInformationThread(_In_ HANDLE Thread, _In_ DWORD InfoClass, _In_reads_bytes_opt_(Size) PVOID Info, _In_ ULONG Size);

CSR_API(UserServerExitWindowsEx);
VOID NTAPI UserServerHardError(_In_opt_ PCSR_THREAD Client, _Inout_ PHARDERROR_MSG Message);
ULONG NTAPI UserServerShutdownProcess(_In_ PCSR_PROCESS CsrProcess, _In_ ULONG Flags, _In_ BOOLEAN FirstPhase);

DWORD UserPumpMessages(_In_opt_ HWND Dialog, _In_ HANDLE Process, _In_ DWORD Timeout);
USER_BLOCK_RESULT UserAskAboutBlockingApp(_Inout_ PUSER_SHUTDOWN_WALK Walk, _In_ HANDLE Process, _In_ HWND BlockingWindow, _In_ BOOL Pending);
