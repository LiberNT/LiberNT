/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that CreateProcessWithLogonW logs the user on and starts the process as that user
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <lm.h>
#include <ntsecapi.h>
#include <ndk/psfuncs.h>

#define TEST_USER L"LntWithLogonTest"
#define TEST_PASSWORD L"Lnt!WithLogon#2026q"

static
BOOL
SetInteractiveLogonRight(
    _In_ PSID Sid,
    _In_ BOOL Grant)
{
    static const WCHAR InteractiveLogon[] = L"SeInteractiveLogonRight";
    LSA_OBJECT_ATTRIBUTES Attributes = {sizeof(Attributes)};
    LSA_UNICODE_STRING Right;
    LSA_HANDLE Policy;
    NTSTATUS Status;

    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_CREATE_ACCOUNT | POLICY_LOOKUP_NAMES, &Policy);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Right.Buffer = (PWSTR)InteractiveLogon;
    Right.Length = sizeof(InteractiveLogon) - sizeof(WCHAR);
    Right.MaximumLength = sizeof(InteractiveLogon);
    if (Grant)
        Status = LsaAddAccountRights(Policy, Sid, &Right, 1);
    else
        Status = LsaRemoveAccountRights(Policy, Sid, TRUE, NULL, 0);
    LsaClose(Policy);
    return NT_SUCCESS(Status);
}

static
VOID
TestStart(
    _In_ PSID UserSid)
{
    STARTUPINFOW StartupInfo = {sizeof(StartupInfo)};
    PROCESS_INFORMATION ProcessInfo = {0};
    PROCESS_SESSION_INFORMATION ChildSession = {MAXULONG};
    union
    {
        TOKEN_USER User;
        BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    } Identity;
    WCHAR CommandLine[MAX_PATH + 32];
    DWORD Session = MAXDWORD, Length;
    HANDLE hChildToken;
    NTSTATUS Status;
    BOOL Result;

    GetModuleFileNameW(NULL, CommandLine, MAX_PATH);
    StringCchCatW(CommandLine, ARRAYSIZE(CommandLine), L" CreateProcessWithLogon child");

    SetLastError(0xdeadbeef);
    Result = CreateProcessWithLogonW(TEST_USER, L".", L"wrong password", 0, NULL, CommandLine, CREATE_SUSPENDED,
                                     NULL, NULL, &StartupInfo, &ProcessInfo);
    ok(!Result, "a wrong password started the process\n");
    if (!Result && GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST)
    {
        skip("there is no secondary logon service\n");
        return;
    }
    ok_dec(GetLastError(), ERROR_LOGON_FAILURE);
    if (Result)
    {
        TerminateProcess(ProcessInfo.hProcess, 0);
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }

    Result = CreateProcessWithLogonW(TEST_USER, L".", TEST_PASSWORD, 0, NULL, CommandLine, CREATE_SUSPENDED,
                                     NULL, NULL, &StartupInfo, &ProcessInfo);
    ok(Result, "CreateProcessWithLogonW failed %lu\n", GetLastError());
    if (!Result)
        return;

    ok(GetProcessId(ProcessInfo.hProcess) == ProcessInfo.dwProcessId, "process handle and id disagree\n");
    ok(ProcessIdToSessionId(GetCurrentProcessId(), &Session), "ProcessIdToSessionId failed %lu\n", GetLastError());
    Status = NtQueryInformationProcess(ProcessInfo.hProcess, ProcessSessionInformation, &ChildSession,
                                       sizeof(ChildSession), NULL);
    ok(NT_SUCCESS(Status), "ProcessSessionInformation query failed 0x%lx\n", Status);
    ok(ChildSession.SessionId == Session, "the process runs in session %lu, the caller in %lu\n",
       ChildSession.SessionId, Session);

    if (OpenProcessToken(ProcessInfo.hProcess, TOKEN_QUERY, &hChildToken))
    {
        ok(GetTokenInformation(hChildToken, TokenUser, &Identity, sizeof(Identity), &Length),
           "GetTokenInformation failed %lu\n", GetLastError());
        ok(EqualSid(Identity.User.User.Sid, UserSid), "the process does not run as the user\n");
        CloseHandle(hChildToken);
    }
    else
    {
        ok_dec(GetLastError(), ERROR_ACCESS_DENIED);
    }

    TerminateProcess(ProcessInfo.hProcess, 0);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
}

START_TEST(CreateProcessWithLogon)
{
    BYTE SidBuffer[SECURITY_MAX_SID_SIZE];
    WCHAR Domain[MAX_PATH];
    DWORD SidSize = sizeof(SidBuffer), DomainSize = ARRAYSIZE(Domain);
    USER_INFO_1 User = {0};
    NET_API_STATUS Status;
    SID_NAME_USE Use;
    char **argv;

    /* The child is only ever looked at, never run */
    if (winetest_get_mainargs(&argv) >= 3)
        return;

    NetUserDel(NULL, TEST_USER);
    User.usri1_name = TEST_USER;
    User.usri1_password = TEST_PASSWORD;
    User.usri1_priv = USER_PRIV_USER;
    User.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    Status = NetUserAdd(NULL, 1, (LPBYTE)&User, NULL);
    if (Status == ERROR_ACCESS_DENIED)
    {
        skip("Creating a user needs administrator rights\n");
        return;
    }
    ok(Status == NERR_Success, "NetUserAdd failed %lu\n", Status);
    if (Status != NERR_Success)
        return;

    if (LookupAccountNameW(NULL, TEST_USER, SidBuffer, &SidSize, Domain, &DomainSize, &Use))
    {
        /* The policy may grant the interactive logon right to no group of the user */
        ok(SetInteractiveLogonRight(SidBuffer, TRUE), "granting the interactive logon right failed\n");
        TestStart(SidBuffer);
        SetInteractiveLogonRight(SidBuffer, FALSE);
    }
    else
    {
        ok(FALSE, "LookupAccountNameW failed %lu\n", GetLastError());
    }

    NetUserDel(NULL, TEST_USER);
}
