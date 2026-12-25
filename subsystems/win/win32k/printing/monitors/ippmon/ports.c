/*
 * PROJECT:     LiberNT Internet Printing Port Monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPP port lifetime, enumeration and document submission
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

BOOL
IppMonGetJobStatus(HANDLE Printer, DWORD JobId, PDWORD Status)
{
    BYTE StackBuffer[1024];
    PBYTE JobBuffer = StackBuffer;
    DWORD BufferSize = sizeof(StackBuffer);
    DWORD Needed = 0;
    BOOL Success;

    if (!Printer || !JobId || !Status)
        return FALSE;

    Success = GetJobW(Printer, JobId, 1, JobBuffer, BufferSize, &Needed);
    if (!Success && GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
        Needed > BufferSize && Needed <= 65536)
    {
        JobBuffer = DllAllocSplMem(Needed);
        if (!JobBuffer)
            return FALSE;
        BufferSize = Needed;
        Success = GetJobW(Printer, JobId, 1, JobBuffer, BufferSize, &Needed);
    }

    if (Success)
        *Status = ((PJOB_INFO_1W)JobBuffer)->Status;
    if (JobBuffer != StackBuffer)
        DllFreeSplMem(JobBuffer);
    return Success;
}

static DWORD IppPortInfo1Offsets[] =
{
    FIELD_OFFSET(PORT_INFO_1W, pName),
    MAXDWORD
};

static DWORD IppPortInfo2Offsets[] =
{
    FIELD_OFFSET(PORT_INFO_2W, pPortName),
    FIELD_OFFSET(PORT_INFO_2W, pMonitorName),
    FIELD_OFFSET(PORT_INFO_2W, pDescription),
    MAXDWORD
};

static PWSTR
IppMonCopyString(PCWSTR String)
{
    size_t Bytes;
    PWSTR Copy;

    if (!String)
        return NULL;
    Bytes = (wcslen(String) + 1) * sizeof(WCHAR);
    Copy = DllAllocSplMem(Bytes);
    if (Copy)
        CopyMemory(Copy, String, Bytes);
    return Copy;
}

static VOID
IppMonGetPortLevel1(PIPPMON_ENDPOINT Endpoint, PPORT_INFO_1W *PortInfo,
                    PBYTE *PortInfoEnd, PDWORD Needed)
{
    PCWSTR Strings[1];

    if (!PortInfo)
    {
        *Needed += sizeof(PORT_INFO_1W) + (wcslen(Endpoint->PortName) + 1) * sizeof(WCHAR);
        return;
    }

    Strings[0] = Endpoint->PortName;
    *PortInfoEnd = PackStrings(Strings, (PBYTE)*PortInfo, IppPortInfo1Offsets, *PortInfoEnd);
    (*PortInfo)++;
}

static VOID
IppMonGetPortLevel2(PIPPMON_ENDPOINT Endpoint, PPORT_INFO_2W *PortInfo,
                    PBYTE *PortInfoEnd, PDWORD Needed)
{
    PCWSTR Strings[3];

    if (!PortInfo)
    {
        *Needed += sizeof(PORT_INFO_2W) +
                   (wcslen(Endpoint->PortName) + 1) * sizeof(WCHAR) +
                   sizeof(IPPMONITOR_NAME_W) + sizeof(IPPMONITOR_DESCRIPTION_W);
        return;
    }

    (*PortInfo)->fPortType = PORT_TYPE_WRITE;
    (*PortInfo)->Reserved = 0;
    Strings[0] = Endpoint->PortName;
    Strings[1] = IPPMONITOR_NAME_W;
    Strings[2] = IPPMONITOR_DESCRIPTION_W;
    *PortInfoEnd = PackStrings(Strings, (PBYTE)*PortInfo, IppPortInfo2Offsets, *PortInfoEnd);
    (*PortInfo)++;
}

BOOL WINAPI
IppMonEnumPorts(HANDLE hMonitor, PWSTR pName, DWORD Level, PBYTE pPorts,
                DWORD cbBuf, PDWORD pcbNeeded, PDWORD pcReturned)
{
    DWORD Error = ERROR_SUCCESS;
    PBYTE PortInfoEnd;
    PLIST_ENTRY Entry;
    PIPPMON_HANDLE Monitor = hMonitor;

    if (!Monitor || !pcbNeeded || !pcReturned)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *pcbNeeded = 0;
    *pcReturned = 0;

    if (Level != 1 && Level != 2)
    {
        SetLastError(ERROR_INVALID_LEVEL);
        return FALSE;
    }

    EnterCriticalSection(&Monitor->Section);
    for (Entry = Monitor->Endpoints.Flink; Entry != &Monitor->Endpoints; Entry = Entry->Flink)
    {
        PIPPMON_ENDPOINT Endpoint = CONTAINING_RECORD(Entry, IPPMON_ENDPOINT, Entry);

        if (Level == 1)
            IppMonGetPortLevel1(Endpoint, NULL, NULL, pcbNeeded);
        else
            IppMonGetPortLevel2(Endpoint, NULL, NULL, pcbNeeded);
    }

    if (cbBuf < *pcbNeeded || (!pPorts && *pcbNeeded))
    {
        LeaveCriticalSection(&Monitor->Section);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    PortInfoEnd = pPorts + *pcbNeeded;
    for (Entry = Monitor->Endpoints.Flink; Entry != &Monitor->Endpoints; Entry = Entry->Flink)
    {
        PIPPMON_ENDPOINT Endpoint = CONTAINING_RECORD(Entry, IPPMON_ENDPOINT, Entry);

        if (Level == 1)
            IppMonGetPortLevel1(Endpoint, (PPORT_INFO_1W *)&pPorts, &PortInfoEnd, NULL);
        else
            IppMonGetPortLevel2(Endpoint, (PPORT_INFO_2W *)&pPorts, &PortInfoEnd, NULL);
        (*pcReturned)++;
    }
    LeaveCriticalSection(&Monitor->Section);

    SetLastError(Error);
    return TRUE;
}

BOOL
IppMonPortOpen(PIPPMON_HANDLE Monitor, PCWSTR PortName)
{
    PLIST_ENTRY Entry;
    PIPPMON_PORT Port;
    BOOL Found = FALSE;

    EnterCriticalSection(&Monitor->Section);
    for (Entry = Monitor->LivePorts.Flink; Entry != &Monitor->LivePorts; Entry = Entry->Flink)
    {
        Port = CONTAINING_RECORD(Entry, IPPMON_PORT, Entry);
        if (!_wcsicmp(Port->PortName, PortName))
        {
            Found = TRUE;
            break;
        }
    }
    LeaveCriticalSection(&Monitor->Section);
    return Found;
}

BOOL WINAPI
IppMonOpenPort(HANDLE hMonitor, PWSTR pName, PHANDLE pHandle)
{
    PIPPMON_HANDLE Monitor = hMonitor;
    PIPPMON_ENDPOINT Endpoint;
    PIPPMON_PORT Port = NULL;
    DWORD Error = ERROR_SUCCESS;

    if (!Monitor || !pName || !pHandle)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Port = DllAllocSplMem(sizeof(*Port));
    if (!Port)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    ZeroMemory(Port, sizeof(*Port));
    Port->DocumentFile = INVALID_HANDLE_VALUE;
    InitializeCriticalSection(&Port->Section);

    EnterCriticalSection(&Monitor->Section);
    Endpoint = IppMonFindEndpoint(Monitor, pName);
    if (!Endpoint)
    {
        Error = ERROR_INVALID_NAME;
    }
    else if (!Endpoint->PrinterUri)
    {
        Error = ERROR_DEVICE_NOT_CONNECTED;
    }
    else
    {
        PCWSTR Format;
        Port->ProbeRaster = FALSE;
        for (Format = Endpoint->DocumentFormats; Format && *Format; Format += wcslen(Format) + 1)
        {
            if (!_wcsicmp(Format, L"application/pdf"))
            {
                Port->ProbeRaster = FALSE;
                break;
            }
            if (!_wcsicmp(Format, L"application/PCLm") || !_wcsicmp(Format, L"image/pwg-raster"))
                Port->ProbeRaster = TRUE;
        }
        Port->PortName = IppMonCopyString(Endpoint->PortName);
        Port->PrinterUri = IppMonCopyString(Endpoint->PrinterUri);
        if (!Port->PortName || !Port->PrinterUri)
            Error = ERROR_NOT_ENOUGH_MEMORY;
    }

    if (Error == ERROR_SUCCESS)
        Error = IppMonParseUri(Port->PrinterUri, &Port->Address);
    if (Error == ERROR_SUCCESS)
    {
        Port->Monitor = Monitor;
        Port->State = IppPortIdle;
        InsertTailList(&Monitor->LivePorts, &Port->Entry);
        *pHandle = Port;
    }
    LeaveCriticalSection(&Monitor->Section);

    if (Error != ERROR_SUCCESS)
    {
        DeleteCriticalSection(&Port->Section);
        IppMonFreeString(Port->PortName);
        IppMonFreeString(Port->PrinterUri);
        DllFreeSplMem(Port);
    }

    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static VOID
IppMonCloseDocument(PIPPMON_PORT Port)
{
    if (Port->DocumentFile != INVALID_HANDLE_VALUE)
    {
        CloseHandle(Port->DocumentFile);
        Port->DocumentFile = INVALID_HANDLE_VALUE;
    }
    if (Port->DocumentPath[0])
    {
        DeleteFileW(Port->DocumentPath);
        Port->DocumentPath[0] = 0;
    }
    Port->DocumentSize = 0;
}

static DWORD
IppMonCreateDocumentFile(PIPPMON_PORT Port, DWORD JobId)
{
    DWORD Attempt;

    for (Attempt = 0; Attempt < 100; Attempt++)
    {
        DWORD Sequence = InterlockedIncrement(&Port->Monitor->TempFileSequence);
        HRESULT hr;

        hr = StringCchPrintfW(Port->DocumentPath, ARRAYSIZE(Port->DocumentPath), L"%s\\ipp%lu-%lu.tmp",
                              Port->Monitor->TempDirectory, JobId, Sequence);
        if (FAILED(hr))
            return ERROR_INSUFFICIENT_BUFFER;

        Port->DocumentFile = CreateFileW(Port->DocumentPath, GENERIC_READ | GENERIC_WRITE,
                                         FILE_SHARE_READ, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, NULL);
        if (Port->DocumentFile != INVALID_HANDLE_VALUE)
            return ERROR_SUCCESS;
        if (GetLastError() != ERROR_FILE_EXISTS && GetLastError() != ERROR_ALREADY_EXISTS)
            return GetLastError();
    }

    return ERROR_TOO_MANY_OPEN_FILES;
}

BOOL WINAPI
IppMonStartDocPort(HANDLE hPort, PWSTR pPrinterName, DWORD JobId, DWORD Level, PBYTE pDocInfo)
{
    PDOC_INFO_1W DocInfo = (PDOC_INFO_1W)pDocInfo;
    PIPPMON_PORT Port = hPort;
    HANDLE Printer = NULL;
    DWORD Error = ERROR_SUCCESS;
    PWSTR JobName = NULL;

    if (!Port || !pPrinterName || !DocInfo || Level < 1 || Level > 3)
    {
        SetLastError(Level > 3 ? ERROR_INVALID_LEVEL : ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (DocInfo->pDatatype && *DocInfo->pDatatype && _wcsicmp(DocInfo->pDatatype, L"RAW"))
    {
        SetLastError(ERROR_UNSUPPORTED_TYPE);
        return FALSE;
    }

    if (!OpenPrinterW(pPrinterName, &Printer, NULL))
    {
        SetLastError(GetLastError());
        return FALSE;
    }

    {
        DWORD JobStatus;

        if (!IppMonGetJobStatus(Printer, JobId, &JobStatus) ||
            (JobStatus & JOB_STATUS_RESTART))
        {
            ClosePrinter(Printer);
            SetLastError(ERROR_IO_INCOMPLETE);
            return FALSE;
        }
    }

    JobName = IppMonCopyString(DocInfo->pDocName && *DocInfo->pDocName ? DocInfo->pDocName : pPrinterName);
    if (!JobName)
    {
        ClosePrinter(Printer);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    EnterCriticalSection(&Port->Section);
    if (Port->State == IppPortDocumentOpen)
    {
        LeaveCriticalSection(&Port->Section);
        ClosePrinter(Printer);
        DllFreeSplMem(JobName);
        SetLastError(ERROR_SUCCESS);
        return TRUE;
    }
    if (Port->State != IppPortIdle && Port->State != IppPortComplete && Port->State != IppPortFailed)
    {
        Error = ERROR_DEVICE_NOT_CONNECTED;
        goto Done;
    }

    Port->State = IppPortDocumentOpen;
    Port->JobId = JobId;
    Port->RemoteJobId = 0;
    Port->RemoteJobState = 0;
    Port->SubmissionError = ERROR_SUCCESS;
    IppMonFreeString(Port->RemoteJobUri);
    Port->RemoteJobUri = NULL;
    IppMonFreeString(Port->JobName);
    Port->JobName = JobName;
    Port->Printer = Printer;
    JobName = NULL;
    Printer = NULL;

    Error = IppMonCreateDocumentFile(Port, JobId);
    if (Error != ERROR_SUCCESS)
    {
        ClosePrinter(Port->Printer);
        Port->Printer = NULL;
        IppMonFreeString(Port->JobName);
        Port->JobName = NULL;
        Port->State = IppPortFailed;
        Port->SubmissionError = Error;
    }

Done:
    LeaveCriticalSection(&Port->Section);
    if (Printer)
        ClosePrinter(Printer);
    if (JobName)
        DllFreeSplMem(JobName);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

BOOL WINAPI
IppMonWritePort(HANDLE hPort, PBYTE pBuffer, DWORD cbBuf, PDWORD pcbWritten)
{
    PIPPMON_PORT Port = hPort;
    DWORD Error = ERROR_SUCCESS;
    DWORD Total = 0;

    if (!Port || !pcbWritten || (cbBuf && !pBuffer))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *pcbWritten = 0;
    EnterCriticalSection(&Port->Section);
    if (Port->State != IppPortDocumentOpen || Port->DocumentFile == INVALID_HANDLE_VALUE)
    {
        Error = ERROR_INVALID_HANDLE;
        goto Done;
    }
    if ((ULONGLONG)cbBuf > IPPMON_JOB_BYTES_MAX - Port->DocumentSize)
    {
        Error = ERROR_DISK_FULL;
        goto Done;
    }

    while (Total < cbBuf)
    {
        DWORD Written = 0;

        if (!WriteFile(Port->DocumentFile, pBuffer + Total, cbBuf - Total, &Written, NULL))
        {
            Error = GetLastError();
            break;
        }
        if (!Written)
        {
            Error = ERROR_WRITE_FAULT;
            break;
        }
        Total += Written;
    }

    Port->DocumentSize += Total;
    *pcbWritten = Total;

Done:
    LeaveCriticalSection(&Port->Section);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

BOOL WINAPI
IppMonEndDocPort(HANDLE hPort)
{
    PIPPMON_PORT Port = hPort;
    IPPMON_RESPONSE Response;
    DWORD Error = ERROR_SUCCESS;
    DWORD ReturnError;

    if (!Port)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    ZeroMemory(&Response, sizeof(Response));
    EnterCriticalSection(&Port->Section);
    if (Port->State == IppPortIdle || Port->State == IppPortComplete || Port->State == IppPortFailed)
    {
        LeaveCriticalSection(&Port->Section);
        SetLastError(ERROR_SUCCESS);
        return TRUE;
    }
    if (Port->State != IppPortDocumentOpen)
    {
        LeaveCriticalSection(&Port->Section);
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    Port->State = IppPortSubmitting;
    if (!FlushFileBuffers(Port->DocumentFile))
        Error = GetLastError();

    if (Error == ERROR_SUCCESS)
    {
        Error = IppMonSubmitDocument(Port->Monitor, &Port->Address, Port, Port->JobName,
                                     Port->DocumentFile, Port->DocumentSize, &Response);
    }

    ReturnError = Error;
    if (Error == ERROR_SUCCESS)
    {
        Port->RemoteJobId = Response.JobId;
        Port->RemoteJobState = Response.JobState;
        IppMonFreeString(Port->RemoteJobUri);
        Port->RemoteJobUri = Response.JobUri;
        Response.JobUri = NULL;
        Port->SubmissionError = ERROR_SUCCESS;
        Port->State = IppPortComplete;

        /* The completion signal removes the job from the queue, so the
         * temporary document has to be gone first: an observer that sees
         * the job leave the queue must not find its spool artifact behind.
         * The close is idempotent and the shared cleanup below becomes a
         * no-op. */
        IppMonCloseDocument(Port);

        if (!SetJobW(Port->Printer, Port->JobId, 0, NULL, JOB_CONTROL_SENT_TO_PRINTER))
        {
            ReturnError = GetLastError();
            Port->SubmissionError = ReturnError;
        }
    }
    else
    {
        Port->SubmissionError = Error;
        Port->State = IppPortFailed;
    }

    if (Port->Printer)
    {
        ClosePrinter(Port->Printer);
        Port->Printer = NULL;
    }
    IppMonCloseDocument(Port);
    IppMonFreeString(Port->JobName);
    Port->JobName = NULL;
    LeaveCriticalSection(&Port->Section);

    IppMonFreeResponse(&Response);
    SetLastError(ReturnError);
    return ReturnError == ERROR_SUCCESS;
}

BOOL WINAPI
IppMonClosePort(HANDLE hPort)
{
    PIPPMON_PORT Port = hPort;
    PIPPMON_HANDLE Monitor;

    if (!Port)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Monitor = Port->Monitor;
    EnterCriticalSection(&Port->Section);
    if (Port->Printer)
    {
        ClosePrinter(Port->Printer);
        Port->Printer = NULL;
    }
    IppMonCloseDocument(Port);
    LeaveCriticalSection(&Port->Section);
    DeleteCriticalSection(&Port->Section);

    EnterCriticalSection(&Monitor->Section);
    RemoveEntryList(&Port->Entry);
    LeaveCriticalSection(&Monitor->Section);

    IppMonFreeString(Port->PortName);
    IppMonFreeString(Port->PrinterUri);
    IppMonFreeString(Port->JobName);
    IppMonFreeString(Port->RemoteJobUri);
    DllFreeSplMem(Port);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

BOOL WINAPI
IppMonReadPort(HANDLE hPort, PBYTE pBuffer, DWORD cbBuffer, PDWORD pcbRead)
{
    if (pcbRead)
        *pcbRead = 0;
    SetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

BOOL WINAPI
IppMonGetPrinterDataFromPort(HANDLE hPort, DWORD ControlID, PWSTR pValueName, PWSTR lpInBuffer,
                             DWORD cbInBuffer, PWSTR lpOutBuffer, DWORD cbOutBuffer, PDWORD lpcbReturned)
{
    if (lpcbReturned)
        *lpcbReturned = 0;
    SetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

BOOL WINAPI
IppMonSetPortTimeOuts(HANDLE hPort, LPCOMMTIMEOUTS lpCTO, DWORD Reserved)
{
    SetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

BOOL WINAPI
IppMonAddPort(HANDLE hMonitor, LPWSTR pName, HWND hWnd, LPWSTR pMonitorName)
{
    SetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

BOOL WINAPI
IppMonAddPortEx(HANDLE hMonitor, LPWSTR pName, DWORD Level, LPBYTE lpBuffer, LPWSTR lpMonitorName)
{
    PPORT_INFO_1W PortInfo = (PPORT_INFO_1W)lpBuffer;
    PIPPMON_HANDLE Monitor = hMonitor;
    DWORD Error;

    if (!Monitor || Level != 1 || !PortInfo || !PortInfo->pName || !lpMonitorName ||
        _wcsicmp(lpMonitorName, IPPMONITOR_NAME_W))
    {
        SetLastError(Level != 1 ? ERROR_INVALID_LEVEL : ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!IppMonIsValidPortName(PortInfo->pName))
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }

    {
        HANDLE Token = RevertToPrinterSelf();

        if (!Token)
        {
            SetLastError(GetLastError());
            return FALSE;
        }
        Error = IppMonCreatePortKey(Monitor, PortInfo->pName);
        if (Error == ERROR_SUCCESS)
        {
            DWORD MemoryError = IppMonAddUnconfiguredEndpoint(Monitor, PortInfo->pName);
            if (MemoryError != ERROR_SUCCESS && MemoryError != ERROR_ALREADY_EXISTS)
            {
                IppMonDeletePortKey(Monitor, PortInfo->pName);
                Error = MemoryError;
            }
        }
        ImpersonatePrinterClient(Token);
    }

    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

BOOL WINAPI
IppMonConfigurePort(HANDLE hMonitor, LPWSTR pName, HWND hWnd, LPWSTR pPortName)
{
    SetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

BOOL WINAPI
IppMonDeletePort(HANDLE hMonitor, LPWSTR pName, HWND hWnd, LPWSTR pPortName)
{
    PIPPMON_HANDLE Monitor = hMonitor;
    DWORD Error;

    if (!Monitor || !pPortName)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (IppMonPortOpen(Monitor, pPortName))
    {
        SetLastError(ERROR_DEVICE_IN_USE);
        return FALSE;
    }

    {
        HANDLE Token = RevertToPrinterSelf();

        if (!Token)
        {
            SetLastError(GetLastError());
            return FALSE;
        }
        Error = IppMonDeletePortKey(Monitor, pPortName);
        if (Error == ERROR_SUCCESS)
            IppMonRemoveEndpoint(Monitor, pPortName);
        ImpersonatePrinterClient(Token);
    }

    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}
