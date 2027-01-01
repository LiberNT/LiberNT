/*
 * PROJECT:     ReactOS Print Spooler Service
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Functions related to Print Monitors
 * COPYRIGHT:   Copyright 2015-2018 Colin Finck (colin@reactos.org)
 */

#include "precomp.h"
#include <marshalling/monitors.h>

DWORD
_RpcAddMonitor(WINSPOOL_HANDLE pName, WINSPOOL_MONITOR_CONTAINER* pMonitorContainer)
{
    DWORD dwErrorCode;

    dwErrorCode = RpcImpersonateClient(NULL);
    if (dwErrorCode != ERROR_SUCCESS)
    {
        ERR("RpcImpersonateClient failed with error %lu!\n", dwErrorCode);
        return dwErrorCode;
    }

    if (!AddMonitorW(pName, pMonitorContainer->Level, (PBYTE)pMonitorContainer->MonitorInfo.pMonitorInfo2))
        dwErrorCode = GetLastError();

    RpcRevertToSelf();
    return dwErrorCode;
}

DWORD
_RpcDeleteMonitor(WINSPOOL_HANDLE pName, WCHAR* pEnvironment, WCHAR* pMonitorName)
{
    DWORD dwErrorCode;

    dwErrorCode = RpcImpersonateClient(NULL);
    if (dwErrorCode != ERROR_SUCCESS)
    {
        ERR("RpcImpersonateClient failed with error %lu!\n", dwErrorCode);
        return dwErrorCode;
    }

    if (!DeleteMonitorW( pName, pEnvironment, pMonitorName ))
        dwErrorCode = GetLastError();

    RpcRevertToSelf();
    return dwErrorCode;
}

DWORD
_RpcEnumMonitors(WINSPOOL_HANDLE pName, DWORD Level, BYTE* pMonitor, DWORD cbBuf, DWORD* pcbNeeded, DWORD* pcReturned)
{
    const DWORD cbAlign = (DWORD)sizeof(ULONG_PTR);
    DWORD dwErrorCode;
    DWORD cbAlignedBuf;
    PBYTE pMonitorAligned;

    if (!pcbNeeded || !pcReturned)
        return ERROR_INVALID_PARAMETER;

    if (Level < 1 || Level > 2)
        return ERROR_INVALID_LEVEL;

    *pcbNeeded = 0;
    *pcReturned = 0;

    dwErrorCode = RpcImpersonateClient(NULL);
    if (dwErrorCode != ERROR_SUCCESS)
    {
        ERR("RpcImpersonateClient failed with error %lu!\n", dwErrorCode);
        return dwErrorCode;
    }

    cbAlignedBuf = cbBuf - (cbBuf % cbAlign);
    if (pMonitor && ((ULONG_PTR)pMonitor % cbAlign) != 0)
    {
        pMonitorAligned = cbAlignedBuf ? (PBYTE)DllAllocSplMem(cbAlignedBuf) : NULL;
        if (cbAlignedBuf && !pMonitorAligned)
        {
            RpcRevertToSelf();
            return ERROR_NOT_ENOUGH_MEMORY;
        }
    }
    else
    {
        pMonitorAligned = pMonitor;
    }

    if (EnumMonitorsW(pName, Level, pMonitorAligned, cbAlignedBuf, pcbNeeded, pcReturned))
    {
        ASSERT(Level >= 1 && Level <= 2);
        if (*pcReturned > 0 &&
            (!pMonitorAligned ||
             *pcReturned > cbAlignedBuf / pMonitorInfoMarshalling[Level]->cbStructureSize ||
             !MarshallDownStructuresArray(pMonitorAligned,
                                          *pcReturned,
                                          pMonitorInfoMarshalling[Level]->pInfo,
                                          pMonitorInfoMarshalling[Level]->cbStructureSize,
                                          TRUE)))
        {
            dwErrorCode = GetLastError();
            if (dwErrorCode == ERROR_SUCCESS)
                dwErrorCode = ERROR_INVALID_DATA;
            *pcReturned = 0;
        }
    }
    else
    {
        dwErrorCode = GetLastError();
        if (dwErrorCode == ERROR_SUCCESS)
            dwErrorCode = ERROR_GEN_FAILURE;
        *pcReturned = 0;
    }

    RpcRevertToSelf();

    if (pMonitorAligned && pMonitorAligned != pMonitor)
    {
        if (dwErrorCode == ERROR_SUCCESS && cbAlignedBuf != 0)
            CopyMemory(pMonitor, pMonitorAligned, cbAlignedBuf);
        DllFreeSplMem(pMonitorAligned);
    }

    if (*pcbNeeded % cbAlign)
    {
        DWORD cbPad = cbAlign - (*pcbNeeded % cbAlign);
        if (*pcbNeeded <= MAXDWORD - cbPad)
        {
            *pcbNeeded += cbPad;
        }
        else
        {
            *pcbNeeded = 0;
            *pcReturned = 0;
            dwErrorCode = ERROR_ARITHMETIC_OVERFLOW;
        }
    }

    return dwErrorCode;
}
