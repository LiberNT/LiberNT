/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that AttachConsole requires access to the process that owns the console
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <winuser.h>
#include <sddl.h>

#define WAIT_MS 30000

#define ATTACH_SUCCEEDED 0x1
#define ERROR_SHIFT      4

static
DWORD
RunAttacher(
    _In_ DWORD Pid)
{
    DWORD Result = 0;
    DWORD Error;

    if (AttachConsole(Pid))
    {
        Result |= ATTACH_SUCCEEDED;
        Error = ERROR_SUCCESS;
        FreeConsole();
    }
    else
    {
        Error = GetLastError();
    }

    return Result | ((Error & 0xFFFF) << ERROR_SHIFT);
}

static
VOID
RunTarget(
    _In_ HANDLE Ready,
    _In_ HANDLE Release)
{
    DWORD Pid;

    if (!GetConsoleProcessList(&Pid, 1) && GetLastError() != ERROR_INVALID_HANDLE)
        ExitProcess(1);
    SetEvent(Ready);
    WaitForSingleObject(Release, INFINITE);
    ExitProcess(0);
}

static
BOOL
SetUserDefaultDacl(
    _In_ HANDLE Token)
{
    DECLSPEC_ALIGN(8) BYTE UserBuffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    PTOKEN_USER User = (PTOKEN_USER)UserBuffer;
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    TOKEN_DEFAULT_DACL DefaultDacl;
    WCHAR SddlBuffer[256];
    PWSTR UserSid = NULL;
    BOOL Present, Defaulted, Success = FALSE;
    DWORD Length;

    if (!GetTokenInformation(Token, TokenUser, User, sizeof(UserBuffer), &Length) ||
        !ConvertSidToStringSidW(User->User.Sid, &UserSid))
    {
        ok(FALSE, "Getting the token user failed with %lu\n", GetLastError());
        return FALSE;
    }
    if (SUCCEEDED(StringCchPrintfW(SddlBuffer, _countof(SddlBuffer), L"D:(A;;GA;;;SY)(A;;GA;;;%s)", UserSid)) &&
        ConvertStringSecurityDescriptorToSecurityDescriptorW(SddlBuffer, SDDL_REVISION_1, &Descriptor, NULL) &&
        GetSecurityDescriptorDacl(Descriptor, &Present, &DefaultDacl.DefaultDacl, &Defaulted) &&
        SetTokenInformation(Token, TokenDefaultDacl, &DefaultDacl, sizeof(DefaultDacl)))
    {
        Success = TRUE;
    }
    ok(Success, "Setting the default DACL failed with %lu\n", GetLastError());
    if (Descriptor)
        LocalFree(Descriptor);
    LocalFree(UserSid);
    return Success;
}

static
BOOL
CreateLowToken(
    _Out_ PHANDLE Token)
{
    SID_IDENTIFIER_AUTHORITY NtAuthority = {SECURITY_NT_AUTHORITY};
    SID_IDENTIFIER_AUTHORITY LabelAuthority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    SID_AND_ATTRIBUTES Disable;
    TOKEN_MANDATORY_LABEL Label;
    PSID Administrators = NULL;
    PSID LowSid = NULL;
    HANDLE ProcessToken;
    BOOL Success = FALSE;

    *Token = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT, &ProcessToken))
    {
        ok(FALSE, "OpenProcessToken failed with %lu\n", GetLastError());
        return FALSE;
    }

    if (!AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0, &Administrators) ||
        !AllocateAndInitializeSid(&LabelAuthority, 1, SECURITY_MANDATORY_LOW_RID, 0, 0, 0, 0, 0, 0, 0, &LowSid))
    {
        ok(FALSE, "AllocateAndInitializeSid failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    Disable.Sid = Administrators;
    Disable.Attributes = 0;
    if (!CreateRestrictedToken(ProcessToken, DISABLE_MAX_PRIVILEGE, 1, &Disable, 0, NULL, 0, NULL, Token))
    {
        ok(FALSE, "CreateRestrictedToken failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    Label.Label.Sid = LowSid;
    Label.Label.Attributes = SE_GROUP_INTEGRITY;
    if (!SetTokenInformation(*Token, TokenIntegrityLevel, &Label, sizeof(Label) + GetLengthSid(LowSid)))
    {
        ok(FALSE, "SetTokenInformation(TokenIntegrityLevel) failed with %lu\n", GetLastError());
        CloseHandle(*Token);
        *Token = NULL;
        goto Cleanup;
    }

    if (!SetUserDefaultDacl(*Token))
    {
        CloseHandle(*Token);
        *Token = NULL;
        goto Cleanup;
    }

    Success = TRUE;

Cleanup:
    if (LowSid) FreeSid(LowSid);
    if (Administrators) FreeSid(Administrators);
    CloseHandle(ProcessToken);
    return Success;
}

static
BOOL
RunAttacherProcess(
    _In_opt_ HANDLE Token,
    _In_ PCWSTR Application,
    _In_ DWORD Pid,
    _Out_ PDWORD ExitCode)
{
    PROCESS_INFORMATION ProcessInfo = {0};
    STARTUPINFOW StartupInfo = {0};
    WCHAR CommandLine[MAX_PATH * 2];
    DWORD WaitResult;
    BOOL Success;

    *ExitCode = STILL_ACTIVE;
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
    StartupInfo.wShowWindow = SW_HIDE;
    if (FAILED(StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" ConsoleAttachAccess attach %lu",
                                Application, Pid)))
        return FALSE;

    if (Token)
        Success = CreateProcessAsUserW(Token, Application, CommandLine, NULL, NULL, FALSE, DETACHED_PROCESS, NULL,
                                       NULL, &StartupInfo, &ProcessInfo);
    else
        Success = CreateProcessW(Application, CommandLine, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL,
                                 &StartupInfo, &ProcessInfo);
    ok(Success, "Creating the attacher failed with %lu\n", GetLastError());
    if (!Success)
        return FALSE;

    WaitResult = WaitForSingleObject(ProcessInfo.hProcess, WAIT_MS);
    ok(WaitResult == WAIT_OBJECT_0, "The attacher wait returned %#lx\n", WaitResult);
    if (WaitResult != WAIT_OBJECT_0)
    {
        TerminateProcess(ProcessInfo.hProcess, ERROR_TIMEOUT);
        WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    }
    Success = WaitResult == WAIT_OBJECT_0 && GetExitCodeProcess(ProcessInfo.hProcess, ExitCode);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return Success;
}

static
VOID
StopTarget(
    _In_ PPROCESS_INFORMATION Target,
    _In_ HANDLE Release)
{
    DWORD WaitResult;

    SetEvent(Release);
    WaitResult = WaitForSingleObject(Target->hProcess, WAIT_MS);
    ok(WaitResult == WAIT_OBJECT_0, "The target did not exit: %#lx\n", WaitResult);
    if (WaitResult != WAIT_OBJECT_0)
        TerminateProcess(Target->hProcess, ERROR_TIMEOUT);
    CloseHandle(Target->hThread);
    CloseHandle(Target->hProcess);
    CloseHandle(Release);
}

static
BOOL
StartTarget(
    _In_opt_ HANDLE Token,
    _In_ DWORD CreationFlags,
    _In_ PCWSTR Application,
    _Out_ PPROCESS_INFORMATION Target,
    _Out_ PHANDLE Release)
{
    SECURITY_ATTRIBUTES Inheritable = { sizeof(Inheritable), NULL, TRUE };
    STARTUPINFOW StartupInfo = {0};
    WCHAR CommandLine[MAX_PATH * 2];
    HANDLE Ready, Waits[2];
    DWORD WaitResult;
    BOOL Success;

    ZeroMemory(Target, sizeof(*Target));
    Ready = CreateEventW(&Inheritable, TRUE, FALSE, NULL);
    *Release = CreateEventW(&Inheritable, TRUE, FALSE, NULL);
    ok(Ready && *Release, "CreateEventW failed with %lu\n", GetLastError());
    if (!Ready || !*Release)
        goto Fail;

    if (FAILED(StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%s\" ConsoleAttachAccess target %Iu %Iu",
                                Application, (ULONG_PTR)Ready, (ULONG_PTR)*Release)))
        goto Fail;
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
    StartupInfo.wShowWindow = SW_HIDE;
    if (Token)
        Success = CreateProcessAsUserW(Token, Application, CommandLine, NULL, NULL, TRUE, CreationFlags, NULL,
                                       NULL, &StartupInfo, Target);
    else
        Success = CreateProcessW(Application, CommandLine, NULL, NULL, TRUE, CreationFlags, NULL, NULL,
                                 &StartupInfo, Target);
    ok(Success, "Creating the target failed with %lu\n", GetLastError());
    if (!Success)
        goto Fail;

    Waits[0] = Ready;
    Waits[1] = Target->hProcess;
    WaitResult = WaitForMultipleObjects(_countof(Waits), Waits, FALSE, WAIT_MS);
    ok(WaitResult == WAIT_OBJECT_0, "The target did not get ready: %#lx\n", WaitResult);
    CloseHandle(Ready);
    if (WaitResult == WAIT_OBJECT_0)
        return TRUE;
    StopTarget(Target, *Release);
    *Release = NULL;
    return FALSE;

Fail:
    if (Ready)
        CloseHandle(Ready);
    if (*Release)
        CloseHandle(*Release);
    *Release = NULL;
    return FALSE;
}

START_TEST(ConsoleAttachAccess)
{
    PROCESS_INFORMATION Target;
    WCHAR Application[MAX_PATH];
    HANDLE Release;
    HANDLE LowToken = NULL;
    DWORD ExitCode;
    int ArgumentCount;
    char **Arguments;

    ArgumentCount = winetest_get_mainargs(&Arguments);
    if (ArgumentCount >= 4 && !strcmp(Arguments[2], "attach"))
        ExitProcess(RunAttacher(strtoul(Arguments[3], NULL, 10)));
    if (ArgumentCount >= 5 && !strcmp(Arguments[2], "target"))
        RunTarget((HANDLE)(ULONG_PTR)_strtoui64(Arguments[3], NULL, 10),
                  (HANDLE)(ULONG_PTR)_strtoui64(Arguments[4], NULL, 10));

    SetLastError(ERROR_SUCCESS);
    if (!GetModuleFileNameW(NULL, Application, _countof(Application)) || GetLastError() == ERROR_INSUFFICIENT_BUFFER)
    {
        ok(FALSE, "GetModuleFileNameW failed with %lu\n", GetLastError());
        return;
    }

    if (!CreateLowToken(&LowToken))
        return;

    if (StartTarget(NULL, CREATE_NEW_CONSOLE, Application, &Target, &Release))
    {
        if (RunAttacherProcess(NULL, Application, Target.dwProcessId, &ExitCode))
            ok(ExitCode & ATTACH_SUCCEEDED, "AttachConsole with the same token failed with %lu\n", ExitCode >> ERROR_SHIFT);

        if (RunAttacherProcess(LowToken, Application, Target.dwProcessId, &ExitCode))
        {
            ok(!(ExitCode & ATTACH_SUCCEEDED), "AttachConsole from a low integrity token to a higher integrity one succeeded\n");
            ok((ExitCode >> ERROR_SHIFT) == ERROR_ACCESS_DENIED,
               "AttachConsole from a low integrity token to a higher integrity one failed with %lu\n", ExitCode >> ERROR_SHIFT);
        }
        StopTarget(&Target, Release);
    }

    if (StartTarget(LowToken, CREATE_NEW_CONSOLE, Application, &Target, &Release))
    {
        if (RunAttacherProcess(LowToken, Application, Target.dwProcessId, &ExitCode))
            ok(ExitCode & ATTACH_SUCCEEDED, "AttachConsole between low integrity tokens failed with %lu\n",
               ExitCode >> ERROR_SHIFT);
        StopTarget(&Target, Release);
    }

    if (StartTarget(NULL, DETACHED_PROCESS, Application, &Target, &Release))
    {
        if (RunAttacherProcess(NULL, Application, Target.dwProcessId, &ExitCode))
        {
            ok(!(ExitCode & ATTACH_SUCCEEDED), "AttachConsole to a process without a console succeeded\n");
            ok((ExitCode >> ERROR_SHIFT) == ERROR_INVALID_HANDLE,
               "AttachConsole to a process without a console failed with %lu\n", ExitCode >> ERROR_SHIFT);
        }
        StopTarget(&Target, Release);
    }

    if (RunAttacherProcess(NULL, Application, 0xFFFFFFFC, &ExitCode))
    {
        ok(!(ExitCode & ATTACH_SUCCEEDED), "AttachConsole to a nonexistent process succeeded\n");
        ok((ExitCode >> ERROR_SHIFT) == ERROR_INVALID_PARAMETER,
           "AttachConsole to a nonexistent process failed with %lu\n", ExitCode >> ERROR_SHIFT);
    }

    CloseHandle(LowToken);
}
