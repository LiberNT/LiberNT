/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a process was started with: command line and startup information
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

/* The flags that give the standard handles of the startup information a meaning */
#define BASEP_STARTUP_HANDLE_FLAGS (STARTF_USESTDHANDLES | STARTF_USEHOTKEY)

static UNICODE_STRING BasepCommandLine;
static ANSI_STRING BasepAnsiCommandLine;
static LPSTARTUPINFOA BasepAnsiStartupInfo;

VOID
WINAPI
InitCommandLines(VOID)
{
    NTSTATUS Status;

    BasepCommandLine = NtCurrentPeb()->ProcessParameters->CommandLine;
    ASSERT(BasepCommandLine.Length % sizeof(WCHAR) == 0);
    ASSERT(BasepCommandLine.Length <= BasepCommandLine.MaximumLength);
    Status = RtlUnicodeStringToAnsiString(&BasepAnsiCommandLine, &BasepCommandLine, TRUE);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("No ANSI command line: %lx\n", Status);
        RtlInitEmptyAnsiString(&BasepAnsiCommandLine, NULL, 0);
    }
}

LPSTR
WINAPI
GetCommandLineA(VOID)
{
    return BasepAnsiCommandLine.Buffer;
}

LPWSTR
WINAPI
GetCommandLineW(VOID)
{
    return BasepCommandLine.Buffer;
}

DECLSPEC_NORETURN
static VOID
BasepRunProcess(
    _In_ PPROCESS_START_ROUTINE Start)
{
    NtSetInformationThread(NtCurrentThread(), ThreadQuerySetWin32StartAddress, &Start, sizeof(Start));
    ExitThread(Start());
}

DECLSPEC_NORETURN
VOID
WINAPI
BaseProcessStartup(
    _In_ PPROCESS_START_ROUTINE lpStartAddress)
{
    _SEH2_TRY
    {
        BasepRunProcess(lpStartAddress);
    }
    _SEH2_EXCEPT(UnhandledExceptionFilter(_SEH2_GetExceptionInformation()))
    {
        ExitProcess(_SEH2_GetExceptionCode());
    }
    _SEH2_END;
    UNREACHABLE;
}

VOID
WINAPI
GetStartupInfoW(
    LPSTARTUPINFOW lpStartupInfo)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NtCurrentPeb()->ProcessParameters;

    lpStartupInfo->cb = sizeof(*lpStartupInfo);
    lpStartupInfo->lpReserved = Parameters->ShellInfo.Buffer;
    lpStartupInfo->lpDesktop = Parameters->DesktopInfo.Buffer;
    lpStartupInfo->lpTitle = Parameters->WindowTitle.Buffer;
    lpStartupInfo->dwX = Parameters->StartingX;
    lpStartupInfo->dwY = Parameters->StartingY;
    lpStartupInfo->dwXSize = Parameters->CountX;
    lpStartupInfo->dwYSize = Parameters->CountY;
    lpStartupInfo->dwXCountChars = Parameters->CountCharsX;
    lpStartupInfo->dwYCountChars = Parameters->CountCharsY;
    lpStartupInfo->dwFillAttribute = Parameters->FillAttribute;
    lpStartupInfo->dwFlags = Parameters->WindowFlags;
    lpStartupInfo->wShowWindow = (WORD)Parameters->ShowWindowFlags;
    lpStartupInfo->cbReserved2 = Parameters->RuntimeData.Length;
    lpStartupInfo->lpReserved2 = Parameters->RuntimeData.Length ? (LPBYTE)Parameters->RuntimeData.Buffer : NULL;

    /* The handles are left as they are when they mean nothing */
    if (lpStartupInfo->dwFlags & BASEP_STARTUP_HANDLE_FLAGS)
    {
        lpStartupInfo->hStdInput = Parameters->StandardInput;
        lpStartupInfo->hStdOutput = Parameters->StandardOutput;
        lpStartupInfo->hStdError = Parameters->StandardError;
    }
}

static NTSTATUS
BasepCopyStartupString(
    _Out_ LPSTR *Ansi,
    _In_opt_ PCWSTR Wide)
{
    UNICODE_STRING String;
    ANSI_STRING Converted;
    NTSTATUS Status;

    RtlInitUnicodeString(&String, Wide ? Wide : L"");
    Status = RtlUnicodeStringToAnsiString(&Converted, &String, TRUE);
    *Ansi = NT_SUCCESS(Status) ? Converted.Buffer : NULL;
    return Status;
}

static VOID
BasepFreeAnsiStartupInfo(
    _In_ LPSTARTUPINFOA Info)
{
    RtlFreeHeap(RtlGetProcessHeap(), 0, Info->lpReserved);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Info->lpDesktop);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Info->lpTitle);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Info);
}

static NTSTATUS
BasepCreateAnsiStartupInfo(
    _Out_ LPSTARTUPINFOA *Created)
{
    STARTUPINFOW Wide = { 0 };
    LPSTARTUPINFOA Info;
    NTSTATUS Status;

    C_ASSERT(sizeof(STARTUPINFOA) == sizeof(STARTUPINFOW));
    C_ASSERT(FIELD_OFFSET(STARTUPINFOA, dwX) == FIELD_OFFSET(STARTUPINFOW, dwX));

    Wide.hStdInput = Wide.hStdOutput = Wide.hStdError = INVALID_HANDLE_VALUE;
    GetStartupInfoW(&Wide);
    Info = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Info));
    if (!Info)
        return STATUS_NO_MEMORY;

    RtlCopyMemory(&Info->dwX, &Wide.dwX, sizeof(*Info) - FIELD_OFFSET(STARTUPINFOA, dwX));
    Info->cb = sizeof(*Info);
    Status = BasepCopyStartupString(&Info->lpReserved, Wide.lpReserved);
    if (NT_SUCCESS(Status))
        Status = BasepCopyStartupString(&Info->lpDesktop, Wide.lpDesktop);
    if (NT_SUCCESS(Status))
        Status = BasepCopyStartupString(&Info->lpTitle, Wide.lpTitle);
    if (!NT_SUCCESS(Status))
    {
        BasepFreeAnsiStartupInfo(Info);
        return Status;
    }
    *Created = Info;
    return STATUS_SUCCESS;
}

VOID
WINAPI
GetStartupInfoA(
    LPSTARTUPINFOA lpStartupInfo)
{
    LPSTARTUPINFOA Info = ReadPointerAcquire((PVOID *)&BasepAnsiStartupInfo), Other;
    NTSTATUS Status;

    /* Every caller gets the same strings, whoever comes first */
    if (!Info)
    {
        Status = BasepCreateAnsiStartupInfo(&Info);
        if (!NT_SUCCESS(Status))
            RtlRaiseStatus(Status);
        Other = InterlockedCompareExchangePointer((PVOID *)&BasepAnsiStartupInfo, Info, NULL);
        if (Other)
        {
            BasepFreeAnsiStartupInfo(Info);
            Info = Other;
        }
    }
    ASSERT(Info->cb == sizeof(*Info));
    *lpStartupInfo = *Info;
}
