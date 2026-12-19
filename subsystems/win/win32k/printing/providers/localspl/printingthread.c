/*
 * PROJECT:     ReactOS Local Spooler
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Implementation of the Thread that actually performs the printing process
 * COPYRIGHT:   Copyright 2015-2017 Colin Finck (colin@reactos.org)
 */

#include "precomp.h"

static BOOL
_JobDeleteRequested(PLOCAL_JOB pJob)
{
    BOOL bPinnedForPrinterDeletion;

    if (!InterlockedCompareExchange(&pJob->dwDeleteRequested, 0, 0) &&
        !(InterlockedCompareExchange((PLONG)&pJob->dwStatus, 0, 0) & JOB_STATUS_DELETED))
    {
        return FALSE;
    }

    /* A delete-pending printer keeps jobs visible while a job handle pins
     * them.  Outside printer deletion, an explicit cancellation is not
     * delayed by job handles.  Read the pinning state under PrinterListLock:
     * the lock is the memory-ordering primitive for these fields on weakly
     * ordered architectures. */
    EnterCriticalSection(&PrinterListLock);
    bPinnedForPrinterDeletion = pJob->pPrinter->bDeletePending &&
                                InterlockedCompareExchange(&pJob->dwJobHandleCount, 0, 0);
    LeaveCriticalSection(&PrinterListLock);

    return !bPinnedForPrinterDeletion;
}

static VOID
_ClosePrintProcessorHandle(PLOCAL_JOB pJob, PLOCAL_PRINT_PROCESSOR pPrintProcessor, HANDLE hPrintProcessor)
{
    /* ControlPrintProcessor callers use PrinterListLock to synchronize with
     * this invalidation.  Once the handle is NULL here, no new caller can use
     * it; a caller that already entered the critical section has finished
     * before the handle is closed. */
    EnterCriticalSection(&PrinterListLock);
    InterlockedExchangePointer((PVOID*)&pJob->hPrintProcessor, NULL);
    LeaveCriticalSection(&PrinterListLock);

    pPrintProcessor->pfnClosePrintProcessor(hPrintProcessor);
}

DWORD WINAPI
PrintingThreadProc(PLOCAL_JOB pJob)
{
    const DWORD cchMaxJobIdDigits = 5;              // Job ID is limited to 5 decimal digits, see IS_VALID_JOB_ID
    const WCHAR wszJobAppendix[] = L", Job ";
    const DWORD cchJobAppendix = _countof(wszJobAppendix) - 1;
    const WCHAR wszPortAppendix[] = L", Port";

    DWORD cchPortName;
    DWORD cchPrinterName;
    DWORD dwErrorCode;
    HANDLE hPrintProcessor = NULL;
    PLOCAL_PRINT_PROCESSOR pPrintProcessor = pJob->pPrintProcessor;
    PRINTPROCESSOROPENDATA OpenData;
    PWSTR pwszPrinterAndJob = NULL;
    PWSTR pwszPrinterPort = NULL;
    PWSTR pwszSPLFile = NULL;

    TRACE("PrintingThreadProc(%p)\n", pJob);

    // Prepare the pPrinterName parameter.
    // This is the string for LocalOpenPrinter to open a port (e.g. "LPT1:, Port").
    cchPortName = wcslen(pJob->pPrinter->pPort->pwszName);
    pwszPrinterPort = DllAllocSplMem(cchPortName * sizeof(WCHAR) + sizeof(wszPortAppendix));
    if (!pwszPrinterPort)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed!\n");
        goto Cleanup;
    }

    CopyMemory(pwszPrinterPort, pJob->pPrinter->pPort->pwszName, cchPortName * sizeof(WCHAR));
    CopyMemory(&pwszPrinterPort[cchPortName], wszPortAppendix, sizeof(wszPortAppendix));

    // Prepare the pPrintProcessorOpenData parameter.
    OpenData.JobId = pJob->dwJobID;
    OpenData.pDatatype = pJob->pwszDatatype;
    OpenData.pDevMode = pJob->pDevMode;
    OpenData.pDocumentName = pJob->pwszDocumentName;
    OpenData.pOutputFile = pJob->pwszOutputFile;
    OpenData.pParameters = pJob->pwszPrintProcessorParameters;
    OpenData.pPrinterName = pJob->pPrinter->pwszPrinterName;

    // Associate our job to the port. The next port handle created through LocalOpenPrinter will pick this up.
    // LocalStartDocPrinter needs this information to call StartDocPort of the Print Monitor, but as the parameters
    // for LocalOpenPrinter and LocalStartDocPrinter are fixed, we can only pass over the information this way.
    EnterCriticalSection(&PrinterListLock);
    pJob->pPrinter->pPort->pNextJobToProcess = pJob;
    LeaveCriticalSection(&PrinterListLock);

    // Open a handle to the Print Processor.
    hPrintProcessor = pPrintProcessor->pfnOpenPrintProcessor(pwszPrinterPort, &OpenData);
    if (!hPrintProcessor)
    {
        dwErrorCode = GetLastError();
        ERR("OpenPrintProcessor failed with error %lu!\n", dwErrorCode);
        goto Cleanup;
    }

    // Let other functions use the Print Processor as well while it's opened.
    // The deletion check below pairs with the status publication in LocalSetJob,
    // so a cancellation cannot pass both checkpoints unnoticed.
    // Publish under PrinterListLock: LocalSetJob reads the handle under the same
    // lock, so a cancellation that is ordered after this publication cannot miss
    // it even on weakly ordered architectures.
    EnterCriticalSection(&PrinterListLock);
    InterlockedExchangePointer((PVOID*)&pJob->hPrintProcessor, hPrintProcessor);
    LeaveCriticalSection(&PrinterListLock);

    if (_JobDeleteRequested(pJob))
    {
        dwErrorCode = ERROR_PRINT_CANCELLED;
        goto Cleanup;
    }

    /* A job paused before its printing started waits here. Cancellation
     * breaks the wait; resuming lets it print.  Read the status with an
     * interlocked operation: writers update it interlocked, and a plain load
     * has no ordering guarantees on weakly ordered architectures. */
    while ((InterlockedCompareExchange((PLONG)&pJob->dwStatus, 0, 0) & JOB_STATUS_PAUSED) &&
           !_JobDeleteRequested(pJob))
    {
        Sleep(100);
    }

    if (_JobDeleteRequested(pJob))
    {
        dwErrorCode = ERROR_PRINT_CANCELLED;
        goto Cleanup;
    }

    // Prepare the pDocumentName parameter.
    cchPrinterName = wcslen(OpenData.pPrinterName);
    pwszPrinterAndJob = DllAllocSplMem((cchPrinterName + cchJobAppendix + cchMaxJobIdDigits + 1) * sizeof(WCHAR));
    if (!pwszPrinterAndJob)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed!\n");
        goto Cleanup;
    }

    CopyMemory(pwszPrinterAndJob, OpenData.pPrinterName, cchPrinterName * sizeof(WCHAR));
    CopyMemory(&pwszPrinterAndJob[cchPrinterName], wszJobAppendix, cchJobAppendix * sizeof(WCHAR));
    _ultow(OpenData.JobId, &pwszPrinterAndJob[cchPrinterName + cchJobAppendix], 10);

    // Printing starts here.
    InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_PRINTING);
    NotifyChange(PRINTER_CHANGE_SET_JOB, pJob->pPrinter, 0, pJob, NOTIFY_JOB_STATUS);

    // Print the document. The port monitor may complete and remove the job
    // from the queue inside this call; the printing thread reference keeps the
    // object itself alive until the end of this procedure.
    if (!pPrintProcessor->pfnPrintDocumentOnPrintProcessor(hPrintProcessor, pwszPrinterAndJob))
    {
        dwErrorCode = GetLastError();
        ERR("PrintDocumentOnPrintProcessor failed with error %lu!\n", dwErrorCode);

        if (!_JobDeleteRequested(pJob))
        {
            /* When the document never reached the port, no completion is
             * signalled and the job is still ours. Leave it in the queue in
             * the error state instead of letting it appear to print forever. */
            EnterCriticalSection(&PrinterListLock);
            if (pJob->bInJobLists)
            {
                InterlockedAnd((PLONG)&pJob->dwStatus, ~JOB_STATUS_PRINTING);
                InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_ERROR);
            }
            LeaveCriticalSection(&PrinterListLock);
        }

        goto Cleanup;
    }

    InterlockedAnd((PLONG)&pJob->dwStatus, ~JOB_STATUS_PRINTING);

    // Delete the spool file. If the monitor already completed the job, this
    // deletion has no effect because removing the job deletes both artifacts.
    pwszSPLFile = DllAllocSplMem(GetJobFilePath(L"SPL", 0, NULL));
    if (!pwszSPLFile)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed!\n");
        goto Cleanup;
    }

    GetJobFilePath(L"SPL", OpenData.JobId, pwszSPLFile);
    DeleteFileW(pwszSPLFile);

    // We were successful!
    dwErrorCode = ERROR_SUCCESS;

Cleanup:
    /* Do not leave a dangling handoff behind when the print processor never
     * reached StartDocPrinter for this job. */
    EnterCriticalSection(&PrinterListLock);
    if (pJob->pPrinter->pPort->pNextJobToProcess == pJob)
        pJob->pPrinter->pPort->pNextJobToProcess = NULL;
    LeaveCriticalSection(&PrinterListLock);

    if (hPrintProcessor)
        _ClosePrintProcessorHandle(pJob, pPrintProcessor, hPrintProcessor);

    /* A cancelled job receives no completion notification when cancellation
     * happens before the port is reached, and some monitors do not report one
     * for an incomplete document. Reclaim those jobs here. */
    if (_JobDeleteRequested(pJob))
        RemoveJob(pJob);

    if (pwszPrinterPort)
        DllFreeSplMem(pwszPrinterPort);

    if (pwszPrinterAndJob)
        DllFreeSplMem(pwszPrinterAndJob);

    if (pwszSPLFile)
        DllFreeSplMem(pwszSPLFile);

    ReleaseJob(pJob);
    return dwErrorCode;
}
