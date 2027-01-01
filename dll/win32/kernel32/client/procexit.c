/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     End the calling process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

DECLSPEC_NORETURN
VOID
WINAPI
ExitProcess(
    UINT uExitCode)
{
    ASSERT(!BaseRunningInServerProcess);

    /* Ends the other threads, waits for them and detaches the libraries */
    RtlExitUserProcess(uExitCode);
}

VOID
WINAPI
FatalExit(
    int ExitCode)
{
    ExitProcess(ExitCode);
}

VOID
WINAPI
FatalAppExitW(
    UINT uAction,
    LPCWSTR lpMessageText)
{
    UNICODE_STRING Text;
    ULONG_PTR Parameter = (ULONG_PTR)&Text;
    ULONG Response;

    UNREFERENCED_PARAMETER(uAction);

    /* The box comes up whatever the error mode of the process is */
    RtlInitUnicodeString(&Text, lpMessageText);
    NtRaiseHardError(STATUS_FATAL_APP_EXIT | HARDERROR_OVERRIDE_ERRORMODE, 1, 1, &Parameter, OptionOk, &Response);
    ExitProcess(0);
}

VOID
WINAPI
FatalAppExitA(
    UINT uAction,
    LPCSTR lpMessageText)
{
    ANSI_STRING String;
    UNICODE_STRING Text;

    RtlInitAnsiString(&String, lpMessageText);
    if (!NT_SUCCESS(RtlAnsiStringToUnicodeString(&Text, &String, TRUE)))
        RtlInitEmptyUnicodeString(&Text, NULL, 0);
    FatalAppExitW(uAction, Text.Buffer);
    RtlFreeUnicodeString(&Text);
}
