/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the answer to a service notification message box of an interactive process
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/extypes.h>

typedef NTSTATUS (NTAPI *PFN_NT_RAISE_HARD_ERROR)(NTSTATUS, ULONG, ULONG, PULONG_PTR, ULONG, PULONG);
typedef int (WINAPI *PFN_MESSAGE_BOX_TIMEOUT_W)(HWND, LPCWSTR, LPCWSTR, UINT, WORD, DWORD);

#ifndef HARDERROR_OVERRIDE_ERRORMODE
#define HARDERROR_OVERRIDE_ERRORMODE 0x10000000
#endif

static const WCHAR NotificationText[] = L"A service notification raised by an interactive process";
static const WCHAR NotificationCaption[] = L"LiberNT service notification test";

static void
RaiseNotification(PFN_NT_RAISE_HARD_ERROR pNtRaiseHardError, ULONG Options, PULONG Response, NTSTATUS *Status)
{
    UNICODE_STRING Text, Caption;
    ULONG_PTR Parameters[4];

    Text.Buffer = (PWSTR)NotificationText;
    Text.Length = sizeof(NotificationText) - sizeof(WCHAR);
    Text.MaximumLength = sizeof(NotificationText);
    Caption.Buffer = (PWSTR)NotificationCaption;
    Caption.Length = sizeof(NotificationCaption) - sizeof(WCHAR);
    Caption.MaximumLength = sizeof(NotificationCaption);
    Parameters[0] = (ULONG_PTR)&Text;
    Parameters[1] = (ULONG_PTR)&Caption;
    Parameters[2] = MB_OK;
    Parameters[3] = 1;

    *Response = 0xdeadbeef;
    *Status = pNtRaiseHardError(STATUS_SERVICE_NOTIFICATION | HARDERROR_OVERRIDE_ERRORMODE,
                                ARRAYSIZE(Parameters), 3, Parameters, Options, Response);
}

START_TEST(ServiceNotification)
{
    PFN_NT_RAISE_HARD_ERROR pNtRaiseHardError;
    PFN_MESSAGE_BOX_TIMEOUT_W pMessageBoxTimeoutW;
    NTSTATUS Status;
    ULONG Response;
    int Result;

    pNtRaiseHardError = (PFN_NT_RAISE_HARD_ERROR)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtRaiseHardError");
    pMessageBoxTimeoutW = (PFN_MESSAGE_BOX_TIMEOUT_W)GetProcAddress(GetModuleHandleW(L"user32.dll"), "MessageBoxTimeoutW");
    ok(pNtRaiseHardError != NULL, "NtRaiseHardError is missing\n");
    ok(pMessageBoxTimeoutW != NULL, "MessageBoxTimeoutW is missing\n");
    if (!pNtRaiseHardError || !pMessageBoxTimeoutW)
        return;

    RaiseNotification(pNtRaiseHardError, OptionOkNoWait, &Response, &Status);
    ok(Status == STATUS_SUCCESS, "OptionOkNoWait: Status 0x%08lx\n", Status);
    ok(Response == ResponseOk, "OptionOkNoWait: Response %lu\n", Response);

    RaiseNotification(pNtRaiseHardError, OptionOk, &Response, &Status);
    ok(Status == STATUS_SUCCESS, "OptionOk: Status 0x%08lx\n", Status);
    ok(Response == ResponseOk, "OptionOk: Response %lu\n", Response);

    Result = pMessageBoxTimeoutW(NULL, NotificationText, NotificationCaption, MB_OK | MB_SERVICE_NOTIFICATION, 0, 1);
    ok(Result == IDOK, "MessageBoxTimeoutW returned %d\n", Result);
}
