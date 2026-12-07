/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that low integrity processes can reach the local security authority
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <aclapi.h>
#include <sddl.h>
#include <stdio.h>

static BOOL HasAllowedAce(PACL Dacl, PCWSTR SidString, ACCESS_MASK Mask)
{
    PSID Sid = NULL;
    BOOL Found = FALSE;
    WORD i;

    if (!Dacl || !ConvertStringSidToSidW(SidString, &Sid))
        return FALSE;
    for (i = 0; i < Dacl->AceCount && !Found; i++)
    {
        ACCESS_ALLOWED_ACE *Ace;

        if (GetAce(Dacl, i, (void **)&Ace) && Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
            Ace->Mask == Mask && EqualSid((PSID)&Ace->SidStart, Sid))
            Found = TRUE;
    }
    LocalFree(Sid);
    return Found;
}

START_TEST(LsaPipeSecurityChild)
{
    WCHAR Name[256], Domain[256];
    DWORD Size = ARRAYSIZE(Name), DomainSize = ARRAYSIZE(Domain);
    BYTE Buffer[256];
    TOKEN_USER *User = (TOKEN_USER *)Buffer;
    SID_NAME_USE Use;
    HANDLE Token;
    BOOL Ok;

    if (!GetEnvironmentVariableW(L"LNT_LSA_CHILD", Name, ARRAYSIZE(Name)))
    {
        skip("Run only by LsaPipeSecurity\n");
        return;
    }
    Size = ARRAYSIZE(Name);
    ok(GetUserNameW(Name, &Size), "Low integrity GetUserNameW failed with %lu\n", GetLastError());
    Ok = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token) &&
         GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Size);
    ok(Ok, "Querying the token user failed with %lu\n", GetLastError());
    if (!Ok)
        return;
    Size = ARRAYSIZE(Name);
    ok(LookupAccountSidW(NULL, User->User.Sid, Name, &Size, Domain, &DomainSize, &Use),
       "Low integrity LookupAccountSidW failed with %lu\n", GetLastError());
    CloseHandle(Token);
}

START_TEST(LsaPipeSecurity)
{
    PSECURITY_DESCRIPTOR Sd = NULL;
    PACL Dacl = NULL, Sacl = NULL;
    SYSTEM_MANDATORY_LABEL_ACE *Label;
    TOKEN_MANDATORY_LABEL MandatoryLabel = { { 0 } };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH + 32], Path[MAX_PATH];
    HANDLE Pipe, Token, LowToken;
    PSID Untrusted = NULL, LowSid = NULL;
    DWORD Error, ExitCode = 1;
    BOOL Ok;

    Pipe = CreateFileW(L"\\\\.\\pipe\\lsarpc", READ_CONTROL, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Pipe != INVALID_HANDLE_VALUE, "Opening \\pipe\\lsarpc failed with %lu\n", GetLastError());
    if (Pipe != INVALID_HANDLE_VALUE)
    {
        Error = GetSecurityInfo(Pipe, SE_KERNEL_OBJECT, DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION,
                                NULL, NULL, &Dacl, &Sacl, &Sd);
        ok(Error == ERROR_SUCCESS, "GetSecurityInfo failed with %lu\n", Error);
        CloseHandle(Pipe);
        if (Error == ERROR_SUCCESS)
        {
            ok(HasAllowedAce(Dacl, L"WD", 0x12019b), "Everyone has no read/write entry\n");
            ok(HasAllowedAce(Dacl, L"AN", 0x12019b), "Anonymous has no read/write entry\n");
            ok(HasAllowedAce(Dacl, L"S-1-15-3-8", 0x12019b), "The S-1-15-3-8 capability has no read/write entry\n");
            ok(HasAllowedAce(Dacl, L"BA", FILE_ALL_ACCESS), "Administrators have no full access entry\n");
            ok(ConvertStringSidToSidW(L"S-1-16-0", &Untrusted), "ConvertStringSidToSid failed\n");
            ok(Sacl && Sacl->AceCount == 1, "The pipe has %u label entries, expected 1\n", Sacl ? Sacl->AceCount : 0);
            if (Untrusted && Sacl && Sacl->AceCount == 1 && GetAce(Sacl, 0, (void **)&Label))
                ok(Label->Header.AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE &&
                   Label->Mask == SYSTEM_MANDATORY_LABEL_NO_WRITE_UP && EqualSid((PSID)&Label->SidStart, Untrusted),
                   "The label entry is type %u mask %#lx\n", Label->Header.AceType, Label->Mask);
            LocalFree(Untrusted);
            LocalFree(Sd);
        }
    }

    ok(SetEnvironmentVariableW(L"LNT_LSA_CHILD", L"1"), "SetEnvironmentVariable failed with %lu\n", GetLastError());
    Ok = OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ADJUST_DEFAULT | TOKEN_ASSIGN_PRIMARY, &Token);
    ok(Ok, "OpenProcessToken failed with %lu\n", GetLastError());
    if (!Ok)
        return;
    Ok = DuplicateTokenEx(Token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &LowToken);
    CloseHandle(Token);
    ok(Ok, "DuplicateTokenEx failed with %lu\n", GetLastError());
    if (!Ok)
        return;
    Ok = ConvertStringSidToSidW(L"S-1-16-4096", &LowSid);
    if (Ok)
    {
        MandatoryLabel.Label.Attributes = SE_GROUP_INTEGRITY;
        MandatoryLabel.Label.Sid = LowSid;
        Ok = SetTokenInformation(LowToken, TokenIntegrityLevel, &MandatoryLabel, sizeof(MandatoryLabel) + GetLengthSid(LowSid));
        LocalFree(LowSid);
    }
    ok(Ok, "Setting the low integrity level failed with %lu\n", GetLastError());

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%s\" LsaPipeSecurityChild", Path);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    fflush(stdout);
    Ok = Ok && CreateProcessAsUserW(LowToken, NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process);
    ok(Ok, "Starting the low integrity child failed with %lu\n", GetLastError());
    CloseHandle(LowToken);
    if (!Ok)
        return;
    ok(WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0, "The low integrity child did not finish\n");
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(ExitCode == 0, "The low integrity child reported %lu failures\n", ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}
