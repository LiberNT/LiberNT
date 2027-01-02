/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO queries and changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static DWORD
MultiSzCharsW(LPCWSTR List)
{
    LPCWSTR End;

    if (!List)
        return 0;
    if (!*List)
        return 2;

    End = List;
    while (*End)
        End += wcslen(End) + 1;

    return (DWORD)(End - List) + 1;
}

static BOOL
PrivilegeListsMatch(LPCWSTR WideList, LPCSTR AnsiList)
{
    CHAR Converted[4096];
    LPCSTR AnsiEnd;
    DWORD WideChars, AnsiBytes;
    int Length;

    if (!WideList || !AnsiList)
        return !WideList && !AnsiList;

    WideChars = MultiSzCharsW(WideList);
    if (WideChars > sizeof(Converted))
        return FALSE;

    if (!*AnsiList)
    {
        AnsiBytes = 2;
    }
    else
    {
        AnsiEnd = AnsiList;
        while (*AnsiEnd)
            AnsiEnd += strlen(AnsiEnd) + 1;
        AnsiBytes = (DWORD)(AnsiEnd - AnsiList) + 1;
    }

    Length = WideCharToMultiByte(CP_ACP,
                                 0,
                                 WideList,
                                 WideChars,
                                 Converted,
                                 sizeof(Converted),
                                 NULL,
                                 NULL);
    if (Length <= 0 || (DWORD)Length != AnsiBytes)
        return FALSE;

    return memcmp(Converted, AnsiList, AnsiBytes) == 0;
}

START_TEST(ServiceRequiredPrivileges)
{
    static WCHAR PrivilegesW[] = L"SeChangeNotifyPrivilege\0";
    static CHAR PrivilegesA[] = "SeChangeNotifyPrivilege\0";
    SERVICE_REQUIRED_PRIVILEGES_INFOW InfoW;
    SERVICE_REQUIRED_PRIVILEGES_INFOA InfoA;
    LPSERVICE_REQUIRED_PRIVILEGES_INFOW QueryW = NULL;
    LPSERVICE_REQUIRED_PRIVILEGES_INFOA QueryA = NULL;
    SC_HANDLE Scm, Service;
    LPBYTE BufferW = NULL, BufferA = NULL;
    DWORD Needed = 0, Error, Size;
    BOOL Ret;

    InfoW.pmszRequiredPrivileges = PrivilegesW;
    InfoA.pmszRequiredPrivileges = PrivilegesA;

    Scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    ok(Scm != NULL, "OpenSCManagerW failed: %lu\n", GetLastError());
    if (!Scm)
        return;

    SetLastError(0xdeadbeef);
    Ret = ChangeServiceConfig2W(NULL, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &InfoW);
    Error = GetLastError();
    ok(!Ret, "ChangeServiceConfig2W(NULL) succeeded\n");
    ok(Error == ERROR_INVALID_HANDLE, "ChangeServiceConfig2W(NULL): error %lu\n", Error);

    SetLastError(0xdeadbeef);
    Ret = ChangeServiceConfig2A(NULL, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &InfoA);
    Error = GetLastError();
    ok(!Ret, "ChangeServiceConfig2A(NULL) succeeded\n");
    ok(Error == ERROR_INVALID_HANDLE, "ChangeServiceConfig2A(NULL): error %lu\n", Error);

    Service = OpenServiceW(Scm, L"RpcSs", SERVICE_QUERY_CONFIG);
    ok(Service != NULL, "OpenServiceW(RpcSs) failed: %lu\n", GetLastError());
    if (!Service)
    {
        CloseServiceHandle(Scm);
        return;
    }

    SetLastError(0xdeadbeef);
    Ret = ChangeServiceConfig2W(Service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &InfoW);
    Error = GetLastError();
    ok(!Ret, "ChangeServiceConfig2W(query-only) succeeded\n");
    ok(Error == ERROR_ACCESS_DENIED, "ChangeServiceConfig2W(query-only): error %lu\n", Error);

    SetLastError(0xdeadbeef);
    Ret = ChangeServiceConfig2A(Service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &InfoA);
    Error = GetLastError();
    ok(!Ret, "ChangeServiceConfig2A(query-only) succeeded\n");
    ok(Error == ERROR_ACCESS_DENIED, "ChangeServiceConfig2A(query-only): error %lu\n", Error);

    Needed = 0;
    SetLastError(0xdeadbeef);
    Ret = QueryServiceConfig2W(Service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, NULL, 0, &Needed);
    Error = GetLastError();
    ok(!Ret, "QueryServiceConfig2W(NULL buffer) succeeded\n");
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "QueryServiceConfig2W(NULL buffer): error %lu\n", Error);
    ok(Needed >= sizeof(SERVICE_REQUIRED_PRIVILEGES_INFOW), "Needed = %lu\n", Needed);

    if (Needed >= sizeof(SERVICE_REQUIRED_PRIVILEGES_INFOW))
    {
        BufferW = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Needed);
        if (BufferW)
        {
            Size = Needed;
            SetLastError(0xdeadbeef);
            Ret = QueryServiceConfig2W(Service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, BufferW, Size, &Needed);
            Error = GetLastError();
            ok(Ret, "QueryServiceConfig2W failed: %lu\n", Error);
            if (Ret)
            {
                QueryW = (LPSERVICE_REQUIRED_PRIVILEGES_INFOW)BufferW;
                ok(Needed == Size, "Needed = %lu, expected %lu\n", Needed, Size);
                if (Needed == sizeof(SERVICE_REQUIRED_PRIVILEGES_INFOW))
                    ok(QueryW->pmszRequiredPrivileges == NULL, "Expected no required privileges\n");
                else
                    ok(QueryW->pmszRequiredPrivileges != NULL && QueryW->pmszRequiredPrivileges[0] != 0,
                       "Expected required privileges\n");
            }
        }
        else
        {
            ok(FALSE, "HeapAlloc failed for W query\n");
        }
    }

    Needed = 0;
    SetLastError(0xdeadbeef);
    Ret = QueryServiceConfig2A(Service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, NULL, 0, &Needed);
    Error = GetLastError();
    ok(!Ret, "QueryServiceConfig2A(NULL buffer) succeeded\n");
    ok(Error == ERROR_INSUFFICIENT_BUFFER, "QueryServiceConfig2A(NULL buffer): error %lu\n", Error);
    ok(Needed >= sizeof(SERVICE_REQUIRED_PRIVILEGES_INFOA), "Needed = %lu\n", Needed);

    if (Needed >= sizeof(SERVICE_REQUIRED_PRIVILEGES_INFOA))
    {
        BufferA = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Needed);
        if (BufferA)
        {
            Size = Needed;
            SetLastError(0xdeadbeef);
            Ret = QueryServiceConfig2A(Service, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, BufferA, Size, &Needed);
            Error = GetLastError();
            ok(Ret, "QueryServiceConfig2A failed: %lu\n", Error);
            if (Ret)
            {
                QueryA = (LPSERVICE_REQUIRED_PRIVILEGES_INFOA)BufferA;
                ok(Needed == Size, "Needed = %lu, expected %lu\n", Needed, Size);
                if (Needed == sizeof(SERVICE_REQUIRED_PRIVILEGES_INFOA))
                    ok(QueryA->pmszRequiredPrivileges == NULL, "Expected no required privileges\n");
                else
                    ok(QueryA->pmszRequiredPrivileges != NULL && QueryA->pmszRequiredPrivileges[0] != 0,
                       "Expected required privileges\n");
            }
        }
        else
        {
            ok(FALSE, "HeapAlloc failed for A query\n");
        }
    }

    if (QueryW && QueryA)
    {
        ok(PrivilegeListsMatch(QueryW->pmszRequiredPrivileges, QueryA->pmszRequiredPrivileges),
           "W and A required privileges differ\n");
    }

    if (BufferW)
        HeapFree(GetProcessHeap(), 0, BufferW);
    if (BufferA)
        HeapFree(GetProcessHeap(), 0, BufferA);
    CloseServiceHandle(Service);
    CloseServiceHandle(Scm);
}
