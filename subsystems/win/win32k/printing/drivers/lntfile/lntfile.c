/*
 * PROJECT:     LiberNT Print to File printer driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User-mode printer graphics DLL
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winddi.h>

#include "lntfile.h"

BOOL APIENTRY
DrvQueryDriverInfo(DWORD dwMode, PVOID pBuffer, DWORD cbBuf, PDWORD pcbNeeded)
{
    if (dwMode != DRVQUERY_USERMODE || !pcbNeeded)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *pcbNeeded = sizeof(DWORD);
    if (!pBuffer || cbBuf < sizeof(DWORD))
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    *(PDWORD)pBuffer = TRUE;
    return TRUE;
}

BOOL APIENTRY
DrvEnableDriver(ULONG iEngineVersion, ULONG cj, PDRVENABLEDATA pded)
{
    UNREFERENCED_PARAMETER(iEngineVersion);
    UNREFERENCED_PARAMETER(cj);
    UNREFERENCED_PARAMETER(pded);

    /* TODO: the DDI entry points for the user-mode printer driver path */
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}
