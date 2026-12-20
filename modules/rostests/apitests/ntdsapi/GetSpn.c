/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for DsGetSpn, DsFreeSpnArray and DsClientMakeSpnForTargetServer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <rpc.h>
#include <ntdsapi.h>
#include <strsafe.h>

static WCHAR DnsName[256], NetbiosName[MAX_COMPUTERNAME_LENGTH + 1];
static LPCWSTR Instances[] = { L"a.example.com", L"B" };
static const USHORT Ports[] = { 1, 0 };

#define CheckSpns(...) CheckSpnsLine(__LINE__, __VA_ARGS__)

static VOID CheckSpnsLine(int Line, DS_SPN_NAME_TYPE Type, LPCWSTR Class, LPCWSTR Name, USHORT Port, USHORT Count,
                          LPCWSTR *Names, const USHORT *NamePorts, LPCWSTR First, LPCWSTR Second)
{
    LPWSTR *Spns = (LPWSTR *)0x77;
    DWORD Error, SpnCount = 0x77;

    Error = DsGetSpnW(Type, Class, Name, Port, Count, Names, NamePorts, &SpnCount, &Spns);
    ok_(__FILE__, Line)(Error == ERROR_SUCCESS && SpnCount == (Second ? 2u : 1u), "%lu, count %lu\n", Error, SpnCount);
    if (Error != ERROR_SUCCESS)
        return;
    ok_(__FILE__, Line)(!wcscmp(Spns[0], First), "[%ls], [%ls] expected\n", Spns[0], First);
    if (Second && SpnCount == 2)
        ok_(__FILE__, Line)(!wcscmp(Spns[1], Second), "[%ls], [%ls] expected\n", Spns[1], Second);
    DsFreeSpnArrayW(SpnCount, Spns);
}

#define CheckInvalid(...) CheckInvalidLine(__LINE__, __VA_ARGS__)

static VOID CheckInvalidLine(int Line, DS_SPN_NAME_TYPE Type, LPCWSTR Class, LPCWSTR Name, USHORT Count, LPCWSTR *Names)
{
    LPWSTR *Spns = (LPWSTR *)0x77;
    DWORD Error, SpnCount = 0x77;

    Error = DsGetSpnW(Type, Class, Name, 0, Count, Names, NULL, &SpnCount, &Spns);
    ok_(__FILE__, Line)(Error == ERROR_INVALID_PARAMETER && SpnCount == 0x77 && Spns == (LPWSTR *)0x77, "%lu\n", Error);
}

static VOID TestGetSpn(VOID)
{
    WCHAR Expected[512], Expected2[512];

    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"http/%s", DnsName);
    CheckSpns(DS_SPN_DNS_HOST, L"http", NULL, 0, 0, NULL, NULL, Expected, NULL);
    CheckSpns(DS_SPN_DN_HOST, L"http", NULL, 0, 0, NULL, NULL, Expected, NULL);
    CheckSpns(DS_SPN_DNS_HOST, L"http", NULL, 0, 0, NULL, Ports, Expected, NULL);
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"http/%s:8080", DnsName);
    CheckSpns(DS_SPN_DNS_HOST, L"http", NULL, 8080, 0, NULL, NULL, Expected, NULL);
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"http/%s", NetbiosName);
    CheckSpns(DS_SPN_NB_HOST, L"http", NULL, 0, 0, NULL, NULL, Expected, NULL);
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"http/%s:8080", NetbiosName);
    CheckSpns(DS_SPN_NB_HOST, L"http", NULL, 8080, 0, NULL, NULL, Expected, NULL);
    CheckSpns(DS_SPN_DNS_HOST, L"http", NULL, 0, 2, Instances, NULL, L"http/a.example.com", L"http/B");
    CheckSpns(DS_SPN_DNS_HOST, L"http", NULL, 99, 2, Instances, NULL, L"http/a.example.com", L"http/B");
    CheckSpns(DS_SPN_DNS_HOST, L"http", NULL, 0, 2, Instances, Ports, L"http/a.example.com:1", L"http/B");

    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"ldap/%s/example.com", DnsName);
    CheckSpns(DS_SPN_DOMAIN, L"ldap", L"example.com", 0, 0, NULL, NULL, Expected, NULL);
    CheckSpns(DS_SPN_DOMAIN, L"ldap", L"example.com", 389, 2, Instances, Ports, L"ldap/a.example.com:1/example.com",
              L"ldap/B/example.com");
    StringCchPrintfW(Expected, ARRAYSIZE(Expected), L"ldap/%s/EXAMPLE", NetbiosName);
    CheckSpns(DS_SPN_NB_DOMAIN, L"ldap", L"EXAMPLE", 0, 0, NULL, NULL, Expected, NULL);
    StringCchPrintfW(Expected2, ARRAYSIZE(Expected2), L"svc/%s:7/svc.example.com", DnsName);
    CheckSpns(DS_SPN_SERVICE, L"svc", L"svc.example.com", 7, 0, NULL, NULL, Expected2, NULL);
    CheckSpns(DS_SPN_SERVICE, L"svc", L"svc.example.com", 7, 2, Instances, Ports, L"svc/a.example.com:1/svc.example.com",
              L"svc/B/svc.example.com");

    CheckInvalid(DS_SPN_DNS_HOST, L"http", L"svc", 0, NULL);
    CheckInvalid(DS_SPN_DN_HOST, L"ldap", L"CN=host,DC=example,DC=com", 0, NULL);
    CheckInvalid(DS_SPN_DOMAIN, L"ldap", NULL, 0, NULL);
    CheckInvalid(DS_SPN_SERVICE, L"svc", NULL, 0, NULL);
    CheckInvalid((DS_SPN_NAME_TYPE)6, L"http", NULL, 0, NULL);
    CheckInvalid(DS_SPN_DNS_HOST, NULL, NULL, 0, NULL);
    CheckInvalid(DS_SPN_DNS_HOST, L"", NULL, 0, NULL);
    CheckInvalid(DS_SPN_DNS_HOST, L"a/b", NULL, 0, NULL);
    CheckInvalid(DS_SPN_SERVICE, L"svc", L"a/b", 0, NULL);
    CheckInvalid(DS_SPN_DNS_HOST, L"http", NULL, 2, NULL);
    ok(DsGetSpnW(DS_SPN_DNS_HOST, L"http", NULL, 0, 0, NULL, NULL, NULL, NULL) == ERROR_INVALID_PARAMETER, "no outputs\n");
    DsFreeSpnArrayW(0, NULL);
}

static VOID TestGetSpnA(VOID)
{
    LPCSTR InstancesA[] = { "a.example.com", "B" };
    char Expected[512];
    LPSTR *Spns = NULL;
    DWORD Error, Count = 0x77;

    Error = DsGetSpnA(DS_SPN_SERVICE, "svc", "svc.example.com", 7, 2, InstancesA, Ports, &Count, &Spns);
    ok(Error == ERROR_SUCCESS && Count == 2, "ANSI service: %lu %lu\n", Error, Count);
    if (Error == ERROR_SUCCESS)
    {
        ok(!strcmp(Spns[0], "svc/a.example.com:1/svc.example.com") && !strcmp(Spns[1], "svc/B/svc.example.com"),
           "ANSI service: [%s] [%s]\n", Spns[0], Spns[1]);
        DsFreeSpnArrayA(Count, Spns);
    }
    Spns = NULL;
    Error = DsGetSpnA(DS_SPN_NB_HOST, "http", NULL, 0, 0, NULL, NULL, &Count, &Spns);
    ok(Error == ERROR_SUCCESS && Count == 1, "ANSI host: %lu %lu\n", Error, Count);
    if (Error == ERROR_SUCCESS)
    {
        StringCchPrintfA(Expected, ARRAYSIZE(Expected), "http/%ls", NetbiosName);
        ok(!strcmp(Spns[0], Expected), "ANSI host: [%s]\n", Spns[0]);
        DsFreeSpnArrayA(Count, Spns);
    }
    ok(DsGetSpnA(DS_SPN_DNS_HOST, "http", "svc", 0, 0, NULL, NULL, &Count, &Spns) == ERROR_INVALID_PARAMETER,
       "ANSI host with a service name\n");
    DsFreeSpnArrayA(0, NULL);
}

static VOID TestTargetServer(VOID)
{
    static const struct
    {
        LPCWSTR Class;
        LPCWSTR Name;
        DWORD Error;
        LPCWSTR Spn;
    } Cases[] =
    {
        { L"http", L"host.example.com", ERROR_SUCCESS, L"http/host.example.com" },
        { L"http", L"host.", ERROR_SUCCESS, L"http/host" },
        { L"http", L"a..b", ERROR_SUCCESS, L"http/a..b" },
        { L"http", L".b", ERROR_SUCCESS, L"http/.b" },
        { L"http", L"a:1.com", ERROR_SUCCESS, L"http/a:1.com" },
        { L"http", L"HOST", ERROR_INVALID_DOMAINNAME, NULL },
        { L"http", L"", ERROR_INVALID_DOMAINNAME, NULL },
        { L"http", L"localhost", ERROR_INVALID_DOMAINNAME, NULL },
        { L"http", L"a/b.com", ERROR_INVALID_PARAMETER, NULL },
        { L"", L"host.example.com", ERROR_INVALID_PARAMETER, NULL },
        { L"a/b", L"host.example.com", ERROR_INVALID_PARAMETER, NULL },
    };
    WCHAR Buffer[256];
    char BufferA[256];
    DWORD Index, Length, Error;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Length = ARRAYSIZE(Buffer);
        Error = DsClientMakeSpnForTargetServerW(Cases[Index].Class, Cases[Index].Name, &Length, Buffer);
        ok(Error == Cases[Index].Error, "[%ls]: %lu\n", Cases[Index].Name, Error);
        if (Cases[Index].Spn && Error == ERROR_SUCCESS)
        {
            ok(!wcscmp(Buffer, Cases[Index].Spn) && Length == wcslen(Cases[Index].Spn) + 1, "[%ls]: [%ls] %lu\n",
               Cases[Index].Name, Buffer, Length);
        }
        else
        {
            ok(Length == ARRAYSIZE(Buffer), "[%ls]: length %lu\n", Cases[Index].Name, Length);
        }
    }
    Length = ARRAYSIZE(Buffer);
    ok(DsClientMakeSpnForTargetServerW(L"http", NetbiosName, &Length, Buffer) == ERROR_INVALID_DOMAINNAME,
       "computer name\n");
    Length = 3;
    ok(DsClientMakeSpnForTargetServerW(L"http", L"host.example.com", &Length, Buffer) == ERROR_BUFFER_OVERFLOW &&
       Length == 22, "short buffer: %lu\n", Length);

    Length = ARRAYSIZE(BufferA);
    Error = DsClientMakeSpnForTargetServerA("http", "host.example.com", &Length, BufferA);
    ok(Error == ERROR_SUCCESS && Length == 22 && !strcmp(BufferA, "http/host.example.com"), "ANSI: %lu %lu [%s]\n",
       Error, Length, BufferA);
    Length = 3;
    ok(DsClientMakeSpnForTargetServerA("http", "host.example.com", &Length, BufferA) == ERROR_BUFFER_OVERFLOW &&
       Length == 22, "ANSI short buffer: %lu\n", Length);
    Length = ARRAYSIZE(BufferA);
    ok(DsClientMakeSpnForTargetServerA("http", "HOST", &Length, BufferA) == ERROR_INVALID_DOMAINNAME &&
       Length == ARRAYSIZE(BufferA), "ANSI single label: %lu\n", Length);
    ok(DsClientMakeSpnForTargetServerA("http", "", &Length, BufferA) == ERROR_INVALID_DOMAINNAME, "ANSI empty\n");
    ok(DsClientMakeSpnForTargetServerA(NULL, "h", &Length, BufferA) == ERROR_INVALID_PARAMETER, "ANSI no class\n");
}

START_TEST(GetSpn)
{
    DWORD Length;

    Length = ARRAYSIZE(DnsName);
    GetComputerNameExW(ComputerNameDnsFullyQualified, DnsName, &Length);
    Length = ARRAYSIZE(NetbiosName);
    GetComputerNameExW(ComputerNameNetBIOS, NetbiosName, &Length);
    TestGetSpn();
    TestGetSpnA();
    TestTargetServer();
}
