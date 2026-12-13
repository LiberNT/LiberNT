/*
 * PROJECT:     LiberNT Spooler Router
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Printer change notifications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define NOTIFY_INFO_VERSION     2
#define NOTIFY_INFO_CAPACITY    128

typedef enum _NOTIFY_TABLE
{
    TABLE_DWORD = 1,
    TABLE_STRING,
    TABLE_DEVMODE,
    TABLE_TIME,
    TABLE_SECURITYDESCRIPTOR
}
NOTIFY_TABLE;

typedef struct _SPOOLSS_CHANGE
{
    HANDLE hEvent;
    DWORD fdwChange;
    PPRINTER_NOTIFY_INFO pInfo;
    BOOL bDiscarded;
    BOOL bClosing;
}
SPOOLSS_CHANGE;

static const BYTE PrinterFieldTables[] =
{
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_SERVER_NAME
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_PRINTER_NAME
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_SHARE_NAME
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_PORT_NAME
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_DRIVER_NAME
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_COMMENT
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_LOCATION
    TABLE_DEVMODE,              // PRINTER_NOTIFY_FIELD_DEVMODE
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_SEPFILE
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_PRINT_PROCESSOR
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_PARAMETERS
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_DATATYPE
    TABLE_SECURITYDESCRIPTOR,   // PRINTER_NOTIFY_FIELD_SECURITY_DESCRIPTOR
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_ATTRIBUTES
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_PRIORITY
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_DEFAULT_PRIORITY
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_START_TIME
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_UNTIL_TIME
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_STATUS
    TABLE_STRING,               // PRINTER_NOTIFY_FIELD_STATUS_STRING
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_CJOBS
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_AVERAGE_PPM
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_TOTAL_PAGES
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_PAGES_PRINTED
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_TOTAL_BYTES
    TABLE_DWORD,                // PRINTER_NOTIFY_FIELD_BYTES_PRINTED
    TABLE_STRING                // PRINTER_NOTIFY_FIELD_OBJECT_GUID
};

static const BYTE JobFieldTables[] =
{
    TABLE_STRING,               // JOB_NOTIFY_FIELD_PRINTER_NAME
    TABLE_STRING,               // JOB_NOTIFY_FIELD_MACHINE_NAME
    TABLE_STRING,               // JOB_NOTIFY_FIELD_PORT_NAME
    TABLE_STRING,               // JOB_NOTIFY_FIELD_USER_NAME
    TABLE_STRING,               // JOB_NOTIFY_FIELD_NOTIFY_NAME
    TABLE_STRING,               // JOB_NOTIFY_FIELD_DATATYPE
    TABLE_STRING,               // JOB_NOTIFY_FIELD_PRINT_PROCESSOR
    TABLE_STRING,               // JOB_NOTIFY_FIELD_PARAMETERS
    TABLE_STRING,               // JOB_NOTIFY_FIELD_DRIVER_NAME
    TABLE_DEVMODE,              // JOB_NOTIFY_FIELD_DEVMODE
    TABLE_DWORD,                // JOB_NOTIFY_FIELD_STATUS
    TABLE_STRING,               // JOB_NOTIFY_FIELD_STATUS_STRING
    TABLE_SECURITYDESCRIPTOR,   // JOB_NOTIFY_FIELD_SECURITY_DESCRIPTOR
    TABLE_STRING,               // JOB_NOTIFY_FIELD_DOCUMENT
    TABLE_DWORD,                // JOB_NOTIFY_FIELD_PRIORITY
    TABLE_DWORD,                // JOB_NOTIFY_FIELD_POSITION
    TABLE_TIME,                 // JOB_NOTIFY_FIELD_SUBMITTED
    TABLE_DWORD,                // JOB_NOTIFY_FIELD_START_TIME
    TABLE_DWORD,                // JOB_NOTIFY_FIELD_UNTIL_TIME
    TABLE_DWORD,                // JOB_NOTIFY_FIELD_TIME
    TABLE_DWORD,                // JOB_NOTIFY_FIELD_TOTAL_PAGES
    TABLE_DWORD,                // JOB_NOTIFY_FIELD_PAGES_PRINTED
    TABLE_DWORD,                // JOB_NOTIFY_FIELD_TOTAL_BYTES
    TABLE_DWORD                 // JOB_NOTIFY_FIELD_BYTES_PRINTED
};

C_ASSERT(_countof(PrinterFieldTables) == PRINTER_NOTIFY_FIELD_OBJECT_GUID + 1);
C_ASSERT(_countof(JobFieldTables) == JOB_NOTIFY_FIELD_BYTES_PRINTED + 1);

// Print Providers call into this file with their own lock held, so never call a Print Provider while holding this one.
static CRITICAL_SECTION NotifyLock;

void
InitializeNotifications(void)
{
    InitializeCriticalSection(&NotifyLock);
}

static DWORD
_GetFieldTable(WORD wType, WORD wField)
{
    if (wType == PRINTER_NOTIFY_TYPE && wField < _countof(PrinterFieldTables))
        return PrinterFieldTables[wField];

    if (wType == JOB_NOTIFY_TYPE && wField < _countof(JobFieldTables))
        return JobFieldTables[wField];

    return 0;
}

static void
_FreeInfoData(PPRINTER_NOTIFY_INFO_DATA pData)
{
    if (pData->Reserved != TABLE_DWORD && pData->NotifyData.Data.pBuf)
        DllFreeSplMem(pData->NotifyData.Data.pBuf);
}

static void
_ClearInfo(PPRINTER_NOTIFY_INFO pInfo)
{
    DWORD i;

    for (i = 0; i < pInfo->Count; i++)
        _FreeInfoData(&pInfo->aData[i]);

    pInfo->Count = 0;
}

static void
_DiscardInfo(PPRINTER_NOTIFY_INFO pInfo)
{
    _ClearInfo(pInfo);
    pInfo->Flags |= PRINTER_NOTIFY_INFO_DISCARDED;
}

static PPRINTER_NOTIFY_INFO_DATA
_FindInfoData(PPRINTER_NOTIFY_INFO pInfo, PPRINTER_NOTIFY_INFO_DATA pData)
{
    DWORD i;

    for (i = 0; i < pInfo->Count; i++)
    {
        if (pInfo->aData[i].Type == pData->Type && pInfo->aData[i].Field == pData->Field && pInfo->aData[i].Id == pData->Id)
            return &pInfo->aData[i];
    }

    return NULL;
}

static SPOOLSS_CHANGE*
_GetOpenChange(HANDLE hPrinter)
{
    PSPOOLSS_PRINTER_HANDLE pHandle = (PSPOOLSS_PRINTER_HANDLE)hPrinter;

    if (!pHandle || !pHandle->pChange || pHandle->pChange->bClosing)
        return NULL;

    return pHandle->pChange;
}

static void
_FreeChange(PSPOOLSS_PRINTER_HANDLE pHandle)
{
    SPOOLSS_CHANGE* pChange;

    EnterCriticalSection(&NotifyLock);
    pChange = pHandle->pChange;
    ASSERT(pChange);
    ASSERT(pChange->bClosing);
    pHandle->pChange = NULL;
    LeaveCriticalSection(&NotifyLock);

    if (pChange->pInfo)
        RouterFreePrinterNotifyInfo(pChange->pInfo);

    CloseHandle(pChange->hEvent);
    DllFreeSplMem(pChange);
}

PPRINTER_NOTIFY_INFO WINAPI
RouterAllocPrinterNotifyInfo(DWORD cPrinterNotifyInfoData)
{
    PPRINTER_NOTIFY_INFO pInfo;

    if (!cPrinterNotifyInfoData)
        cPrinterNotifyInfoData = NOTIFY_INFO_CAPACITY;

    if (cPrinterNotifyInfoData > (MAXDWORD - FIELD_OFFSET(PRINTER_NOTIFY_INFO, aData)) / sizeof(PRINTER_NOTIFY_INFO_DATA))
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    pInfo = DllAllocSplMem(FIELD_OFFSET(PRINTER_NOTIFY_INFO, aData) + cPrinterNotifyInfoData * sizeof(PRINTER_NOTIFY_INFO_DATA));
    if (!pInfo)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    pInfo->Version = NOTIFY_INFO_VERSION;
    return pInfo;
}

BOOL WINAPI
RouterFreePrinterNotifyInfo(PPRINTER_NOTIFY_INFO pInfo)
{
    if (!pInfo)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    _ClearInfo(pInfo);
    return DllFreeSplMem(pInfo);
}

BOOL WINAPI
AppendPrinterNotifyInfoData(PPRINTER_NOTIFY_INFO pInfoDest, PPRINTER_NOTIFY_INFO_DATA pInfoDataSrc, DWORD fdwFlags)
{
    DWORD dwTable;
    PRINTER_NOTIFY_INFO_DATA Data;
    PPRINTER_NOTIFY_INFO_DATA pExisting = NULL;

    if (!pInfoDataSrc || (pInfoDest->Flags & PRINTER_NOTIFY_INFO_DISCARDED))
    {
        _DiscardInfo(pInfoDest);
        SetLastError(ERROR_OUT_OF_STRUCTURES);
        return FALSE;
    }

    Data = *pInfoDataSrc;
    dwTable = _GetFieldTable(Data.Type, Data.Field);
    if (!Data.Reserved)
        Data.Reserved = dwTable;

    if (!dwTable || Data.Reserved != dwTable)
    {
        _DiscardInfo(pInfoDest);
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (dwTable != TABLE_DWORD && Data.NotifyData.Data.cbBuf)
    {
        Data.NotifyData.Data.pBuf = DllAllocSplMem(Data.NotifyData.Data.cbBuf);
        if (!Data.NotifyData.Data.pBuf)
        {
            _DiscardInfo(pInfoDest);
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }

        CopyMemory(Data.NotifyData.Data.pBuf, pInfoDataSrc->NotifyData.Data.pBuf, Data.NotifyData.Data.cbBuf);
    }
    else if (dwTable != TABLE_DWORD)
    {
        Data.NotifyData.Data.pBuf = NULL;
    }

    if (fdwFlags & PRINTER_NOTIFY_INFO_DATA_COMPACT)
        pExisting = _FindInfoData(pInfoDest, &Data);

    if (pExisting)
    {
        _FreeInfoData(pExisting);
        *pExisting = Data;
    }
    else
    {
        pInfoDest->aData[pInfoDest->Count++] = Data;
    }

    return TRUE;
}

static BOOL
_AppendChangeData(SPOOLSS_CHANGE* pChange, PPRINTER_NOTIFY_INFO_DATA pData)
{
    BOOL bReturnValue = FALSE;

    if (!pChange->pInfo)
    {
        pChange->pInfo = RouterAllocPrinterNotifyInfo(0);
        if (!pChange->pInfo)
        {
            pChange->bDiscarded = TRUE;
            return FALSE;
        }
    }

    if (!pData || pChange->bDiscarded)
    {
        _DiscardInfo(pChange->pInfo);
        bReturnValue = TRUE;
    }
    else if (pChange->pInfo->Count < NOTIFY_INFO_CAPACITY || _FindInfoData(pChange->pInfo, pData))
    {
        bReturnValue = AppendPrinterNotifyInfoData(pChange->pInfo, pData, PRINTER_NOTIFY_INFO_DATA_COMPACT);
    }
    else
    {
        _DiscardInfo(pChange->pInfo);
        SetLastError(ERROR_OUT_OF_STRUCTURES);
    }

    if (pChange->pInfo->Flags & PRINTER_NOTIFY_INFO_DISCARDED)
        pChange->bDiscarded = TRUE;

    return bReturnValue;
}

BOOL WINAPI
PartialReplyPrinterChangeNotification(HANDLE hNotify, PPRINTER_NOTIFY_INFO_DATA pInfoDataSrc)
{
    BOOL bReturnValue = FALSE;
    SPOOLSS_CHANGE* pChange;

    EnterCriticalSection(&NotifyLock);

    pChange = _GetOpenChange(hNotify);
    if (pChange)
        bReturnValue = _AppendChangeData(pChange, pInfoDataSrc);
    else
        SetLastError(ERROR_INVALID_HANDLE);

    LeaveCriticalSection(&NotifyLock);
    return bReturnValue;
}

BOOL WINAPI
ReplyPrinterChangeNotification(HANDLE hNotify, DWORD fdwFlags, PDWORD pdwResult, PVOID pPrinterNotifyInfo)
{
    BOOL bReturnValue = FALSE;
    DWORD i;
    PPRINTER_NOTIFY_INFO pInfo = (PPRINTER_NOTIFY_INFO)pPrinterNotifyInfo;
    SPOOLSS_CHANGE* pChange;

    if (pdwResult)
        *pdwResult = 0;

    EnterCriticalSection(&NotifyLock);

    pChange = _GetOpenChange(hNotify);
    if (pChange)
    {
        if (pInfo && (pInfo->Flags & PRINTER_NOTIFY_INFO_DISCARDED))
            _AppendChangeData(pChange, NULL);

        for (i = 0; pInfo && i < pInfo->Count; i++)
            _AppendChangeData(pChange, &pInfo->aData[i]);

        if (pdwResult && pChange->bDiscarded)
            *pdwResult = PRINTER_NOTIFY_INFO_DISCARDED;

        pChange->fdwChange |= fdwFlags;
        if (pChange->fdwChange || pChange->pInfo)
            bReturnValue = SetEvent(pChange->hEvent);
        else
            bReturnValue = TRUE;
    }
    else
    {
        SetLastError(ERROR_INVALID_HANDLE);
    }

    LeaveCriticalSection(&NotifyLock);
    return bReturnValue;
}

BOOL WINAPI
SpoolerFindFirstPrinterChangeNotification(HANDLE hPrinter, DWORD fdwFilterFlags, DWORD fdwOptions, PVOID pPrinterNotifyOptions, PVOID pvReserved, PVOID pNotificationConfig, PHANDLE phNotify, PHANDLE phEvent)
{
    BOOL bBusy;
    DWORD dwErrorCode;
    DWORD fdwStatus = 0;
    PNOTIFICATION_CONFIG_1 pConfig = (PNOTIFICATION_CONFIG_1)pNotificationConfig;
    PRINTER_NOTIFY_INIT NotifyInit = { sizeof(NotifyInit) };
    PSPOOLSS_PRINTER_HANDLE pHandle = (PSPOOLSS_PRINTER_HANDLE)hPrinter;
    SPOOLSS_CHANGE* pChange;

    TRACE("SpoolerFindFirstPrinterChangeNotification(%p, %lx, %lx, %p, %p, %p, %p, %p)\n", hPrinter, fdwFilterFlags, fdwOptions, pPrinterNotifyOptions, pvReserved, pNotificationConfig, phNotify, phEvent);

    if (!pHandle)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if ((!fdwFilterFlags && !pPrinterNotifyOptions) || !pConfig || pConfig->cbSize < sizeof(NOTIFICATION_CONFIG_1))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* TODO: NOTIFICATION_CONFIG_REGISTER_CALLBACK and NOTIFICATION_CONFIG_ASYNC_CHANNEL */
    if (pConfig->fdwFlags != (NOTIFICATION_CONFIG_CREATE_EVENT | NOTIFICATION_CONFIG_EVENT_TRIGGER) || !pHandle->pPrintProvider->PrintProvider.fpFindFirstPrinterChangeNotification)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }

    pChange = DllAllocSplMem(sizeof(SPOOLSS_CHANGE));
    if (!pChange)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    pChange->hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!pChange->hEvent)
    {
        dwErrorCode = GetLastError();
        DllFreeSplMem(pChange);
        SetLastError(dwErrorCode);
        return FALSE;
    }

    EnterCriticalSection(&NotifyLock);
    bBusy = (pHandle->pChange != NULL);
    if (!bBusy)
        pHandle->pChange = pChange;
    LeaveCriticalSection(&NotifyLock);

    if (bBusy)
    {
        CloseHandle(pChange->hEvent);
        DllFreeSplMem(pChange);
        SetLastError(ERROR_ALREADY_WAITING);
        return FALSE;
    }

    if (!pHandle->pPrintProvider->PrintProvider.fpFindFirstPrinterChangeNotification(pHandle->hPrinter, fdwFilterFlags, fdwOptions, hPrinter, &fdwStatus, pPrinterNotifyOptions, &NotifyInit))
    {
        dwErrorCode = GetLastError();

        EnterCriticalSection(&NotifyLock);
        pChange->bClosing = TRUE;
        LeaveCriticalSection(&NotifyLock);

        _FreeChange(pHandle);
        SetLastError(dwErrorCode);
        return FALSE;
    }

    /* TODO: Poll Print Providers that return PRINTER_NOTIFY_STATUS_POLL */

    if (phNotify)
        *phNotify = hPrinter;

    if (phEvent)
        *phEvent = pChange->hEvent;

    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

BOOL WINAPI
SpoolerRefreshPrinterChangeNotification(HANDLE hPrinter, DWORD dwColor, PPRINTER_NOTIFY_OPTIONS pOptions, PPRINTER_NOTIFY_INFO* ppInfo)
{
    PSPOOLSS_PRINTER_HANDLE pHandle = (PSPOOLSS_PRINTER_HANDLE)hPrinter;
    SPOOLSS_CHANGE* pChange;
    PPRINTER_NOTIFY_INFO pStale = NULL;

    TRACE("SpoolerRefreshPrinterChangeNotification(%p, %lu, %p, %p)\n", hPrinter, dwColor, pOptions, ppInfo);

    if (!ppInfo)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *ppInfo = NULL;

    EnterCriticalSection(&NotifyLock);
    pChange = _GetOpenChange(hPrinter);
    if (pChange)
    {
        pStale = pChange->pInfo;
        pChange->pInfo = NULL;
        pChange->bDiscarded = FALSE;
    }
    LeaveCriticalSection(&NotifyLock);

    if (!pChange)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (pStale)
        RouterFreePrinterNotifyInfo(pStale);

    if (!pHandle->pPrintProvider->PrintProvider.fpRefreshPrinterChangeNotification)
    {
        SetLastError(ERROR_NOT_SUPPORTED);
        return FALSE;
    }

    return pHandle->pPrintProvider->PrintProvider.fpRefreshPrinterChangeNotification(pHandle->hPrinter, dwColor, pOptions, ppInfo);
}

BOOL WINAPI
SpoolerFindNextPrinterChangeNotification(HANDLE hPrinter, LPDWORD pfdwChange, LPVOID pPrinterNotifyOptions, LPVOID* ppPrinterNotifyInfo)
{
    PPRINTER_NOTIFY_INFO pInfo = NULL;
    PPRINTER_NOTIFY_OPTIONS pOptions = (PPRINTER_NOTIFY_OPTIONS)pPrinterNotifyOptions;
    SPOOLSS_CHANGE* pChange;

    TRACE("SpoolerFindNextPrinterChangeNotification(%p, %p, %p, %p)\n", hPrinter, pfdwChange, pPrinterNotifyOptions, ppPrinterNotifyInfo);

    EnterCriticalSection(&NotifyLock);
    pChange = _GetOpenChange(hPrinter);
    if (pChange)
    {
        pInfo = pChange->pInfo;
        *pfdwChange = pChange->fdwChange;
        pChange->pInfo = NULL;
        pChange->fdwChange = 0;
        ResetEvent(pChange->hEvent);
    }
    LeaveCriticalSection(&NotifyLock);

    if (!pChange)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (ppPrinterNotifyInfo && pOptions && (pOptions->Flags & PRINTER_NOTIFY_OPTIONS_REFRESH))
    {
        if (pInfo)
            RouterFreePrinterNotifyInfo(pInfo);

        return SpoolerRefreshPrinterChangeNotification(hPrinter, 0, pOptions, (PPRINTER_NOTIFY_INFO*)ppPrinterNotifyInfo);
    }

    if (ppPrinterNotifyInfo)
        *ppPrinterNotifyInfo = pInfo;
    else if (pInfo)
        RouterFreePrinterNotifyInfo(pInfo);

    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

VOID WINAPI
SpoolerFreePrinterNotifyInfo(PPRINTER_NOTIFY_INFO pInfo)
{
    RouterFreePrinterNotifyInfo(pInfo);
}

BOOL WINAPI
SpoolerFindClosePrinterChangeNotification(HANDLE hPrinter)
{
    PSPOOLSS_PRINTER_HANDLE pHandle = (PSPOOLSS_PRINTER_HANDLE)hPrinter;
    SPOOLSS_CHANGE* pChange;

    TRACE("SpoolerFindClosePrinterChangeNotification(%p)\n", hPrinter);

    EnterCriticalSection(&NotifyLock);
    pChange = _GetOpenChange(hPrinter);
    if (pChange)
        pChange->bClosing = TRUE;
    LeaveCriticalSection(&NotifyLock);

    if (!pChange)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    // Once this returns, the Print Provider does not use our handle for notifications anymore.
    if (pHandle->pPrintProvider->PrintProvider.fpFindClosePrinterChangeNotification)
        pHandle->pPrintProvider->PrintProvider.fpFindClosePrinterChangeNotification(pHandle->hPrinter);

    _FreeChange(pHandle);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}
