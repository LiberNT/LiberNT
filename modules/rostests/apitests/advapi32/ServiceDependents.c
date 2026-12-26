/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the list of services that depend on a service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SERVICES_KEY L"SYSTEM\\CurrentControlSet\\Services\\"

static WCHAR Names[6][64];
static CHAR NamesA[6][64];

static SC_HANDLE
CreateTestService(SC_HANDLE Manager, DWORD Index, DWORD StartType, PCWSTR Dependencies)
{
    SC_HANDLE Service;

    Service = CreateServiceW(Manager, Names[Index], NULL, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             StartType, SERVICE_ERROR_NORMAL, L"unused.exe", NULL, NULL, Dependencies, NULL, NULL);
    ok(Service != NULL, "CreateServiceW(%lu) failed: %lu\n", Index, GetLastError());
    return Service;
}

static void
DeleteTestService(SC_HANDLE Service)
{
    BOOL Ret;

    if (!Service)
        return;
    Ret = DeleteService(Service);
    ok(Ret, "DeleteService failed: %lu\n", GetLastError());
    CloseServiceHandle(Service);
}

static void
CheckDependents(int Line, SC_HANDLE Service, DWORD State, DWORD Count, const DWORD *Expected)
{
    ENUM_SERVICE_STATUSW *Buffer;
    ENUM_SERVICE_STATUSA *BufferA;
    DWORD Needed = 0xdeadbeef, Returned = 0xdeadbeef, Size = 0, Packed = 0, i, Allocated, NeededA;
    BOOL Ret;

    for (i = 0; i < Count; i++)
    {
        Size += sizeof(*Buffer) + 2 * (lstrlenW(Names[Expected[i]]) + 1) * sizeof(WCHAR);
        Packed += 2 * sizeof(DWORD) + sizeof(SERVICE_STATUS) + 2 * (lstrlenW(Names[Expected[i]]) + 1) * sizeof(WCHAR);
    }

    SetLastError(0xdeadbeef);
    Ret = EnumDependentServicesW(Service, State, NULL, 0, &Needed, &Returned);
    ok(Returned == 0, "line %d: %lu services from the size query\n", Line, Returned);
    if (!Count)
    {
        ok(Ret, "line %d: size query failed: %lu\n", Line, GetLastError());
        ok(Needed == 0, "line %d: %lu bytes needed\n", Line, Needed);
        return;
    }
    ok(!Ret && GetLastError() == ERROR_MORE_DATA, "line %d: size query: %d, error %lu\n", Line, Ret, GetLastError());
    Packed = Packed * sizeof(*Buffer) / (2 * sizeof(DWORD) + sizeof(SERVICE_STATUS));
    ok(Needed == Packed, "line %d: %lu bytes needed, expected %lu\n", Line, Needed, Packed);

    Allocated = max(Size, 65536);
    Buffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Allocated);
    if (!Buffer)
    {
        skip("Out of memory\n");
        return;
    }
    Needed = Returned = 0xdeadbeef;
    Ret = EnumDependentServicesW(Service, State, Buffer, Size, &Needed, &Returned);
    ok(Ret, "line %d: enumeration failed: %lu\n", Line, GetLastError());
    ok(Returned == Count, "line %d: %lu services, expected %lu\n", Line, Returned, Count);
    ok(Needed == 0, "line %d: %lu bytes still needed\n", Line, Needed);
    if (Ret && Returned == Count)
    {
        for (i = 0; i < Count; i++)
        {
            ok(!lstrcmpiW(Buffer[i].lpServiceName, Names[Expected[i]]), "line %d: entry %lu is %ls, expected %ls\n",
               Line, i, Buffer[i].lpServiceName, Names[Expected[i]]);
            ok(!lstrcmpiW(Buffer[i].lpDisplayName, Names[Expected[i]]), "line %d: entry %lu is displayed as %ls\n",
               Line, i, Buffer[i].lpDisplayName);
            ok(Buffer[i].ServiceStatus.dwCurrentState == SERVICE_STOPPED, "line %d: entry %lu has state %lu\n",
               Line, i, Buffer[i].ServiceStatus.dwCurrentState);
        }
    }

    NeededA = Returned = 0xdeadbeef;
    BufferA = (ENUM_SERVICE_STATUSA *)Buffer;
    Ret = EnumDependentServicesA(Service, State, BufferA, Allocated, &NeededA, &Returned);
    ok(Ret, "line %d: ANSI enumeration failed: %lu\n", Line, GetLastError());
    ok(Returned == Count, "line %d: %lu ANSI services, expected %lu\n", Line, Returned, Count);
    if (Ret && Returned == Count)
    {
        for (i = 0; i < Count; i++)
            ok(!lstrcmpiA(BufferA[i].lpServiceName, NamesA[Expected[i]]), "line %d: ANSI entry %lu is %s\n",
               Line, i, BufferA[i].lpServiceName);
    }
    for (i = Size; i < Packed + 8; i++)
    {
        Returned = 0xdeadbeef;
        Ret = EnumDependentServicesW(Service, State, Buffer, i, &Needed, &Returned);
        ok(Ret && Returned == Count, "line %d: %lu bytes: %d, error %lu, %lu services\n", Line, i, Ret, GetLastError(), Returned);
    }
    if (Count > 1)
    {
        Ret = EnumDependentServicesW(Service, State, Buffer, Size - 1, &Needed, &Returned);
        ok(!Ret && GetLastError() == ERROR_MORE_DATA, "line %d: one byte less: %d, error %lu\n", Line, Ret, GetLastError());
        ok(Returned < Count, "line %d: one byte less: %lu services\n", Line, Returned);
        ok(Needed >= Packed, "line %d: one byte less: %lu bytes needed\n", Line, Needed);
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
}

START_TEST(ServiceDependents)
{
    static const DWORD Chain[] = { 2, 1 }, Last[] = { 2 }, Diamond[] = { 3, 2, 1 }, Tree[] = { 3, 4, 2, 1 };
    SC_HANDLE Manager, Services[5] = { NULL }, Limited, Spooler;
    WCHAR Dependencies[1200], Path[160];
    DWORD i, Length, Needed, Returned;
    HKEY Key;
    LONG Error;
    BOOL Ret;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "OpenSCManagerW failed: %lu\n", GetLastError());
    if (!Manager)
        return;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        StringCchPrintfW(Names[i], ARRAYSIZE(Names[i]), L"LntDep%lu_%lu", i, GetCurrentProcessId());
        StringCchPrintfA(NamesA[i], ARRAYSIZE(NamesA[i]), "LntDep%lu_%lu", i, GetCurrentProcessId());
    }

    Services[0] = CreateTestService(Manager, 0, SERVICE_DEMAND_START, NULL);
    if (!Services[0])
    {
        CloseServiceHandle(Manager);
        return;
    }
    CheckDependents(__LINE__, Services[0], SERVICE_STATE_ALL, 0, NULL);

    ZeroMemory(Dependencies, sizeof(Dependencies));
    StringCchCopyW(Dependencies, ARRAYSIZE(Dependencies) - 1, Names[0]);
    Services[1] = CreateTestService(Manager, 1, SERVICE_DEMAND_START, Dependencies);
    ZeroMemory(Dependencies, sizeof(Dependencies));
    StringCchCopyW(Dependencies, ARRAYSIZE(Dependencies) - 1, Names[1]);
    Services[2] = CreateTestService(Manager, 2, SERVICE_DEMAND_START, Dependencies);

    CheckDependents(__LINE__, Services[0], SERVICE_STATE_ALL, ARRAYSIZE(Chain), Chain);
    CheckDependents(__LINE__, Services[0], SERVICE_INACTIVE, ARRAYSIZE(Chain), Chain);
    CheckDependents(__LINE__, Services[0], SERVICE_ACTIVE, 0, NULL);
    CheckDependents(__LINE__, Services[1], SERVICE_STATE_ALL, ARRAYSIZE(Last), Last);
    CheckDependents(__LINE__, Services[2], SERVICE_STATE_ALL, 0, NULL);

    ZeroMemory(Dependencies, sizeof(Dependencies));
    Length = 0;
    for (i = 0; i < 12; i++)
    {
        StringCchPrintfW(Dependencies + Length, ARRAYSIZE(Dependencies) - Length - 1, L"LntMissingDependencyNumber%lu", i);
        Length += lstrlenW(Dependencies + Length) + 1;
    }
    StringCchCopyW(Dependencies + Length, ARRAYSIZE(Dependencies) - Length - 1, Names[0]);
    Length += lstrlenW(Names[0]) + 1;
    StringCchCopyW(Dependencies + Length, ARRAYSIZE(Dependencies) - Length - 1, Names[1]);
    Services[3] = CreateTestService(Manager, 3, SERVICE_DEMAND_START, Dependencies);
    CheckDependents(__LINE__, Services[0], SERVICE_STATE_ALL, ARRAYSIZE(Diamond), Diamond);

    ZeroMemory(Dependencies, sizeof(Dependencies));
    StringCchCopyW(Dependencies, ARRAYSIZE(Dependencies) - 1, Names[2]);
    Services[4] = CreateTestService(Manager, 4, SERVICE_DEMAND_START, Dependencies);
    CheckDependents(__LINE__, Services[0], SERVICE_STATE_ALL, ARRAYSIZE(Tree), Tree);

    StringCchPrintfW(Path, ARRAYSIZE(Path), SERVICES_KEY L"%ls", Names[5]);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW returned %ld\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ZeroMemory(Dependencies, sizeof(Dependencies));
        StringCchCopyW(Dependencies, ARRAYSIZE(Dependencies) - 1, Names[0]);
        Error = RegSetValueExW(Key, L"DependOnService", 0, REG_MULTI_SZ, (const BYTE *)Dependencies,
                               (lstrlenW(Dependencies) + 2) * sizeof(WCHAR));
        ok(Error == ERROR_SUCCESS, "RegSetValueExW returned %ld\n", Error);
        CheckDependents(__LINE__, Services[0], SERVICE_STATE_ALL, ARRAYSIZE(Tree), Tree);
        RegCloseKey(Key);
        Error = RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path);
        ok(Error == ERROR_SUCCESS, "RegDeleteKeyW returned %ld\n", Error);
    }

    Limited = OpenServiceW(Manager, Names[0], SERVICE_QUERY_STATUS);
    ok(Limited != NULL, "OpenServiceW failed: %lu\n", GetLastError());
    if (Limited)
    {
        Ret = EnumDependentServicesW(Limited, SERVICE_STATE_ALL, NULL, 0, &Needed, &Returned);
        ok(!Ret && GetLastError() == ERROR_ACCESS_DENIED, "without access: %d, error %lu\n", Ret, GetLastError());
        CloseServiceHandle(Limited);
    }
    Ret = EnumDependentServicesW(Services[0], 0, NULL, 0, &Needed, &Returned);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "state 0: %d, error %lu\n", Ret, GetLastError());
    Ret = EnumDependentServicesW(Services[0], SERVICE_STATE_ALL + 1, NULL, 0, &Needed, &Returned);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "state 4: %d, error %lu\n", Ret, GetLastError());

    Spooler = OpenServiceW(Manager, L"Spooler", SERVICE_ENUMERATE_DEPENDENTS);
    ok(Spooler != NULL, "OpenServiceW(Spooler) failed: %lu\n", GetLastError());
    if (Spooler)
    {
        SetLastError(0xdeadbeef);
        Ret = EnumDependentServicesW(Spooler, SERVICE_STATE_ALL, NULL, 0, &Needed, &Returned);
        ok(Ret || GetLastError() == ERROR_MORE_DATA, "Spooler: error %lu\n", GetLastError());
        CloseServiceHandle(Spooler);
    }

    for (i = ARRAYSIZE(Services); i-- > 0;)
        DeleteTestService(Services[i]);
    CloseServiceHandle(Manager);
}
