/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS net command
 * FILE:            base/applications/network/net/cmdStart.c
 * PURPOSE:
 *
 * PROGRAMMERS:     Magnus Olsen (greatlord@reactos.org)
 */

#include "net.h"
#include "startwait.h"

/* Enumerate all running services */
static
INT
EnumerateRunningServices(VOID)
{
    SC_HANDLE hManager = NULL;
    SC_HANDLE hService = NULL;
    DWORD dwBufferSize = 0;
    DWORD dwServiceCount;
    DWORD dwResumeHandle = 0;
    LPENUM_SERVICE_STATUSW lpServiceBuffer = NULL;
    INT i;
    INT nError = 0;
    DWORD dwError = ERROR_SUCCESS;
    BOOL ret;

    hManager = OpenSCManagerW(NULL,
                              SERVICES_ACTIVE_DATABASE,
                              SC_MANAGER_ENUMERATE_SERVICE);
    if (hManager == NULL)
    {
        dwError = GetLastError();
        nError = 1;
        goto done;
    }

    ret = EnumServicesStatusW(hManager,
                              SERVICE_WIN32,
                              SERVICE_ACTIVE,
                              NULL,
                              0,
                              &dwBufferSize,
                              &dwServiceCount,
                              &dwResumeHandle);
    if (ret)
    {
        /* Nothing to enumerate ?! */
        goto done;
    }
    dwError = GetLastError();
    if (dwError != ERROR_INSUFFICIENT_BUFFER)
        goto done;

    if (dwBufferSize != 0)
    {
        lpServiceBuffer = HeapAlloc(GetProcessHeap(), 0, dwBufferSize);
        if (lpServiceBuffer != NULL)
        {
            if (EnumServicesStatusW(hManager,
                                    SERVICE_WIN32,
                                    SERVICE_ACTIVE,
                                    lpServiceBuffer,
                                    dwBufferSize,
                                    &dwBufferSize,
                                    &dwServiceCount,
                                    &dwResumeHandle))
            {
                ConPuts(StdOut, L"The following services have been started:\n\n");

                for (i = 0; i < dwServiceCount; i++)
                {
                    ConPrintf(StdOut, L"  %s\n", lpServiceBuffer[i].lpDisplayName);
                }
            }

            HeapFree(GetProcessHeap(), 0, lpServiceBuffer);
        }
    }

done:
    if (hService != NULL)
        CloseServiceHandle(hService);

    if (hManager != NULL)
        CloseServiceHandle(hManager);

     if (dwError != ERROR_SUCCESS)
    {
        /* FIXME: Print proper error message */
        ConPrintf(StdErr, L"Error: %lu\n", dwError);
    }

    return nError;
}

static
INT
StartOneService(PCWSTR pszServiceName, DWORD dwArgCount, PCWSTR *lpArgVectors)
{
    SC_HANDLE hManager = NULL;
    SC_HANDLE hService = NULL;
    WCHAR szDisplayName[256];
    DWORD dwLength = ARRAYSIZE(szDisplayName);
    SERVICE_STATUS ServiceStatus;
    DWORD dwError = ERROR_SUCCESS;
    INT nError = 0;

    hManager = OpenSCManagerW(NULL,
                              SERVICES_ACTIVE_DATABASE,
                              SC_MANAGER_ENUMERATE_SERVICE);
    if (hManager == NULL)
    {
        dwError = GetLastError();
        nError = 1;
        goto done;
    }

    hService = OpenServiceW(hManager,
                            pszServiceName,
                            SERVICE_START | SERVICE_QUERY_STATUS);
    if (hService == NULL)
    {
        dwError = GetLastError();
        nError = 1;
        goto done;
    }

    if (!StartServiceW(hService,
                       dwArgCount,
                       lpArgVectors))
    {
        dwError = GetLastError();
        nError = 1;
        goto done;
    }

    if (!GetServiceDisplayNameW(hManager, pszServiceName, szDisplayName, &dwLength))
        StringCchCopyW(szDisplayName, ARRAYSIZE(szDisplayName), pszServiceName);

    PrintMessageStringV(3522, szDisplayName);
    dwError = WaitForServiceStart(hService, &ServiceStatus);
    ConPuts(StdOut, L"\n");
    if (dwError != ERROR_SUCCESS)
    {
        nError = 1;
        goto done;
    }

    if (ServiceStatus.dwCurrentState == SERVICE_RUNNING)
    {
        PrintMessageStringV(3524, szDisplayName);
        goto done;
    }

    nError = 1;
    PrintMessageStringV(3523, szDisplayName);
    if (ServiceStatus.dwWin32ExitCode == ERROR_SERVICE_SPECIFIC_ERROR)
    {
        WCHAR szCode[16];

        StringCchPrintfW(szCode, ARRAYSIZE(szCode), L"%lu", ServiceStatus.dwServiceSpecificExitCode);
        PrintMessageStringV(3547, szCode);
    }
    else if (ServiceStatus.dwWin32ExitCode == NO_ERROR)
    {
        PrintMessageString(3534);
    }
    else
    {
        PrintErrorMessage(ServiceStatus.dwWin32ExitCode);
    }

done:
    if (hService != NULL)
        CloseServiceHandle(hService);

    if (hManager != NULL)
        CloseServiceHandle(hManager);

    if (dwError != ERROR_SUCCESS)
    {
        /* FIXME: Print proper error message */
        ConPrintf(StdErr, L"Error: %lu\n", dwError);
    }

    return nError;
}

static
BOOL
IsSwitch(PCWSTR pszArgument, PCWSTR pszSwitch)
{
    size_t Length = wcslen(pszArgument);

    return Length > 1 && _wcsnicmp(pszArgument, pszSwitch, Length) == 0;
}

INT
cmdStart(INT argc, WCHAR **argv)
{
    PCWSTR pszServiceName = NULL;
    BOOL bYes = FALSE, bNo = FALSE, bHelp = FALSE, bSyntaxError = FALSE;
    INT i, nNames = 0, nServiceArgs = 0;

    for (i = 2; i < argc; i++)
    {
        if (argv[i][0] != L'/')
        {
            nNames++;
            if (nNames == 1)
                pszServiceName = argv[i];
            else if (nNames > 2 || argv[i][0] == UNICODE_NULL)
                bSyntaxError = TRUE;
        }
        else if (IsSwitch(argv[i], L"/yes"))
        {
            bYes = TRUE;
        }
        else if (IsSwitch(argv[i], L"/no"))
        {
            bNo = TRUE;
        }
        else
        {
            if (_wcsicmp(argv[i], L"/help") == 0)
                bHelp = TRUE;
            argv[nServiceArgs++] = argv[i];
        }
    }

    if (bYes && bNo)
    {
        PrintErrorMessage(3510);
        return 2;
    }

    if (pszServiceName == NULL && nServiceArgs == 0)
    {
        return EnumerateRunningServices();
    }

    if (pszServiceName == NULL || bSyntaxError)
    {
        PrintMessageString(4381);
        ConPuts(StdOut, L"\n");
        PrintNetMessage(MSG_START_SYNTAX);
        if (bHelp)
            PrintNetMessage(MSG_START_HELP);
        return 1;
    }

    return StartOneService(pszServiceName, nServiceArgs, (PCWSTR *)argv);
}
