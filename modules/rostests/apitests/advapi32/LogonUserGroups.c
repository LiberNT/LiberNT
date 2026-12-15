/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the user, primary group and first groups in the token of a local account
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winbase.h>
#include <lm.h>

#define TEST_PASSWORD L"Logon-Groups!2026"

static
ULONG
CountGroup(
    _In_ PTOKEN_GROUPS Groups,
    _In_ PSID Sid,
    _In_ PCSTR Name)
{
    const ULONG Flags = SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED;
    ULONG Index, Count = 0;

    for (Index = 0; Index < Groups->GroupCount; Index++)
    {
        ok(IsValidSid(Groups->Groups[Index].Sid), "group %lu has no valid SID\n", Index);
        if (!EqualSid(Groups->Groups[Index].Sid, Sid))
            continue;
        Count++;
        ok((Groups->Groups[Index].Attributes & Flags) == Flags, "%s: attributes 0x%lx\n", Name,
           Groups->Groups[Index].Attributes);
    }
    return Count;
}

static
VOID
CheckToken(
    _In_ HANDLE Token,
    _In_ PSID UserSid)
{
    static BYTE Buffer[8192];
    BYTE NoneSid[SECURITY_MAX_SID_SIZE], AuthenticatedSid[SECURITY_MAX_SID_SIZE];
    DWORD Length = sizeof(AuthenticatedSid);
    BOOL Result;

    Result = CreateWellKnownSid(WinAuthenticatedUserSid, NULL, AuthenticatedSid, &Length);
    ok(Result, "CreateWellKnownSid failed %lu\n", GetLastError());

    /* The SID of the user with another RID */
    CopySid(sizeof(NoneSid), NoneSid, UserSid);
    *GetSidSubAuthority(NoneSid, *GetSidSubAuthorityCount(NoneSid) - 1) = DOMAIN_GROUP_RID_USERS;

    Result = GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Length);
    ok(Result, "TokenUser failed %lu\n", GetLastError());
    if (Result)
        ok(EqualSid(((PTOKEN_USER)Buffer)->User.Sid, UserSid), "the token is for another user\n");

    Result = GetTokenInformation(Token, TokenPrimaryGroup, Buffer, sizeof(Buffer), &Length);
    ok(Result, "TokenPrimaryGroup failed %lu\n", GetLastError());
    if (Result)
        ok(EqualSid(((PTOKEN_PRIMARY_GROUP)Buffer)->PrimaryGroup, NoneSid), "another primary group\n");

    Result = GetTokenInformation(Token, TokenGroups, Buffer, sizeof(Buffer), &Length);
    ok(Result, "TokenGroups failed %lu\n", GetLastError());
    if (Result)
    {
        ok(CountGroup((PTOKEN_GROUPS)Buffer, NoneSid, "None") == 1, "the None group is not there once\n");
        ok(CountGroup((PTOKEN_GROUPS)Buffer, AuthenticatedSid, "Authenticated Users") == 1,
           "the Authenticated Users group is not there once\n");
        ok(CountGroup((PTOKEN_GROUPS)Buffer, UserSid, "the user") == 0, "the user is a group as well\n");
    }
}

START_TEST(LogonUserGroups)
{
    WCHAR User[16], Password[] = TEST_PASSWORD, Domain[DNLEN + 1];
    DWORD Length, DomainLength = ARRAYSIZE(Domain);
    BYTE UserSid[SECURITY_MAX_SID_SIZE];
    USER_INFO_1 Info = { 0 };
    NET_API_STATUS Status;
    SID_NAME_USE Use;
    HANDLE Token;
    BOOL Result;

    _snwprintf(User, ARRAYSIZE(User), L"lg%06lx", GetTickCount() & 0xffffff);
    Info.usri1_name = User;
    Info.usri1_password = Password;
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    Status = NetUserAdd(NULL, 1, (LPBYTE)&Info, NULL);
    if (Status == ERROR_ACCESS_DENIED)
    {
        skip("Creating a user needs administrator rights\n");
        return;
    }
    ok(Status == NERR_Success, "NetUserAdd failed %lu\n", Status);
    if (Status != NERR_Success)
        return;

    Length = sizeof(UserSid);
    Result = LookupAccountNameW(NULL, User, UserSid, &Length, Domain, &DomainLength, &Use);
    ok(Result, "LookupAccountNameW failed %lu\n", GetLastError());
    if (Result)
    {
        Result = LogonUserW(User, L".", Password, LOGON32_LOGON_NETWORK, LOGON32_PROVIDER_DEFAULT, &Token);
        ok(Result, "LogonUserW failed %lu\n", GetLastError());
        if (Result)
        {
            CheckToken(Token, UserSid);
            CloseHandle(Token);
        }
    }

    Status = NetUserDel(NULL, User);
    ok(Status == NERR_Success, "NetUserDel failed %lu\n", Status);
}
