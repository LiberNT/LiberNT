/*
 * PROJECT:     LiberNT Spooler API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Printer change notifications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

C_ASSERT(sizeof(WINSPOOL_V2_NOTIFY_OPTIONS) == sizeof(PRINTER_NOTIFY_OPTIONS));
C_ASSERT(sizeof(WINSPOOL_V2_NOTIFY_OPTIONS_TYPE) == sizeof(PRINTER_NOTIFY_OPTIONS_TYPE));
C_ASSERT(sizeof(WINSPOOL_V2_NOTIFY_INFO_DATA) == sizeof(PRINTER_NOTIFY_INFO_DATA));
C_ASSERT(FIELD_OFFSET(WINSPOOL_V2_NOTIFY_INFO_DATA, Data) == FIELD_OFFSET(PRINTER_NOTIFY_INFO_DATA, NotifyData));
C_ASSERT(FIELD_OFFSET(WINSPOOL_V2_NOTIFY_INFO, aData) == FIELD_OFFSET(PRINTER_NOTIFY_INFO, aData));

typedef struct _CHANGE_ENTRY
{
    LIST_ENTRY Entry;
    HANDLE hEvent;                              /** The change notification handle of the application. */
    PSPOOLER_HANDLE pHandle;
}
CHANGE_ENTRY, *PCHANGE_ENTRY;

static LIST_ENTRY ChangeList = { &ChangeList, &ChangeList };

static PCHANGE_ENTRY
_FindChangeByEvent(HANDLE hEvent)
{
    PCHANGE_ENTRY pChange;
    PLIST_ENTRY pEntry;

    for (pEntry = ChangeList.Flink; pEntry != &ChangeList; pEntry = pEntry->Flink)
    {
        pChange = CONTAINING_RECORD(pEntry, CHANGE_ENTRY, Entry);
        if (pChange->hEvent == hEvent)
            return pChange;
    }

    return NULL;
}

static PCHANGE_ENTRY
_FindChangeByPrinter(PSPOOLER_HANDLE pHandle)
{
    PCHANGE_ENTRY pChange;
    PLIST_ENTRY pEntry;

    for (pEntry = ChangeList.Flink; pEntry != &ChangeList; pEntry = pEntry->Flink)
    {
        pChange = CONTAINING_RECORD(pEntry, CHANGE_ENTRY, Entry);
        if (pChange->pHandle == pHandle)
            return pChange;
    }

    return NULL;
}

static void
_FreeChange(PCHANGE_ENTRY pChange)
{
    CloseHandle(pChange->hEvent);
    HeapFree(hProcessHeap, 0, pChange);
}

void
ForgetPrinterChange(PSPOOLER_HANDLE pHandle)
{
    PCHANGE_ENTRY pChange;

    EnterCriticalSection(&rtlCritSec);
    pChange = _FindChangeByPrinter(pHandle);
    if (pChange)
        RemoveEntryList(&pChange->Entry);
    LeaveCriticalSection(&rtlCritSec);

    if (pChange)
        _FreeChange(pChange);
}

static DWORD
_CloseServerChange(HANDLE hPrinter)
{
    DWORD dwErrorCode;

    RpcTryExcept
    {
        dwErrorCode = _RpcFindClosePrinterChangeNotification(hPrinter);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwErrorCode = RpcExceptionCode();
        ERR("_RpcFindClosePrinterChangeNotification failed with exception code %lu!\n", dwErrorCode);
    }
    RpcEndExcept;

    return dwErrorCode;
}

HANDLE WINAPI
FindFirstPrinterChangeNotification(HANDLE hPrinter, DWORD fdwFilter, DWORD fdwOptions, PVOID pPrinterNotifyOptions)
{
    DWORD dwErrorCode;
    DWORD dwEvent = 0;
    PCHANGE_ENTRY pChange;
    PSPOOLER_HANDLE pHandle = (PSPOOLER_HANDLE)hPrinter;

    TRACE("FindFirstPrinterChangeNotification(%p, %lx, %lx, %p)\n", hPrinter, fdwFilter, fdwOptions, pPrinterNotifyOptions);

    if (IntProtectHandle(hPrinter, FALSE))
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return INVALID_HANDLE_VALUE;
    }

    pChange = HeapAlloc(hProcessHeap, HEAP_ZERO_MEMORY, sizeof(CHANGE_ENTRY));
    if (!pChange)
    {
        IntUnprotectHandle(pHandle);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_HANDLE_VALUE;
    }

    RpcTryExcept
    {
        dwErrorCode = _RpcClientFindFirstPrinterChangeNotification(pHandle->hPrinter, fdwFilter, fdwOptions, GetCurrentProcessId(), pPrinterNotifyOptions, &dwEvent);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwErrorCode = RpcExceptionCode();
        ERR("_RpcClientFindFirstPrinterChangeNotification failed with exception code %lu!\n", dwErrorCode);
    }
    RpcEndExcept;

    if (dwErrorCode == ERROR_SUCCESS)
    {
        pChange->hEvent = UlongToHandle(dwEvent);
        pChange->pHandle = pHandle;

        EnterCriticalSection(&rtlCritSec);
        InsertTailList(&ChangeList, &pChange->Entry);
        LeaveCriticalSection(&rtlCritSec);
    }
    else
    {
        HeapFree(hProcessHeap, 0, pChange);
    }

    IntUnprotectHandle(pHandle);
    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS) ? UlongToHandle(dwEvent) : INVALID_HANDLE_VALUE;
}

BOOL WINAPI
FindNextPrinterChangeNotification(HANDLE hChange, PDWORD pdwChange, LPVOID pPrinterNotifyOptions, LPVOID* ppPrinterNotifyInfo)
{
    DWORD dwErrorCode;
    DWORD dwChange = 0;
    PCHANGE_ENTRY pChange;
    PSPOOLER_HANDLE pHandle = NULL;
    WINSPOOL_V2_NOTIFY_INFO* pInfo = NULL;

    TRACE("FindNextPrinterChangeNotification(%p, %p, %p, %p)\n", hChange, pdwChange, pPrinterNotifyOptions, ppPrinterNotifyInfo);

    EnterCriticalSection(&rtlCritSec);
    pChange = _FindChangeByEvent(hChange);
    if (pChange && !IntProtectHandle(pChange->pHandle, FALSE))
        pHandle = pChange->pHandle;
    LeaveCriticalSection(&rtlCritSec);

    if (!pHandle)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    RpcTryExcept
    {
        dwErrorCode = _RpcFindNextPrinterChangeNotification(pHandle->hPrinter, &dwChange, ppPrinterNotifyInfo ? pPrinterNotifyOptions : NULL, &pInfo);
    }
    RpcExcept(EXCEPTION_EXECUTE_HANDLER)
    {
        dwErrorCode = RpcExceptionCode();
        ERR("_RpcFindNextPrinterChangeNotification failed with exception code %lu!\n", dwErrorCode);
    }
    RpcEndExcept;

    IntUnprotectHandle(pHandle);

    if (dwErrorCode == ERROR_SUCCESS)
    {
        if (pdwChange)
            *pdwChange = dwChange;

        if (ppPrinterNotifyInfo)
            *ppPrinterNotifyInfo = pInfo;
        else if (pInfo)
            FreePrinterNotifyInfo((PPRINTER_NOTIFY_INFO)pInfo);
    }

    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

BOOL WINAPI
FindClosePrinterChangeNotification(HANDLE hChange)
{
    DWORD dwErrorCode;
    PCHANGE_ENTRY pChange;
    PSPOOLER_HANDLE pHandle = NULL;

    TRACE("FindClosePrinterChangeNotification(%p)\n", hChange);

    EnterCriticalSection(&rtlCritSec);
    pChange = _FindChangeByEvent(hChange);
    if (pChange && !IntProtectHandle(pChange->pHandle, FALSE))
    {
        pHandle = pChange->pHandle;
        RemoveEntryList(&pChange->Entry);
    }
    LeaveCriticalSection(&rtlCritSec);

    if (!pHandle)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    dwErrorCode = _CloseServerChange(pHandle->hPrinter);
    _FreeChange(pChange);
    IntUnprotectHandle(pHandle);

    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

BOOL WINAPI
FreePrinterNotifyInfo(PPRINTER_NOTIFY_INFO pPrinterNotifyInfo)
{
    DWORD i;
    WINSPOOL_V2_NOTIFY_INFO* pInfo = (WINSPOOL_V2_NOTIFY_INFO*)pPrinterNotifyInfo;

    TRACE("FreePrinterNotifyInfo(%p)\n", pPrinterNotifyInfo);

    if (!pInfo)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    for (i = 0; i < pInfo->Count; i++)
    {
        if (pInfo->aData[i].Reserved != WINSPOOL_TABLE_DWORD && pInfo->aData[i].Data.String.pszString)
            midl_user_free(pInfo->aData[i].Data.String.pszString);
    }

    midl_user_free(pInfo);
    return TRUE;
}
