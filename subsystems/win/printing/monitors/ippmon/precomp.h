/*
 * PROJECT:     LiberNT Internet Printing Port Monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared types for the IPP port monitor
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define WIN32_NO_STATUS
#include <stdlib.h>
#include <string.h>

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <winnls.h>
#include <winspool.h>
#include <winsplp.h>
#include <winhttp.h>
#include <strsafe.h>
#include <ndk/rtlfuncs.h>

#include <spoolss.h>

#include <wine/debug.h>
WINE_DEFAULT_DEBUG_CHANNEL(ippmon);

#define IPPMONITOR_NAME_W L"Internet Printing Port"
#define IPPMONITOR_DESCRIPTION_W L"Internet Printing Protocol Port"
#define IPPMONITOR_DLL_W L"ippmon.dll"
#define IPPMONITOR_PORTS_KEY_W L"Ports"
#define IPPMONITOR_VALUE_PRINTER_URI_W L"PrinterUri"
#define IPPMONITOR_VALUE_DOCUMENT_FORMATS_W L"DocumentFormats"
#define IPPMONITOR_VALUE_MEDIA_SUPPORTED_W L"MediaSupported"
#define IPPMONITOR_VALUE_MEDIA_INTERSECT_W L"MediaIntersect"

#define IPPMON_AP_VERSION 1
#define IPPMON_PROTOCOL_IPP 2
#define IPPMON_URI_CHARS 260
#define IPPMON_URI_VALUE_MAX 1023
#define IPPMON_PORT_NAME_CHARS 256
#define IPPMON_PROBE_TIMEOUT_MS 5000
#define IPPMON_JOB_TIMEOUT_MS 30000
#define IPPMON_RESPONSE_MAX_BYTES (1024 * 1024)
#define IPPMON_JOB_BYTES_MAX (256ull * 1024ull * 1024ull)

/* RFC 8011 appendix B.1.5.8: server-error-busy is a temporary rejection and
 * the client is expected to resubmit the unmodified request. The resubmission
 * budget stays bounded so a printer that never clears its busy state still
 * produces a visible error instead of a job stuck in printing. */
#define IPP_STATUS_SERVER_ERROR_BUSY 0x0507
#define IPPMON_BUSY_RETRY_COUNT 8

typedef struct _IPPMON_APPORT_DATA_1
{
    DWORD Version;
    DWORD Protocol;
    WCHAR DeviceOrServiceUrl[IPPMON_URI_CHARS];
} IPPMON_APPORT_DATA_1, *PIPPMON_APPORT_DATA_1;

C_ASSERT(sizeof(IPPMON_APPORT_DATA_1) == 528);

typedef struct _IPPMON_ENDPOINT_ADDRESS
{
    WCHAR HostName[256];
    WCHAR ObjectPath[IPPMON_URI_CHARS];
    CHAR PrinterUriA[IPPMON_URI_CHARS];
    INTERNET_PORT Port;
    BOOL Secure;
} IPPMON_ENDPOINT_ADDRESS, *PIPPMON_ENDPOINT_ADDRESS;

typedef struct _IPPMON_ENDPOINT
{
    LIST_ENTRY Entry;
    PWSTR PortName;
    PWSTR PrinterUri;
    PWSTR DocumentFormats;
    PWSTR MediaSupported;
    PWSTR MediaIntersect;
} IPPMON_ENDPOINT, *PIPPMON_ENDPOINT;

typedef enum _IPPMON_PORT_STATE
{
    IppPortIdle,
    IppPortDocumentOpen,
    IppPortSubmitting,
    IppPortComplete,
    IppPortFailed
} IPPMON_PORT_STATE;

typedef struct _IPPMON_HANDLE
{
    CRITICAL_SECTION Section;
    LIST_ENTRY Endpoints;
    LIST_ENTRY LivePorts;
    LIST_ENTRY XcvHandles;
    HINTERNET HttpSession;
    HKEYMONITOR RegistryRoot;
    HKEYMONITOR PortsKey;
    HANDLE Spooler;
    PMONITORREG MonitorReg;
    LONG RequestId;
    LONG TempFileSequence;
    WCHAR TempDirectory[MAX_PATH];
} IPPMON_HANDLE, *PIPPMON_HANDLE;

typedef struct _IPPMON_PORT
{
    LIST_ENTRY Entry;
    PIPPMON_HANDLE Monitor;
    PWSTR PortName;
    PWSTR PrinterUri;
    BOOL ProbeRaster;
    IPPMON_ENDPOINT_ADDRESS Address;
    CRITICAL_SECTION Section;
    IPPMON_PORT_STATE State;
    DWORD JobId;
    PWSTR JobName;
    HANDLE Printer;
    HANDLE DocumentFile;
    WCHAR DocumentPath[MAX_PATH];
    ULONGLONG DocumentSize;
    DWORD RemoteJobId;
    PWSTR RemoteJobUri;
    DWORD RemoteJobState;
    DWORD SubmissionError;
} IPPMON_PORT, *PIPPMON_PORT;

typedef struct _IPPMON_XCV
{
    LIST_ENTRY Entry;
    ACCESS_MASK GrantedAccess;
    PIPPMON_HANDLE Monitor;
    PWSTR ObjectName;
    BOOL IsPort;
} IPPMON_XCV, *PIPPMON_XCV;

typedef struct _IPPMON_RESPONSE
{
    DWORD StatusCode;
    DWORD RequestId;
    PSTR DocumentFormats;
    DWORD DocumentFormatCount;
    PSTR MediaSupported;
    DWORD MediaSupportedCount;
    BOOL PclmRle;
    BOOL Pclm600;
    BOOL Pclm64;
    BOOL Pclm128;
    BOOL Pwg300, PwgGray, PwgRgb;
    BOOL Simplex, LongEdge, ShortEdge, HaveBack;
    DWORD Back;
    CHAR DefaultMedia[128];
    PSTR PrinterStateReasons;
    DWORD PrinterStateReasonCount;
    DWORD JobId;
    DWORD JobState;
    PWSTR JobUri;
} IPPMON_RESPONSE, *PIPPMON_RESPONSE;

VOID WINAPI IppMonShutdown(HANDLE hMonitor);

BOOL IppMonPortOpen(PIPPMON_HANDLE Monitor, PCWSTR PortName);
BOOL WINAPI IppMonOpenPort(HANDLE hMonitor, PWSTR pName, PHANDLE pHandle);
BOOL WINAPI IppMonStartDocPort(HANDLE hPort, PWSTR pPrinterName, DWORD JobId, DWORD Level, PBYTE pDocInfo);
BOOL WINAPI IppMonWritePort(HANDLE hPort, PBYTE pBuffer, DWORD cbBuf, PDWORD pcbWritten);
BOOL WINAPI IppMonReadPort(HANDLE hPort, PBYTE pBuffer, DWORD cbBuffer, PDWORD pcbRead);
BOOL WINAPI IppMonEndDocPort(HANDLE hPort);
BOOL WINAPI IppMonClosePort(HANDLE hPort);
BOOL WINAPI IppMonEnumPorts(HANDLE hMonitor, PWSTR pName, DWORD Level, PBYTE pPorts, DWORD cbBuf, PDWORD pcbNeeded, PDWORD pcReturned);
BOOL WINAPI IppMonAddPort(HANDLE hMonitor, LPWSTR pName, HWND hWnd, LPWSTR pMonitorName);
BOOL WINAPI IppMonAddPortEx(HANDLE hMonitor, LPWSTR pName, DWORD Level, LPBYTE lpBuffer, LPWSTR lpMonitorName);
BOOL WINAPI IppMonConfigurePort(HANDLE hMonitor, LPWSTR pName, HWND hWnd, LPWSTR pPortName);
BOOL WINAPI IppMonDeletePort(HANDLE hMonitor, LPWSTR pName, HWND hWnd, LPWSTR pPortName);
BOOL WINAPI IppMonGetPrinterDataFromPort(HANDLE hPort, DWORD ControlID, PWSTR pValueName, PWSTR lpInBuffer, DWORD cbInBuffer, PWSTR lpOutBuffer, DWORD cbOutBuffer, PDWORD lpcbReturned);
BOOL WINAPI IppMonSetPortTimeOuts(HANDLE hPort, LPCOMMTIMEOUTS lpCTO, DWORD Reserved);

BOOL WINAPI IppMonXcvOpenPort(HANDLE hMonitor, PCWSTR pszObject, ACCESS_MASK GrantedAccess, PHANDLE phXcv);
DWORD WINAPI IppMonXcvDataPort(HANDLE hXcv, PCWSTR pszDataName, PBYTE pInputData, DWORD cbInputData, PBYTE pOutputData, DWORD cbOutputData, PDWORD pcbOutputNeeded);
BOOL WINAPI IppMonXcvClosePort(HANDLE hXcv);

BOOL IppMonIsValidPortName(PCWSTR PortName);
PIPPMON_ENDPOINT IppMonFindEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName);
DWORD IppMonLoadEndpoints(PIPPMON_HANDLE Monitor);
VOID IppMonFreeEndpoint(PIPPMON_ENDPOINT Endpoint);
DWORD IppMonCreatePortKey(PIPPMON_HANDLE Monitor, PCWSTR PortName);
DWORD IppMonDeletePortKey(PIPPMON_HANDLE Monitor, PCWSTR PortName);
DWORD IppMonStoreEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName, PCWSTR PrinterUri, PCWSTR DocumentFormats, PCWSTR MediaSupported, PCWSTR MediaIntersect);
DWORD IppMonUpdateEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName, PCWSTR PrinterUri, PCWSTR DocumentFormats, PCWSTR MediaSupported, PCWSTR MediaIntersect);
DWORD IppMonReadEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName, PWSTR *PrinterUri, PWSTR *DocumentFormats, PWSTR *MediaSupported, PWSTR *MediaIntersect);
DWORD IppMonAddUnconfiguredEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName);
DWORD IppMonRemoveEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PortName);
VOID IppMonFreeString(PWSTR String);

BOOL IppMonGetJobStatus(HANDLE Printer, DWORD JobId, PDWORD Status);
DWORD IppMonParseUri(PCWSTR Uri, PIPPMON_ENDPOINT_ADDRESS Address);
DWORD IppMonSelectFormat(PIPPMON_RESPONSE Response, PDWORD StripHeight);
DWORD IppMonProbeEndpoint(PIPPMON_HANDLE Monitor, PCWSTR PrinterUri, PIPPMON_RESPONSE Response);
DWORD IppMonSubmitDocument(PIPPMON_HANDLE Monitor, PIPPMON_ENDPOINT_ADDRESS Address, PIPPMON_PORT Port, PCWSTR JobName, HANDLE DocumentFile, ULONGLONG DocumentSize, PIPPMON_RESPONSE Response);
DWORD IppMonCancelJob(PIPPMON_HANDLE Monitor, PIPPMON_ENDPOINT_ADDRESS Address, DWORD JobId);
DWORD IppMonGetJobAttributes(PIPPMON_HANDLE Monitor, PIPPMON_ENDPOINT_ADDRESS Address, DWORD JobId, PIPPMON_RESPONSE Response);
VOID IppMonFreeResponse(PIPPMON_RESPONSE Response);
DWORD IppMonAsciiListToMultiSz(PCSTR Values, DWORD Count, PWSTR *MultiSz);
BOOL IppMonAsciiListContains(PCSTR Values, DWORD Count, PCSTR Value);
DWORD IppMonIntersectMedia(PCSTR Values, DWORD Count, PCSTR DefaultMedia, PWSTR *MultiSz);
DWORD IppMonNextRequestId(PIPPMON_HANDLE Monitor);
