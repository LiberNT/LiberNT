/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the domain names NetWkstaGetInfo and NetGetJoinInformation return
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include <ntsecapi.h>
#include <lmcons.h>
#include <lmapibuf.h>
#include <lmerr.h>
#include <lmwksta.h>
#include <lmjoin.h>

static void CheckName(PCSTR What, LPCWSTR Name, PCUNICODE_STRING Expected)
{
    int Length = Expected->Length / sizeof(WCHAR);

    ok(Name != NULL, "%s is NULL\n", What);
    if (!Name)
        return;
    ok(lstrlenW(Name) == Length, "%s '%ls' has %d characters, expected %d\n", What, Name, lstrlenW(Name), Length);
    ok(!wcsncmp(Name, Expected->Buffer, Length), "%s is '%ls', expected '%.*ls'\n", What, Name, Length, Expected->Buffer);
}

static void CheckNames(PCSTR Context, PCUNICODE_STRING Expected, NETSETUP_JOIN_STATUS ExpectedType, BOOL CheckLevel100)
{
    PWKSTA_INFO_100 Info100 = NULL;
    PWKSTA_INFO_101 Info101 = NULL;
    LPWSTR JoinName = NULL;
    NETSETUP_JOIN_STATUS JoinType;
    NET_API_STATUS Status;
    char What[64];

    if (CheckLevel100)
    {
        Status = NetWkstaGetInfo(NULL, 100, (LPBYTE *)&Info100);
        ok(Status == NERR_Success, "%s: NetWkstaGetInfo(100) failed with %lu\n", Context, Status);
        if (Status == NERR_Success)
        {
            sprintf(What, "%s: wki100_langroup", Context);
            CheckName(What, Info100->wki100_langroup, Expected);
            NetApiBufferFree(Info100);
        }
    }

    Status = NetWkstaGetInfo(NULL, 101, (LPBYTE *)&Info101);
    ok(Status == NERR_Success, "%s: NetWkstaGetInfo(101) failed with %lu\n", Context, Status);
    if (Status == NERR_Success)
    {
        sprintf(What, "%s: wki101_langroup", Context);
        CheckName(What, Info101->wki101_langroup, Expected);
        NetApiBufferFree(Info101);
    }

    Status = NetGetJoinInformation(NULL, &JoinName, &JoinType);
    ok(Status == NERR_Success, "%s: NetGetJoinInformation failed with %lu\n", Context, Status);
    if (Status == NERR_Success)
    {
        ok(JoinType == ExpectedType, "%s: join type is %d, expected %d\n", Context, JoinType, ExpectedType);
        sprintf(What, "%s: join name", Context);
        CheckName(What, JoinName, Expected);
        NetApiBufferFree(JoinName);
    }
}

/* Returns FALSE when the thread may still be impersonating */
static BOOL CheckNamesAsStandardUser(PCUNICODE_STRING Expected, NETSETUP_JOIN_STATUS ExpectedType)
{
    BYTE AdminsSid[SECURITY_MAX_SID_SIZE];
    DWORD SidSize = sizeof(AdminsSid);
    SID_AND_ATTRIBUTES Disable;
    HANDLE Process, Restricted;
    BOOL Ret;

    Ret = CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, AdminsSid, &SidSize);
    ok(Ret, "CreateWellKnownSid failed with %lu\n", GetLastError());
    if (!Ret)
        return TRUE;

    Ret = OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_IMPERSONATE, &Process);
    ok(Ret, "OpenProcessToken failed with %lu\n", GetLastError());
    if (!Ret)
        return TRUE;

    Disable.Sid = AdminsSid;
    Disable.Attributes = 0;
    Ret = CreateRestrictedToken(Process, DISABLE_MAX_PRIVILEGE, 1, &Disable, 0, NULL, 0, NULL, &Restricted);
    ok(Ret, "CreateRestrictedToken failed with %lu\n", GetLastError());
    CloseHandle(Process);
    if (!Ret)
        return TRUE;

    Ret = ImpersonateLoggedOnUser(Restricted);
    ok(Ret, "ImpersonateLoggedOnUser failed with %lu\n", GetLastError());
    CloseHandle(Restricted);
    if (!Ret)
        return TRUE;

    CheckNames("standard user", Expected, ExpectedType, TRUE);
    Ret = RevertToSelf();
    ok(Ret, "RevertToSelf failed with %lu\n", GetLastError());
    return Ret;
}

static BOOL IsLiveCD(void)
{
    WCHAR Options[512];
    DWORD Size = sizeof(Options);

    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control", L"SystemStartOptions",
                        RRF_RT_REG_SZ, NULL, Options, &Size) == ERROR_SUCCESS && wcsstr(Options, L"MININT") != NULL;
}

START_TEST(NetWkstaGetInfo)
{
    UNICODE_STRING Workgroup = RTL_CONSTANT_STRING(L"WORKGROUP");
    NETSETUP_JOIN_STATUS JoinType;
    static WCHAR CountedName[] = { L'L', L'N', L'T', L'G', L'R', L'O', L'U', L'P' };
    LSA_OBJECT_ATTRIBUTES Attributes;
    LSA_HANDLE Policy;
    PPOLICY_PRIMARY_DOMAIN_INFO Domain = NULL;
    POLICY_PRIMARY_DOMAIN_INFO Counted;
    NTSTATUS NtStatus;

    ZeroMemory(&Attributes, sizeof(Attributes));
    NtStatus = LsaOpenPolicy(NULL, &Attributes, POLICY_VIEW_LOCAL_INFORMATION | POLICY_TRUST_ADMIN, &Policy);
    ok(NtStatus == STATUS_SUCCESS, "LsaOpenPolicy failed with %#lx\n", NtStatus);
    if (!NT_SUCCESS(NtStatus))
        return;
    NtStatus = LsaQueryInformationPolicy(Policy, PolicyPrimaryDomainInformation, (PVOID *)&Domain);
    ok(NtStatus == STATUS_SUCCESS, "LsaQueryInformationPolicy failed with %#lx\n", NtStatus);
    if (!NT_SUCCESS(NtStatus))
    {
        LsaClose(Policy);
        return;
    }
    ok(Domain->Name.Length != 0, "The primary domain name is empty\n");

    if (IsLiveCD())
    {
        ok(RtlEqualUnicodeString(&Domain->Name, &Workgroup, FALSE), "The live CD workgroup name is '%wZ'\n", &Domain->Name);
        ok(Domain->Sid == NULL, "The live CD has a primary domain SID\n");
    }

    JoinType = Domain->Sid ? NetSetupDomainName : NetSetupWorkgroupName;
    CheckNames("current name", &Domain->Name, JoinType, TRUE);
    if (!CheckNamesAsStandardUser(&Domain->Name, JoinType))
    {
        LsaFreeMemory(Domain);
        LsaClose(Policy);
        return;
    }

    if (Domain->Sid == NULL)
    {
        Counted.Name.Buffer = CountedName;
        Counted.Name.Length = sizeof(CountedName);
        Counted.Name.MaximumLength = sizeof(CountedName);
        Counted.Sid = NULL;
        NtStatus = LsaSetInformationPolicy(Policy, PolicyPrimaryDomainInformation, &Counted);
        if (NtStatus == STATUS_ACCESS_DENIED)
            skip("Changing the workgroup name needs an administrator\n");
        else
            ok(NtStatus == STATUS_SUCCESS, "Setting a counted workgroup name failed with %#lx\n", NtStatus);
        if (NT_SUCCESS(NtStatus))
        {
            /* Level 100 may keep reporting the workgroup name the service read when it started */
            CheckNames("counted name", &Counted.Name, JoinType, FALSE);
            NtStatus = LsaSetInformationPolicy(Policy, PolicyPrimaryDomainInformation, Domain);
            ok(NtStatus == STATUS_SUCCESS, "Restoring the workgroup name failed with %#lx\n", NtStatus);
        }
    }
    else
    {
        skip("The machine is joined to a domain\n");
    }

    LsaFreeMemory(Domain);
    LsaClose(Policy);
}
