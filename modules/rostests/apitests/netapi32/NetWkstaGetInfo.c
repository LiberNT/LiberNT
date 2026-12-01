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
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include <ntsecapi.h>
#include <lmcons.h>
#include <lmapibuf.h>
#include <winerror.h>
#include <strsafe.h>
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

static void CheckNames(PCSTR Context, PCUNICODE_STRING Expected, BOOL CheckLevel100)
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
        ok(JoinType == NetSetupWorkgroupName || JoinType == NetSetupDomainName, "%s: join type is %d\n", Context, JoinType);
        sprintf(What, "%s: join name", Context);
        CheckName(What, JoinName, Expected);
        NetApiBufferFree(JoinName);
    }
}

/*
 * The level-dependent fields and the error levels (LiberNT SMB client branch):
 * levels 100, 101 and 102, ERROR_INVALID_LEVEL, and the legacy level 1. The
 * checks skip with a logged reason when the workstation service does not answer.
 */
static void CheckLevels(void)
{
    LPWKSTA_INFO_100 Info100;
    LPWKSTA_INFO_101 Info101;
    LPWKSTA_INFO_102 Info102;
    DWORD Error;

    Info100 = NULL;
    SetLastError(0xdeadbeef);
    Error = NetWkstaGetInfo(NULL, 100, (LPBYTE *)&Info100);
    trace("NetWkstaGetInfo(level 100) returned %lu\n", Error);
    if (Error != NERR_Success)
    {
        skip("NetWkstaGetInfo needs the workstation service (lane B): it returned %lu\n", Error);
        return;
    }
    ok(Info100->wki100_computername != NULL && Info100->wki100_computername[0] != 0, "level 100 has no computer name\n");
    ok(Info100->wki100_langroup != NULL, "level 100 has no LAN group\n");
    ok(Info100->wki100_ver_major > 0, "level 100 major version %lu\n", Info100->wki100_ver_major);
    ok(Info100->wki100_platform_id == PLATFORM_ID_NT, "level 100 platform id %lu, expected PLATFORM_ID_NT\n", Info100->wki100_platform_id);
    NetApiBufferFree(Info100);

    /* level 101 adds the LAN root directory */
    Info101 = NULL;
    Error = NetWkstaGetInfo(NULL, 101, (LPBYTE *)&Info101);
    ok(Error == NERR_Success, "NetWkstaGetInfo(level 101) returned %lu, expected NERR_Success\n", Error);
    if (Error == NERR_Success)
    {
        ok(Info101->wki101_computername != NULL && Info101->wki101_computername[0] != 0, "level 101 has no computer name\n");
        ok(Info101->wki101_langroup != NULL, "level 101 has no LAN group\n");
        ok(Info101->wki101_ver_major > 0, "level 101 major version %lu\n", Info101->wki101_ver_major);
        ok(Info101->wki101_platform_id == PLATFORM_ID_NT, "level 101 platform id %lu, expected PLATFORM_ID_NT\n", Info101->wki101_platform_id);
        NetApiBufferFree(Info101);
    }

    /* level 102 adds the count of logged-on users */
    Info102 = NULL;
    Error = NetWkstaGetInfo(NULL, 102, (LPBYTE *)&Info102);
    ok(Error == NERR_Success, "NetWkstaGetInfo(level 102) returned %lu, expected NERR_Success\n", Error);
    if (Error == NERR_Success)
    {
        ok(Info102->wki102_computername != NULL && Info102->wki102_computername[0] != 0, "level 102 has no computer name\n");
        ok(Info102->wki102_langroup != NULL, "level 102 has no LAN group\n");
        NetApiBufferFree(Info102);
    }

    /* a level that does not exist is ERROR_INVALID_LEVEL (124) */
    Info100 = NULL;
    Error = NetWkstaGetInfo(NULL, 999, (LPBYTE *)&Info100);
    ok(Error == ERROR_INVALID_LEVEL, "NetWkstaGetInfo(level 999) returned %lu, expected ERROR_INVALID_LEVEL(124)\n", Error);
    if (Error == NERR_Success)
        NetApiBufferFree(Info100);

    /* level 1 (the legacy structure) is valid on Windows */
    {
        LPVOID Info1 = NULL;
        Error = NetWkstaGetInfo(NULL, 1, (LPBYTE *)&Info1);
        trace("NetWkstaGetInfo(level 1) returned %lu\n", Error);
        ok(Error == NERR_Success || Error == ERROR_INVALID_LEVEL, "NetWkstaGetInfo(level 1) returned %lu, expected NERR_Success or ERROR_INVALID_LEVEL\n", Error);
        if (Error == NERR_Success)
            NetApiBufferFree(Info1);
    }
}

START_TEST(NetWkstaGetInfo)
{
    CheckLevels();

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

    CheckNames("current name", &Domain->Name, TRUE);

    if (Domain->Sid == NULL)
    {
        Counted.Name.Buffer = CountedName;
        Counted.Name.Length = sizeof(CountedName);
        Counted.Name.MaximumLength = sizeof(CountedName);
        Counted.Sid = NULL;
        NtStatus = LsaSetInformationPolicy(Policy, PolicyPrimaryDomainInformation, &Counted);
        ok(NtStatus == STATUS_SUCCESS, "Setting a counted workgroup name failed with %#lx\n", NtStatus);
        if (NT_SUCCESS(NtStatus))
        {
            /* Level 100 may keep reporting the workgroup name the service read when it started */
            CheckNames("counted name", &Counted.Name, FALSE);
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
