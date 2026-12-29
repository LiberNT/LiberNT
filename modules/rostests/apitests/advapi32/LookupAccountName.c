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

static void
TestService(PCWSTR ServiceName, PCWSTR KeyName, SID_NAME_USE ExpectedUse)
{
    BYTE SidBuffer[SECURITY_MAX_SID_SIZE];
    WCHAR Qualified[128], Name[64], Domain[64];
    DWORD cbSid = sizeof(SidBuffer), cchName = ARRAYSIZE(Name), cchDomain = ARRAYSIZE(Domain);
    UNICODE_STRING ServiceNameU;
    SID_NAME_USE Use;
    PWSTR SidString;
    NTSTATUS Status;
    BOOL Ret;

    RtlInitUnicodeString(&ServiceNameU, ServiceName);
    Status = RtlCreateServiceSid(&ServiceNameU, SidBuffer, &cbSid);
    ok(Status == STATUS_SUCCESS, "%s: RtlCreateServiceSid returned %#lx\n", wine_dbgstr_w(ServiceName), Status);
    if (!NT_SUCCESS(Status))
        return;
    Ret = ConvertSidToStringSidW(SidBuffer, &SidString);
    ok(Ret, "ConvertSidToStringSidW failed: %lu\n", GetLastError());
    if (!Ret)
        return;

    StringCchPrintfW(Qualified, ARRAYSIZE(Qualified), L"NT SERVICE\\%s", ServiceName);
    if (ExpectedUse == SidTypeUnknown)
    {
        TestUnmappedName(Qualified);
    }
    else
    {
        ACCOUNT_TEST Test = {Qualified, SidString, L"NT SERVICE", ExpectedUse};

        TestAccount(&Test);
        TestServiceTranslation(Qualified, SidTypeUnknown);
    }

    SetLastError(0xdeadbeef);
    Ret = LookupAccountSidW(NULL, SidBuffer, Name, &cchName, Domain, &cchDomain, &Use);
    if (ExpectedUse == SidTypeUnknown)
    {
        ok(!Ret, "%s: SID lookup succeeded\n", wine_dbgstr_w(ServiceName));
        ok(GetLastError() == ERROR_NONE_MAPPED, "%s: SID lookup error %lu\n", wine_dbgstr_w(ServiceName), GetLastError());
    }
    else
    {
        ok(Ret, "%s: SID lookup failed with error %lu\n", wine_dbgstr_w(ServiceName), GetLastError());
        if (Ret)
        {
            ok(!wcscmp(Name, KeyName), "%s: name %s\n", wine_dbgstr_w(ServiceName), wine_dbgstr_w(Name));
            ok(!wcscmp(Domain, L"NT SERVICE"), "%s: domain %s\n", wine_dbgstr_w(ServiceName), wine_dbgstr_w(Domain));
            ok(Use == ExpectedUse, "%s: use %d\n", wine_dbgstr_w(ServiceName), Use);
        }
    }
    LocalFree(SidString);
}

static void
TestSeveralServices(void)
{
    static const PCWSTR Names[] =
        {L"NT SERVICE\\EventLog", L"NT SERVICE\\LntNoSuchService", L"SYSTEM", L"NT SERVICE\\RpcSs"};
    LSA_OBJECT_ATTRIBUTES Attributes = {0};
    LSA_UNICODE_STRING NamesU[ARRAYSIZE(Names)];
    PLSA_REFERENCED_DOMAIN_LIST Domains = NULL;
    PLSA_TRANSLATED_SID2 Sids = NULL;
    LSA_HANDLE Policy;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
        RtlInitUnicodeString(&NamesU[i], Names[i]);
    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_LOOKUP_NAMES, &Policy);
    ok(Status == STATUS_SUCCESS, "LsaOpenPolicy returned %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = LsaLookupNames2(Policy, 0, ARRAYSIZE(Names), NamesU, &Domains, &Sids);
    ok(Status == STATUS_SOME_NOT_MAPPED, "LsaLookupNames2 returned %#lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok(Sids[0].Use == SidTypeWellKnownGroup, "EventLog use %d\n", Sids[0].Use);
        ok(Sids[1].Use == SidTypeUnknown, "missing service use %d\n", Sids[1].Use);
        ok(Sids[1].Sid == NULL, "missing service has a SID\n");
        ok(Sids[2].Use == SidTypeWellKnownGroup, "SYSTEM use %d\n", Sids[2].Use);
        ok(Sids[3].Use == SidTypeWellKnownGroup, "RpcSs use %d\n", Sids[3].Use);
        ok(Sids[0].DomainIndex == Sids[3].DomainIndex, "domains %ld and %ld\n", Sids[0].DomainIndex, Sids[3].DomainIndex);
        ok(Domains->Entries == 2, "%lu domains\n", Domains->Entries);
    }
    if (Sids)
        LsaFreeMemory(Sids);
    if (Domains)
        LsaFreeMemory(Domains);
    LsaClose(Policy);
}

static void
TestSeveralServiceSids(void)
{
    static const PCWSTR Services[] = {L"EventLog", L"LntNoSuchService", L"RpcSs", L"EventLog"};
    ULONG SidBuffers[ARRAYSIZE(Services)][SECURITY_MAX_SID_SIZE / sizeof(ULONG)];
    PSID Sids[ARRAYSIZE(Services)];
    LSA_OBJECT_ATTRIBUTES Attributes = {0};
    PLSA_REFERENCED_DOMAIN_LIST Domains = NULL;
    PLSA_TRANSLATED_NAME Names = NULL;
    UNICODE_STRING Service;
    LSA_HANDLE Policy;
    NTSTATUS Status;
    ULONG i, Length;

    for (i = 0; i < ARRAYSIZE(Services); i++)
    {
        RtlInitUnicodeString(&Service, Services[i]);
        Length = sizeof(SidBuffers[i]);
        Sids[i] = SidBuffers[i];
        Status = RtlCreateServiceSid(&Service, Sids[i], &Length);
        ok(Status == STATUS_SUCCESS, "RtlCreateServiceSid returned %#lx\n", Status);
        if (!NT_SUCCESS(Status))
            return;
    }
    Status = LsaOpenPolicy(NULL, &Attributes, POLICY_LOOKUP_NAMES, &Policy);
    ok(Status == STATUS_SUCCESS, "LsaOpenPolicy returned %#lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = LsaLookupSids(Policy, ARRAYSIZE(Sids), Sids, &Domains, &Names);
    ok(NT_SUCCESS(Status), "LsaLookupSids returned %#lx\n", Status);
    for (i = 0; NT_SUCCESS(Status) && i < ARRAYSIZE(Services); i++)
    {
        SID_NAME_USE Use = i == 1 ? SidTypeUnknown : SidTypeWellKnownGroup;

        ok(Names[i].Use == Use, "%lu: use %d\n", i, Names[i].Use);
        if (Use == SidTypeUnknown)
            continue;
        RtlInitUnicodeString(&Service, Services[i]);
        ok(RtlEqualUnicodeString(&Service, (PUNICODE_STRING)&Names[i].Name, TRUE), "%lu: wrong name\n", i);
        ok(Names[i].DomainIndex == Names[0].DomainIndex, "%lu: domain %ld\n", i, Names[i].DomainIndex);
    }
    if (Names)
        LsaFreeMemory(Names);
    if (Domains)
        LsaFreeMemory(Domains);
    LsaClose(Policy);
}

START_TEST(ServiceAccountLookup)
{
    static const struct
    {
        PCWSTR Name;
        PCWSTR UpperName;
        DWORD Type;
        SID_NAME_USE Use;
    } Created[] =
    {
        {L"LntLookupOwn", L"LNTLOOKUPOWN", SERVICE_WIN32_OWN_PROCESS, SidTypeWellKnownGroup},
        {L"LntLookupShare", L"LNTLOOKUPSHARE", SERVICE_WIN32_SHARE_PROCESS, SidTypeWellKnownGroup},
        {L"LntLookupDriver", L"LNTLOOKUPDRIVER", SERVICE_KERNEL_DRIVER, SidTypeUnknown},
    };
    SC_HANDLE Manager, Service;
    ULONG i;

    TestService(L"EventLog", L"EventLog", SidTypeWellKnownGroup);
    TestService(L"eventlog", L"EventLog", SidTypeWellKnownGroup);
    TestService(L"Tcpip", NULL, SidTypeUnknown);
    TestService(L"LntNoSuchService", NULL, SidTypeUnknown);
    TestUnmappedName(L"EventLog");
    TestUnmappedName(L"NT AUTHORITY\\EventLog");
    TestUnmappedName(L"NT SERVICE\\EventLog ");
    TestUnmappedName(L"NT SERVICE\\EventLog\\Application");
    TestSeveralServices();
    TestSeveralServiceSids();

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!Manager)
    {
        skip("The service manager refused access: %lu\n", GetLastError());
        return;
    }

    for (i = 0; i < ARRAYSIZE(Created); i++)
    {
        TestService(Created[i].Name, NULL, SidTypeUnknown);
        Service = CreateServiceW(Manager, Created[i].Name, NULL, DELETE, Created[i].Type, SERVICE_DEMAND_START,
                                 SERVICE_ERROR_IGNORE, L"C:\\LntNoSuchFile.exe", NULL, NULL, NULL, NULL, NULL);
        ok(Service != NULL, "CreateServiceW(%s) failed: %lu\n", wine_dbgstr_w(Created[i].Name), GetLastError());
        if (!Service)
            continue;
        TestService(Created[i].Name, Created[i].Name, Created[i].Use);
        TestService(Created[i].UpperName, Created[i].Name, Created[i].Use);

        ok(DeleteService(Service), "DeleteService failed: %lu\n", GetLastError());
        TestService(Created[i].Name, NULL, SidTypeUnknown);
        CloseServiceHandle(Service);
        TestService(Created[i].Name, NULL, SidTypeUnknown);
    }
    CloseServiceHandle(Manager);
}
