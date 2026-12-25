/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS net command
 * FILE:            base/applications/network/net/cmdStart.c
 * PURPOSE:
 *
 * PROGRAMMERS:     Magnus Olsen (greatlord@reactos.org)
 */

#include "net.h"

#define START_POLL_INTERVAL     1000
#define START_PROGRESS_TIMEOUT  30000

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
DWORD
WaitForServiceStart(
    SC_HANDLE hService,
    LPSERVICE_STATUS lpStatus)
{
    DWORD dwCheckPoint = 0, dwWaitHint = 0;
    DWORD dwProgressTime = GetTickCount();

    for (;;)
    {
        if (!QueryServiceStatus(hService, lpStatus))
            return GetLastError();

        if (lpStatus->dwCurrentState != SERVICE_START_PENDING)
            return ERROR_SUCCESS;

        if (lpStatus->dwCheckPoint != dwCheckPoint || lpStatus->dwWaitHint != dwWaitHint)
        {
            dwCheckPoint = lpStatus->dwCheckPoint;
            dwWaitHint = lpStatus->dwWaitHint;
            dwProgressTime = GetTickCount();
        }
        else if (GetTickCount() - dwProgressTime > max(dwWaitHint, START_PROGRESS_TIMEOUT))
        {
            return ERROR_SERVICE_REQUEST_TIMEOUT;
        }

        ConPuts(StdOut, L".");
        Sleep(START_POLL_INTERVAL);
    }
}

/* Start the service argv[2] */
static
INT
StartOneService(INT argc, WCHAR **argv)
{
    SC_HANDLE hManager = NULL;
    SC_HANDLE hService = NULL;
    LPCWSTR *lpArgVectors = NULL;
    WCHAR szDisplayName[256];
    DWORD dwLength = ARRAYSIZE(szDisplayName);
    SERVICE_STATUS ServiceStatus;
    DWORD dwError = ERROR_SUCCESS;
    INT nError = 0;
    INT i;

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
                            argv[2],
                            SERVICE_START | SERVICE_QUERY_STATUS);
    if (hService == NULL)
    {
        dwError = GetLastError();
        nError = 1;
        goto done;
    }

    lpArgVectors = HeapAlloc(GetProcessHeap(),
                             0,
                             (argc - 2) * sizeof(LPCWSTR));
    if (lpArgVectors == NULL)
    {
        dwError = GetLastError();
        nError = 1;
        goto done;
    }

    for (i = 2; i < argc; i++)
    {
        lpArgVectors[i - 2] = argv[i];
    }

    if (!StartServiceW(hService,
                       (DWORD)argc - 2,
                       lpArgVectors))
    {
        dwError = GetLastError();
        nError = 1;
        goto done;
    }

    if (!GetServiceDisplayNameW(hManager, argv[2], szDisplayName, &dwLength))
        StringCchCopyW(szDisplayName, ARRAYSIZE(szDisplayName), argv[2]);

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
    if (lpArgVectors != NULL)
        HeapFree(GetProcessHeap(), 0, (LPVOID)lpArgVectors);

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

INT
cmdStart(INT argc, WCHAR **argv)
{
    INT i;

    if (argc == 2)
    {
        return EnumerateRunningServices();
    }

    for (i = 2; i < argc; i++)
    {
        if (_wcsicmp(argv[i], L"/help") == 0)
        {
            PrintMessageString(4381);
            ConPuts(StdOut, L"\n");
            PrintNetMessage(MSG_START_SYNTAX);
            PrintNetMessage(MSG_START_HELP);
            return 1;
        }
    }

    return StartOneService(argc, argv);
}
