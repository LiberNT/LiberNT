/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a token holds each local group of its user once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <lm.h>
#include <stdio.h>

#define PASSWORD L"Alias-Groups!2026"

static BOOL
AddMember(PCWSTR Group, PCWSTR User)
{
    LOCALGROUP_MEMBERS_INFO_3 Member;
    NET_API_STATUS Error;

    Member.lgrmi3_domainandname = (LPWSTR)User;
    Error = NetLocalGroupAddMembers(NULL, Group, 3, (LPBYTE)&Member, 1);
    ok(Error == NERR_Success, "Adding %ls to %ls failed with %lu\n", User, Group, Error);
    return Error == NERR_Success;
}

static VOID
CheckGroup(PTOKEN_GROUPS Groups, PSID Sid, PCWSTR Name, ULONG Expected)
{
    const ULONG Flags = SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED;
    ULONG Index, Count = 0;

    for (Index = 0; Index < Groups->GroupCount; Index++)
    {
        if (!EqualSid(Groups->Groups[Index].Sid, Sid))
            continue;
        Count++;
        ok((Groups->Groups[Index].Attributes & Flags) == Flags, "%ls: attributes 0x%lx\n", Name,
           Groups->Groups[Index].Attributes);
    }
    ok(Count == Expected, "%ls: the token holds the group %lu times, not %lu\n", Name, Count, Expected);
}

static VOID
CheckLogon(LPWSTR User, PSID First, PSID Second, ULONG Expected)
{
    WCHAR Password[] = PASSWORD;
    PTOKEN_GROUPS Groups;
    HANDLE Token = NULL;
    DWORD Length = 0;
    BOOL Ret;

    Ret = LogonUserW(User, (LPWSTR)L".", Password, LOGON32_LOGON_NETWORK, LOGON32_PROVIDER_DEFAULT, &Token);
    ok(Ret, "LogonUserW failed: %lu\n", GetLastError());
    if (!Ret)
        return;

    GetTokenInformation(Token, TokenGroups, NULL, 0, &Length);
    Groups = LocalAlloc(LMEM_FIXED, Length);
    Ret = Groups && GetTokenInformation(Token, TokenGroups, Groups, Length, &Length);
    ok(Ret, "TokenGroups failed: %lu\n", GetLastError());
    if (Ret)
    {
        CheckGroup(Groups, First, L"The new group", Expected);
        CheckGroup(Groups, Second, L"Performance Monitor Users", Expected);
    }
    LocalFree(Groups);
    CloseHandle(Token);
}

START_TEST(LogonAliasGroups)
{
    SID_IDENTIFIER_AUTHORITY Nt = {SECURITY_NT_AUTHORITY};
    BYTE GroupSid[SECURITY_MAX_SID_SIZE];
    WCHAR User[16], Group[16], Monitor[GNLEN + 1], Domain[DNLEN + 1], Password[] = PASSWORD;
    DWORD SidLength = sizeof(GroupSid), NameLength = ARRAYSIZE(Monitor), DomainLength = ARRAYSIZE(Domain);
    LOCALGROUP_INFO_0 GroupInfo;
    USER_INFO_1 Info = {0};
    SID_NAME_USE Use;
    PSID MonitorSid = NULL;
    NET_API_STATUS Error;
    BOOL Ret;

    _snwprintf(User, ARRAYSIZE(User), L"au%06lx", GetTickCount() & 0xffffff);
    _snwprintf(Group, ARRAYSIZE(Group), L"ag%06lx", GetTickCount() & 0xffffff);
    Info.usri1_name = User;
    Info.usri1_password = Password;
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD;
    Error = NetUserAdd(NULL, 1, (LPBYTE)&Info, NULL);
    if (Error != NERR_Success)
    {
        skip("NetUserAdd failed with %lu\n", Error);
        return;
    }

    GroupInfo.lgrpi0_name = Group;
    Error = NetLocalGroupAdd(NULL, 0, (LPBYTE)&GroupInfo, NULL);
    ok(Error == NERR_Success, "NetLocalGroupAdd failed with %lu\n", Error);
    if (Error == NERR_Success)
    {
        Ret = LookupAccountNameW(NULL, Group, GroupSid, &SidLength, Domain, &DomainLength, &Use);
        ok(Ret, "%ls has no SID: %lu\n", Group, GetLastError());
        if (Ret && AllocateAndInitializeSid(&Nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_MONITORING_USERS,
                                            0, 0, 0, 0, 0, 0, &MonitorSid))
        {
            DomainLength = ARRAYSIZE(Domain);
            Ret = LookupAccountSidW(NULL, MonitorSid, Monitor, &NameLength, Domain, &DomainLength, &Use);
            ok(Ret, "Performance Monitor Users has no name: %lu\n", GetLastError());
            if (Ret)
            {
                CheckLogon(User, GroupSid, MonitorSid, 0);
                if (AddMember(Group, User) && AddMember(Monitor, User))
                    CheckLogon(User, GroupSid, MonitorSid, 1);
            }
            FreeSid(MonitorSid);
        }
        Error = NetLocalGroupDel(NULL, Group);
        ok(Error == NERR_Success, "NetLocalGroupDel failed with %lu\n", Error);
    }
    Error = NetUserDel(NULL, User);
    ok(Error == NERR_Success, "NetUserDel failed with %lu\n", Error);
}
