/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the local groups an untrusted LsaLogonUser caller passes
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <ntsecapi.h>
#include <sddl.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

static WCHAR User[256];
static WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];

static
NTSTATUS
LogonS4U(HANDLE Lsa, ULONG Package, PTOKEN_GROUPS Groups, HANDLE *Token, NTSTATUS *SubStatus)
{
    BYTE Buffer[sizeof(MSV1_0_S4U_LOGON) + 1024];
    PMSV1_0_S4U_LOGON Info = (PMSV1_0_S4U_LOGON)Buffer;
    USHORT ULen = (USHORT)(wcslen(User) * sizeof(WCHAR)), DLen = (USHORT)(wcslen(Computer) * sizeof(WCHAR));
    LSA_STRING Origin;
    TOKEN_SOURCE Source = {{'L','o','c','G','r','p','s',' '}, {0, 0}};
    PVOID Profile = NULL;
    ULONG ProfileLen = 0;
    LUID LogonId;
    QUOTA_LIMITS Quotas;
    NTSTATUS Status;

    ZeroMemory(Buffer, sizeof(Buffer));
    Info->MessageType = MsV1_0S4ULogon;
    Info->UserPrincipalName.Length = Info->UserPrincipalName.MaximumLength = ULen;
    Info->UserPrincipalName.Buffer = (PWSTR)(Info + 1);
    memcpy(Info->UserPrincipalName.Buffer, User, ULen);
    Info->DomainName.Length = Info->DomainName.MaximumLength = DLen;
    Info->DomainName.Buffer = (PWSTR)((PBYTE)(Info + 1) + ULen);
    memcpy(Info->DomainName.Buffer, Computer, DLen);
    Origin.Buffer = "LocGrps";
    Origin.Length = Origin.MaximumLength = 7;
    AllocateLocallyUniqueId(&Source.SourceIdentifier);
    *Token = NULL;
    *SubStatus = 0x0BADF00D;
    Status = LsaLogonUser(Lsa, &Origin, Network, Package, Info, sizeof(*Info) + ULen + DLen, Groups, &Source,
                          &Profile, &ProfileLen, &LogonId, Token, &Quotas, SubStatus);
    if (Profile)
        LsaFreeReturnBuffer(Profile);
    return Status;
}

static
DWORD
FindGroup(HANDLE Token, PCWSTR SidString)
{
    BYTE Buffer[8192];
    PTOKEN_GROUPS Groups = (PTOKEN_GROUPS)Buffer;
    PSID Sid = NULL;
    DWORD Length, Index, Found = 0xFFFFFFFF;

    if (!ConvertStringSidToSidW(SidString, &Sid))
        return Found;
    if (GetTokenInformation(Token, TokenGroups, Groups, sizeof(Buffer), &Length))
    {
        for (Index = 0; Index < Groups->GroupCount; Index++)
        {
            if (EqualSid(Groups->Groups[Index].Sid, Sid))
                Found = Groups->Groups[Index].Attributes;
        }
    }
    LocalFree(Sid);
    return Found;
}

static
VOID
TestGroup(HANDLE Lsa, ULONG Package, PCWSTR SidString)
{
    TOKEN_GROUPS Groups;
    PSID Sid = NULL;
    HANDLE Token;
    NTSTATUS Status, SubStatus;

    if (!ConvertStringSidToSidW(SidString, &Sid))
    {
        ok(FALSE, "ConvertStringSidToSid failed with %lu\n", GetLastError());
        return;
    }
    Groups.GroupCount = 1;
    Groups.Groups[0].Sid = Sid;
    Groups.Groups[0].Attributes = SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED;
    Status = LogonS4U(Lsa, Package, &Groups, &Token, &SubStatus);
    ok(Status == STATUS_ACCESS_DENIED, "%ls: LsaLogonUser returned 0x%08lx\n", SidString, Status);
    ok(Token == NULL, "%ls: LsaLogonUser returned a token\n", SidString);
    if (Token)
    {
        ok(FindGroup(Token, SidString) == 0xFFFFFFFF, "%ls: the token holds the group\n", SidString);
        CloseHandle(Token);
    }
    LocalFree(Sid);
}

static
VOID
TestLogonSid(HANDLE Token)
{
    BYTE Buffer[8192];
    PTOKEN_GROUPS Groups = (PTOKEN_GROUPS)Buffer;
    SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY };
    DWORD Length, Index, Found = 0;
    PSID Sid;

    if (!GetTokenInformation(Token, TokenGroups, Groups, sizeof(Buffer), &Length))
    {
        ok(FALSE, "GetTokenInformation failed with %lu\n", GetLastError());
        return;
    }
    for (Index = 0; Index < Groups->GroupCount; Index++)
    {
        if ((Groups->Groups[Index].Attributes & SE_GROUP_LOGON_ID) != SE_GROUP_LOGON_ID)
            continue;
        Found++;
        Sid = Groups->Groups[Index].Sid;
        ok(Groups->Groups[Index].Attributes ==
           (SE_GROUP_LOGON_ID | SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED),
           "The logon SID has attributes 0x%08lx\n", Groups->Groups[Index].Attributes);
        ok(*GetSidSubAuthorityCount(Sid) == SECURITY_LOGON_IDS_RID_COUNT &&
           !memcmp(GetSidIdentifierAuthority(Sid), &NtAuthority, sizeof(NtAuthority)) &&
           *GetSidSubAuthority(Sid, 0) == SECURITY_LOGON_IDS_RID,
           "The logon SID is not S-1-5-5-X-Y\n");
    }
    ok(Found == 1, "The token holds %lu logon SIDs\n", Found);
}

START_TEST(LogonLocalGroups)
{
    LSA_STRING PackageName;
    HANDLE Lsa;
    ULONG Package;
    DWORD Length;
    NTSTATUS Status;

    Length = ARRAYSIZE(User);
    ok(GetUserNameW(User, &Length), "GetUserNameW failed with %lu\n", GetLastError());
    Length = ARRAYSIZE(Computer);
    ok(GetComputerNameW(Computer, &Length), "GetComputerNameW failed with %lu\n", GetLastError());

    Status = LsaConnectUntrusted(&Lsa);
    ok(Status == STATUS_SUCCESS, "LsaConnectUntrusted returned 0x%08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    PackageName.Buffer = MSV1_0_PACKAGE_NAME;
    PackageName.Length = PackageName.MaximumLength = (USHORT)strlen(MSV1_0_PACKAGE_NAME);
    Status = LsaLookupAuthenticationPackage(Lsa, &PackageName, &Package);
    ok(Status == STATUS_SUCCESS, "LsaLookupAuthenticationPackage returned 0x%08lx\n", Status);

    if (NT_SUCCESS(Status))
    {
        HANDLE Token;
        NTSTATUS SubStatus;

        Status = LogonS4U(Lsa, Package, NULL, &Token, &SubStatus);
        ok(Status == STATUS_SUCCESS, "LsaLogonUser without local groups returned 0x%08lx\n", Status);
        if (Token)
        {
            TestLogonSid(Token);
            CloseHandle(Token);
        }

        TestGroup(Lsa, Package, L"S-1-5-32-544");
        TestGroup(Lsa, Package, L"S-1-16-16384");
        TestGroup(Lsa, Package, L"S-1-1-0");
    }

    LsaDeregisterLogonProcess(Lsa);
}
