/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test NetJoinDomain and NetUnjoinDomain on a computer that is not in a domain
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <lm.h>
#include <lmjoin.h>
#include <shlobj.h>
#include <strsafe.h>

#define ACCOUNT L"NOSUCH\\nobody"
#define UNKNOWN_DOMAIN L"nosuch.invalid"

static
VOID
TestDomainNames(VOID)
{
    static const struct
    {
        PCWSTR Name;
        NET_API_STATUS Error;
    } Tests[] =
    {
        { NULL, RPC_X_NULL_REF_POINTER },
        { L"", ERROR_INVALID_NAME },
        { L"a b", DNS_ERROR_INVALID_NAME_CHAR },
        { L"ad*test", DNS_ERROR_INVALID_NAME_CHAR },
        { L"NOSUCHFLATNAME", ERROR_NO_SUCH_DOMAIN },
        { UNKNOWN_DOMAIN, ERROR_NO_SUCH_DOMAIN },
    };
    NET_API_STATUS Error;
    WCHAR Long[300];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        Error = NetJoinDomain(NULL, Tests[Index].Name, NULL, ACCOUNT, L"password",
                              NETSETUP_JOIN_DOMAIN | NETSETUP_ACCT_CREATE);
        ok(Error == Tests[Index].Error, "%ls: got %lu\n", Tests[Index].Name ? Tests[Index].Name : L"(null)", Error);
    }

    for (Index = 0; Index < ARRAYSIZE(Long) - 1; Index++)
        Long[Index] = L'a';
    Long[Index] = UNICODE_NULL;
    Error = NetJoinDomain(NULL, Long, NULL, ACCOUNT, L"password", NETSETUP_JOIN_DOMAIN);
    ok(Error == ERROR_INVALID_NAME, "long name: got %lu\n", Error);
    Error = NetJoinDomain(NULL, UNKNOWN_DOMAIN, NULL, ACCOUNT, Long, NETSETUP_JOIN_DOMAIN);
    ok(Error == ERROR_PASSWORD_RESTRICTION, "long password: got %lu\n", Error);
}

static
VOID
TestOptions(VOID)
{
    NET_API_STATUS Error, Expected;
    ULONG Bit;

    for (Bit = 1; Bit < 32; Bit++)
    {
        Expected = (1u << Bit) & 0x880 ? ERROR_INVALID_PARAMETER : ERROR_NO_SUCH_DOMAIN;
        Error = NetJoinDomain(NULL, UNKNOWN_DOMAIN, NULL, ACCOUNT, L"password", NETSETUP_JOIN_DOMAIN | (1u << Bit));
        ok(Error == Expected, "option %lx: got %lu\n", 1ul << Bit, Error);
        Error = NetUnjoinDomain(NULL, NULL, NULL, 1u << Bit);
        ok(Error == NERR_SetupNotJoined, "leaving with option %lx: got %lu\n", 1ul << Bit, Error);
    }
    Error = NetUnjoinDomain(NULL, NULL, NULL, 0);
    ok(Error == NERR_SetupNotJoined, "leaving: got %lu\n", Error);
}

static
VOID
CheckWorkgroup(
    _In_ PCWSTR Expected)
{
    NETSETUP_JOIN_STATUS Type = NetSetupUnknownStatus;
    PWSTR Name = NULL;
    NET_API_STATUS Error;

    Error = NetGetJoinInformation(NULL, &Name, &Type);
    ok(Error == NERR_Success, "got %lu\n", Error);
    ok(Type == NetSetupWorkgroupName, "type %d\n", Type);
    ok(Name && !wcscmp(Name, Expected), "name %ls, expected %ls\n", Name ? Name : L"(null)", Expected);
    if (Name)
        NetApiBufferFree(Name);
}

static
VOID
TestWorkgroup(
    _In_ PCWSTR Current)
{
    static const PCWSTR Valid[] = { L"NEWGROUP", L"newgroup", L"A B", L"a.b", L"ABCDEFGHIJKLMNO" };
    static const PCWSTR Invalid[] = { L"", L"a*b", L"ABCDEFGHIJKLMNOP" };
    WCHAR ComputerName[MAX_COMPUTERNAME_LENGTH + 1];
    ULONG Length = ARRAYSIZE(ComputerName), Index;
    NET_API_STATUS Error;

    for (Index = 0; Index < ARRAYSIZE(Invalid); Index++)
    {
        Error = NetJoinDomain(NULL, Invalid[Index], NULL, NULL, NULL, 0);
        ok(Error == NERR_InvalidWorkgroupName, "%ls: got %lu\n", Invalid[Index], Error);
    }
    Error = NetJoinDomain(NULL, L"a*b", NULL, NULL, NULL, 0x80000000);
    ok(Error == NERR_InvalidWorkgroupName, "with an option: got %lu\n", Error);
    ok(GetComputerNameW(ComputerName, &Length), "got %lu\n", GetLastError());
    Error = NetJoinDomain(NULL, ComputerName, NULL, NULL, NULL, 0);
    ok(Error == NERR_InvalidWorkgroupName, "name of the computer: got %lu\n", Error);
    CheckWorkgroup(Current);

    for (Index = 0; Index < ARRAYSIZE(Valid); Index++)
    {
        Error = NetJoinDomain(NULL, Valid[Index], NULL, NULL, NULL, 0);
        ok(Error == NERR_Success, "%ls: got %lu\n", Valid[Index], Error);
        CheckWorkgroup(Valid[Index]);
    }

    Error = NetJoinDomain(NULL, Current, NULL, NULL, NULL, 0);
    ok(Error == NERR_Success, "%ls: got %lu\n", Current, Error);
    CheckWorkgroup(Current);
}

static
VOID
TestAccess(
    _In_ PCWSTR Current)
{
    UCHAR Administrators[SECURITY_MAX_SID_SIZE];
    ULONG Size = sizeof(Administrators);
    SID_AND_ATTRIBUTES Disabled = { Administrators, 0 };
    HANDLE Token = NULL, Restricted = NULL, Thread = NULL;
    NET_API_STATUS Error;

    ok(CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Administrators, &Size), "got %lu\n", GetLastError());
    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_QUERY, &Token),
       "got %lu\n", GetLastError());
    ok(CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 1, &Disabled, 0, NULL, 0, NULL, &Restricted),
       "got %lu\n", GetLastError());
    ok(DuplicateTokenEx(Restricted, TOKEN_IMPERSONATE | TOKEN_QUERY, NULL, SecurityImpersonation,
                        TokenImpersonation, &Thread), "got %lu\n", GetLastError());
    if (Thread && SetThreadToken(NULL, Thread))
    {
        Error = NetJoinDomain(NULL, L"NEWGROUP", NULL, NULL, NULL, 0);
        RevertToSelf();
        ok(Error == ERROR_ACCESS_DENIED, "without administrator rights: got %lu\n", Error);
        CheckWorkgroup(Current);
    }
    else
    {
        ok(FALSE, "no impersonation: %lu\n", GetLastError());
    }
    CloseHandle(Thread);
    CloseHandle(Restricted);
    CloseHandle(Token);
}

START_TEST(NetJoinDomainArguments)
{
    NETSETUP_JOIN_STATUS Type;
    NET_API_STATUS Error;
    PWSTR Name = NULL;

    Error = NetGetJoinInformation(NULL, &Name, &Type);
    ok(Error == NERR_Success, "got %lu\n", Error);
    if (Error != NERR_Success)
        return;
    if (Type != NetSetupWorkgroupName || !Name)
    {
        skip("The computer is not in a workgroup\n");
    }
    else if (!IsUserAnAdmin())
    {
        skip("Joining needs an administrator\n");
    }
    else
    {
        TestDomainNames();
        TestOptions();
        TestAccess(Name);
        TestWorkgroup(Name);
    }
    if (Name)
        NetApiBufferFree(Name);
}
