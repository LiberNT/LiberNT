/*
 * PROJECT:     ReactOS Standard Print Processor
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Printing a job with RAW datatype
 * COPYRIGHT:   Copyright 2015 Colin Finck (colin@reactos.org)
 */

#include "precomp.h"

/**
 * @name PrintRawJob
 *
 * @param pHandle
 * Pointer to a WINPRINT_HANDLE structure containing information about this job.
 *
 * @param pwszPrinterAndJob
 * String in the format "Printer, Job N" that is passed to OpenPrinterW to read from the spooled print job.
 *
 * @return
 * An error code indicating success or failure.
 */
DWORD
PrintRawJob(PWINPRINT_HANDLE pHandle, PWSTR pwszPrinterAndJob)
{
    // Use a read buffer of 256 KB size like Windows does.
    const DWORD cbReadBuffer = 262144;

    BOOL bStartedDoc = FALSE;
    DOC_INFO_1W DocInfo1;
    DWORD cbRead;
    DWORD cbWritten;
    DWORD dwErrorCode;
    HANDLE hPrintJob = NULL;
    HANDLE hPrintMonitor = NULL;
    PBYTE pBuffer = NULL;

    // Open the spooled job to read from it.
    if (!OpenPrinterW(pwszPrinterAndJob, &hPrintJob, NULL))
    {
        dwErrorCode = GetLastError();
        ERR("OpenPrinterW failed for \"%S\" with error %lu!\n", pwszPrinterAndJob, GetLastError());
        goto Cleanup;
    }

    // Open a Print Monitor handle to write to it.
    if (!OpenPrinterW(pHandle->pwszPrinterPort, &hPrintMonitor, NULL))
    {
        dwErrorCode = GetLastError();
        ERR("OpenPrinterW failed for \"%S\" with error %lu!\n", pHandle->pwszPrinterPort, GetLastError());
        goto Cleanup;
    }

    // Fill the Document Information.
    DocInfo1.pDatatype = pHandle->pwszDatatype;
    DocInfo1.pDocName = pHandle->pwszDocumentName;
    DocInfo1.pOutputFile = pHandle->pwszOutputFile;

    // Tell the Print Monitor that we're starting a new document.
    if (!StartDocPrinterW(hPrintMonitor, 1, (PBYTE)&DocInfo1))
    {
        dwErrorCode = GetLastError();
        ERR("StartDocPrinterW failed with error %lu!\n", GetLastError());
        goto Cleanup;
    }

    bStartedDoc = TRUE;

    // Allocate a read buffer on the heap. This would easily exceed the stack size.
    pBuffer = DllAllocSplMem(cbReadBuffer);
    if (!pBuffer)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed with error %lu!\n", GetLastError());
        goto Cleanup;
    }

    // Loop as long as data is available.
    while (ReadPrinter(hPrintJob, pBuffer, cbReadBuffer, &cbRead) && cbRead)
    {
        // A cancellation through ControlPrintProcessor stops the job at the
        // next chunk boundary. The output written so far is an incomplete
        // document, which is exactly what a cancelled job must leave behind.
        if (pHandle->lCancelled)
        {
            dwErrorCode = ERROR_PRINT_CANCELLED;
            goto Cleanup;
        }

        // A paused job waits here; cancellation still breaks out of the wait.
        while (pHandle->lPaused && !pHandle->lCancelled)
            Sleep(100);

        if (pHandle->lCancelled)
        {
            dwErrorCode = ERROR_PRINT_CANCELLED;
            goto Cleanup;
        }

        // Write it to the Print Monitor.
        if (!WritePrinter(hPrintMonitor, pBuffer, cbRead, &cbWritten) || cbWritten != cbRead)
        {
            dwErrorCode = GetLastError();
            if (dwErrorCode == ERROR_SUCCESS)
                dwErrorCode = ERROR_WRITE_FAULT;
            goto Cleanup;
        }
    }

    if (pHandle->lCancelled)
    {
        dwErrorCode = ERROR_PRINT_CANCELLED;
        goto Cleanup;
    }

    dwErrorCode = ERROR_SUCCESS;

Cleanup:
    if (pBuffer)
        DllFreeSplMem(pBuffer);

    /* Close the spooled job before ending the document at the monitor: the
     * end of the document reclaims the job object together with its spool
     * files, and the spool file cannot be deleted while this handle still
     * keeps it open. */
    if (hPrintJob)
        ClosePrinter(hPrintJob);

    if (bStartedDoc && !EndDocPrinter(hPrintMonitor) && dwErrorCode == ERROR_SUCCESS)
        dwErrorCode = GetLastError();

    if (hPrintMonitor)
        ClosePrinter(hPrintMonitor);

    return dwErrorCode;
}
