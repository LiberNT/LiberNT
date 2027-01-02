/*
 * PROJECT:     ReactOS Local Spooler
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Functions related to Spool Files and printing
 * COPYRIGHT:   Copyright 1998-2020 ReactOS
 */

#include "precomp.h"

BOOL WINAPI
LocalGetSpoolFileInfo(
    HANDLE hPrinter,
    LPWSTR *pSpoolDir,
    LPHANDLE phFile,
    HANDLE hSpoolerProcess,
    HANDLE hAppProcess )
{
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;

    TRACE("LocalGetSpoolFileInfo(%p, %p, %p, %p, %p)\n", hPrinter, pSpoolDir, phFile, hSpoolerProcess, hAppProcess);

    if (!pHandle || pHandle->HandleType != HandleType_Printer)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (!((PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle)->bStartedDoc)
    {
        SetLastError(ERROR_SPL_NO_STARTDOC);
        return FALSE;
    }

    /* TODO: Hand out the spool file of the started document */
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL WINAPI
LocalCommitSpoolData( HANDLE hPrinter, DWORD cbCommit)
{
    FIXME("LocalCommitSpoolData(%p, %lu)\n", hPrinter, cbCommit);
    return FALSE;
}

BOOL WINAPI
LocalCloseSpoolFileHandle( HANDLE hPrinter)
{
    FIXME("LocalCloseSpoolFileHandle(%p)\n", hPrinter);
    return FALSE;
}

