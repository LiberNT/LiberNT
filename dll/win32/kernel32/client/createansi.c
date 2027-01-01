/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start a process with ANSI names, and WinExec
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

#define WINEXEC_SUCCESS 33
#define WINEXEC_IDLE_TIMEOUT 30000

BOOL
WINAPI
CreateProcessInternalW(HANDLE hUserToken, LPCWSTR lpApplicationName, LPWSTR lpCommandLine,
                       LPSECURITY_ATTRIBUTES lpProcessAttributes, LPSECURITY_ATTRIBUTES lpThreadAttributes,
                       BOOL bInheritHandles, DWORD dwCreationFlags, LPVOID lpEnvironment, LPCWSTR lpCurrentDirectory,
                       LPSTARTUPINFOW lpStartupInfo, LPPROCESS_INFORMATION lpProcessInformation, PHANDLE hNewToken);

/* user32 sets this when it is loaded */
WaitForInputIdleType UserWaitForInputIdleRoutine;

BOOL
WINAPI
RegisterWaitForInputIdle(
    WaitForInputIdleType lpfnRegisterWaitForInputIdle)
{
    UserWaitForInputIdleRoutine = lpfnRegisterWaitForInputIdle;
    return TRUE;
}

/* These strings are plain ANSI, also for a program that switched its file names to OEM */
static NTSTATUS
BasepWidenString(
    _Out_ PUNICODE_STRING Wide,
    _In_opt_ PCSTR Text)
{
    ANSI_STRING String;
    NTSTATUS Status;

    RtlInitEmptyUnicodeString(Wide, NULL, 0);
    if (!Text)
        return STATUS_SUCCESS;
    Status = RtlInitAnsiStringEx(&String, Text);
    if (!NT_SUCCESS(Status))
        return Status;
    return RtlAnsiStringToUnicodeString(Wide, &String, TRUE);
}

BOOL
WINAPI
CreateProcessInternalA(HANDLE hUserToken, LPCSTR lpApplicationName, LPSTR lpCommandLine,
                       LPSECURITY_ATTRIBUTES lpProcessAttributes, LPSECURITY_ATTRIBUTES lpThreadAttributes,
                       BOOL bInheritHandles, DWORD dwCreationFlags, LPVOID lpEnvironment, LPCSTR lpCurrentDirectory,
                       LPSTARTUPINFOA lpStartupInfo, LPPROCESS_INFORMATION lpProcessInformation, PHANDLE hNewToken)
{
    UNICODE_STRING Application = { 0 }, Directory = { 0 }, CommandLine = { 0 }, Desktop = { 0 }, Title = { 0 }, Reserved = { 0 };
    STARTUPINFOEXW Startup;
    NTSTATUS Status;
    BOOL Result = FALSE;

    C_ASSERT(sizeof(STARTUPINFOEXA) == sizeof(STARTUPINFOEXW));

    if (lpStartupInfo)
    {
        /* The attribute list is only there when the caller says so */
        if (dwCreationFlags & EXTENDED_STARTUPINFO_PRESENT)
            RtlCopyMemory(&Startup, lpStartupInfo, sizeof(Startup));
        else
            RtlCopyMemory(&Startup.StartupInfo, lpStartupInfo, sizeof(Startup.StartupInfo));
    }

    if (lpApplicationName && !Basep8BitStringToDynamicUnicodeString(&Application, lpApplicationName))
        goto Exit;
    if (lpCurrentDirectory && !Basep8BitStringToDynamicUnicodeString(&Directory, lpCurrentDirectory))
        goto Exit;
    Status = BasepWidenString(&CommandLine, lpCommandLine);
    if (NT_SUCCESS(Status) && lpStartupInfo)
        Status = BasepWidenString(&Desktop, lpStartupInfo->lpDesktop);
    if (NT_SUCCESS(Status) && lpStartupInfo)
        Status = BasepWidenString(&Title, lpStartupInfo->lpTitle);
    if (NT_SUCCESS(Status) && lpStartupInfo)
        Status = BasepWidenString(&Reserved, lpStartupInfo->lpReserved);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        goto Exit;
    }
    Startup.StartupInfo.lpDesktop = Desktop.Buffer;
    Startup.StartupInfo.lpTitle = Title.Buffer;
    Startup.StartupInfo.lpReserved = Reserved.Buffer;

    Result = CreateProcessInternalW(hUserToken, Application.Buffer, CommandLine.Buffer, lpProcessAttributes, lpThreadAttributes,
                                    bInheritHandles, dwCreationFlags, lpEnvironment, Directory.Buffer,
                                    lpStartupInfo ? &Startup.StartupInfo : NULL, lpProcessInformation, hNewToken);

Exit:
    RtlFreeUnicodeString(&Application);
    RtlFreeUnicodeString(&Directory);
    RtlFreeUnicodeString(&CommandLine);
    RtlFreeUnicodeString(&Desktop);
    RtlFreeUnicodeString(&Title);
    RtlFreeUnicodeString(&Reserved);
    return Result;
}

BOOL
WINAPI
DECLSPEC_HOTPATCH
CreateProcessA(LPCSTR lpApplicationName, LPSTR lpCommandLine, LPSECURITY_ATTRIBUTES lpProcessAttributes,
               LPSECURITY_ATTRIBUTES lpThreadAttributes, BOOL bInheritHandles, DWORD dwCreationFlags,
               LPVOID lpEnvironment, LPCSTR lpCurrentDirectory, LPSTARTUPINFOA lpStartupInfo,
               LPPROCESS_INFORMATION lpProcessInformation)
{
    return CreateProcessInternalA(NULL, lpApplicationName, lpCommandLine, lpProcessAttributes, lpThreadAttributes,
                                  bInheritHandles, dwCreationFlags, lpEnvironment, lpCurrentDirectory, lpStartupInfo,
                                  lpProcessInformation, NULL);
}

UINT
WINAPI
DECLSPEC_HOTPATCH
WinExec(
    LPCSTR lpCmdLine,
    UINT uCmdShow)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;

    Startup.dwFlags = STARTF_USESHOWWINDOW;
    Startup.wShowWindow = (WORD)uCmdShow;
    if (CreateProcessA(NULL, (LPSTR)lpCmdLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        if (UserWaitForInputIdleRoutine)
            UserWaitForInputIdleRoutine(Process.hProcess, WINEXEC_IDLE_TIMEOUT);
        NtClose(Process.hThread);
        NtClose(Process.hProcess);
        return WINEXEC_SUCCESS;
    }

    /* The result keeps the few codes that 16-bit programs know */
    switch (GetLastError())
    {
        case ERROR_FILE_NOT_FOUND:
            return ERROR_FILE_NOT_FOUND;
        case ERROR_PATH_NOT_FOUND:
            return ERROR_PATH_NOT_FOUND;
        case ERROR_BAD_EXE_FORMAT:
            return ERROR_BAD_FORMAT;
        default:
            return 0;
    }
}
