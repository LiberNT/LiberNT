/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results, sizes and errors of the computer name functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define EXPECT(Call, Result, Error) \
    do { DWORD Got, Last; SetLastError(0xdeadbeef); Got = (DWORD)(Call); Last = GetLastError(); \
         ok(Got == (DWORD)(Result), "%s: result %lu, expected %lu\n", #Call, Got, (DWORD)(Result)); \
         ok(Last == (DWORD)(Error), "%s: error %lu, expected %lu\n", #Call, Last, (DWORD)(Error)); } while (0)

#define KEPT 0xdeadbeef

typedef DWORD (WINAPI *PFN_CHANGE_NAME)(LPCWSTR, ULONG);
typedef DWORD (WINAPI *PFN_ENUMERATE)(INT, ULONG, LPWSTR, LPDWORD);
typedef DWORD (WINAPI *PFN_ENUMERATE_A)(INT, ULONG, LPSTR, LPDWORD);

static const WCHAR TcpipKey[] = L"System\\CurrentControlSet\\Services\\Tcpip\\Parameters";
static const WCHAR PendingKey[] = L"System\\CurrentControlSet\\Control\\ComputerName\\ComputerName";
static const WCHAR DnscacheKey[] = L"System\\CurrentControlSet\\Services\\Dnscache\\Parameters";

static struct
{
    PCWSTR Key, Value;
    LONG Error;
    DWORD Type, Size;
    BYTE Data[1024];
} Saved[] =
{
    { TcpipKey, L"Hostname" }, { TcpipKey, L"Domain" }, { TcpipKey, L"NV Hostname" }, { TcpipKey, L"NV Domain" },
    { PendingKey, L"ComputerName" }, { DnscacheKey, L"AlternateComputerNames" },
};

static void
SetValue(PCWSTR KeyName, PCWSTR Value, PCWSTR Data)
{
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
        return;
    if (Data)
        RegSetValueExW(Key, Value, 0, REG_SZ, (const BYTE *)Data, (lstrlenW(Data) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, Value);
    RegCloseKey(Key);
}

static void
CheckValue(int Line, PCWSTR KeyName, PCWSTR Value, PCWSTR Expected)
{
    WCHAR Data[256] = L"";
    DWORD Size = sizeof(Data) - sizeof(WCHAR);
    LONG Error;
    HKEY Key;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_QUERY_VALUE, &Key);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegQueryValueExW(Key, Value, NULL, NULL, (BYTE *)Data, &Size);
        RegCloseKey(Key);
    }
    ok_(__FILE__, Line)(Error == ERROR_SUCCESS && !lstrcmpW(Data, Expected), "%S: error %ld, '%S', expected '%S'\n",
                        Value, Error, Data, Expected);
}

static BOOL
SaveValues(void)
{
    ULONG i;
    HKEY Key;

    for (i = 0; i < ARRAYSIZE(Saved); i++)
    {
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Saved[i].Key, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
            return FALSE;
        Saved[i].Size = sizeof(Saved[i].Data);
        Saved[i].Error = RegQueryValueExW(Key, Saved[i].Value, NULL, &Saved[i].Type, Saved[i].Data, &Saved[i].Size);
        RegCloseKey(Key);
    }
    return TRUE;
}

static void
RestoreValues(void)
{
    ULONG i;
    HKEY Key;

    for (i = 0; i < ARRAYSIZE(Saved); i++)
    {
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Saved[i].Key, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
            continue;
        if (Saved[i].Error == ERROR_SUCCESS)
            RegSetValueExW(Key, Saved[i].Value, 0, Saved[i].Type, Saved[i].Data, Saved[i].Size);
        else
            RegDeleteValueW(Key, Saved[i].Value);
        RegCloseKey(Key);
    }
}

static void
CheckName(int Line, COMPUTER_NAME_FORMAT Format, PCWSTR Expected, DWORD Error)
{
    WCHAR Name[256];
    DWORD Size = ARRAYSIZE(Name), Last;
    BOOL Ret;

    Name[0] = UNICODE_NULL;
    SetLastError(0xdeadbeef);
    Ret = GetComputerNameExW(Format, Name, &Size);
    Last = GetLastError();
    ok_(__FILE__, Line)(Ret == (Expected != NULL), "[%d] returned %d\n", Format, Ret);
    ok_(__FILE__, Line)(Last == Error, "[%d] error %lu, expected %lu\n", Format, Last, Error);
    if (Expected)
    {
        ok_(__FILE__, Line)(!lstrcmpW(Name, Expected), "[%d] '%S', expected '%S'\n", Format, Name, Expected);
        ok_(__FILE__, Line)(Size == (DWORD)lstrlenW(Expected), "[%d] size %lu\n", Format, Size);
    }
}

static void
TestActiveNames(void)
{
    WCHAR Name[64];
    DWORD Size;
    ULONG i;

    for (i = 0; i < ComputerNameMax; i++)
    {
        winetest_push_context("%lu", i);
        memset(Name, 0x55, sizeof(Name));
        Size = 1;
        SetValue(TcpipKey, L"Domain", L"long.domain");
        EXPECT(GetComputerNameExW(i, Name, &Size), FALSE, ERROR_MORE_DATA);
        ok(Size > 1 && Name[0] == 0, "size %lu, first %x\n", Size, Name[0]);
        winetest_pop_context();
    }
    memset(Name, 0x55, sizeof(Name));
    Size = 1;
    EXPECT(GetComputerNameW(Name, &Size), FALSE, ERROR_BUFFER_OVERFLOW);
    ok(Size > 1 && Name[0] == 0x5555, "size %lu, first %x\n", Size, Name[0]);

    /* What waits for the next start in the NV values is not what the physical names report */
    SetValue(TcpipKey, L"Hostname", L"acthost");
    SetValue(TcpipKey, L"NV Hostname", L"nexthost");
    SetValue(TcpipKey, L"Domain", L"act.dom");
    SetValue(TcpipKey, L"NV Domain", L"next.dom");
    CheckName(__LINE__, ComputerNameDnsHostname, L"acthost", ERROR_ENVVAR_NOT_FOUND);
    CheckName(__LINE__, ComputerNameDnsDomain, L"act.dom", ERROR_ENVVAR_NOT_FOUND);
    CheckName(__LINE__, ComputerNameDnsFullyQualified, L"acthost.act.dom", ERROR_ENVVAR_NOT_FOUND);
    CheckName(__LINE__, ComputerNamePhysicalDnsHostname, L"acthost", KEPT);
    CheckName(__LINE__, ComputerNamePhysicalDnsDomain, L"act.dom", KEPT);
    CheckName(__LINE__, ComputerNamePhysicalDnsFullyQualified, L"acthost.act.dom", KEPT);
    CheckName(__LINE__, ComputerNameMax, NULL, ERROR_INVALID_PARAMETER);

    /* An empty domain leaves no dot in the name, but one more character in the size */
    SetValue(TcpipKey, L"Domain", L"");
    CheckName(__LINE__, ComputerNameDnsDomain, L"", ERROR_ENVVAR_NOT_FOUND);
    CheckName(__LINE__, ComputerNameDnsFullyQualified, L"acthost", ERROR_ENVVAR_NOT_FOUND);
    CheckName(__LINE__, ComputerNamePhysicalDnsFullyQualified, L"acthost", KEPT);
    Size = 0;
    EXPECT(GetComputerNameExW(ComputerNamePhysicalDnsFullyQualified, NULL, &Size), FALSE, ERROR_MORE_DATA);
    ok(Size == 9, "size %lu\n", Size);
    Size = 9;
    EXPECT(GetComputerNameExW(ComputerNamePhysicalDnsFullyQualified, Name, &Size), TRUE, KEPT);
    ok(Size == 7, "size %lu\n", Size);

    SetValue(TcpipKey, L"Domain", NULL);
    CheckName(__LINE__, ComputerNameDnsDomain, NULL, ERROR_FILE_NOT_FOUND);
    CheckName(__LINE__, ComputerNamePhysicalDnsDomain, NULL, ERROR_FILE_NOT_FOUND);
    memset(Name, 0x55, sizeof(Name));
    Size = ARRAYSIZE(Name);
    EXPECT(GetComputerNameExW(ComputerNamePhysicalDnsFullyQualified, Name, &Size), FALSE, ERROR_FILE_NOT_FOUND);
    ok(Size == 0 && !memcmp(Name, L"acthost.", sizeof(L"acthost.")), "size %lu, first %x\n", Size, Name[0]);

    SetValue(TcpipKey, L"Hostname", NULL);
    CheckName(__LINE__, ComputerNamePhysicalDnsHostname, NULL, ERROR_FILE_NOT_FOUND);
    CheckName(__LINE__, ComputerNamePhysicalDnsFullyQualified, NULL, ERROR_FILE_NOT_FOUND);
    RestoreValues();
}

static void
TestClusterNames(void)
{
    WCHAR Name[64];
    DWORD Size;

    SetValue(TcpipKey, L"Domain", L"");
    SetEnvironmentVariableW(L"_CLUSTER_NETWORK_NAME_", L"CLUSTER");
    SetEnvironmentVariableW(L"_CLUSTER_NETWORK_HOSTNAME_", L"cluster-host");
    SetEnvironmentVariableW(L"_CLUSTER_NETWORK_DOMAIN_", L"cluster.dom");
    CheckName(__LINE__, ComputerNameNetBIOS, L"CLUSTER", KEPT);
    CheckName(__LINE__, ComputerNameDnsHostname, L"cluster-host", KEPT);
    CheckName(__LINE__, ComputerNameDnsDomain, L"cluster.dom", KEPT);
    CheckName(__LINE__, ComputerNameDnsFullyQualified, L"cluster-host.cluster.dom", ERROR_ENVVAR_NOT_FOUND);
    SetEnvironmentVariableW(L"_CLUSTER_NETWORK_FQDN_", L"full.cluster");
    CheckName(__LINE__, ComputerNameDnsFullyQualified, L"full.cluster", KEPT);
    CheckName(__LINE__, ComputerNamePhysicalDnsDomain, L"", KEPT);

    Size = 3;
    memset(Name, 0x55, sizeof(Name));
    EXPECT(GetComputerNameW(Name, &Size), FALSE, ERROR_BUFFER_OVERFLOW);
    ok(Size == 8 && Name[0] == 0 && Name[1] == 0x5555, "size %lu, first %x %x\n", Size, Name[0], Name[1]);
    Size = 3;
    memset(Name, 0x55, sizeof(Name));
    EXPECT(GetComputerNameExW(ComputerNameNetBIOS, Name, &Size), FALSE, ERROR_MORE_DATA);
    ok(Size == 8 && Name[0] == 0 && Name[1] == 0x5555, "size %lu, first %x %x\n", Size, Name[0], Name[1]);
    Size = 8;
    EXPECT(GetComputerNameW(Name, &Size), TRUE, KEPT);
    ok(Size == 7 && !lstrcmpW(Name, L"CLUSTER"), "size %lu, '%S'\n", Size, Name);

    SetEnvironmentVariableW(L"_CLUSTER_NETWORK_NAME_", NULL);
    SetEnvironmentVariableW(L"_CLUSTER_NETWORK_HOSTNAME_", NULL);
    SetEnvironmentVariableW(L"_CLUSTER_NETWORK_DOMAIN_", NULL);
    SetEnvironmentVariableW(L"_CLUSTER_NETWORK_FQDN_", NULL);
    RestoreValues();
}

static void
TestNetbiosFromDns(void)
{
    static const struct
    {
        PCWSTR Host, Name;
    } Names[] =
    {
        { L"abc", L"ABC" }, { L"ABC.def", L"ABC" }, { L"a b", L"A B" }, { L"a/b:c", L"A/B:C" }, { L"12", L"12" },
        { L"abcdefghijklmnopqrst", L"ABCDEFGHIJKLMNO" }, { L"abcdefghijklmno.x", L"ABCDEFGHIJKLMNO" },
        { L"", NULL }, { L".x", NULL }, { L"a\x4e00z", NULL },
    };
    WCHAR Name[32];
    CHAR Host[32], NameA[32];
    DWORD Size, Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        winetest_push_context("%lu", i);
        Size = ARRAYSIZE(Name);
        if (!Names[i].Name)
        {
            EXPECT(DnsHostnameToComputerNameW(Names[i].Host, Name, &Size), FALSE, ERROR_INVALID_COMPUTERNAME);
            ok(Size == ARRAYSIZE(Name), "size %lu\n", Size);
            winetest_pop_context();
            continue;
        }
        Length = lstrlenW(Names[i].Name);
        EXPECT(DnsHostnameToComputerNameW(Names[i].Host, Name, &Size), TRUE, KEPT);
        ok(Size == Length && !lstrcmpW(Name, Names[i].Name), "size %lu, '%S'\n", Size, Name);
        Size = 2;
        Name[0] = 0x5555;
        EXPECT(DnsHostnameToComputerNameW(Names[i].Host, Name, &Size), FALSE, ERROR_MORE_DATA);
        ok(Size == Length && Name[0] == 0x5555, "size %lu, first %x\n", Size, Name[0]);

        WideCharToMultiByte(CP_ACP, 0, Names[i].Host, -1, Host, sizeof(Host), NULL, NULL);
        Size = sizeof(NameA);
        EXPECT(DnsHostnameToComputerNameA(Host, NameA, &Size), TRUE, KEPT);
        ok(Size == Length && NameA[0] == (CHAR)Names[i].Name[0], "size %lu, '%s'\n", Size, NameA);
        Size = 2;
        EXPECT(DnsHostnameToComputerNameA(Host, NameA, &Size), FALSE, ERROR_MORE_DATA);
        ok(Size == 2, "size %lu\n", Size);
        winetest_pop_context();
    }
}

static void
TestSetNames(void)
{
    static const WCHAR Refused[] = L"\"+,/:;<=>?[\\]|\x01\x1f\t";
    static const WCHAR Accepted[] = L"!#$%&'()*-.@^_`{}~ \x7f";
    static const struct
    {
        PCWSTR Name;
        BOOL Host, Domain;
    } DnsNames[] =
    {
        { L"1", TRUE, TRUE }, { L"-", TRUE, TRUE }, { L"_", TRUE, TRUE }, { L"a", TRUE, TRUE },
        { L"a.b", FALSE, TRUE }, { L".", FALSE, TRUE }, { L"", FALSE, TRUE },
        { L" ", FALSE, FALSE }, { L"a ", FALSE, FALSE }, { L" a", FALSE, FALSE },
    };
    WCHAR Name[] = L"a?b";
    ULONG i;

    for (i = 0; Refused[i]; i++)
    {
        winetest_push_context("%x", Refused[i]);
        Name[1] = Refused[i];
        EXPECT(SetComputerNameW(Name), FALSE, ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }
    for (i = 0; Accepted[i]; i++)
    {
        winetest_push_context("%x", Accepted[i]);
        Name[1] = Accepted[i];
        EXPECT(SetComputerNameExW(ComputerNamePhysicalNetBIOS, Name), TRUE, KEPT);
        CheckValue(__LINE__, PendingKey, L"ComputerName", Name);
        winetest_pop_context();
    }
    EXPECT(SetComputerNameW(L""), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetComputerNameW(L" a"), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetComputerNameW(L"a "), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetComputerNameW(L"abcdefghijklmno"), TRUE, KEPT);
    EXPECT(SetComputerNameW(L"abcdefghijklmnop"), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetComputerNameA("MixedCase"), TRUE, KEPT);
    CheckValue(__LINE__, PendingKey, L"ComputerName", L"MixedCase");

    for (i = 0; i <= ComputerNameMax; i++)
    {
        if (i >= ComputerNamePhysicalNetBIOS && i <= ComputerNamePhysicalDnsDomain)
            continue;
        winetest_push_context("%lu", i);
        EXPECT(SetComputerNameExW(i, L"name"), FALSE, ERROR_INVALID_PARAMETER);
        EXPECT(SetComputerNameExA(i, "name.dom"), FALSE, ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }

    EXPECT(SetComputerNameExW(ComputerNamePhysicalDnsHostname, L"A-Longer-Host-Name"), TRUE, ERROR_SUCCESS);
    CheckValue(__LINE__, TcpipKey, L"NV Hostname", L"A-Longer-Host-Name");
    CheckValue(__LINE__, PendingKey, L"ComputerName", L"A-LONGER-HOST-N");
    for (i = 0; i < ARRAYSIZE(DnsNames); i++)
    {
        winetest_push_context("'%S'", DnsNames[i].Name);
        EXPECT(SetComputerNameExW(ComputerNamePhysicalDnsHostname, DnsNames[i].Name), DnsNames[i].Host,
               DnsNames[i].Host ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER);
        EXPECT(SetComputerNameExW(ComputerNamePhysicalDnsDomain, DnsNames[i].Name), DnsNames[i].Domain,
               DnsNames[i].Domain ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER);
        winetest_pop_context();
    }
    EXPECT(SetComputerNameExA(ComputerNamePhysicalDnsHostname, NULL), FALSE, ERROR_INVALID_PARAMETER);

    EXPECT(SetComputerNameExW(ComputerNamePhysicalDnsDomain, L"new.dom"), TRUE, ERROR_SUCCESS);
    CheckValue(__LINE__, TcpipKey, L"NV Domain", L"new.dom");
    EXPECT(SetComputerNameExW(ComputerNamePhysicalDnsDomain, L"bad name"), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetComputerNameExW(ComputerNamePhysicalDnsDomain, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetComputerNameExA(ComputerNamePhysicalDnsDomain, NULL), TRUE, ERROR_SUCCESS);
    CheckValue(__LINE__, TcpipKey, L"NV Domain", L"");
    RestoreValues();
}

/* Every size from nothing to what is enough: a primary name that does not fit changes the size asked for */
static void
CheckList(int Line, PFN_ENUMERATE Enumerate, PFN_ENUMERATE_A EnumerateA, INT Type, PCWSTR Expected, DWORD Length,
          DWORD PrimaryNeeded, DWORD NeededWithout, DWORD Needed)
{
    DWORD Size, Result, Error, i, j;
    WCHAR Names[256];
    CHAR NamesA[256];

    for (i = 0; i <= Needed; i++)
    {
        DWORD Wanted = i < PrimaryNeeded ? NeededWithout : Needed;

        memset(Names, 0x55, sizeof(Names));
        Size = i;
        SetLastError(KEPT);
        Result = Enumerate(Type, 0, i ? Names : NULL, &Size);
        Error = GetLastError();
        ok_(__FILE__, Line)(Result == (i < Needed ? ERROR_MORE_DATA : ERROR_SUCCESS), "[%d] %lu: result %lu\n", Type, i, Result);
        ok_(__FILE__, Line)(Size == (i < Needed ? Wanted : Length), "[%d] %lu: size %lu\n", Type, i, Size);
        ok_(__FILE__, Line)(Error == (i < PrimaryNeeded ? ERROR_MORE_DATA : KEPT), "[%d] %lu: error %lu\n", Type, i, Error);
        if (i == Needed)
            ok_(__FILE__, Line)(!memcmp(Names, Expected, (Length + 1) * sizeof(WCHAR)), "[%d] wrong list '%S'\n", Type, Names);

        memset(NamesA, 0x55, sizeof(NamesA));
        Size = i;
        SetLastError(KEPT);
        Result = EnumerateA(Type, 0, i ? NamesA : NULL, &Size);
        Error = GetLastError();
        ok_(__FILE__, Line)(Result == (i < Needed ? ERROR_MORE_DATA : ERROR_SUCCESS), "[%d] A %lu: result %lu\n", Type, i, Result);
        ok_(__FILE__, Line)(Size == (i < Needed ? Wanted : Length), "[%d] A %lu: size %lu\n", Type, i, Size);
        ok_(__FILE__, Line)(Error == (i < PrimaryNeeded ? ERROR_MORE_DATA : KEPT), "[%d] A %lu: error %lu\n", Type, i, Error);
        if (i < Needed)
        {
            ok_(__FILE__, Line)(NamesA[0] == 0x55, "[%d] A %lu: wrote %x\n", Type, i, NamesA[0]);
            continue;
        }
        for (j = 0; j <= Length && NamesA[j] == (CHAR)Expected[j]; j++);
        ok_(__FILE__, Line)(j == Length + 1, "[%d] A: wrong character %lu\n", Type, j);
    }
}

static void
CheckFullName(PCWSTR Host, PCWSTR Domain)
{
    ULONG HostLength = (ULONG)wcslen(Host), DomainLength = (ULONG)wcslen(Domain), Needed = HostLength + DomainLength + 2, i;
    WCHAR Expected[64], Name[64];
    DWORD Size;
    BOOL Result;

    SetValue(TcpipKey, L"Hostname", Host);
    SetValue(TcpipKey, L"Domain", Domain);
    for (i = 0; i <= Needed; i++)
    {
        memset(Name, 0x55, sizeof(Name));
        memset(Expected, 0x55, sizeof(Expected));
        if (i)
            Expected[0] = UNICODE_NULL;
        if (i > HostLength)
        {
            memcpy(Expected, Host, HostLength * sizeof(WCHAR));
            Expected[HostLength] = L'.';
        }
        if (i > HostLength + 1)
            Expected[HostLength + 1] = UNICODE_NULL;
        if (i == Needed)
        {
            wcscpy(&Expected[HostLength + 1], Domain);
            if (!DomainLength)
                Expected[HostLength] = UNICODE_NULL;
        }
        Size = i;
        SetLastError(KEPT);
        Result = GetComputerNameExW(ComputerNamePhysicalDnsFullyQualified, i ? Name : NULL, &Size);
        ok(Result == (i == Needed) && GetLastError() == (Result ? KEPT : ERROR_MORE_DATA), "%lu: %d/%lu\n", i, Result, GetLastError());
        ok(Size == (Result ? (DomainLength ? Needed - 1 : HostLength) : Needed), "%lu: size %lu\n", i, Size);
        ok(!memcmp(Name, Expected, sizeof(Name)), "%lu: wrong buffer\n", i);
    }
}

static void
TestAlternateNames(void)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    PFN_CHANGE_NAME Add = (PVOID)GetProcAddress(Kernel32, "AddLocalAlternateComputerNameW");
    PFN_CHANGE_NAME Remove = (PVOID)GetProcAddress(Kernel32, "RemoveLocalAlternateComputerNameW");
    PFN_CHANGE_NAME SetPrimary = (PVOID)GetProcAddress(Kernel32, "SetLocalPrimaryComputerNameW");
    PFN_ENUMERATE Enumerate = (PVOID)GetProcAddress(Kernel32, "EnumerateLocalComputerNamesW");
    PFN_ENUMERATE_A EnumerateA = (PVOID)GetProcAddress(Kernel32, "EnumerateLocalComputerNamesA");
    WCHAR Names[64];
    DWORD Size;

    ok(Add && Remove && SetPrimary && Enumerate && EnumerateA, "missing export\n");
    if (!Add || !Remove || !SetPrimary || !Enumerate || !EnumerateA)
        return;

    SetValue(TcpipKey, L"Hostname", L"prime");
    SetValue(TcpipKey, L"Domain", L"");
    SetValue(TcpipKey, L"NV Hostname", L"next");
    SetValue(TcpipKey, L"NV Domain", L"dom");
    SetValue(DnscacheKey, L"AlternateComputerNames", NULL);

    CheckList(__LINE__, Enumerate, EnumerateA, 0, L"prime\0", 6, 8, 8, 8);
    CheckList(__LINE__, Enumerate, EnumerateA, 1, L"", 0, 0, 1, 1);
    CheckList(__LINE__, Enumerate, EnumerateA, 2, L"prime\0", 6, 7, 8, 7);
    Size = ARRAYSIZE(Names);
    EXPECT(Enumerate(1, 0, Names, &Size), ERROR_SUCCESS, KEPT);
    ok(Size == 0, "size %lu\n", Size);
    EXPECT(Enumerate(3, 0, Names, &Size), ERROR_INVALID_PARAMETER, KEPT);
    EXPECT(Enumerate(0, 1, Names, &Size), ERROR_INVALID_PARAMETER, KEPT);

    EXPECT(Add(L"alt-one.ex", 0), ERROR_SUCCESS, ERROR_MORE_DATA);
    EXPECT(Add(L"alt-two.ex", 0), ERROR_SUCCESS, ERROR_MORE_DATA);
    CheckList(__LINE__, Enumerate, EnumerateA, 0, L"prime\0", 6, 8, 8, 8);
    CheckList(__LINE__, Enumerate, EnumerateA, 1, L"alt-one.ex\0alt-two.ex\0", 22, 0, 23, 23);
    CheckList(__LINE__, Enumerate, EnumerateA, 2, L"prime\0alt-one.ex\0alt-two.ex\0", 28, 7, 30, 29);
    CheckFullName(L"prime", L"dom.x");
    CheckList(__LINE__, Enumerate, EnumerateA, 0, L"prime.dom.x\0", 12, 13, 13, 13);
    CheckList(__LINE__, Enumerate, EnumerateA, 2, L"prime.dom.x\0alt-one.ex\0alt-two.ex\0", 34, 12, 35, 35);
    CheckFullName(L"prime", L"");
    EXPECT(Add(L"1", 0), ERROR_SUCCESS, ERROR_MORE_DATA);
    EXPECT(Remove(L"1", 0), ERROR_SUCCESS, ERROR_MORE_DATA);
    EXPECT(Add(L"bad name", 0), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER);
    EXPECT(Add(L"", 0), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER);
    EXPECT(Add(L"..", 0), ERROR_INVALID_PARAMETER, ERROR_INVALID_PARAMETER);
    EXPECT(Add(L".", 0), ERROR_INVALID_COMPUTERNAME, ERROR_INVALID_COMPUTERNAME);
    EXPECT(Remove(L".", 0), ERROR_INVALID_COMPUTERNAME, ERROR_INVALID_COMPUTERNAME);
    EXPECT(Remove(L"", 0), ERROR_NOT_FOUND, KEPT);
    EXPECT(Add(L"dotted.ex.", 0), ERROR_SUCCESS, ERROR_MORE_DATA);
    EXPECT(Remove(L"dotted.ex", 0), ERROR_NOT_FOUND, KEPT);
    EXPECT(Remove(L"dotted.ex.", 0), ERROR_SUCCESS, ERROR_MORE_DATA);
    EXPECT(Remove(L"missing.ex", 0), ERROR_NOT_FOUND, KEPT);
    EXPECT(Remove(L"bad name", 0), ERROR_NOT_FOUND, KEPT);
    EXPECT(Remove(L"alt-one.ex", 1), ERROR_INVALID_PARAMETER, KEPT);
    EXPECT(Remove(NULL, 0), ERROR_INVALID_PARAMETER, KEPT);
    EXPECT(SetPrimary(L"alt-one.ex", 1), ERROR_INVALID_PARAMETER, KEPT);
    EXPECT(SetPrimary(L"missing.ex", 0), ERROR_INVALID_PARAMETER, KEPT);
    EXPECT(SetPrimary(NULL, 0), ERROR_INVALID_PARAMETER, KEPT);

    /* Both the name in use and the pending one become alternates of the new primary name */
    EXPECT(SetPrimary(L"ALT-one.ex", 0), ERROR_SUCCESS, ERROR_MORE_DATA);
    CheckValue(__LINE__, TcpipKey, L"NV Hostname", L"ALT-one");
    CheckValue(__LINE__, TcpipKey, L"NV Domain", L"ex");
    CheckValue(__LINE__, TcpipKey, L"Hostname", L"prime");
    CheckValue(__LINE__, PendingKey, L"ComputerName", L"ALT-ONE");
    CheckList(__LINE__, Enumerate, EnumerateA, 1, L"alt-two.ex\0prime\0next.dom\0", 26, 0, 27, 27);

    EXPECT(Remove(L"ALT-TWO.ex", 0), ERROR_SUCCESS, ERROR_MORE_DATA);
    CheckList(__LINE__, Enumerate, EnumerateA, 1, L"prime\0next.dom\0", 15, 0, 16, 16);
    RestoreValues();
}

static void
TestAnsiNetbiosName(void)
{
    WCHAR Wide[MAX_COMPUTERNAME_LENGTH + 1];
    CHAR Name[64];
    DWORD Length = RTL_NUMBER_OF(Wide), Size, i;

    ok(GetComputerNameW(Wide, &Length), "error %lu\n", GetLastError());
    EXPECT(GetComputerNameA(Name, NULL), FALSE, ERROR_INVALID_PARAMETER);
    Size = 1;
    EXPECT(GetComputerNameA(NULL, &Size), FALSE, ERROR_INVALID_PARAMETER);
    ok(Size == 1, "size %lu\n", Size);
    for (i = 0; i < Length + 3; i++)
    {
        Size = i;
        memset(Name, 0x55, sizeof(Name));
        if (i <= Length)
        {
            EXPECT(GetComputerNameA(i ? Name : NULL, &Size), FALSE, ERROR_BUFFER_OVERFLOW);
            ok(Size == Length + 1, "%lu: size %lu\n", i, Size);
            ok(Name[0] == 0x55, "%lu: wrote %x\n", i, Name[0]);
        }
        else
        {
            SetLastError(KEPT);
            ok(GetComputerNameA(Name, &Size), "%lu: error %lu\n", i, GetLastError());
            trace("%lu: last error %lu\n", i, GetLastError());
            ok(Size == Length && strlen(Name) == Length && Name[0] == (CHAR)Wide[0], "%lu: size %lu, '%s'\n", i, Size, Name);
        }
    }
}

START_TEST(ComputerNames)
{
    TestAnsiNetbiosName();
    if (!SaveValues())
    {
        skip("The computer names cannot be changed\n");
        return;
    }
    TestActiveNames();
    TestClusterNames();
    TestNetbiosFromDns();
    TestSetNames();
    TestAlternateNames();
}
