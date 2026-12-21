/*
 * PROJECT:     LiberNT Internet Printing Port Monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Xcv administration and capability probes for IPP ports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define IPPMON_PROBE_RESULT_VERSION 1

typedef struct _IPPMON_PROBE_RESULT
{
    DWORD Version;
    DWORD IppStatus;
    DWORD DocumentFormatCount;
    DWORD MediaSupportedCount;
    CHAR DefaultMedia[128];
    DWORD MediaIntersectCount;
    DWORD PrinterStateReasonCount;
    DWORD DocumentFormatsOffset;
    DWORD MediaSupportedOffset;
    DWORD MediaIntersectOffset;
    DWORD PrinterStateReasonsOffset;
} IPPMON_PROBE_RESULT, *PIPPMON_PROBE_RESULT;

static DWORD
IppMonCopyInputString(PBYTE InputData, DWORD InputSize, PWSTR Output, DWORD OutputChars)
{
    DWORD Chars;
    DWORD i;

    if (!InputData || InputSize < sizeof(WCHAR) || (InputSize % sizeof(WCHAR)))
        return ERROR_INVALID_PARAMETER;

    Chars = InputSize / sizeof(WCHAR);
    if (Chars > OutputChars)
        return ERROR_INVALID_PARAMETER;

    CopyMemory(Output, InputData, Chars * sizeof(WCHAR));
    for (i = 0; i < Chars; i++)
    {
        if (!Output[i])
        {
            if (!i)
                return ERROR_INVALID_PARAMETER;
            return ERROR_SUCCESS;
        }
    }

    return ERROR_INVALID_PARAMETER;
}

static DWORD
IppMonCopyApportInput(PBYTE InputData, DWORD InputSize, PIPPMON_APPORT_DATA_1 Output)
{
    DWORD i;
    BOOL Terminated = FALSE;

    if (!InputData || InputSize != sizeof(*Output))
        return ERROR_INVALID_PARAMETER;

    CopyMemory(Output, InputData, sizeof(*Output));
    if (Output->Version != IPPMON_AP_VERSION || Output->Protocol != IPPMON_PROTOCOL_IPP)
        return ERROR_INVALID_DATA;

    for (i = 0; i < ARRAYSIZE(Output->DeviceOrServiceUrl); i++)
    {
        if (!Output->DeviceOrServiceUrl[i])
        {
            Terminated = TRUE;
            break;
        }
    }
    if (!Terminated || !Output->DeviceOrServiceUrl[0])
        return ERROR_INVALID_DATA;

    return ERROR_SUCCESS;
}

static DWORD
IppMonMultiSzBytes(PCWSTR Value)
{
    DWORD Chars = 0;

    if (!Value)
        return 2 * sizeof(WCHAR);
    while (Value[Chars] || Value[Chars + 1])
        Chars += wcslen(Value + Chars) + 1;
    return (Chars + 2) * sizeof(WCHAR);
}

static DWORD
IppMonMultiSzCount(PCWSTR Value)
{
    DWORD Count = 0;

    if (!Value)
        return 0;
    while (*Value)
    {
        Count++;
        Value += wcslen(Value) + 1;
    }
    return Count;
}

static DWORD
IppMonWriteProbeOutput(PBYTE OutputData, DWORD OutputSize, PDWORD OutputNeeded,
                       DWORD IppStatus, PCWSTR DocumentFormats, PCWSTR MediaSupported,
                       PCWSTR MediaIntersect, PCWSTR PrinterStateReasons)
{
    PIPPMON_PROBE_RESULT Result;
    DWORD Sizes[4];
    DWORD Needed;
    PBYTE Out;

    Sizes[0] = IppMonMultiSzBytes(DocumentFormats);
    Sizes[1] = IppMonMultiSzBytes(MediaSupported);
    Sizes[2] = IppMonMultiSzBytes(MediaIntersect);
    Sizes[3] = IppMonMultiSzBytes(PrinterStateReasons);
    Needed = sizeof(*Result) + Sizes[0] + Sizes[1] + Sizes[2] + Sizes[3];
    *OutputNeeded = Needed;

    if (!OutputData || OutputSize < Needed)
        return ERROR_INSUFFICIENT_BUFFER;

    ZeroMemory(OutputData, Needed);
    Result = (PIPPMON_PROBE_RESULT)OutputData;
    Result->Version = IPPMON_PROBE_RESULT_VERSION;
    Result->IppStatus = IppStatus;
    Result->DocumentFormatCount = IppMonMultiSzCount(DocumentFormats);
    Result->MediaSupportedCount = IppMonMultiSzCount(MediaSupported);
    Result->MediaIntersectCount = IppMonMultiSzCount(MediaIntersect);
    Result->PrinterStateReasonCount = IppMonMultiSzCount(PrinterStateReasons);
    Result->DocumentFormatsOffset = sizeof(*Result);
    Result->MediaSupportedOffset = Result->DocumentFormatsOffset + Sizes[0];
    Result->MediaIntersectOffset = Result->MediaSupportedOffset + Sizes[1];
    Result->PrinterStateReasonsOffset = Result->MediaIntersectOffset + Sizes[2];

    Out = OutputData + sizeof(*Result);
    if (DocumentFormats)
        CopyMemory(Out, DocumentFormats, Sizes[0]);
    Out += Sizes[0];
    if (MediaSupported)
        CopyMemory(Out, MediaSupported, Sizes[1]);
    Out += Sizes[1];
    if (MediaIntersect)
        CopyMemory(Out, MediaIntersect, Sizes[2]);
    Out += Sizes[2];
    if (PrinterStateReasons)
        CopyMemory(Out, PrinterStateReasons, Sizes[3]);

    return ERROR_SUCCESS;
}

static DWORD
IppMonProbeAndConvert(PIPPMON_HANDLE Monitor, PCWSTR PrinterUri,
                      PIPPMON_RESPONSE Response, PWSTR *DocumentFormats,
                      PWSTR *MediaSupported, PWSTR *MediaIntersect,
                      PWSTR *PrinterStateReasons)
{
    DWORD Error;

    *DocumentFormats = NULL;
    *MediaSupported = NULL;
    *MediaIntersect = NULL;
    *PrinterStateReasons = NULL;

    Error = IppMonProbeEndpoint(Monitor, PrinterUri, Response);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = IppMonAsciiListToMultiSz(Response->DocumentFormats, Response->DocumentFormatCount,
                                     DocumentFormats);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = IppMonAsciiListToMultiSz(Response->MediaSupported, Response->MediaSupportedCount,
                                     MediaSupported);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = IppMonAsciiListToMultiSz(Response->PrinterStateReasons, Response->PrinterStateReasonCount,
                                     PrinterStateReasons);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = IppMonIntersectMedia(Response->MediaSupported, Response->MediaSupportedCount,
                                 Response->DefaultMedia, MediaIntersect);
    return Error;
}

static VOID
IppMonFreeProbeStrings(PWSTR *DocumentFormats, PWSTR *MediaSupported,
                       PWSTR *MediaIntersect, PWSTR *PrinterStateReasons)
{
    IppMonFreeString(*DocumentFormats);
    IppMonFreeString(*MediaSupported);
    IppMonFreeString(*MediaIntersect);
    IppMonFreeString(*PrinterStateReasons);
    *DocumentFormats = NULL;
    *MediaSupported = NULL;
    *MediaIntersect = NULL;
    *PrinterStateReasons = NULL;
}

static DWORD
IppMonHandleAddPort(PIPPMON_XCV Xcv, PBYTE InputData, DWORD InputSize, PDWORD OutputNeeded)
{
    WCHAR PortName[IPPMON_PORT_NAME_CHARS];
    HANDLE Token = NULL;
    DWORD Error;

    *OutputNeeded = 0;
    Error = IppMonCopyInputString(InputData, InputSize, PortName, ARRAYSIZE(PortName));
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!IppMonIsValidPortName(PortName))
        return ERROR_INVALID_NAME;
    if (!(Xcv->GrantedAccess & SERVER_ACCESS_ADMINISTER))
        return ERROR_ACCESS_DENIED;

    Token = RevertToPrinterSelf();
    if (!Token)
        return GetLastError();

    Error = IppMonCreatePortKey(Xcv->Monitor, PortName);
    if (Error == ERROR_SUCCESS)
    {
        DWORD MemoryError = IppMonAddUnconfiguredEndpoint(Xcv->Monitor, PortName);
        if (MemoryError != ERROR_SUCCESS && MemoryError != ERROR_ALREADY_EXISTS)
        {
            IppMonDeletePortKey(Xcv->Monitor, PortName);
            Error = MemoryError;
        }
    }

    ImpersonatePrinterClient(Token);
    return Error;
}

static DWORD
IppMonHandleDeletePort(PIPPMON_XCV Xcv, PBYTE InputData, DWORD InputSize, PDWORD OutputNeeded)
{
    WCHAR PortName[IPPMON_PORT_NAME_CHARS];
    HANDLE Token = NULL;
    DWORD Error;

    *OutputNeeded = 0;
    Error = IppMonCopyInputString(InputData, InputSize, PortName, ARRAYSIZE(PortName));
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!(Xcv->GrantedAccess & SERVER_ACCESS_ADMINISTER))
        return ERROR_ACCESS_DENIED;
    if (IppMonPortOpen(Xcv->Monitor, PortName))
        return ERROR_DEVICE_IN_USE;

    Token = RevertToPrinterSelf();
    if (!Token)
        return GetLastError();

    Error = IppMonDeletePortKey(Xcv->Monitor, PortName);
    if (Error == ERROR_SUCCESS)
        IppMonRemoveEndpoint(Xcv->Monitor, PortName);

    ImpersonatePrinterClient(Token);
    return Error;
}

static DWORD
IppMonHandlePortExists(PIPPMON_HANDLE Monitor, PBYTE InputData, DWORD InputSize, PDWORD OutputNeeded)
{
    WCHAR PortName[IPPMON_PORT_NAME_CHARS];
    DWORD Error;

    *OutputNeeded = 0;
    Error = IppMonCopyInputString(InputData, InputSize, PortName, ARRAYSIZE(PortName));
    if (Error != ERROR_SUCCESS)
        return Error;

    EnterCriticalSection(&Monitor->Section);
    Error = IppMonFindEndpoint(Monitor, PortName) ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
    LeaveCriticalSection(&Monitor->Section);
    return Error;
}

static DWORD
IppMonProbeOnly(PIPPMON_HANDLE Monitor, PCWSTR PrinterUri)
{
    IPPMON_RESPONSE Response;
    PWSTR DocumentFormats = NULL;
    PWSTR MediaSupported = NULL;
    PWSTR MediaIntersect = NULL;
    PWSTR PrinterStateReasons = NULL;
    DWORD Error;

    ZeroMemory(&Response, sizeof(Response));
    Error = IppMonProbeAndConvert(Monitor, PrinterUri, &Response, &DocumentFormats,
                                  &MediaSupported, &MediaIntersect, &PrinterStateReasons);
    if (Error == ERROR_SUCCESS &&
        !IppMonAsciiListContains(Response.DocumentFormats, Response.DocumentFormatCount, "application/pdf"))
    {
        Error = ERROR_UNSUPPORTED_TYPE;
    }
    IppMonFreeProbeStrings(&DocumentFormats, &MediaSupported, &MediaIntersect, &PrinterStateReasons);
    IppMonFreeResponse(&Response);
    return Error;
}

static DWORD
IppMonProbeToOutput(PIPPMON_HANDLE Monitor, PCWSTR PrinterUri,
                    PBYTE OutputData, DWORD OutputSize, PDWORD OutputNeeded)
{
    IPPMON_RESPONSE Response;
    PWSTR DocumentFormats = NULL;
    PWSTR MediaSupported = NULL;
    PWSTR MediaIntersect = NULL;
    PWSTR PrinterStateReasons = NULL;
    DWORD Error;
    DWORD Status;

    ZeroMemory(&Response, sizeof(Response));
    Error = IppMonProbeAndConvert(Monitor, PrinterUri, &Response, &DocumentFormats,
                                  &MediaSupported, &MediaIntersect, &PrinterStateReasons);
    if (Error == ERROR_SUCCESS &&
        !IppMonAsciiListContains(Response.DocumentFormats, Response.DocumentFormatCount, "application/pdf"))
    {
        Error = ERROR_UNSUPPORTED_TYPE;
    }
    if (Error == ERROR_SUCCESS)
    {
        Status = Response.StatusCode;
        Error = IppMonWriteProbeOutput(OutputData, OutputSize, OutputNeeded, Status,
                                       DocumentFormats, MediaSupported, MediaIntersect,
                                       PrinterStateReasons);
    }

    IppMonFreeProbeStrings(&DocumentFormats, &MediaSupported, &MediaIntersect, &PrinterStateReasons);
    IppMonFreeResponse(&Response);
    return Error;
}

static DWORD
IppMonHandlePortIsValid(PIPPMON_XCV Xcv, PBYTE InputData, DWORD InputSize,
                        PBYTE OutputData, DWORD OutputSize, PDWORD OutputNeeded)
{
    WCHAR PortName[IPPMON_PORT_NAME_CHARS];
    PWSTR PrinterUri = NULL;
    PWSTR DocumentFormats = NULL;
    PWSTR MediaSupported = NULL;
    PWSTR MediaIntersect = NULL;
    DWORD Error;

    *OutputNeeded = 0;
    Error = IppMonCopyInputString(InputData, InputSize, PortName, ARRAYSIZE(PortName));
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = IppMonReadEndpoint(Xcv->Monitor, PortName, &PrinterUri, &DocumentFormats,
                               &MediaSupported, &MediaIntersect);
    if (Error == ERROR_FILE_NOT_FOUND)
        Error = ERROR_FILE_NOT_FOUND;
    else if (Error == ERROR_SUCCESS && !PrinterUri)
        Error = ERROR_DEVICE_NOT_CONNECTED;

    if (Error == ERROR_SUCCESS)
        Error = IppMonProbeOnly(Xcv->Monitor, PrinterUri);

    IppMonFreeString(PrinterUri);
    IppMonFreeString(DocumentFormats);
    IppMonFreeString(MediaSupported);
    IppMonFreeString(MediaIntersect);
    return Error;
}

static DWORD
IppMonHandleProbePort(PIPPMON_XCV Xcv, PBYTE InputData, DWORD InputSize,
                      PBYTE OutputData, DWORD OutputSize, PDWORD OutputNeeded)
{
    WCHAR PortName[IPPMON_PORT_NAME_CHARS];
    PWSTR PrinterUri = NULL;
    PWSTR DocumentFormats = NULL;
    PWSTR MediaSupported = NULL;
    PWSTR MediaIntersect = NULL;
    DWORD Error;

    *OutputNeeded = 0;
    Error = IppMonCopyInputString(InputData, InputSize, PortName, ARRAYSIZE(PortName));
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = IppMonReadEndpoint(Xcv->Monitor, PortName, &PrinterUri, &DocumentFormats,
                               &MediaSupported, &MediaIntersect);
    if (Error == ERROR_SUCCESS && !PrinterUri)
        Error = ERROR_DEVICE_NOT_CONNECTED;
    if (Error == ERROR_SUCCESS)
        Error = IppMonProbeToOutput(Xcv->Monitor, PrinterUri, OutputData, OutputSize, OutputNeeded);

    IppMonFreeString(PrinterUri);
    IppMonFreeString(DocumentFormats);
    IppMonFreeString(MediaSupported);
    IppMonFreeString(MediaIntersect);
    return Error;
}

static DWORD
IppMonHandleProbeUri(PIPPMON_XCV Xcv, PBYTE InputData, DWORD InputSize,
                     PBYTE OutputData, DWORD OutputSize, PDWORD OutputNeeded)
{
    WCHAR PrinterUri[IPPMON_URI_CHARS];
    DWORD Error;

    *OutputNeeded = 0;
    Error = IppMonCopyInputString(InputData, InputSize, PrinterUri, ARRAYSIZE(PrinterUri));
    if (Error != ERROR_SUCCESS)
        return Error;

    return IppMonProbeToOutput(Xcv->Monitor, PrinterUri, OutputData, OutputSize, OutputNeeded);
}

static DWORD
IppMonHandleCheckApPortSupport(PIPPMON_XCV Xcv, PBYTE InputData, DWORD InputSize,
                               PBYTE OutputData, DWORD OutputSize, PDWORD OutputNeeded)
{
    DWORD Zero = 0;

    *OutputNeeded = sizeof(Zero);
    if (!OutputData || OutputSize < sizeof(Zero))
        return ERROR_INSUFFICIENT_BUFFER;
    CopyMemory(OutputData, &Zero, sizeof(Zero));
    return ERROR_SUCCESS;
}

static DWORD
IppMonHandleConfigApPort(PIPPMON_XCV Xcv, PBYTE InputData, DWORD InputSize,
                         PBYTE OutputData, DWORD OutputSize, PDWORD OutputNeeded)
{
    IPPMON_APPORT_DATA_1 PortData;
    WCHAR PortName[IPPMON_PORT_NAME_CHARS];
    IPPMON_RESPONSE Response;
    PWSTR DocumentFormats = NULL;
    PWSTR MediaSupported = NULL;
    PWSTR MediaIntersect = NULL;
    PWSTR PrinterStateReasons = NULL;
    HANDLE Token = NULL;
    DWORD Error;

    *OutputNeeded = 0;
    if (!(Xcv->GrantedAccess & SERVER_ACCESS_ADMINISTER))
        return ERROR_ACCESS_DENIED;
    if (!Xcv->IsPort)
        return ERROR_INVALID_PARAMETER;
    if (wcslen(Xcv->ObjectName) >= ARRAYSIZE(PortName))
        return ERROR_INVALID_NAME;

    wcscpy(PortName, Xcv->ObjectName);
    Error = IppMonCopyApportInput(InputData, InputSize, &PortData);
    if (Error != ERROR_SUCCESS)
        return Error;

    Token = RevertToPrinterSelf();
    if (!Token)
        return GetLastError();

    ZeroMemory(&Response, sizeof(Response));
    Error = IppMonProbeAndConvert(Xcv->Monitor, PortData.DeviceOrServiceUrl, &Response,
                                  &DocumentFormats, &MediaSupported, &MediaIntersect,
                                  &PrinterStateReasons);
    if (Error == ERROR_SUCCESS)
    {
        Error = IppMonStoreEndpoint(Xcv->Monitor, PortName, PortData.DeviceOrServiceUrl,
                                    DocumentFormats, MediaSupported, MediaIntersect);
        if (Error == ERROR_SUCCESS)
            Error = IppMonUpdateEndpoint(Xcv->Monitor, PortName, PortData.DeviceOrServiceUrl,
                                         DocumentFormats, MediaSupported, MediaIntersect);
    }

    ImpersonatePrinterClient(Token);
    IppMonFreeProbeStrings(&DocumentFormats, &MediaSupported, &MediaIntersect, &PrinterStateReasons);
    IppMonFreeResponse(&Response);
    return Error;
}

static DWORD
IppMonHandleGetApPortInfo(PIPPMON_XCV Xcv, PBYTE OutputData, DWORD OutputSize, PDWORD OutputNeeded)
{
    IPPMON_APPORT_DATA_1 PortData;
    PWSTR PrinterUri = NULL;
    PWSTR DocumentFormats = NULL;
    PWSTR MediaSupported = NULL;
    PWSTR MediaIntersect = NULL;
    DWORD Error;

    *OutputNeeded = sizeof(PortData);
    if (!Xcv->IsPort)
        return ERROR_INVALID_PARAMETER;
    if (!OutputData || OutputSize < sizeof(PortData))
        return ERROR_INSUFFICIENT_BUFFER;

    Error = IppMonReadEndpoint(Xcv->Monitor, Xcv->ObjectName, &PrinterUri, &DocumentFormats,
                               &MediaSupported, &MediaIntersect);
    if (Error == ERROR_SUCCESS && !PrinterUri)
        Error = ERROR_DEVICE_NOT_CONNECTED;
    if (Error == ERROR_SUCCESS && wcslen(PrinterUri) >= ARRAYSIZE(PortData.DeviceOrServiceUrl))
        Error = ERROR_INVALID_DATA;
    if (Error == ERROR_SUCCESS)
    {
        ZeroMemory(&PortData, sizeof(PortData));
        PortData.Version = IPPMON_AP_VERSION;
        PortData.Protocol = IPPMON_PROTOCOL_IPP;
        wcscpy(PortData.DeviceOrServiceUrl, PrinterUri);
        CopyMemory(OutputData, &PortData, sizeof(PortData));
    }

    IppMonFreeString(PrinterUri);
    IppMonFreeString(DocumentFormats);
    IppMonFreeString(MediaSupported);
    IppMonFreeString(MediaIntersect);
    return Error;
}

BOOL WINAPI
IppMonXcvOpenPort(HANDLE hMonitor, PCWSTR pszObject, ACCESS_MASK GrantedAccess, PHANDLE phXcv)
{
    PIPPMON_HANDLE Monitor = hMonitor;
    PIPPMON_XCV Xcv;
    BOOL IsPort;
    DWORD Error = ERROR_SUCCESS;

    if (!Monitor || !pszObject || !*pszObject || !phXcv)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    EnterCriticalSection(&Monitor->Section);
    IsPort = IppMonFindEndpoint(Monitor, pszObject) != NULL;
    LeaveCriticalSection(&Monitor->Section);
    if (!IsPort && _wcsicmp(pszObject, IPPMONITOR_NAME_W))
    {
        SetLastError(ERROR_INVALID_NAME);
        return FALSE;
    }

    Xcv = DllAllocSplMem(sizeof(*Xcv));
    if (!Xcv)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Xcv->ObjectName = DllAllocSplMem((wcslen(pszObject) + 1) * sizeof(WCHAR));
    if (!Xcv->ObjectName)
    {
        DllFreeSplMem(Xcv);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    wcscpy(Xcv->ObjectName, pszObject);
    Xcv->GrantedAccess = GrantedAccess;
    Xcv->Monitor = Monitor;
    Xcv->IsPort = IsPort;

    EnterCriticalSection(&Monitor->Section);
    InsertTailList(&Monitor->XcvHandles, &Xcv->Entry);
    LeaveCriticalSection(&Monitor->Section);

    *phXcv = Xcv;
    SetLastError(Error);
    return TRUE;
}

DWORD WINAPI
IppMonXcvDataPort(HANDLE hXcv, PCWSTR pszDataName, PBYTE pInputData, DWORD cbInputData,
                  PBYTE pOutputData, DWORD cbOutputData, PDWORD pcbOutputNeeded)
{
    PIPPMON_XCV Xcv = hXcv;

    if (!Xcv || !pszDataName || !pcbOutputNeeded)
        return ERROR_INVALID_PARAMETER;

    *pcbOutputNeeded = 0;
    if (!_wcsicmp(pszDataName, L"AddPort"))
        return IppMonHandleAddPort(Xcv, pInputData, cbInputData, pcbOutputNeeded);
    if (!_wcsicmp(pszDataName, L"DeletePort"))
        return IppMonHandleDeletePort(Xcv, pInputData, cbInputData, pcbOutputNeeded);
    if (!_wcsicmp(pszDataName, L"PortExists"))
        return IppMonHandlePortExists(Xcv->Monitor, pInputData, cbInputData, pcbOutputNeeded);
    if (!_wcsicmp(pszDataName, L"PortIsValid"))
        return IppMonHandlePortIsValid(Xcv, pInputData, cbInputData, pOutputData, cbOutputData, pcbOutputNeeded);
    if (!_wcsicmp(pszDataName, L"IppMonProbePort"))
        return IppMonHandleProbePort(Xcv, pInputData, cbInputData, pOutputData, cbOutputData, pcbOutputNeeded);
    if (!_wcsicmp(pszDataName, L"IppMonProbeUri"))
        return IppMonHandleProbeUri(Xcv, pInputData, cbInputData, pOutputData, cbOutputData, pcbOutputNeeded);
    if (!_wcsicmp(pszDataName, L"CheckAPPortSupport"))
        return IppMonHandleCheckApPortSupport(Xcv, pInputData, cbInputData, pOutputData, cbOutputData, pcbOutputNeeded);
    if (!_wcsicmp(pszDataName, L"ConfigAPPort"))
        return IppMonHandleConfigApPort(Xcv, pInputData, cbInputData, pOutputData, cbOutputData, pcbOutputNeeded);
    if (!_wcsicmp(pszDataName, L"GetAPPortInfo"))
        return IppMonHandleGetApPortInfo(Xcv, pOutputData, cbOutputData, pcbOutputNeeded);
    if (!_wcsicmp(pszDataName, L"MonitorUI"))
    {
        static WCHAR MonitorUi[] = L"ippmon.dll";
        DWORD Needed = sizeof(MonitorUi);

        *pcbOutputNeeded = Needed;
        if (!pOutputData || cbOutputData < Needed)
            return ERROR_INSUFFICIENT_BUFFER;
        CopyMemory(pOutputData, MonitorUi, Needed);
        return ERROR_SUCCESS;
    }

    return ERROR_INVALID_PARAMETER;
}

BOOL WINAPI
IppMonXcvClosePort(HANDLE hXcv)
{
    PIPPMON_XCV Xcv = hXcv;
    PIPPMON_HANDLE Monitor;

    if (!Xcv)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Monitor = Xcv->Monitor;
    EnterCriticalSection(&Monitor->Section);
    RemoveEntryList(&Xcv->Entry);
    LeaveCriticalSection(&Monitor->Section);

    IppMonFreeString(Xcv->ObjectName);
    DllFreeSplMem(Xcv);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}
