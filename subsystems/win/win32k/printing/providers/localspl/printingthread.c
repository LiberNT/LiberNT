/*
 * PROJECT:     ReactOS Local Spooler
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Implementation of the Thread that actually performs the printing process
 * COPYRIGHT:   Copyright 2015-2017 Colin Finck (colin@reactos.org)
 */

#include "precomp.h"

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

    if (pJob->dwStatus & JOB_STATUS_DELETING)
    {
        DeleteSpooledJob(pJob);
        return ERROR_SUCCESS;
    }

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
    pJob->pPrinter->pPort->pNextJobToProcess = pJob;

    // Open a handle to the Print Processor.
    hPrintProcessor = pPrintProcessor->pfnOpenPrintProcessor(pwszPrinterPort, &OpenData);
    if (!hPrintProcessor)
    {
        dwErrorCode = GetLastError();
        ERR("OpenPrintProcessor failed with error %lu!\n", dwErrorCode);
        goto Cleanup;
    }

    // Let other functions use the Print Processor as well while it's opened.
    // Published with release ordering: the cancellation handshake relies on
    // this store being visible before the deleting-flag check below, on every
    // architecture.
    InterlockedExchangePointer((PVOID*)&pJob->hPrintProcessor, hPrintProcessor);

    /* If the job was cancelled before printing even started, this is the last
     * checkpoint: the cancelling side publishes JOB_STATUS_DELETING before it
     * looks at the print processor handle, so a cancellation cannot slip
     * through both checkpoints unnoticed. Reclaim the job here, because no
     * port completion will ever be signalled for it. */
    if (pJob->dwStatus & JOB_STATUS_DELETING)
    {
        dwErrorCode = ERROR_PRINT_CANCELLED;
        goto CancelledBeforePrinting;
    }

    /* A job paused before its printing started waits here. Cancellation
     * breaks the wait; resuming lets it print. */
    while ((pJob->dwStatus & (JOB_STATUS_PAUSED | JOB_STATUS_DELETING)) == JOB_STATUS_PAUSED)
        Sleep(100);

    if (pJob->dwStatus & JOB_STATUS_DELETING)
    {
        dwErrorCode = ERROR_PRINT_CANCELLED;
        goto CancelledBeforePrinting;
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
    pJob->dwStatus |= JOB_STATUS_PRINTING;
    NotifyChange(PRINTER_CHANGE_SET_JOB, pJob->pPrinter, 0, pJob, NOTIFY_JOB_STATUS);

    // Print the document.
    // Note that pJob is freed inside this call when the port completes the document,
    // so it may not be accessed anymore without checking that it is still alive.
    if (!pPrintProcessor->pfnPrintDocumentOnPrintProcessor(hPrintProcessor, pwszPrinterAndJob))
    {
        dwErrorCode = GetLastError();
        ERR("PrintDocumentOnPrintProcessor failed with error %lu!\n", dwErrorCode);

        /* When the document never reached the port, no completion is signalled
         * and the job is still ours. Leave it in the queue in the error state
         * instead of letting it appear to print forever: the caller has to be
         * able to tell that no output was produced. */
        if (LookupElementSkiplist(&GlobalJobList, &OpenData.JobId, NULL) == pJob)
        {
            InterlockedAnd((PLONG)&pJob->dwStatus, ~JOB_STATUS_PRINTING);
            InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_ERROR);
        }

        goto Cleanup;
    }

    // Close the Print Processor.
    pPrintProcessor->pfnClosePrintProcessor(hPrintProcessor);
    hPrintProcessor = NULL;

    // Delete the spool file.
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
    if (hPrintProcessor)
    {
        /* The job object keeps a copy of this handle; invalidate it before
         * closing so that no other thread can act on the closed handle. */
        if (LookupElementSkiplist(&GlobalJobList, &OpenData.JobId, NULL) == pJob)
            InterlockedExchangePointer((PVOID*)&pJob->hPrintProcessor, NULL);

        pPrintProcessor->pfnClosePrintProcessor(hPrintProcessor);
    }

    if (pwszPrinterPort)
        DllFreeSplMem(pwszPrinterPort);

    if (pwszPrinterAndJob)
        DllFreeSplMem(pwszPrinterAndJob);

    if (pwszSPLFile)
        DllFreeSplMem(pwszSPLFile);

    return dwErrorCode;

CancelledBeforePrinting:
    pPrintProcessor->pfnClosePrintProcessor(hPrintProcessor);

    // Delete the spool file of the cancelled job.
    pwszSPLFile = DllAllocSplMem(GetJobFilePath(L"SPL", 0, NULL));
    if (pwszSPLFile)
    {
        GetJobFilePath(L"SPL", OpenData.JobId, pwszSPLFile);
        DeleteFileW(pwszSPLFile);
        DllFreeSplMem(pwszSPLFile);
    }

    // Reclaim the job itself; nothing else references it from here on.
    FreeJob(pJob);

    if (pwszPrinterPort)
        DllFreeSplMem(pwszPrinterPort);

    return dwErrorCode;
}
