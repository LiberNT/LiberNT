/*
 * PROJECT:     LiberNT Local Spooler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Job state ownership and waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "jobstate.h"

typedef struct _LNT_JOB_WITH_STATE
{
    LOCAL_JOB Job;
    HANDLE StateChange;
}
LNT_JOB_WITH_STATE, *PLNT_JOB_WITH_STATE;

static CRITICAL_SECTION LntJobStateLock;

VOID
LntInitializeJobState(VOID)
{
    InitializeCriticalSection(&LntJobStateLock);
}

VOID
LntEnterJobStateLock(VOID)
{
    EnterCriticalSection(&LntJobStateLock);
}

VOID
LntLeaveJobStateLock(VOID)
{
    LeaveCriticalSection(&LntJobStateLock);
}

PLOCAL_JOB
LntAllocateJobWithState(VOID)
{
    PLNT_JOB_WITH_STATE pJobWithState = DllAllocSplMem(sizeof(LNT_JOB_WITH_STATE));
    DWORD dwErrorCode;

    if (!pJobWithState)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    pJobWithState->StateChange = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!pJobWithState->StateChange)
    {
        dwErrorCode = GetLastError();
        DllFreeSplMem(pJobWithState);
        SetLastError(dwErrorCode);
        return NULL;
    }

    return &pJobWithState->Job;
}

VOID
LntFreeJobWithState(PLOCAL_JOB pJob)
{
    PLNT_JOB_WITH_STATE pJobWithState = (PLNT_JOB_WITH_STATE)pJob;

    if (pJobWithState->StateChange)
        CloseHandle(pJobWithState->StateChange);

    DllFreeSplMem(pJobWithState);
}

static VOID
LntSignalJobState(PLOCAL_JOB pJob)
{
    PLNT_JOB_WITH_STATE pJobWithState = (PLNT_JOB_WITH_STATE)pJob;

    SetEvent(pJobWithState->StateChange);
}

BOOL
LntControlJobState(PLOCAL_JOB pJob, DWORD dwCommand)
{
    HANDLE hPrintProcessor;
    LONG lPreviousStatus;

    if (dwCommand == JOB_CONTROL_CANCEL || dwCommand == JOB_CONTROL_DELETE)
    {
        lPreviousStatus = InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_DELETING);
        LntSignalJobState(pJob);
        if (!(lPreviousStatus & JOB_STATUS_DELETING))
            NotifyChange(PRINTER_CHANGE_SET_JOB, pJob->pPrinter, 0, pJob, NOTIFY_JOB_STATUS);

        hPrintProcessor = InterlockedCompareExchangePointer((PVOID*)&pJob->hPrintProcessor, NULL, NULL);
        if (hPrintProcessor)
            pJob->pPrintProcessor->pfnControlPrintProcessor(hPrintProcessor, JOB_CONTROL_CANCEL);

        return TRUE;
    }

    if (dwCommand == JOB_CONTROL_PAUSE || dwCommand == JOB_CONTROL_RESUME)
    {
        if (dwCommand == JOB_CONTROL_PAUSE)
        {
            lPreviousStatus = InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_PAUSED);
        }
        else
        {
            lPreviousStatus = InterlockedAnd((PLONG)&pJob->dwStatus, ~JOB_STATUS_PAUSED);
            LntSignalJobState(pJob);
        }

        if ((dwCommand == JOB_CONTROL_PAUSE && !(lPreviousStatus & JOB_STATUS_PAUSED)) ||
            (dwCommand == JOB_CONTROL_RESUME && (lPreviousStatus & JOB_STATUS_PAUSED)))
        {
            NotifyChange(PRINTER_CHANGE_SET_JOB, pJob->pPrinter, 0, pJob, NOTIFY_JOB_STATUS);
        }

        hPrintProcessor = InterlockedCompareExchangePointer((PVOID*)&pJob->hPrintProcessor, NULL, NULL);
        if (hPrintProcessor)
            pJob->pPrintProcessor->pfnControlPrintProcessor(hPrintProcessor, dwCommand);

        return TRUE;
    }

    return FALSE;
}

BOOL
LntWaitWhileJobPaused(PLOCAL_JOB pJob)
{
    PLNT_JOB_WITH_STATE pJobWithState = (PLNT_JOB_WITH_STATE)pJob;

    while ((InterlockedCompareExchange((PLONG)&pJob->dwStatus, 0, 0) &
            (JOB_STATUS_PAUSED | JOB_STATUS_DELETING)) == JOB_STATUS_PAUSED)
    {
        WaitForSingleObject(pJobWithState->StateChange, INFINITE);
    }

    return (InterlockedCompareExchange((PLONG)&pJob->dwStatus, 0, 0) & JOB_STATUS_DELETING) != 0;
}

BOOL
LntJobIsDeleting(PLOCAL_JOB pJob)
{
    return (InterlockedCompareExchange((PLONG)&pJob->dwStatus, 0, 0) & JOB_STATUS_DELETING) != 0;
}

VOID
LntPublishJobPrintProcessor(PLOCAL_JOB pJob, HANDLE hPrintProcessor)
{
    InterlockedExchangePointer((PVOID*)&pJob->hPrintProcessor, hPrintProcessor);
}

VOID
LntWithdrawJobPrintProcessor(PLOCAL_JOB pJob, DWORD dwJobId)
{
    LntEnterJobStateLock();
    if (LookupElementSkiplist(&GlobalJobList, &dwJobId, NULL) == pJob)
        InterlockedExchangePointer((PVOID*)&pJob->hPrintProcessor, NULL);
    LntLeaveJobStateLock();
}

DWORD
LntMarkJobPrinting(PLOCAL_JOB pJob)
{
    LONG lStatus;

    for (;;)
    {
        lStatus = InterlockedCompareExchange((PLONG)&pJob->dwStatus, 0, 0);
        if (lStatus & JOB_STATUS_DELETING)
            return JOB_STATUS_DELETING;

        if (lStatus & JOB_STATUS_PAUSED)
            return JOB_STATUS_PAUSED;

        if (InterlockedCompareExchange((PLONG)&pJob->dwStatus,
                                       lStatus | JOB_STATUS_PRINTING,
                                       lStatus) == lStatus)
        {
            break;
        }
    }

    NotifyChange(PRINTER_CHANGE_SET_JOB, pJob->pPrinter, 0, pJob, NOTIFY_JOB_STATUS);
    return 0;
}

VOID
LntMarkJobPrintError(PLOCAL_JOB pJob, DWORD dwJobId)
{
    LntEnterJobStateLock();
    if (LookupElementSkiplist(&GlobalJobList, &dwJobId, NULL) == pJob)
    {
        InterlockedAnd((PLONG)&pJob->dwStatus, ~JOB_STATUS_PRINTING);
        InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_ERROR);
    }
    LntLeaveJobStateLock();
}

DWORD
LntCancelJobBeforePrinting(PLOCAL_JOB pJob, HANDLE hPrintProcessor, PWSTR pwszPrinterPort, DWORD dwJobId)
{
    PLOCAL_PRINT_PROCESSOR pPrintProcessor = pJob->pPrintProcessor;
    PWSTR pwszSPLFile;

    LntEnterJobStateLock();

    InterlockedCompareExchangePointer((PVOID*)&pJob->pPrinter->pPort->pNextJobToProcess, NULL, pJob);
    LntWithdrawJobPrintProcessor(pJob, dwJobId);
    pPrintProcessor->pfnClosePrintProcessor(hPrintProcessor);

    pwszSPLFile = DllAllocSplMem(GetJobFilePath(L"SPL", 0, NULL));
    if (pwszSPLFile)
    {
        GetJobFilePath(L"SPL", dwJobId, pwszSPLFile);
        DeleteFileW(pwszSPLFile);
        DllFreeSplMem(pwszSPLFile);
    }

    FreeJob(pJob);

    if (pwszPrinterPort)
        DllFreeSplMem(pwszPrinterPort);

    LntLeaveJobStateLock();

    return ERROR_PRINT_CANCELLED;
}

VOID
LntDeleteSpooledJob(PLOCAL_JOB pJob)
{
    WCHAR wszFullPath[MAX_PATH];

    GetJobFilePath(L"SPL", pJob->dwJobID, wszFullPath);
    DeleteFileW(wszFullPath);

    FreeJob(pJob);
}

VOID
LntMarkJobDeleted(PLOCAL_JOB pJob)
{
    InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_DELETED);
    NotifyChange(PRINTER_CHANGE_DELETE_JOB | PRINTER_CHANGE_SET_PRINTER, pJob->pPrinter, NOTIFY_JOB_COUNT, pJob, NOTIFY_JOB_STATUS);
}
