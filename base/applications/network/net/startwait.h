/*
 * PROJECT:     LiberNT net command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wait until a service has started, shared with net_apitest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define START_POLL_INTERVAL     1000
#define START_PROGRESS_TIMEOUT  30000

static
DWORD
WaitForServiceStart(
    SC_HANDLE hService,
    LPSERVICE_STATUS lpStatus)
{
    DWORD dwCheckPoint = 0;
    ULONGLONG ullProgressTime = GetTickCount64();

    for (;;)
    {
        if (!QueryServiceStatus(hService, lpStatus))
            return GetLastError();

        if (lpStatus->dwCurrentState != SERVICE_START_PENDING)
            return ERROR_SUCCESS;

        if (lpStatus->dwCheckPoint > dwCheckPoint)
        {
            dwCheckPoint = lpStatus->dwCheckPoint;
            ullProgressTime = GetTickCount64();
        }
        else if (GetTickCount64() - ullProgressTime > max(lpStatus->dwWaitHint, START_PROGRESS_TIMEOUT))
        {
            return ERROR_SERVICE_REQUEST_TIMEOUT;
        }

        ConPuts(StdOut, L".");
        Sleep(START_POLL_INTERVAL);
    }
}
