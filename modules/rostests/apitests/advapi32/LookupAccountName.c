/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests LookupAccountNameW with well-known account names
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <sddl.h>
#include <ntsecapi.h>

typedef struct
{
    PCWSTR Name;
    PCWSTR Sid;
    PCWSTR Domain;
    SID_NAME_USE Use;
} ACCOUNT_TEST;

static const ACCOUNT_TEST Tests[] =
{
    { L"INTERACTIVE", L"S-1-5-4", L"NT AUTHORITY", SidTypeWellKnownGroup },
    { L"NT AUTHORITY\\INTERACTIVE", L"S-1-5-4", L"NT AUTHORITY", SidTypeWellKnownGroup },
    { L"SYSTEM", L"S-1-5-18", L"NT AUTHORITY", SidTypeWellKnownGroup },
    { L"NETWORK SERVICE", L"S-1-5-20", L"NT AUTHORITY", SidTypeWellKnownGroup },
    { L"Everyone", L"S-1-1-0", L"", SidTypeWellKnownGroup },
    { L"Administrators", L"S-1-5-32-544", L"BUILTIN", SidTypeAlias },
    { L"ALL APPLICATION PACKAGES", L"S-1-15-2-1", L"APPLICATION PACKAGE AUTHORITY", SidTypeWellKnownGroup },
    { L"ALL RESTRICTED APPLICATION PACKAGES", L"S-1-15-2-2", L"APPLICATION PACKAGE AUTHORITY", SidTypeWellKnownGroup },
    { L"Your Internet connection", L"S-1-15-3-1", L"APPLICATION PACKAGE AUTHORITY", SidTypeWellKnownGroup },
};

static const PCWSTR UnmappedNames[] =
{
    L"APPLICATION PACKAGE AUTHORITY\\ALL APPLICATION PACKAGES",
    L"APPLICATION PACKAGE AUTHORITY\\Your Internet connection",
    L"APPLICATION PACKAGE AUTHORITY",
};

static void
TestAccount(const ACCOUNT_TEST *Test)
{
    BYTE SidBuffer[SECURITY_MAX_SID_SIZE];
    WCHAR Domain[256];
    DWORD cbSid, cchDomain;
    SID_NAME_USE Use;
    PWSTR SidString = NULL;
    BOOL Ret;

    cbSid = 0;
    cchDomain = 0;
    SetLastError(0xdeadbeef);
    Ret = LookupAccountNameW(NULL, Test->Name, NULL, &cbSid, NULL, &cchDomain, &Use);
    ok(!Ret, "%s: size query succeeded\n", wine_dbgstr_w(Test->Name));
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "%s: size query error %lu\n", wine_dbgstr_w(Test->Name), GetLastError());
    ok(cbSid > 0 && cbSid <= sizeof(SidBuffer), "%s: SID size %lu\n", wine_dbgstr_w(Test->Name), cbSid);
    ok(cchDomain == wcslen(Test->Domain) + 1, "%s: domain size %lu\n", wine_dbgstr_w(Test->Name), cchDomain);

    cbSid = sizeof(SidBuffer);
    cchDomain = ARRAYSIZE(Domain);
    SetLastError(0xdeadbeef);
    Ret = LookupAccountNameW(NULL, Test->Name, SidBuffer, &cbSid, Domain, &cchDomain, &Use);
    ok(Ret, "%s: lookup failed with error %lu\n", wine_dbgstr_w(Test->Name), GetLastError());
    if (!Ret)
        return;

    ok(ConvertSidToStringSidW((PSID)SidBuffer, &SidString), "ConvertSidToStringSidW failed: %lu\n", GetLastError());
    ok(SidString && !wcscmp(SidString, Test->Sid), "%s: SID is %s\n", wine_dbgstr_w(Test->Name), wine_dbgstr_w(SidString));
    ok(!wcscmp(Domain, Test->Domain), "%s: domain is %s\n", wine_dbgstr_w(Test->Name), wine_dbgstr_w(Domain));
    ok(cchDomain == wcslen(Test->Domain), "%s: returned domain length %lu\n", wine_dbgstr_w(Test->Name), cchDomain);
    ok(Use == Test->Use, "%s: use is %d\n", wine_dbgstr_w(Test->Name), Use);
    if (SidString)
        LocalFree(SidString);
}

static void
TestUnmappedName(PCWSTR Name)
{
    BYTE SidBuffer[SECURITY_MAX_SID_SIZE];
    WCHAR Domain[256];
    DWORD cbSid = sizeof(SidBuffer), cchDomain = ARRAYSIZE(Domain);
    SID_NAME_USE Use;
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = LookupAccountNameW(NULL, Name, SidBuffer, &cbSid, Domain, &cchDomain, &Use);
    ok(!Ret, "%s: lookup succeeded\n", wine_dbgstr_w(Name));
    ok(GetLastError() == ERROR_NONE_MAPPED, "%s: error %lu\n", wine_dbgstr_w(Name), GetLastError());
}

START_TEST(LookupAccountName)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
        TestAccount(&Tests[i]);
    for (i = 0; i < ARRAYSIZE(UnmappedNames); i++)
        TestUnmappedName(UnmappedNames[i]);
}

static void
TestServiceTranslation(PCWSTR Qualified, SID_NAME_USE LegacyUse)
{
    LSA_OBJECT_ATTRIBUTES Attributes = {0};
    PLSA_REFERENCED_DOMAIN_LIST Domains = NULL;
    PLSA_TRANSLATED_SID Translated = NULL;
    LSA_UNICODE_STRING Name;
    LSA_HANDLE Policy;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Qualified);
    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_LOOKUP_NAMES, &Policy);
    ok(Status == STATUS_SUCCESS, "LsaOpenPolicy returned %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = LsaLookupNames(Policy, 1, &Name, &Domains, &Translated);
    ok(Status == STATUS_SUCCESS, "LsaLookupNames(%s) returned %#lx\n", wine_dbgstr_w(Qualified), Status);
    if (NT_SUCCESS(Status) && Translated)
    {
        ULONG ExpectedRid = LegacyUse == SidTypeDomain ? MAXULONG : 0;
        ok(Translated->Use == LegacyUse, "%s: legacy SID use %d\n", wine_dbgstr_w(Qualified), Translated->Use);
        ok(Translated->RelativeId == ExpectedRid, "%s: legacy RID %lu\n", wine_dbgstr_w(Qualified), Translated->RelativeId);
    }
    if (Translated)
        LsaFreeMemory(Translated);
    if (Domains)
        LsaFreeMemory(Domains);
    LsaClose(Policy);
}

START_TEST(ServiceAccountName)
{
    static const ACCOUNT_TEST Tests[] =
    {
        {L"NT SERVICE", L"S-1-5-80", L"NT SERVICE", SidTypeDomain},
        {L"NT SERVICE\\", L"S-1-5-80", L"NT SERVICE", SidTypeWellKnownGroup},
        {L"NT SERVICE\\ALL SERVICES", L"S-1-5-80-0", L"NT SERVICE", SidTypeWellKnownGroup},
    };
    static const PCWSTR Names[] = {L"NT SERVICE", L"ALL SERVICES"};
    PSID Sid;
    DWORD i, NameSize, DomainSize;
    WCHAR Name[64], Domain[64];
    SID_NAME_USE Use;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        TestAccount(&Tests[i]);
        TestServiceTranslation(Tests[i].Name, Tests[i].Use == SidTypeDomain ? SidTypeDomain : SidTypeUnknown);
    }
    TestUnmappedName(L"ALL SERVICES");
    TestUnmappedName(L"NT SERVICE\\NT SERVICE");
    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        const ACCOUNT_TEST *Test = &Tests[i ? 2 : 0];
        Ret = ConvertStringSidToSidW(Test->Sid, &Sid);
        ok(Ret, "ConvertStringSidToSidW failed: %lu\n", GetLastError());
        if (!Ret)
            continue;
        NameSize = ARRAYSIZE(Name);
        DomainSize = ARRAYSIZE(Domain);
        Ret = LookupAccountSidW(NULL, Sid, Name, &NameSize, Domain, &DomainSize, &Use);
        ok(Ret, "LookupAccountSidW failed: %lu\n", GetLastError());
        if (Ret)
        {
            ok(!wcscmp(Name, Names[i]), "name %s\n", wine_dbgstr_w(Name));
            ok(!wcscmp(Domain, Test->Domain), "domain %s\n", wine_dbgstr_w(Domain));
            ok(Use == Test->Use, "use %d\n", Use);
        }
        LocalFree(Sid);
    }
}
