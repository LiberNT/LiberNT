/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPP port monitor registration, configuration, persistence and printing tests
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>

#include <prtcontract.h>
#include <rawpdf.h>

#define IPP_MONITOR_NAME L"Internet Printing Port"
#define IPP_PORT1 L"IPPP2A:"
#define IPP_PORT2 L"IPPP2B:"
#define IPP_QUEUE1 L"P2 IPP A"
#define IPP_QUEUE2 L"P2 IPP B"
#define IPP_DRIVER_NAME L"LiberNT Print to File"
#define IPP_JOB_WAIT_MS 20000

typedef struct _IPPTEST_APPORT_DATA_1
{
    DWORD Version;
    DWORD Protocol;
    WCHAR DeviceOrServiceUrl[260];
} IPPTEST_APPORT_DATA_1;

typedef struct _IPPTEST_PROBE_OUTPUT
{
    DWORD Version;
    DWORD IppStatus;
    DWORD DocumentFormatCount;
    DWORD MediaSupportedCount;
    DWORD MediaIntersectCount;
    DWORD PrinterStateReasonCount;
    DWORD DocumentFormatsOffset;
    DWORD MediaSupportedOffset;
    DWORD MediaIntersectionOffset;
    DWORD PrinterStateReasonsOffset;
} IPPTEST_PROBE_OUTPUT;

static DWORD
IppTest_Xcv(HANDLE hXcv, PCWSTR pwszCommand, PVOID pvInput, DWORD cbInput,
            PVOID pvOutput, DWORD cbOutput, PDWORD pcbOutputNeeded, PBOOL pbApiResult)
{
    DWORD dwNeeded = 0;
    DWORD dwStatus = ERROR_INVALID_PARAMETER;
    BOOL bResult;

    SetLastError(ERROR_SUCCESS);
    bResult = XcvDataW(hXcv, pwszCommand, (PBYTE)pvInput, cbInput,
                       (PBYTE)pvOutput, cbOutput, &dwNeeded, &dwStatus);
    if (pcbOutputNeeded)
        *pcbOutputNeeded = dwNeeded;
    if (pbApiResult)
        *pbApiResult = bResult;
    return dwStatus;
}

static BOOL
IppTest_OpenXcvMonitor(PHANDLE phXcv, DWORD dwAccess)
{
    WCHAR wszName[256];
    PRINTER_DEFAULTSW Defaults;

    wcscpy(wszName, L", XcvMonitor ");
    wcscat(wszName, IPP_MONITOR_NAME);
    ZeroMemory(&Defaults, sizeof(Defaults));
    Defaults.DesiredAccess = dwAccess;
    return OpenPrinterW(wszName, phXcv, &Defaults);
}

static BOOL
IppTest_OpenXcvPort(PCWSTR pwszPort, PHANDLE phXcv, DWORD dwAccess)
{
    WCHAR wszName[256];
    PRINTER_DEFAULTSW Defaults;

    wcscpy(wszName, L", XcvPort ");
    wcscat(wszName, pwszPort);
    ZeroMemory(&Defaults, sizeof(Defaults));
    Defaults.DesiredAccess = dwAccess;
    return OpenPrinterW(wszName, phXcv, &Defaults);
}

static BOOL
IppTest_FindMonitor(PCWSTR pwszMonitor)
{
    BYTE abBuffer[8192];
    DWORD cbNeeded = 0;
    DWORD cReturned = 0;
    DWORD i;
    BOOL bResult;

    bResult = EnumMonitorsW(NULL, 1, abBuffer, sizeof(abBuffer), &cbNeeded, &cReturned);
    if (!bResult)
        return FALSE;

    for (i = 0; i < cReturned; i++)
    {
        PMONITOR_INFO_1W pInfo = (PMONITOR_INFO_1W)abBuffer + i;
        if (!_wcsicmp(pInfo->pName, pwszMonitor))
            return TRUE;
    }
    return FALSE;
}

static BOOL
IppTest_StringInBuffer(PCWSTR pwszString, PBYTE pbBuffer, DWORD cbBuffer, PBYTE pbStructEnd)
{
    PCWSTR pwszScan;
    PBYTE pbEnd = pbBuffer + cbBuffer;

    if (!pwszString)
        return TRUE;
    if ((PBYTE)pwszString < pbStructEnd || (PBYTE)pwszString >= pbEnd || ((ULONG_PTR)pwszString & 1))
        return FALSE;

    pwszScan = pwszString;
    while ((PBYTE)(pwszScan + 1) <= pbEnd)
    {
        if (!*pwszScan)
            return TRUE;
        pwszScan++;
    }
    return FALSE;
}

static BOOL
IppTest_CheckPortStrings(PCWSTR pwszString, PCWSTR pwszLabel, PBYTE pbBuffer, DWORD cbBuffer, PBYTE pbStructEnd)
{
    BOOL bValid = IppTest_StringInBuffer(pwszString, pbBuffer, cbBuffer, pbStructEnd);
    ok(bValid, "%S points outside the EnumPortsW buffer or is unterminated\n", pwszLabel);
    return bValid;
}

static VOID
IppTest_CheckEnumPortsIntegrity(VOID)
{
    PBYTE pbBuffer = NULL;
    PBYTE pbStructEnd;
    DWORD cbNeeded = 0;
    DWORD cReturned = 0;
    DWORD i;
    BOOL bValid = TRUE;
    BOOL bResult;

    SetLastError(ERROR_SUCCESS);
    bResult = EnumPortsW(NULL, 1, NULL, 0, &cbNeeded, &cReturned);
    ok(!bResult, "EnumPortsW level 1 size query unexpectedly succeeded\n");
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER, "EnumPortsW level 1 size query error %lu\n", GetLastError());
    ok(cbNeeded != 0, "EnumPortsW level 1 reports no packed size\n");
    if (!cbNeeded)
        return;

    pbBuffer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbNeeded);
    ok(pbBuffer != NULL, "EnumPortsW allocation failed\n");
    if (!pbBuffer)
        return;

    bResult = EnumPortsW(NULL, 1, pbBuffer, cbNeeded, &cbNeeded, &cReturned);
    ok(bResult, "EnumPortsW level 1 failed with %lu\n", GetLastError());
    ok(cReturned != 0, "EnumPortsW level 1 returned no ports\n");
    if (!bResult || cReturned > cbNeeded / sizeof(PORT_INFO_1W))
    {
        ok(0, "EnumPortsW level 1 count %lu invalid for %lu bytes\n", cReturned, cbNeeded);
        goto Cleanup;
    }

    pbStructEnd = pbBuffer + cReturned * sizeof(PORT_INFO_1W);
    for (i = 0; i < cReturned; i++)
    {
        PPORT_INFO_1W pInfo = (PPORT_INFO_1W)pbBuffer + i;
        if (!IppTest_CheckPortStrings(pInfo->pName, L"port pName", pbBuffer, cbNeeded, pbStructEnd))
            bValid = FALSE;
    }
    ok(bValid, "EnumPortsW level 1 packed output failed integrity checks\n");

Cleanup:
    HeapFree(GetProcessHeap(), 0, pbBuffer);
}

static BOOL
IppTest_FindPort(PCWSTR pwszPort)
{
    PBYTE pbBuffer = NULL;
    DWORD cbNeeded = 0;
    DWORD cReturned = 0;
    DWORD i;
    BOOL bFound = FALSE;
    BOOL bResult;

    EnumPortsW(NULL, 1, NULL, 0, &cbNeeded, &cReturned);
    if (!cbNeeded)
        return FALSE;

    pbBuffer = HeapAlloc(GetProcessHeap(), 0, cbNeeded);
    if (!pbBuffer)
        return FALSE;

    bResult = EnumPortsW(NULL, 1, pbBuffer, cbNeeded, &cbNeeded, &cReturned);
    if (bResult)
    {
        for (i = 0; i < cReturned; i++)
        {
            PPORT_INFO_1W pInfo = (PPORT_INFO_1W)pbBuffer + i;
            if (!_wcsicmp(pInfo->pName, pwszPort))
            {
                bFound = TRUE;
                break;
            }
        }
    }

    HeapFree(GetProcessHeap(), 0, pbBuffer);
    return bFound;
}

static VOID
IppTest_DeletePrinterIfPresent(PCWSTR pwszPrinter)
{
    HANDLE hPrinter;
    PRINTER_DEFAULTSW Defaults;
    BOOL bDeleted = TRUE;
    BOOL bClosed = TRUE;

    ZeroMemory(&Defaults, sizeof(Defaults));
    Defaults.DesiredAccess = PRINTER_ACCESS_ADMINISTER;
    if (OpenPrinterW((PWSTR)pwszPrinter, &hPrinter, &Defaults))
    {
        bDeleted = DeletePrinter(hPrinter);
        ok(bDeleted, "DeletePrinter %S failed with %lu\n", pwszPrinter, GetLastError());
        bClosed = ClosePrinter(hPrinter);
        ok(bClosed, "ClosePrinter %S failed with %lu\n", pwszPrinter, GetLastError());
    }
}

static BOOL
IppTest_GetPrinterPort(PCWSTR pwszPrinter, PWSTR pwszPort, DWORD cchPort)
{
    BYTE abBuffer[4096];
    DWORD cbNeeded = 0;
    HANDLE hPrinter;
    PPRINTER_INFO_2W pInfo;
    BOOL bResult = FALSE;

    if (!OpenPrinterW((PWSTR)pwszPrinter, &hPrinter, NULL))
        return FALSE;

    if (GetPrinterW(hPrinter, 2, abBuffer, sizeof(abBuffer), &cbNeeded))
    {
        pInfo = (PPRINTER_INFO_2W)abBuffer;
        if (pInfo->pPortName && wcslen(pInfo->pPortName) < cchPort)
        {
            wcscpy(pwszPort, pInfo->pPortName);
            bResult = TRUE;
        }
    }

    ClosePrinter(hPrinter);
    return bResult;
}

static PCWSTR
IppTest_ProbeString(PBYTE pbProbe, DWORD dwOffset)
{
    if (!dwOffset)
        return NULL;
    return (PCWSTR)(pbProbe + dwOffset);
}

static BOOL
IppTest_MultiSzContains(PCWSTR pwszMulti, PCWSTR pwszValue)
{
    if (!pwszMulti)
        return FALSE;
    while (*pwszMulti)
    {
        if (!_wcsicmp(pwszMulti, pwszValue))
            return TRUE;
        pwszMulti += wcslen(pwszMulti) + 1;
    }
    return FALSE;
}

static DWORD
IppTest_ConfigurePort(HANDLE hMonitorXcv, PCWSTR pwszPort, PCWSTR pwszUri)
{
    HANDLE hPortXcv = NULL;
    IPPTEST_APPORT_DATA_1 PortData;
    IPPTEST_APPORT_DATA_1 ReadBack;
    DWORD dwStatus;
    DWORD dwNeeded;
    BOOL bApi;

    if (!IppTest_OpenXcvPort(pwszPort, &hPortXcv, SERVER_ACCESS_ADMINISTER))
        return GetLastError();

    ZeroMemory(&PortData, sizeof(PortData));
    PortData.Version = 1;
    PortData.Protocol = 2;
    wcscpy(PortData.DeviceOrServiceUrl, pwszUri);

    dwStatus = IppTest_Xcv(hPortXcv, L"ConfigAPPort", &PortData, sizeof(PortData),
                           NULL, 0, &dwNeeded, &bApi);
    ok(bApi, "ConfigAPPort XcvData API failed with %lu\n", GetLastError());
    ok(dwStatus == ERROR_SUCCESS, "ConfigAPPort %S -> %S status %lu\n", pwszPort, pwszUri, dwStatus);
    if (dwStatus != ERROR_SUCCESS)
        goto Cleanup;

    ZeroMemory(&ReadBack, sizeof(ReadBack));
    dwStatus = IppTest_Xcv(hPortXcv, L"GetAPPortInfo", NULL, 0,
                           &ReadBack, sizeof(ReadBack), &dwNeeded, &bApi);
    ok(bApi, "GetAPPortInfo XcvData API failed with %lu\n", GetLastError());
    ok(dwStatus == ERROR_SUCCESS, "GetAPPortInfo %S status %lu\n", pwszPort, dwStatus);
    ok(dwNeeded == sizeof(ReadBack), "GetAPPortInfo needed %lu expected %u\n", dwNeeded, (unsigned)sizeof(ReadBack));
    ok(ReadBack.Version == 1, "GetAPPortInfo version %lu\n", ReadBack.Version);
    ok(ReadBack.Protocol == 2, "GetAPPortInfo protocol %lu\n", ReadBack.Protocol);
    ok(!wcscmp(ReadBack.DeviceOrServiceUrl, pwszUri),
       "GetAPPortInfo URI %S expected %S\n", ReadBack.DeviceOrServiceUrl, pwszUri);

Cleanup:
    ClosePrinter(hPortXcv);
    return dwStatus;
}

static BOOL
IppTest_ProbePort(PCWSTR pwszPort, PBYTE pbProbe, DWORD cbProbe)
{
    HANDLE hMonitorXcv = NULL;
    DWORD dwStatus;
    DWORD dwNeeded = 0;
    BOOL bApi;
    BOOL bResult = FALSE;

    if (!IppTest_OpenXcvMonitor(&hMonitorXcv, SERVER_ACCESS_ADMINISTER))
        return FALSE;

    ZeroMemory(pbProbe, cbProbe);
    dwStatus = IppTest_Xcv(hMonitorXcv, L"IppMonProbePort", (PVOID)pwszPort,
                           (DWORD)((wcslen(pwszPort) + 1) * sizeof(WCHAR)),
                           pbProbe, cbProbe, &dwNeeded, &bApi);
    ok(bApi, "IppMonProbePort XcvData API failed with %lu\n", GetLastError());
    ok(dwStatus == ERROR_SUCCESS, "IppMonProbePort %S status %lu\n", pwszPort, dwStatus);
    bResult = (dwStatus == ERROR_SUCCESS && dwNeeded <= cbProbe);

    ClosePrinter(hMonitorXcv);
    return bResult;
}

static BOOL
IppTest_CheckProbe(PBYTE pbProbe, PCWSTR pwszLabel, BOOL bExpectTextPlain)
{
    IPPTEST_PROBE_OUTPUT Header;
    PCWSTR pwszFormats;
    PCWSTR pwszMedia;
    PCWSTR pwszIntersection;

    CopyMemory(&Header, pbProbe, sizeof(Header));
    ok(Header.Version == 1, "%S probe version %lu\n", pwszLabel, Header.Version);
    ok(Header.IppStatus == 0, "%S probe IPP status 0x%lx\n", pwszLabel, Header.IppStatus);

    pwszFormats = IppTest_ProbeString(pbProbe, Header.DocumentFormatsOffset);
    pwszMedia = IppTest_ProbeString(pbProbe, Header.MediaSupportedOffset);
    pwszIntersection = IppTest_ProbeString(pbProbe, Header.MediaIntersectionOffset);

    ok(pwszFormats != NULL, "%S probe has no document formats\n", pwszLabel);
    ok(pwszMedia != NULL, "%S probe has no supported media\n", pwszLabel);
    ok(pwszIntersection != NULL, "%S probe has no media intersection\n", pwszLabel);
    if (!pwszFormats || !pwszMedia || !pwszIntersection)
        return FALSE;

    ok(IppTest_MultiSzContains(pwszFormats, L"application/pdf"),
       "%S document formats do not contain application/pdf\n", pwszLabel);
    ok(IppTest_MultiSzContains(pwszMedia, L"iso_a4_210x297mm"),
       "%S printer media do not contain iso_a4_210x297mm\n", pwszLabel);
    ok(IppTest_MultiSzContains(pwszIntersection, L"iso_a4_210x297mm"),
       "%S media intersection does not contain iso_a4_210x297mm\n", pwszLabel);
    ok(IppTest_MultiSzContains(pwszFormats, L"text/plain") == bExpectTextPlain,
       "%S text/plain support mismatch\n", pwszLabel);
    return TRUE;
}

static BOOL
IppTest_AddPrinterQueue(PCWSTR pwszQueue, PCWSTR pwszPort, PHANDLE phPrinter)
{
    PRINTER_INFO_2W Info2;

    ZeroMemory(&Info2, sizeof(Info2));
    Info2.pPrinterName = (PWSTR)pwszQueue;
    Info2.pPortName = (PWSTR)pwszPort;
    Info2.pDriverName = (PWSTR)IPP_DRIVER_NAME;
    Info2.pPrintProcessor = (PWSTR)L"winprint";
    Info2.pDatatype = (PWSTR)L"RAW";

    *phPrinter = AddPrinterW(NULL, 2, (PBYTE)&Info2);
    return *phPrinter != NULL;
}

static BOOL
IppTest_PrintPdf(HANDLE hPrinter, PCWSTR pwszLabel, PCWSTR pwszDocumentName)
{
    DOC_INFO_1W DocInfo;
    PBYTE pbPdf = NULL;
    DWORD cbPdf;
    DWORD cbWritten = 0;
    DWORD dwJobId;
    DWORD dwLastStatus = 0;
    long lElapsed = 0;
    CHAR szChain[128];
    BOOL bGone;
    BOOL bResult = FALSE;

    cbPdf = RawPdf_Build(&pbPdf);
    ok(cbPdf != 0, "%S RawPdf_Build failed\n", pwszLabel);
    if (!cbPdf)
        return FALSE;

    ZeroMemory(&DocInfo, sizeof(DocInfo));
    DocInfo.pDocName = (PWSTR)pwszDocumentName;
    DocInfo.pDatatype = (PWSTR)L"RAW";

    dwJobId = StartDocPrinterW(hPrinter, 1, (PBYTE)&DocInfo);
    ok(dwJobId != 0, "%S StartDocPrinterW failed with %lu\n", pwszLabel, GetLastError());
    if (!dwJobId)
        goto Cleanup;

    ok(WritePrinter(hPrinter, pbPdf, cbPdf / 2, &cbWritten), "%S first WritePrinter failed with %lu\n", pwszLabel, GetLastError());
    ok(cbWritten == cbPdf / 2, "%S first WritePrinter wrote %lu of %lu\n", pwszLabel, cbWritten, cbPdf / 2);
    ok(WritePrinter(hPrinter, pbPdf + cbPdf / 2, cbPdf - cbPdf / 2, &cbWritten),
       "%S second WritePrinter failed with %lu\n", pwszLabel, GetLastError());
    ok(cbWritten == cbPdf - cbPdf / 2, "%S second WritePrinter wrote %lu of %lu\n", pwszLabel, cbWritten, cbPdf - cbPdf / 2);
    ok(EndDocPrinter(hPrinter), "%S EndDocPrinter failed with %lu\n", pwszLabel, GetLastError());

    szChain[0] = 0;
    bGone = PrtContract_WatchJob(hPrinter, dwJobId, IPP_JOB_WAIT_MS, &dwLastStatus, &lElapsed, szChain, sizeof(szChain));
    ok(bGone, "%S job %lu did not leave the queue, status 0x%lx chain %s\n", pwszLabel, dwJobId, dwLastStatus, szChain);
    bResult = bGone;

Cleanup:
    HeapFree(GetProcessHeap(), 0, pbPdf);
    return bResult;
}

static BOOL
IppTest_PrintPdfExpectRemoteError(HANDLE hPrinter, PCWSTR pwszLabel, PCWSTR pwszDocumentName)
{
    DOC_INFO_1W DocInfo;
    PBYTE pbPdf = NULL;
    DWORD cbPdf;
    DWORD cbWritten = 0;
    DWORD dwJobId;
    DWORD dwLastStatus = 0;
    DWORD dwStart;
    BOOL bResult = FALSE;

    cbPdf = RawPdf_Build(&pbPdf);
    ok(cbPdf != 0, "%S RawPdf_Build failed\n", pwszLabel);
    if (!cbPdf)
        return FALSE;

    ZeroMemory(&DocInfo, sizeof(DocInfo));
    DocInfo.pDocName = (PWSTR)pwszDocumentName;
    DocInfo.pDatatype = (PWSTR)L"RAW";

    dwJobId = StartDocPrinterW(hPrinter, 1, (PBYTE)&DocInfo);
    ok(dwJobId != 0, "%S StartDocPrinterW failed with %lu\n", pwszLabel, GetLastError());
    if (!dwJobId)
        goto Cleanup;

    ok(WritePrinter(hPrinter, pbPdf, cbPdf, &cbWritten), "%S WritePrinter failed with %lu\n", pwszLabel, GetLastError());
    ok(cbWritten == cbPdf, "%S WritePrinter wrote %lu of %lu\n", pwszLabel, cbWritten, cbPdf);
    ok(EndDocPrinter(hPrinter), "%S EndDocPrinter failed with %lu\n", pwszLabel, GetLastError());

    dwStart = GetTickCount();
    for (;;)
    {
        BYTE abJob[2048];
        DWORD cbNeeded = 0;
        DWORD dwStatus = 0;

        if (GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded))
        {
            PJOB_INFO_1W pJobInfo = (PJOB_INFO_1W)abJob;
            dwStatus = pJobInfo->Status;
            dwLastStatus = dwStatus;
            if ((dwStatus & JOB_STATUS_ERROR) && !(dwStatus & (JOB_STATUS_PRINTING | JOB_STATUS_SPOOLING)))
            {
                bResult = TRUE;
                break;
            }
        }
        else
        {
            break;
        }

        if ((long)(GetTickCount() - dwStart) > IPP_JOB_WAIT_MS)
            break;
        Sleep(100);
    }

    ok(bResult, "%S job %lu did not reach a terminal error state, status 0x%lx\n", pwszLabel, dwJobId, dwLastStatus);

Cleanup:
    HeapFree(GetProcessHeap(), 0, pbPdf);
    return bResult;
}

static DWORD
IppTest_CountIppTemporaryFiles(VOID)
{
    WCHAR wszPattern[MAX_PATH];
    WIN32_FIND_DATAW FindData;
    HANDLE hFind;
    DWORD dwCount = 0;

    if (!GetSystemDirectoryW(wszPattern, ARRAYSIZE(wszPattern) - 32))
        return 0;
    wcscat(wszPattern, L"\\spool\\ippmon\\ipp*.tmp");

    hFind = FindFirstFileW(wszPattern, &FindData);
    if (hFind == INVALID_HANDLE_VALUE)
        return 0;
    do
    {
        if (!(FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            dwCount++;
    } while (FindNextFileW(hFind, &FindData));
    FindClose(hFind);
    return dwCount;
}

static BOOL
IppTest_GetEnvironment(PCWSTR pwszName, PWSTR pwszValue, DWORD cchValue)
{
    DWORD dwLength = GetEnvironmentVariableW(pwszName, pwszValue, cchValue);
    return dwLength != 0 && dwLength < cchValue;
}

static VOID
IppTest_CleanupInitialState(HANDLE hMonitorXcv)
{
    WCHAR wszPort[64];
    DWORD dwStatus;
    DWORD dwNeeded;
    BOOL bApi;

    IppTest_DeletePrinterIfPresent(IPP_QUEUE1);
    IppTest_DeletePrinterIfPresent(IPP_QUEUE2);

    wcscpy(wszPort, IPP_PORT1);
    dwStatus = IppTest_Xcv(hMonitorXcv, L"PortExists", wszPort,
                           (DWORD)((wcslen(wszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    if (dwStatus == ERROR_SUCCESS)
        IppTest_Xcv(hMonitorXcv, L"DeletePort", wszPort,
                    (DWORD)((wcslen(wszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);

    wcscpy(wszPort, IPP_PORT2);
    dwStatus = IppTest_Xcv(hMonitorXcv, L"PortExists", wszPort,
                           (DWORD)((wcslen(wszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    if (dwStatus == ERROR_SUCCESS)
        IppTest_Xcv(hMonitorXcv, L"DeletePort", wszPort,
                    (DWORD)((wcslen(wszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
}

static VOID
IppTest_SetupAndExercise(PCWSTR pwszUri1, PCWSTR pwszUri2, PCWSTR pwszTextUri, PCWSTR pwszOfflineUri)
{
    MONITOR_INFO_2W MonitorInfo;
    HANDLE hMonitorXcv = NULL;
    HANDLE hNoAdminXcv = NULL;
    HANDLE hPrinter1 = NULL;
    HANDLE hPrinter2 = NULL;
    WCHAR wszPort[64];
    WCHAR wszPortRead[64];
    PBYTE pbProbe1 = NULL;
    PBYTE pbProbe2 = NULL;
    DWORD cbProbe = 32768;
    DWORD dwStatus;
    DWORD dwNeeded;
    DWORD dwSupport = 0xdeadbeef;
    BOOL bApi;
    BOOL bMonitorPresent;

    bMonitorPresent = IppTest_FindMonitor(IPP_MONITOR_NAME);
    if (!bMonitorPresent)
    {
        ZeroMemory(&MonitorInfo, sizeof(MonitorInfo));
        MonitorInfo.pName = (PWSTR)IPP_MONITOR_NAME;
        MonitorInfo.pDLLName = (PWSTR)L"ippmon.dll";
        ok(AddMonitorW(NULL, 2, (PBYTE)&MonitorInfo), "AddMonitorW failed with %lu\n", GetLastError());
        bMonitorPresent = IppTest_FindMonitor(IPP_MONITOR_NAME);
    }
    ok(bMonitorPresent, "IPP monitor is not registered\n");
    if (!bMonitorPresent)
        return;

    ok(IppTest_OpenXcvMonitor(&hMonitorXcv, SERVER_ACCESS_ADMINISTER),
       "OpenPrinterW XcvMonitor failed with %lu\n", GetLastError());
    if (!hMonitorXcv)
        return;

    if (IppTest_OpenXcvMonitor(&hNoAdminXcv, 0))
    {
        wcscpy(wszPort, L"IPPNOPRIV:");
        dwStatus = IppTest_Xcv(hNoAdminXcv, L"AddPort", wszPort,
                               (DWORD)((wcslen(wszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
        ok(bApi, "unprivileged AddPort XcvData API failed\n");
        ok(dwStatus == ERROR_ACCESS_DENIED, "unprivileged AddPort status %lu\n", dwStatus);
        if (dwStatus == ERROR_SUCCESS)
        {
            HANDLE hCleanup;
            if (IppTest_OpenXcvMonitor(&hCleanup, SERVER_ACCESS_ADMINISTER))
            {
                IppTest_Xcv(hCleanup, L"DeletePort", wszPort,
                            (DWORD)((wcslen(wszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
                ClosePrinter(hCleanup);
            }
        }
        ClosePrinter(hNoAdminXcv);
    }
    else
    {
        ok(0, "OpenPrinterW unprivileged XcvMonitor failed with %lu\n", GetLastError());
    }

    IppTest_CleanupInitialState(hMonitorXcv);

    wcscpy(wszPort, IPP_PORT1);
    dwStatus = IppTest_Xcv(hMonitorXcv, L"AddPort", wszPort,
                           (DWORD)((wcslen(wszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    ok(dwStatus == ERROR_SUCCESS, "AddPort %S status %lu\n", wszPort, dwStatus);
    wcscpy(wszPort, IPP_PORT2);
    dwStatus = IppTest_Xcv(hMonitorXcv, L"AddPort", wszPort,
                           (DWORD)((wcslen(wszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    ok(dwStatus == ERROR_SUCCESS, "AddPort %S status %lu\n", wszPort, dwStatus);

    ok(IppTest_FindPort(IPP_PORT1), "%S absent from EnumPortsW level 1\n", IPP_PORT1);
    ok(IppTest_FindPort(IPP_PORT2), "%S absent from EnumPortsW level 1\n", IPP_PORT2);

    dwNeeded = 0;
    dwSupport = 0xdeadbeef;
    dwStatus = IppTest_Xcv(hMonitorXcv, L"CheckAPPortSupport", NULL, 0,
                           &dwSupport, sizeof(dwSupport), &dwNeeded, &bApi);
    ok(dwStatus == ERROR_SUCCESS, "CheckAPPortSupport status %lu\n", dwStatus);
    ok(dwSupport == 0, "CheckAPPortSupport value 0x%lx\n", dwSupport);
    ok(dwNeeded == sizeof(dwSupport), "CheckAPPortSupport needed %lu\n", dwNeeded);

    if (IppTest_ConfigurePort(hMonitorXcv, IPP_PORT1, pwszUri1) != ERROR_SUCCESS)
        goto Cleanup;
    if (IppTest_ConfigurePort(hMonitorXcv, IPP_PORT2, pwszUri2) != ERROR_SUCCESS)
        goto Cleanup;

    pbProbe1 = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbProbe);
    pbProbe2 = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbProbe);
    ok(pbProbe1 != NULL && pbProbe2 != NULL, "probe allocation failed\n");
    if (!pbProbe1 || !pbProbe2)
        goto Cleanup;

    if (!IppTest_ProbePort(IPP_PORT1, pbProbe1, cbProbe))
        goto Cleanup;
    if (!IppTest_ProbePort(IPP_PORT2, pbProbe2, cbProbe))
        goto Cleanup;
    IppTest_CheckProbe(pbProbe1, L"port1", FALSE);
    IppTest_CheckProbe(pbProbe2, L"port2", TRUE);

    {
        WCHAR wszBadUri[] = L"http://10.0.2.2:631/ipp/print";
        dwStatus = IppTest_Xcv(hMonitorXcv, L"IppMonProbeUri", wszBadUri,
                               (DWORD)((wcslen(wszBadUri) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
        ok(dwStatus == ERROR_INVALID_NAME, "http URI probe status %lu\n", dwStatus);
    }

    if (pwszTextUri && *pwszTextUri)
    {
        dwStatus = IppTest_Xcv(hMonitorXcv, L"IppMonProbeUri", (PVOID)pwszTextUri,
                               (DWORD)((wcslen(pwszTextUri) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
        ok(dwStatus == ERROR_UNSUPPORTED_TYPE, "text-only URI probe status %lu\n", dwStatus);
    }

    if (pwszOfflineUri && *pwszOfflineUri)
    {
        dwStatus = IppTest_Xcv(hMonitorXcv, L"IppMonProbeUri", (PVOID)pwszOfflineUri,
                               (DWORD)((wcslen(pwszOfflineUri) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
        ok(dwStatus != ERROR_SUCCESS, "offline URI probe unexpectedly succeeded\n");
        trace("offline URI probe status %lu\n", dwStatus);
    }

    ok(IppTest_AddPrinterQueue(IPP_QUEUE1, IPP_PORT1, &hPrinter1),
       "AddPrinterW %S failed with %lu\n", IPP_QUEUE1, GetLastError());
    ok(IppTest_AddPrinterQueue(IPP_QUEUE2, IPP_PORT2, &hPrinter2),
       "AddPrinterW %S failed with %lu\n", IPP_QUEUE2, GetLastError());
    if (!hPrinter1 || !hPrinter2)
        goto Cleanup;

    {
        IPPTEST_PROBE_OUTPUT Header;
        PCWSTR First;
        BYTE Buffer[4096];
        DWORD Needed;
        PPRINTER_INFO_2W Info = (PPRINTER_INFO_2W)Buffer;

        CopyMemory(&Header, pbProbe1, sizeof(Header));
        First = IppTest_ProbeString(pbProbe1, Header.MediaIntersectionOffset);
        if (First && !wcscmp(First, L"iso_a4_210x297mm"))
        {
            ok(GetPrinterW(hPrinter1, 2, Buffer, sizeof(Buffer), &Needed) &&
               Info->pDevMode && (Info->pDevMode->dmFields & DM_PAPERSIZE) &&
               Info->pDevMode->dmPaperSize == DMPAPER_A4 &&
               !wcscmp(Info->pDevMode->dmFormName, L"A4"),
               "the queue did not adopt the A4 port profile\n");
        }
    }

    wszPortRead[0] = 0;
    ok(IppTest_GetPrinterPort(IPP_QUEUE1, wszPortRead, ARRAYSIZE(wszPortRead)), "GetPrinterW queue1 failed\n");
    ok(!wcscmp(wszPortRead, IPP_PORT1), "queue1 port %S expected %S\n", wszPortRead, IPP_PORT1);
    wszPortRead[0] = 0;
    ok(IppTest_GetPrinterPort(IPP_QUEUE2, wszPortRead, ARRAYSIZE(wszPortRead)), "GetPrinterW queue2 failed\n");
    ok(!wcscmp(wszPortRead, IPP_PORT2), "queue2 port %S expected %S\n", wszPortRead, IPP_PORT2);

    IppTest_PrintPdf(hPrinter1, L"queue1", L"IPP fixture job A");
    IppTest_PrintPdf(hPrinter2, L"queue2", L"IPP fixture job B");

    ok(IppTest_CountIppTemporaryFiles() == 0, "ippmon temporary file count %lu\n", IppTest_CountIppTemporaryFiles());

Cleanup:
    if (hPrinter1)
        ClosePrinter(hPrinter1);
    if (hPrinter2)
        ClosePrinter(hPrinter2);
    if (hMonitorXcv)
        ClosePrinter(hMonitorXcv);
    if (pbProbe1)
        HeapFree(GetProcessHeap(), 0, pbProbe1);
    if (pbProbe2)
        HeapFree(GetProcessHeap(), 0, pbProbe2);
}

static VOID
IppTest_VerifyPersistent(PCWSTR pwszUri1, PCWSTR pwszUri2, PCWSTR pwszTextUri)
{
    HANDLE hMonitorXcv = NULL;
    HANDLE hPrinter1 = NULL;
    WCHAR wszPortRead[64];
    PBYTE pbProbe1 = NULL;
    PBYTE pbProbe2 = NULL;
    DWORD cbProbe = 32768;
    DWORD dwStatus;
    DWORD dwNeeded;
    BOOL bApi;

    ok(IppTest_FindMonitor(IPP_MONITOR_NAME), "IPP monitor registration did not persist\n");
    ok(IppTest_FindPort(IPP_PORT1), "%S did not persist across reboot\n", IPP_PORT1);
    ok(IppTest_FindPort(IPP_PORT2), "%S did not persist across reboot\n", IPP_PORT2);

    wszPortRead[0] = 0;
    ok(IppTest_GetPrinterPort(IPP_QUEUE1, wszPortRead, ARRAYSIZE(wszPortRead)), "persistent GetPrinterW queue1 failed\n");
    ok(!wcscmp(wszPortRead, IPP_PORT1), "persistent queue1 port %S expected %S\n", wszPortRead, IPP_PORT1);
    wszPortRead[0] = 0;
    ok(IppTest_GetPrinterPort(IPP_QUEUE2, wszPortRead, ARRAYSIZE(wszPortRead)), "persistent GetPrinterW queue2 failed\n");
    ok(!wcscmp(wszPortRead, IPP_PORT2), "persistent queue2 port %S expected %S\n", wszPortRead, IPP_PORT2);

    if (IppTest_ConfigurePort(NULL, IPP_PORT1, pwszUri1) != ERROR_SUCCESS)
        ok(0, "persistent port1 URI validation failed\n");
    if (IppTest_ConfigurePort(NULL, IPP_PORT2, pwszUri2) != ERROR_SUCCESS)
        ok(0, "persistent port2 URI validation failed\n");

    pbProbe1 = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbProbe);
    pbProbe2 = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbProbe);
    if (pbProbe1 && pbProbe2)
    {
        if (IppTest_ProbePort(IPP_PORT1, pbProbe1, cbProbe))
            IppTest_CheckProbe(pbProbe1, L"persistent port1", FALSE);
        if (IppTest_ProbePort(IPP_PORT2, pbProbe2, cbProbe))
            IppTest_CheckProbe(pbProbe2, L"persistent port2", TRUE);
    }

    IppTest_DeletePrinterIfPresent(IPP_QUEUE2);
    if (!IppTest_OpenXcvMonitor(&hMonitorXcv, SERVER_ACCESS_ADMINISTER))
    {
        ok(0, "persistent OpenPrinterW XcvMonitor failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    dwStatus = IppTest_Xcv(hMonitorXcv, L"DeletePort", (PVOID)IPP_PORT2,
                           (DWORD)((wcslen(IPP_PORT2) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    ok(dwStatus == ERROR_SUCCESS, "DeletePort %S status %lu\n", IPP_PORT2, dwStatus);
    dwStatus = IppTest_Xcv(hMonitorXcv, L"PortExists", (PVOID)IPP_PORT2,
                           (DWORD)((wcslen(IPP_PORT2) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    ok(dwStatus != ERROR_SUCCESS, "PortExists deleted %S unexpectedly returned success\n", IPP_PORT2);
    dwStatus = IppTest_Xcv(hMonitorXcv, L"PortExists", (PVOID)IPP_PORT1,
                           (DWORD)((wcslen(IPP_PORT1) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    ok(dwStatus == ERROR_SUCCESS, "PortExists surviving %S status %lu\n", IPP_PORT1, dwStatus);
    ok(IppTest_FindPort(IPP_PORT1), "%S absent after deleting %S\n", IPP_PORT1, IPP_PORT2);
    ok(!IppTest_FindPort(IPP_PORT2), "%S still enumerated after deletion\n", IPP_PORT2);

    if (OpenPrinterW((PWSTR)IPP_QUEUE1, &hPrinter1, NULL))
    {
        IppTest_PrintPdf(hPrinter1, L"persistent queue1", L"IPP persistent job A");
        ClosePrinter(hPrinter1);
        hPrinter1 = NULL;
    }
    else
    {
        ok(0, "OpenPrinterW persistent queue1 failed with %lu\n", GetLastError());
    }

    if (pwszTextUri && *pwszTextUri)
    {
        dwStatus = IppTest_ConfigurePort(NULL, IPP_PORT1, pwszTextUri);
        ok(dwStatus == ERROR_SUCCESS, "text-only port reconfiguration status %lu\n", dwStatus);
        if (dwStatus == ERROR_SUCCESS && OpenPrinterW((PWSTR)IPP_QUEUE1, &hPrinter1, NULL))
        {
            IppTest_PrintPdfExpectRemoteError(hPrinter1, L"unsupported-format queue1", L"IPP unsupported format job");
            ClosePrinter(hPrinter1);
            hPrinter1 = NULL;
        }
        else if (dwStatus == ERROR_SUCCESS)
        {
            ok(0, "OpenPrinterW unsupported-format queue1 failed with %lu\n", GetLastError());
        }
        ok(IppTest_CountIppTemporaryFiles() == 0, "ippmon temporary file count after failed job %lu\n", IppTest_CountIppTemporaryFiles());
        dwStatus = IppTest_ConfigurePort(NULL, IPP_PORT1, pwszUri1);
        ok(dwStatus == ERROR_SUCCESS, "restoring persistent port1 status %lu\n", dwStatus);
    }

Cleanup:
    if (hMonitorXcv)
        ClosePrinter(hMonitorXcv);
    if (pbProbe1)
        HeapFree(GetProcessHeap(), 0, pbProbe1);
    if (pbProbe2)
        HeapFree(GetProcessHeap(), 0, pbProbe2);
}

START_TEST(IppPortMonitor)
{
    WCHAR wszPhase[32];
    WCHAR wszUri1[256];
    WCHAR wszUri2[256];
    WCHAR wszTextUri[256] = {0};
    WCHAR wszOfflineUri[256] = {0};

    IppTest_CheckEnumPortsIntegrity();

    if (!IppTest_GetEnvironment(L"IPPTEST_URI1", wszUri1, ARRAYSIZE(wszUri1)) ||
        !IppTest_GetEnvironment(L"IPPTEST_URI2", wszUri2, ARRAYSIZE(wszUri2)))
    {
        skip("IPPTEST_URI1 and IPPTEST_URI2 are not set\n");
        return;
    }

    IppTest_GetEnvironment(L"IPPTEST_TEXT_URI", wszTextUri, ARRAYSIZE(wszTextUri));
    IppTest_GetEnvironment(L"IPPTEST_OFFLINE_URI", wszOfflineUri, ARRAYSIZE(wszOfflineUri));

    if (!IppTest_GetEnvironment(L"IPPTEST_PHASE", wszPhase, ARRAYSIZE(wszPhase)) ||
        !_wcsicmp(wszPhase, L"setup"))
    {
        IppTest_SetupAndExercise(wszUri1, wszUri2, wszTextUri, wszOfflineUri);
    }
    else if (!_wcsicmp(wszPhase, L"verify"))
    {
        IppTest_VerifyPersistent(wszUri1, wszUri2, wszTextUri);
    }
    else
    {
        skip("Unknown IPPTEST_PHASE %S\n", wszPhase);
    }
}
