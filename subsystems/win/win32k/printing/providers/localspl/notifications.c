/*
 * PROJECT:     LiberNT Local Spooler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Printer change notifications
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define PRINTER_FIELD_COUNT     (PRINTER_NOTIFY_FIELD_OBJECT_GUID + 1)
#define JOB_FIELD_COUNT         (JOB_NOTIFY_FIELD_BYTES_PRINTED + 1)

C_ASSERT(PRINTER_FIELD_COUNT <= 32);
C_ASSERT(JOB_FIELD_COUNT <= 32);

typedef struct _LOCAL_LISTENER
{
    LIST_ENTRY Entry;
    PLOCAL_HANDLE pHandle;
    PLOCAL_PRINTER pPrinter;                    /** NULL for a Print Server handle, which gets the changes of all printers. */
    HANDLE hNotify;
    DWORD fdwFlags;
    DWORD dwPrinterFields;
    DWORD dwJobFields;
}
LOCAL_LISTENER, *PLOCAL_LISTENER;

// The Spooler Router takes its own lock when we reply to it, so it never calls us while holding that one.
static CRITICAL_SECTION ListenerLock;
static LIST_ENTRY ListenerList;

void
InitializeNotifications(void)
{
    InitializeCriticalSection(&ListenerLock);
    InitializeListHead(&ListenerList);
}

static void
_SetDwordData(PPRINTER_NOTIFY_INFO_DATA pData, DWORD dwValue)
{
    pData->NotifyData.adwData[0] = dwValue;
    pData->NotifyData.adwData[1] = 0;
}

static void
_SetBufferData(PPRINTER_NOTIFY_INFO_DATA pData, PVOID pBuffer, DWORD cbBuffer)
{
    pData->NotifyData.Data.cbBuf = cbBuffer;
    pData->NotifyData.Data.pBuf = pBuffer;
}

static void
_SetStringData(PPRINTER_NOTIFY_INFO_DATA pData, PCWSTR pwszString)
{
    if (!pwszString)
        pwszString = L"";

    _SetBufferData(pData, (PVOID)pwszString, (wcslen(pwszString) + 1) * sizeof(WCHAR));
}

static void
_SetDevModeData(PPRINTER_NOTIFY_INFO_DATA pData, PDEVMODEW pDevMode)
{
    _SetBufferData(pData, pDevMode, pDevMode ? pDevMode->dmSize + pDevMode->dmDriverExtra : 0);
}

static void
_GetPrinterField(PLOCAL_PRINTER pPrinter, PPRINTER_NOTIFY_INFO_DATA pData, PWSTR pwszServerName)
{
    DWORD cchServerName = MAX_COMPUTERNAME_LENGTH + 1;

    switch (pData->Field)
    {
        case PRINTER_NOTIFY_FIELD_SERVER_NAME:
            pwszServerName[0] = L'\\';
            pwszServerName[1] = L'\\';
            if (!GetComputerNameW(&pwszServerName[2], &cchServerName))
                pwszServerName[0] = UNICODE_NULL;

            _SetStringData(pData, pwszServerName);
            break;

        case PRINTER_NOTIFY_FIELD_PRINTER_NAME:
            _SetStringData(pData, pPrinter->pwszPrinterName);
            break;

        case PRINTER_NOTIFY_FIELD_PORT_NAME:
            _SetStringData(pData, pPrinter->pPort ? pPrinter->pPort->pwszName : NULL);
            break;

        case PRINTER_NOTIFY_FIELD_DRIVER_NAME:
            _SetStringData(pData, pPrinter->pwszPrinterDriver);
            break;

        case PRINTER_NOTIFY_FIELD_COMMENT:
            _SetStringData(pData, pPrinter->pwszDescription);
            break;

        case PRINTER_NOTIFY_FIELD_LOCATION:
            _SetStringData(pData, pPrinter->pwszLocation);
            break;

        case PRINTER_NOTIFY_FIELD_DEVMODE:
            _SetDevModeData(pData, pPrinter->pDefaultDevMode);
            break;

        case PRINTER_NOTIFY_FIELD_PRINT_PROCESSOR:
            _SetStringData(pData, pPrinter->pPrintProcessor ? pPrinter->pPrintProcessor->pwszName : NULL);
            break;

        case PRINTER_NOTIFY_FIELD_DATATYPE:
            _SetStringData(pData, pPrinter->pwszDefaultDatatype);
            break;

        case PRINTER_NOTIFY_FIELD_ATTRIBUTES:
            _SetDwordData(pData, pPrinter->dwAttributes);
            break;

        case PRINTER_NOTIFY_FIELD_PRIORITY:
            _SetDwordData(pData, DEF_PRIORITY);
            break;

        case PRINTER_NOTIFY_FIELD_STATUS:
            _SetDwordData(pData, pPrinter->dwStatus);
            break;

        case PRINTER_NOTIFY_FIELD_CJOBS:
            _SetDwordData(pData, CountVisibleJobs(pPrinter));
            break;

        /* TODO: The local spooler has no share name, separator file, parameters, status string or directory object for a printer */
        case PRINTER_NOTIFY_FIELD_SHARE_NAME:
        case PRINTER_NOTIFY_FIELD_SEPFILE:
        case PRINTER_NOTIFY_FIELD_PARAMETERS:
        case PRINTER_NOTIFY_FIELD_STATUS_STRING:
        case PRINTER_NOTIFY_FIELD_OBJECT_GUID:
            _SetStringData(pData, NULL);
            break;

        /* TODO: The local spooler has no security descriptor for a printer */
        case PRINTER_NOTIFY_FIELD_SECURITY_DESCRIPTOR:
            _SetBufferData(pData, NULL, 0);
            break;

        /* TODO: The local spooler has no default priority, start and until time or page and byte counts for a printer */
        default:
            _SetDwordData(pData, 0);
            break;
    }
}

static DWORD
_GetJobPosition(PLOCAL_JOB pJob)
{
    DWORD dwIndex;

    if (!LookupElementSkiplist(&pJob->pPrinter->JobList, pJob, &dwIndex))
        return 0;

    return dwIndex + 1;
}

static DWORD
_GetJobAge(PLOCAL_JOB pJob)
{
    FILETIME ftNow;
    FILETIME ftSubmitted;
    ULARGE_INTEGER uliNow;
    ULARGE_INTEGER uliSubmitted;

    if (!SystemTimeToFileTime(&pJob->stSubmitted, &ftSubmitted))
        return 0;

    GetSystemTimeAsFileTime(&ftNow);
    uliNow.LowPart = ftNow.dwLowDateTime;
    uliNow.HighPart = ftNow.dwHighDateTime;
    uliSubmitted.LowPart = ftSubmitted.dwLowDateTime;
    uliSubmitted.HighPart = ftSubmitted.dwHighDateTime;
    return (DWORD)((uliNow.QuadPart - uliSubmitted.QuadPart) / 10000);
}

static void
_GetJobField(PLOCAL_JOB pJob, PPRINTER_NOTIFY_INFO_DATA pData)
{
    switch (pData->Field)
    {
        case JOB_NOTIFY_FIELD_PRINTER_NAME:
            _SetStringData(pData, pJob->pPrinter->pwszPrinterName);
            break;

        case JOB_NOTIFY_FIELD_MACHINE_NAME:
            _SetStringData(pData, pJob->pwszMachineName);
            break;

        case JOB_NOTIFY_FIELD_PORT_NAME:
            _SetStringData(pData, pJob->pPrinter->pPort ? pJob->pPrinter->pPort->pwszName : NULL);
            break;

        case JOB_NOTIFY_FIELD_USER_NAME:
            _SetStringData(pData, pJob->pwszUserName);
            break;

        case JOB_NOTIFY_FIELD_NOTIFY_NAME:
            _SetStringData(pData, pJob->pwszNotifyName);
            break;

        case JOB_NOTIFY_FIELD_DATATYPE:
            _SetStringData(pData, pJob->pwszDatatype);
            break;

        case JOB_NOTIFY_FIELD_PRINT_PROCESSOR:
            _SetStringData(pData, pJob->pPrintProcessor ? pJob->pPrintProcessor->pwszName : NULL);
            break;

        case JOB_NOTIFY_FIELD_PARAMETERS:
            _SetStringData(pData, pJob->pwszPrintProcessorParameters);
            break;

        case JOB_NOTIFY_FIELD_DRIVER_NAME:
            _SetStringData(pData, pJob->pPrinter->pwszPrinterDriver);
            break;

        case JOB_NOTIFY_FIELD_DEVMODE:
            _SetDevModeData(pData, pJob->pDevMode);
            break;

        case JOB_NOTIFY_FIELD_STATUS:
            _SetDwordData(pData, pJob->dwStatus);
            break;

        case JOB_NOTIFY_FIELD_STATUS_STRING:
            _SetStringData(pData, pJob->pwszStatus);
            break;

        /* TODO: The local spooler has no security descriptor for a job */
        case JOB_NOTIFY_FIELD_SECURITY_DESCRIPTOR:
            _SetBufferData(pData, NULL, 0);
            break;

        case JOB_NOTIFY_FIELD_DOCUMENT:
            _SetStringData(pData, pJob->pwszDocumentName);
            break;

        case JOB_NOTIFY_FIELD_PRIORITY:
            _SetDwordData(pData, pJob->dwPriority);
            break;

        case JOB_NOTIFY_FIELD_POSITION:
            _SetDwordData(pData, _GetJobPosition(pJob));
            break;

        case JOB_NOTIFY_FIELD_SUBMITTED:
            _SetBufferData(pData, &pJob->stSubmitted, sizeof(pJob->stSubmitted));
            break;

        case JOB_NOTIFY_FIELD_START_TIME:
            _SetDwordData(pData, pJob->dwStartTime);
            break;

        case JOB_NOTIFY_FIELD_UNTIL_TIME:
            _SetDwordData(pData, pJob->dwUntilTime);
            break;

        case JOB_NOTIFY_FIELD_TIME:
            _SetDwordData(pData, _GetJobAge(pJob));
            break;

        case JOB_NOTIFY_FIELD_TOTAL_PAGES:
            _SetDwordData(pData, pJob->dwTotalPages);
            break;

        case JOB_NOTIFY_FIELD_PAGES_PRINTED:
            _SetDwordData(pData, pJob->dwPagesPrinted);
            break;

        /* TODO: The local spooler does not count the bytes of a job */
        default:
            _SetDwordData(pData, 0);
            break;
    }
}

static BOOL
_SendData(HANDLE hNotify, PPRINTER_NOTIFY_INFO pInfo, PPRINTER_NOTIFY_INFO_DATA pData)
{
    if (pInfo)
        return AppendPrinterNotifyInfoData(pInfo, pData, 0);

    return PartialReplyPrinterChangeNotification(hNotify, pData);
}

static BOOL
_SendPrinterFields(HANDLE hNotify, PPRINTER_NOTIFY_INFO pInfo, PLOCAL_PRINTER pPrinter, DWORD dwFields)
{
    PRINTER_NOTIFY_INFO_DATA Data = { PRINTER_NOTIFY_TYPE };
    WCHAR wszServerName[2 + MAX_COMPUTERNAME_LENGTH + 1];
    WORD wField;

    Data.Id = pPrinter->dwNotifyID;

    for (wField = 0; wField < PRINTER_FIELD_COUNT; wField++)
    {
        if (!(dwFields & (1u << wField)))
            continue;

        Data.Field = wField;
        _GetPrinterField(pPrinter, &Data, wszServerName);
        if (!_SendData(hNotify, pInfo, &Data))
            return FALSE;
    }

    return TRUE;
}

static BOOL
_SendJobFields(HANDLE hNotify, PPRINTER_NOTIFY_INFO pInfo, PLOCAL_JOB pJob, DWORD dwFields)
{
    PRINTER_NOTIFY_INFO_DATA Data = { JOB_NOTIFY_TYPE };
    WORD wField;

    Data.Id = pJob->dwJobID;

    for (wField = 0; wField < JOB_FIELD_COUNT; wField++)
    {
        if (!(dwFields & (1u << wField)))
            continue;

        Data.Field = wField;
        _GetJobField(pJob, &Data);
        if (!_SendData(hNotify, pInfo, &Data))
            return FALSE;
    }

    return TRUE;
}

/**
 * @name NotifyChange
 *
 * Reports a change to everyone who asked for it.
 *
 * @param fdwChange
 * PRINTER_CHANGE_* flags of this change.
 *
 * @param pPrinter
 * The changed printer, or NULL for a change that only concerns the Print Server.
 *
 * @param dwPrinterFields
 * NOTIFY_FIELD bits of the changed printer fields.
 *
 * @param pJob
 * The changed job of pPrinter, or NULL.
 *
 * @param dwJobFields
 * NOTIFY_FIELD bits of the changed job fields.
 */
void
NotifyChange(DWORD fdwChange, PLOCAL_PRINTER pPrinter, DWORD dwPrinterFields, PLOCAL_JOB pJob, DWORD dwJobFields)
{
    DWORD fdwFlags;
    PLIST_ENTRY pEntry;
    PLOCAL_LISTENER pListener;

    ASSERT(pPrinter || (!dwPrinterFields && !pJob));
    ASSERT(pJob || !dwJobFields);
    ASSERT(!pJob || pJob->pPrinter == pPrinter);

    EnterCriticalSection(&PrinterListLock);
    EnterCriticalSection(&ListenerLock);

    for (pEntry = ListenerList.Flink; pEntry != &ListenerList; pEntry = pEntry->Flink)
    {
        pListener = CONTAINING_RECORD(pEntry, LOCAL_LISTENER, Entry);
        if (pListener->pPrinter && pListener->pPrinter != pPrinter)
            continue;

        fdwFlags = fdwChange & pListener->fdwFlags;
        if (!fdwFlags && !(dwPrinterFields & pListener->dwPrinterFields) && !(dwJobFields & pListener->dwJobFields))
            continue;

        if (!pPrinter || _SendPrinterFields(pListener->hNotify, NULL, pPrinter, dwPrinterFields & pListener->dwPrinterFields))
        {
            if (pJob)
                _SendJobFields(pListener->hNotify, NULL, pJob, dwJobFields & pListener->dwJobFields);
        }

        ReplyPrinterChangeNotification(pListener->hNotify, fdwFlags, NULL, NULL);
    }

    LeaveCriticalSection(&ListenerLock);
    LeaveCriticalSection(&PrinterListLock);
}

static PLOCAL_LISTENER
_FindListener(PLOCAL_HANDLE pHandle)
{
    PLIST_ENTRY pEntry;
    PLOCAL_LISTENER pListener;

    for (pEntry = ListenerList.Flink; pEntry != &ListenerList; pEntry = pEntry->Flink)
    {
        pListener = CONTAINING_RECORD(pEntry, LOCAL_LISTENER, Entry);
        if (pListener->pHandle == pHandle)
            return pListener;
    }

    return NULL;
}

static BOOL
_ReadOptions(PLOCAL_LISTENER pListener, PPRINTER_NOTIFY_OPTIONS pOptions)
{
    DWORD i;
    DWORD j;
    PPRINTER_NOTIFY_OPTIONS_TYPE pType;

    if (!pOptions)
        return TRUE;

    if (pOptions->Count && !pOptions->pTypes)
        return FALSE;

    for (i = 0; i < pOptions->Count; i++)
    {
        pType = &pOptions->pTypes[i];
        if (pType->Count && !pType->pFields)
            return FALSE;

        for (j = 0; j < pType->Count; j++)
        {
            if (pType->Type == PRINTER_NOTIFY_TYPE && pType->pFields[j] < PRINTER_FIELD_COUNT)
                pListener->dwPrinterFields |= NOTIFY_FIELD(pType->pFields[j]);
            else if (pType->Type == JOB_NOTIFY_TYPE && pType->pFields[j] < JOB_FIELD_COUNT)
                pListener->dwJobFields |= NOTIFY_FIELD(pType->pFields[j]);
            else
                WARN("Ignoring field %u of type %u\n", pType->pFields[j], pType->Type);
        }
    }

    return TRUE;
}

BOOL WINAPI
LocalFindFirstPrinterChangeNotification(HANDLE hPrinter, DWORD fdwFlags, DWORD fdwOptions, HANDLE hNotify, PDWORD pfdwStatus, PVOID pPrinterNotifyOptions, PVOID pPrinterNotifyInit)
{
    BOOL bBusy;
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_LISTENER pListener;

    TRACE("LocalFindFirstPrinterChangeNotification(%p, %lx, %lx, %p, %p, %p, %p)\n", hPrinter, fdwFlags, fdwOptions, hNotify, pfdwStatus, pPrinterNotifyOptions, pPrinterNotifyInit);

    if (!pHandle || (pHandle->HandleType != HandleType_Printer && pHandle->HandleType != HandleType_PrintServer))
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    pListener = DllAllocSplMem(sizeof(LOCAL_LISTENER));
    if (!pListener)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    pListener->pHandle = pHandle;
    pListener->hNotify = hNotify;
    pListener->fdwFlags = fdwFlags;
    if (pHandle->HandleType == HandleType_Printer)
        pListener->pPrinter = ((PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle)->pPrinter;

    if (!_ReadOptions(pListener, pPrinterNotifyOptions))
    {
        DllFreeSplMem(pListener);
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    EnterCriticalSection(&ListenerLock);
    bBusy = (_FindListener(pHandle) != NULL);
    if (!bBusy)
        InsertTailList(&ListenerList, &pListener->Entry);
    LeaveCriticalSection(&ListenerLock);

    if (bBusy)
    {
        DllFreeSplMem(pListener);
        SetLastError(ERROR_ALREADY_WAITING);
        return FALSE;
    }

    if (pfdwStatus)
        *pfdwStatus = PRINTER_NOTIFY_STATUS_ENDPOINT;

    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

BOOL WINAPI
LocalFindClosePrinterChangeNotification(HANDLE hPrinter)
{
    PLOCAL_LISTENER pListener;

    TRACE("LocalFindClosePrinterChangeNotification(%p)\n", hPrinter);

    EnterCriticalSection(&ListenerLock);
    pListener = _FindListener((PLOCAL_HANDLE)hPrinter);
    if (pListener)
        RemoveEntryList(&pListener->Entry);
    LeaveCriticalSection(&ListenerLock);

    if (!pListener)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    DllFreeSplMem(pListener);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

static DWORD
_CountBits(DWORD dwBits)
{
    DWORD cBits = 0;

    for (; dwBits; dwBits &= dwBits - 1)
        cBits++;

    return cBits;
}

static DWORD
_CountPrinterData(PLOCAL_PRINTER pPrinter, PLOCAL_LISTENER pListener)
{
    return _CountBits(pListener->dwPrinterFields) + CountVisibleJobs(pPrinter) * _CountBits(pListener->dwJobFields);
}

static BOOL
_SendPrinter(PPRINTER_NOTIFY_INFO pInfo, DWORD cCapacity, PLOCAL_PRINTER pPrinter, PLOCAL_LISTENER pListener)
{
    PSKIPLIST_NODE pNode;

    if (cCapacity - pInfo->Count < _CountPrinterData(pPrinter, pListener))
        return FALSE;

    if (!_SendPrinterFields(NULL, pInfo, pPrinter, pListener->dwPrinterFields))
        return FALSE;

    for (pNode = pPrinter->JobList.Head.Next[0]; pNode; pNode = pNode->Next[0])
    {
        PLOCAL_JOB pJob = (PLOCAL_JOB)pNode->Element;

        if (IsJobHiddenForDeletion(pJob))
            continue;

        if (!_SendJobFields(NULL, pInfo, pJob, pListener->dwJobFields))
            return FALSE;
    }

    return TRUE;
}

BOOL WINAPI
LocalRefreshPrinterChangeNotification(HANDLE hPrinter, DWORD Reserved, PVOID pvReserved, PVOID pPrinterNotifyInfo)
{
    BOOL bReturnValue = TRUE;
    DWORD cData = 0;
    LOCAL_LISTENER Listener;
    PLOCAL_LISTENER pListener;
    PPRINTER_NOTIFY_INFO pInfo;
    PPRINTER_NOTIFY_INFO* ppInfo = (PPRINTER_NOTIFY_INFO*)pPrinterNotifyInfo;
    PSKIPLIST_NODE pNode;

    TRACE("LocalRefreshPrinterChangeNotification(%p, %lu, %p, %p)\n", hPrinter, Reserved, pvReserved, pPrinterNotifyInfo);

    EnterCriticalSection(&ListenerLock);
    pListener = _FindListener((PLOCAL_HANDLE)hPrinter);
    if (pListener)
        Listener = *pListener;
    LeaveCriticalSection(&ListenerLock);

    if (!pListener)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    /* PrinterListLock is recursive here; ListenerLock is never taken after it. */
    EnterCriticalSection(&PrinterListLock);

    if (Listener.pPrinter)
    {
        cData = _CountPrinterData(Listener.pPrinter, &Listener);
    }
    else
    {
        for (pNode = PrinterList.Head.Next[0]; pNode; pNode = pNode->Next[0])
            cData += _CountPrinterData((PLOCAL_PRINTER)pNode->Element, &Listener);
    }

    pInfo = RouterAllocPrinterNotifyInfo(cData);
    if (!pInfo)
    {
        LeaveCriticalSection(&PrinterListLock);
        return FALSE;
    }

    if (Listener.pPrinter)
    {
        bReturnValue = _SendPrinter(pInfo, cData, Listener.pPrinter, &Listener);
    }
    else
    {
        for (pNode = PrinterList.Head.Next[0]; pNode && bReturnValue; pNode = pNode->Next[0])
            bReturnValue = _SendPrinter(pInfo, cData, (PLOCAL_PRINTER)pNode->Element, &Listener);
    }

    if (!bReturnValue)
        AppendPrinterNotifyInfoData(pInfo, NULL, 0);

    *ppInfo = pInfo;
    LeaveCriticalSection(&PrinterListLock);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}
