/*
 * PROJECT:     LiberNT Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Query and set the required privileges of a service
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include "sc.h"

BOOL QueryPrivileges(LPCTSTR ServiceName)
{
    SC_HANDLE hManager = NULL;
    SC_HANDLE hService = NULL;
    LPSERVICE_REQUIRED_PRIVILEGES_INFO pPrivileges = NULL;
    DWORD cbBytesNeeded = 0;
    BOOL bResult = TRUE;
    LPCTSTR lpPrivilege;

    hManager = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (hManager == NULL)
    {
        _tprintf(_T("[SC] OpenSCManager FAILED %lu:\n\n"), GetLastError());
        bResult = FALSE;
        goto done;
    }

    hService = OpenService(hManager, ServiceName, SERVICE_QUERY_CONFIG);
    if (hService == NULL)
    {
        _tprintf(_T("[SC] OpenService FAILED %lu:\n\n"), GetLastError());
        bResult = FALSE;
        goto done;
    }

    if (!QueryServiceConfig2(hService, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, NULL, 0, &cbBytesNeeded) &&
        cbBytesNeeded == 0)
    {
        _tprintf(_T("[SC] QueryServiceConfig2 FAILED %lu:\n\n"), GetLastError());
        bResult = FALSE;
        goto done;
    }

    pPrivileges = HeapAlloc(GetProcessHeap(), 0, cbBytesNeeded);
    if (pPrivileges == NULL)
    {
        SetLastError(ERROR_OUTOFMEMORY);
        _tprintf(_T("[SC] HeapAlloc FAILED %lu:\n\n"), GetLastError());
        bResult = FALSE;
        goto done;
    }

    if (!QueryServiceConfig2(hService, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, (LPBYTE)pPrivileges,
                             cbBytesNeeded, &cbBytesNeeded))
    {
        _tprintf(_T("[SC] QueryServiceConfig2 FAILED %lu:\n\n"), GetLastError());
        bResult = FALSE;
        goto done;
    }

    _tprintf(_T("[SC] QueryServiceConfig2 SUCCESS\n\n"));
    _tprintf(_T("SERVICE_NAME: %s\n"), ServiceName);
    _tprintf(_T("        PRIVILEGES       : "));
    lpPrivilege = pPrivileges->pmszRequiredPrivileges;
    if (lpPrivilege == NULL || *lpPrivilege == _T('\0'))
        _tprintf(_T("\n"));
    while (lpPrivilege != NULL && *lpPrivilege != _T('\0'))
    {
        _tprintf(_T("%s\n"), lpPrivilege);
        lpPrivilege += _tcslen(lpPrivilege) + 1;
        if (*lpPrivilege != _T('\0'))
            _tprintf(_T("                         : "));
    }

done:
    if (bResult == FALSE)
        ReportLastError();

    if (pPrivileges != NULL)
        HeapFree(GetProcessHeap(), 0, pPrivileges);

    if (hService)
        CloseServiceHandle(hService);

    if (hManager)
        CloseServiceHandle(hManager);

    return bResult;
}


BOOL SetPrivileges(LPCTSTR *ServiceArgs, INT ArgCount)
{
    SC_HANDLE hManager = NULL;
    SC_HANDLE hService = NULL;
    SERVICE_REQUIRED_PRIVILEGES_INFO RequiredPrivileges;
    LPTSTR lpPrivileges = NULL;
    BOOL bResult = TRUE;
    SIZE_T cchPrivileges;
    LPTSTR lpChar;

    if (ArgCount < 2)
    {
        SetPrivilegesUsage();
        return FALSE;
    }

    cchPrivileges = _tcslen(ServiceArgs[1]) + 2;
    lpPrivileges = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cchPrivileges * sizeof(TCHAR));
    if (lpPrivileges == NULL)
    {
        SetLastError(ERROR_OUTOFMEMORY);
        _tprintf(_T("[SC] HeapAlloc FAILED %lu:\n\n"), GetLastError());
        bResult = FALSE;
        goto done;
    }

    _tcscpy(lpPrivileges, ServiceArgs[1]);
    for (lpChar = lpPrivileges; *lpChar != _T('\0'); lpChar++)
    {
        if (*lpChar == _T('/'))
            *lpChar = _T('\0');
    }

    hManager = OpenSCManager(NULL, NULL, SC_MANAGER_CONNECT);
    if (hManager == NULL)
    {
        _tprintf(_T("[SC] OpenSCManager FAILED %lu:\n\n"), GetLastError());
        bResult = FALSE;
        goto done;
    }

    hService = OpenService(hManager, ServiceArgs[0], SERVICE_CHANGE_CONFIG);
    if (hService == NULL)
    {
        _tprintf(_T("[SC] OpenService FAILED %lu:\n\n"), GetLastError());
        bResult = FALSE;
        goto done;
    }

    RequiredPrivileges.pmszRequiredPrivileges = lpPrivileges;
    if (!ChangeServiceConfig2(hService, SERVICE_CONFIG_REQUIRED_PRIVILEGES_INFO, &RequiredPrivileges))
    {
        _tprintf(_T("[SC] ChangeServiceConfig2 FAILED %lu:\n\n"), GetLastError());
        bResult = FALSE;
        goto done;
    }

    _tprintf(_T("[SC] ChangeServiceConfig2 SUCCESS\n\n"));

done:
    if (bResult == FALSE)
        ReportLastError();

    if (lpPrivileges != NULL)
        HeapFree(GetProcessHeap(), 0, lpPrivileges);

    if (hService)
        CloseServiceHandle(hService);

    if (hManager)
        CloseServiceHandle(hManager);

    return bResult;
}
