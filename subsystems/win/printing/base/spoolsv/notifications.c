/*
 * PROJECT:     ReactOS Print Spooler Service
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Functions related to Printer Configuration Data
 * COPYRIGHT:   Copyright 2015 Colin Finck (colin@reactos.org)
 */

#include "precomp.h"

C_ASSERT(sizeof(WINSPOOL_V2_NOTIFY_OPTIONS) == sizeof(PRINTER_NOTIFY_OPTIONS));
C_ASSERT(sizeof(WINSPOOL_V2_NOTIFY_OPTIONS_TYPE) == sizeof(PRINTER_NOTIFY_OPTIONS_TYPE));
C_ASSERT(sizeof(WINSPOOL_V2_NOTIFY_INFO_DATA) == sizeof(PRINTER_NOTIFY_INFO_DATA));
C_ASSERT(FIELD_OFFSET(WINSPOOL_V2_NOTIFY_INFO_DATA, Data) == FIELD_OFFSET(PRINTER_NOTIFY_INFO_DATA, NotifyData));
C_ASSERT(FIELD_OFFSET(WINSPOOL_V2_NOTIFY_INFO, aData) == FIELD_OFFSET(PRINTER_NOTIFY_INFO, aData));

DWORD
_RpcClientFindFirstPrinterChangeNotification(WINSPOOL_PRINTER_HANDLE hPrinter, DWORD fdwFlags, DWORD fdwOptions, DWORD dwProcessId, WINSPOOL_V2_NOTIFY_OPTIONS* pOptions, DWORD* pdwEvent)
{
    DWORD dwErrorCode;
    HANDLE hClientEvent;
    HANDLE hClientProcess;
    HANDLE hEvent;
    NOTIFICATION_CONFIG_1 Config = { sizeof(Config), NOTIFICATION_CONFIG_CREATE_EVENT | NOTIFICATION_CONFIG_EVENT_TRIGGER };

    *pdwEvent = 0;

    dwErrorCode = RpcImpersonateClient(NULL);
    if (dwErrorCode != ERROR_SUCCESS)
    {
        ERR("RpcImpersonateClient failed with error %lu!\n", dwErrorCode);
        return dwErrorCode;
    }

    hClientProcess = OpenProcess(PROCESS_DUP_HANDLE, FALSE, dwProcessId);
    if (!hClientProcess)
    {
        dwErrorCode = GetLastError();
        RpcRevertToSelf();
        return dwErrorCode;
    }

    if (!SpoolerFindFirstPrinterChangeNotification(hPrinter, fdwFlags, fdwOptions, pOptions, NULL, &Config, NULL, &hEvent))
    {
        dwErrorCode = GetLastError();
    }
    else if (DuplicateHandle(GetCurrentProcess(), hEvent, hClientProcess, &hClientEvent, 0, FALSE, DUPLICATE_SAME_ACCESS))
    {
        *pdwEvent = HandleToUlong(hClientEvent);
    }
    else
    {
        dwErrorCode = GetLastError();
        SpoolerFindClosePrinterChangeNotification(hPrinter);
    }

    CloseHandle(hClientProcess);
    RpcRevertToSelf();
    return dwErrorCode;
}

DWORD
_RpcFindClosePrinterChangeNotification(WINSPOOL_PRINTER_HANDLE hPrinter)
{
    DWORD dwErrorCode;

    dwErrorCode = RpcImpersonateClient(NULL);
    if (dwErrorCode != ERROR_SUCCESS)
    {
        ERR("RpcImpersonateClient failed with error %lu!\n", dwErrorCode);
        return dwErrorCode;
    }

    if (!SpoolerFindClosePrinterChangeNotification(hPrinter))
        dwErrorCode = GetLastError();

    RpcRevertToSelf();
    return dwErrorCode;
}

DWORD
_RpcFindNextPrinterChangeNotification(WINSPOOL_PRINTER_HANDLE hPrinter, DWORD* pdwChange, WINSPOOL_V2_NOTIFY_OPTIONS* pOptions, WINSPOOL_V2_NOTIFY_INFO** ppInfo)
{
    DWORD dwErrorCode;

    *pdwChange = 0;
    *ppInfo = NULL;

    dwErrorCode = RpcImpersonateClient(NULL);
    if (dwErrorCode != ERROR_SUCCESS)
    {
        ERR("RpcImpersonateClient failed with error %lu!\n", dwErrorCode);
        return dwErrorCode;
    }

    if (!SpoolerFindNextPrinterChangeNotification(hPrinter, pdwChange, pOptions, (PVOID*)ppInfo))
        dwErrorCode = GetLastError();

    RpcRevertToSelf();
    return dwErrorCode;
}

DWORD
_RpcRemoteFindFirstPrinterChangeNotification(WINSPOOL_PRINTER_HANDLE hPrinter, DWORD fdwFlags, DWORD fdwOptions, WCHAR* pszLocalMachine, DWORD dwPrinterLocal, DWORD cbBuffer, BYTE* pBuffer)
{
    UNIMPLEMENTED;
    return ERROR_INVALID_FUNCTION;
}

DWORD
_RpcRemoteFindFirstPrinterChangeNotificationEx(WINSPOOL_PRINTER_HANDLE hPrinter, DWORD fdwFlags, DWORD fdwOptions, WCHAR* pszLocalMachine, DWORD dwPrinterLocal, WINSPOOL_V2_NOTIFY_OPTIONS* pOptions)
{
    UNIMPLEMENTED;
    return ERROR_INVALID_FUNCTION;
}

DWORD
_RpcReplyClosePrinter(WINSPOOL_PRINTER_HANDLE* phNotify)
{
    UNIMPLEMENTED;
    return ERROR_INVALID_FUNCTION;
}

DWORD
_RpcReplyOpenPrinter(WINSPOOL_HANDLE pMachine, WINSPOOL_PRINTER_HANDLE* phPrinterNotify, DWORD dwPrinterRemote, DWORD dwType, DWORD cbBuffer, BYTE* pBuffer)
{
    UNIMPLEMENTED;
    return ERROR_INVALID_FUNCTION;
}

DWORD
_RpcRouterFindFirstPrinterChangeNotificationOld(VOID)
{
    UNIMPLEMENTED;
    return ERROR_INVALID_FUNCTION;
}

DWORD
_RpcRouterRefreshPrinterChangeNotification(WINSPOOL_PRINTER_HANDLE hPrinter, DWORD dwColor, WINSPOOL_V2_NOTIFY_OPTIONS* pOptions, WINSPOOL_V2_NOTIFY_INFO** ppInfo)
{
    DWORD dwErrorCode;

    *ppInfo = NULL;

    dwErrorCode = RpcImpersonateClient(NULL);
    if (dwErrorCode != ERROR_SUCCESS)
    {
        ERR("RpcImpersonateClient failed with error %lu!\n", dwErrorCode);
        return dwErrorCode;
    }

    if (!SpoolerRefreshPrinterChangeNotification(hPrinter, dwColor, (PPRINTER_NOTIFY_OPTIONS)pOptions, (PPRINTER_NOTIFY_INFO*)ppInfo))
        dwErrorCode = GetLastError();

    RpcRevertToSelf();
    return dwErrorCode;
}

DWORD
_RpcRouterReplyPrinter(WINSPOOL_PRINTER_HANDLE hNotify, DWORD fdwFlags, DWORD cbBuffer, BYTE* pBuffer)
{
    UNIMPLEMENTED;
    return ERROR_INVALID_FUNCTION;
}

DWORD
_RpcRouterReplyPrinterEx(WINSPOOL_PRINTER_HANDLE hNotify, DWORD dwColor, DWORD fdwFlags, DWORD* pdwResult, DWORD dwReplyType, WINSPOOL_V2_UREPLY_PRINTER Reply)
{
    UNIMPLEMENTED;
    return ERROR_INVALID_FUNCTION;
}

DWORD
_RpcWaitForPrinterChange(WINSPOOL_PRINTER_HANDLE hPrinter, DWORD Flags, DWORD* pFlags)
{
    UNIMPLEMENTED;
    return ERROR_INVALID_FUNCTION;
}
