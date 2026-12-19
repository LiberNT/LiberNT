/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPP document submission tests: RAW and GDI success paths with
 *              job-name correlation, transport failure surfaces and recovery
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winspool.h>
#include <strsafe.h>

#include <prtcontract.h>
#include <prtfixture.h>
#include <rawpdf.h>

#define IPP3_MONITOR_NAME L"Internet Printing Port"
#define IPP3_PORT L"IPPP3A:"
#define IPP3_QUEUE L"P3 IPP A"
#define IPP3_DRIVER_NAME L"LiberNT Print to File"
#define IPP3_JOB_WAIT_MS 20000
#define IPP3_SILENT_WAIT_MS 55000

typedef struct _IPP3_APPORT_DATA_1
{
    DWORD Version;
    DWORD Protocol;
    WCHAR DeviceOrServiceUrl[260];
} IPP3_APPORT_DATA_1;

typedef enum _IPP3_WATCH_RESULT
{
    Ipp3WatchVanished,
    Ipp3WatchTerminalError,
    Ipp3WatchTimeout
} IPP3_WATCH_RESULT;

static DWORD
IppSub_Xcv(HANDLE hXcv, PCWSTR pwszCommand, PVOID pvInput, DWORD cbInput,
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
IppSub_OpenXcvMonitor(PHANDLE phXcv, DWORD dwAccess)
{
    WCHAR wszName[256];
    PRINTER_DEFAULTSW Defaults;

    wcscpy(wszName, L", XcvMonitor ");
    wcscat(wszName, IPP3_MONITOR_NAME);
    ZeroMemory(&Defaults, sizeof(Defaults));
    Defaults.DesiredAccess = dwAccess;
    return OpenPrinterW(wszName, phXcv, &Defaults);
}

static BOOL
IppSub_OpenXcvPort(PCWSTR pwszPort, PHANDLE phXcv, DWORD dwAccess)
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
IppSub_GetEnvironment(PCWSTR pwszName, PWSTR pwszValue, DWORD cchValue)
{
    DWORD dwLength = GetEnvironmentVariableW(pwszName, pwszValue, cchValue);
    return dwLength != 0 && dwLength < cchValue;
}

static DWORD
IppSub_ConfigurePort(PCWSTR pwszPort, PCWSTR pwszUri)
{
    HANDLE hPortXcv = NULL;
    IPP3_APPORT_DATA_1 PortData;
    DWORD dwStatus;
    DWORD dwNeeded;
    BOOL bApi;

    if (!IppSub_OpenXcvPort(pwszPort, &hPortXcv, SERVER_ACCESS_ADMINISTER))
        return GetLastError();

    ZeroMemory(&PortData, sizeof(PortData));
    PortData.Version = 1;
    PortData.Protocol = 2;
    wcscpy(PortData.DeviceOrServiceUrl, pwszUri);

    dwStatus = IppSub_Xcv(hPortXcv, L"ConfigAPPort", &PortData, sizeof(PortData),
                          NULL, 0, &dwNeeded, &bApi);
    ok(bApi, "ConfigAPPort XcvData API failed with %lu\n", GetLastError());
    ClosePrinter(hPortXcv);
    return dwStatus;
}

static VOID
IppSub_DeletePrinterIfPresent(PCWSTR pwszPrinter)
{
    HANDLE hPrinter;
    PRINTER_DEFAULTSW Defaults;

    ZeroMemory(&Defaults, sizeof(Defaults));
    Defaults.DesiredAccess = PRINTER_ACCESS_ADMINISTER;
    if (OpenPrinterW((PWSTR)pwszPrinter, &hPrinter, &Defaults))
    {
        DeletePrinter(hPrinter);
        ClosePrinter(hPrinter);
    }
}

static BOOL
IppSub_MonitorPresent(VOID)
{
    BYTE abBuffer[8192];
    DWORD cbNeeded = 0;
    DWORD cReturned = 0;
    DWORD i;

    if (!EnumMonitorsW(NULL, 1, abBuffer, sizeof(abBuffer), &cbNeeded, &cReturned))
        return FALSE;

    for (i = 0; i < cReturned; i++)
    {
        PMONITOR_INFO_1W pInfo = (PMONITOR_INFO_1W)abBuffer + i;
        if (!_wcsicmp(pInfo->pName, IPP3_MONITOR_NAME))
            return TRUE;
    }
    return FALSE;
}

static DWORD
IppSub_CountIppTemporaryFiles(VOID)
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

/* FNV-1a over the submitted bytes: the host side compares this value with the
 * digest of both the independently generated golden PDF and the payload the
 * IPP peer captured, closing the byte-exactness chain. */
static DWORD
IppSub_Fnv1a(const BYTE* pbData, DWORD cbData)
{
    DWORD dwHash = 2166136261u;
    DWORD i;

    for (i = 0; i < cbData; i++)
    {
        dwHash ^= pbData[i];
        dwHash *= 16777619u;
    }
    return dwHash;
}

/* Watch the job until it leaves the queue, reaches a terminal error state or
 * the timeout expires. A terminal error has the ERROR bit without PRINTING or
 * SPOOLING: the printing thread finished its attempt. */
static IPP3_WATCH_RESULT
IppSub_WatchJobEx(HANDLE hPrinter, DWORD dwJobId, DWORD dwTimeoutMs, PDWORD pdwLastStatus)
{
    DWORD dwStart = GetTickCount();
    DWORD dwLastStatus = 0;

    for (;;)
    {
        BYTE abJob[2048];
        DWORD cbNeeded = 0;

        if (GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded))
        {
            PJOB_INFO_1W pJobInfo = (PJOB_INFO_1W)abJob;
            dwLastStatus = pJobInfo->Status;
            if ((dwLastStatus & JOB_STATUS_ERROR) &&
                !(dwLastStatus & (JOB_STATUS_PRINTING | JOB_STATUS_SPOOLING)))
            {
                *pdwLastStatus = dwLastStatus;
                return Ipp3WatchTerminalError;
            }
        }
        else
        {
            *pdwLastStatus = dwLastStatus;
            return Ipp3WatchVanished;
        }

        if ((long)(GetTickCount() - dwStart) > (long)dwTimeoutMs)
        {
            *pdwLastStatus = dwLastStatus;
            return Ipp3WatchTimeout;
        }

        Sleep(100);
    }
}

static BOOL
IppSub_WaitJobGone(HANDLE hPrinter, DWORD dwJobId, DWORD dwTimeoutMs)
{
    DWORD dwStart = GetTickCount();

    for (;;)
    {
        BYTE abJob[2048];
        DWORD cbNeeded = 0;

        if (!GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded))
            return TRUE;
        if ((long)(GetTickCount() - dwStart) > (long)dwTimeoutMs)
            return FALSE;
        Sleep(100);
    }
}

/* Submit the reference PDF as one RAW job in odd-sized chunks. The document
 * name carries the nonce so the host side can correlate the local job with
 * exactly one remote job. Returns the job id for artifact bookkeeping. */
static DWORD
IppSub_PrintRawJob(HANDLE hPrinter, PCWSTR pwszLabel, PCWSTR pwszDocumentName,
                   BOOL bExpectSuccess, DWORD dwTimeoutMs)
{
    static const DWORD adwChunks[] = { 7, 4096, 65536, 1, 13 };
    DOC_INFO_1W DocInfo;
    PBYTE pbPdf = NULL;
    DWORD cbPdf;
    DWORD cbOff;
    DWORD cbWrittenTotal = 0;
    unsigned int uChunk = 0;
    DWORD dwJobId;
    DWORD dwLastStatus = 0;
    IPP3_WATCH_RESULT Watch;
    WCHAR wszArtifactDir[MAX_PATH];
    BOOL bResult = TRUE;

    cbPdf = RawPdf_Build(&pbPdf);
    ok(cbPdf != 0, "%S RawPdf_Build failed\n", pwszLabel);
    if (!cbPdf)
        return 0;

    trace("%S submit bytes=%lu fnv1a=%08lx name=%ls\n",
          pwszLabel, cbPdf, (unsigned long)IppSub_Fnv1a(pbPdf, cbPdf), pwszDocumentName);

    if (IppSub_GetEnvironment(L"IPPTEST_ARTIFACT_DIR", wszArtifactDir, ARRAYSIZE(wszArtifactDir)))
    {
        WCHAR wszPath[MAX_PATH];
        HANDLE hRef;
        DWORD cbWrote = 0;

        StringCchPrintfW(wszPath, ARRAYSIZE(wszPath), L"%s\\%s.pdf", wszArtifactDir, pwszDocumentName);
        hRef = CreateFileW(wszPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (hRef != INVALID_HANDLE_VALUE)
        {
            WriteFile(hRef, pbPdf, cbPdf, &cbWrote, NULL);
            CloseHandle(hRef);
            ok(cbWrote == cbPdf, "%S artifact write %lu of %lu\n", pwszLabel, cbWrote, cbPdf);
        }
        else
        {
            ok(0, "%S artifact %S unwritable gle %lu\n", pwszLabel, wszPath, GetLastError());
        }
    }

    ZeroMemory(&DocInfo, sizeof(DocInfo));
    DocInfo.pDocName = (PWSTR)pwszDocumentName;
    DocInfo.pDatatype = (PWSTR)L"RAW";

    dwJobId = StartDocPrinterW(hPrinter, 1, (PBYTE)&DocInfo);
    ok(dwJobId != 0, "%S StartDocPrinterW failed with %lu\n", pwszLabel, GetLastError());
    if (!dwJobId)
        goto Cleanup;

    cbOff = 0;
    while (cbOff < cbPdf)
    {
        DWORD cbNow = adwChunks[uChunk % ARRAYSIZE(adwChunks)];
        DWORD cbWritten = 0;
        BOOL bOk;

        if (cbNow > cbPdf - cbOff)
            cbNow = cbPdf - cbOff;

        bOk = WritePrinter(hPrinter, pbPdf + cbOff, cbNow, &cbWritten);
        ok(bOk, "%S WritePrinter at offset %lu failed with %lu\n", pwszLabel, cbOff, GetLastError());
        ok(cbWritten == cbNow, "%S WritePrinter at offset %lu wrote %lu of %lu\n",
           pwszLabel, cbOff, cbWritten, cbNow);
        if (!bOk || cbWritten != cbNow)
        {
            bResult = FALSE;
            break;
        }

        cbOff += cbNow;
        cbWrittenTotal += cbWritten;
        uChunk++;
    }
    ok(cbWrittenTotal == cbPdf, "%S wrote %lu of %lu bytes\n", pwszLabel, cbWrittenTotal, cbPdf);

    ok(EndDocPrinter(hPrinter), "%S EndDocPrinter failed with %lu\n", pwszLabel, GetLastError());

    Watch = IppSub_WatchJobEx(hPrinter, dwJobId, dwTimeoutMs, &dwLastStatus);
    if (bExpectSuccess)
    {
        ok(Watch == Ipp3WatchVanished,
           "%S job %lu did not leave the queue, watch %d status 0x%lx\n",
           pwszLabel, dwJobId, (int)Watch, dwLastStatus);
    }
    else
    {
        ok(Watch == Ipp3WatchTerminalError,
           "%S job %lu did not reach a terminal error state, watch %d status 0x%lx\n",
           pwszLabel, dwJobId, (int)Watch, dwLastStatus);
    }

Cleanup:
    HeapFree(GetProcessHeap(), 0, pbPdf);
    return bResult ? dwJobId : 0;
}

/* Print the asymmetric two-page fixture through a GDI device context on the
 * IPP queue. Every page carries a nonce; the document name correlates the
 * local job with the remote capture. */
static BOOL
IppSub_PrintGdiFixture(PCWSTR pwszPrinter, PCWSTR pwszLabel, PCWSTR pwszDocumentName,
                       PCWSTR pwszNonce1, PCWSTR pwszNonce2)
{
    HANDLE hPrinter = NULL;
    PDEVMODEW pdm = NULL;
    HDC hdc = NULL;
    LONG lDmSize;
    DOCINFOW di;
    int iJob = 0;
    DWORD dwLastStatus = 0;
    IPP3_WATCH_RESULT Watch;
    BOOL bResult = FALSE;

    if (!OpenPrinterW((PWSTR)pwszPrinter, &hPrinter, NULL))
    {
        ok(0, "%S OpenPrinterW failed with %lu\n", pwszLabel, GetLastError());
        return FALSE;
    }

    lDmSize = DocumentPropertiesW(NULL, hPrinter, (PWSTR)pwszPrinter, NULL, NULL, 0);
    ok(lDmSize > 0, "%S DocumentPropertiesW size query returned %ld\n", pwszLabel, lDmSize);
    if (lDmSize <= 0)
        goto Cleanup;

    pdm = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, lDmSize);
    if (!pdm)
        goto Cleanup;
    if (DocumentPropertiesW(NULL, hPrinter, (PWSTR)pwszPrinter, pdm, NULL, DM_OUT_BUFFER) != IDOK)
    {
        ok(0, "%S DocumentPropertiesW DM_OUT_BUFFER failed with %lu\n", pwszLabel, GetLastError());
        goto Cleanup;
    }

    pdm->dmPaperSize = DMPAPER_A4;
    pdm->dmFields |= DM_PAPERSIZE;
    pdm->dmOrientation = DMORIENT_PORTRAIT;
    pdm->dmFields |= DM_ORIENTATION;

    hdc = CreateDCW(NULL, pwszPrinter, NULL, pdm);
    ok(hdc != NULL, "%S CreateDCW failed with %lu\n", pwszLabel, GetLastError());
    if (!hdc)
        goto Cleanup;

    trace("%S geometry %dx%d device px, dpi %dx%d\n", pwszLabel,
          GetDeviceCaps(hdc, HORZRES), GetDeviceCaps(hdc, VERTRES),
          GetDeviceCaps(hdc, LOGPIXELSX), GetDeviceCaps(hdc, LOGPIXELSY));

    ZeroMemory(&di, sizeof(di));
    di.cbSize = sizeof(di);
    di.lpszDocName = pwszDocumentName;

    iJob = StartDocW(hdc, &di);
    ok(iJob > 0, "%S StartDocW failed with %lu\n", pwszLabel, GetLastError());
    if (iJob <= 0)
        goto Cleanup;

    ok(StartPage(hdc) > 0, "%S StartPage 1 failed\n", pwszLabel);
    ok(PrtFixture_RenderPage1(hdc, pwszNonce1), "%S RenderPage1 failed\n", pwszLabel);
    ok(EndPage(hdc) > 0, "%S EndPage 1 failed\n", pwszLabel);
    ok(StartPage(hdc) > 0, "%S StartPage 2 failed\n", pwszLabel);
    ok(PrtFixture_RenderPage2(hdc, pwszNonce2), "%S RenderPage2 failed\n", pwszLabel);
    ok(EndPage(hdc) > 0, "%S EndPage 2 failed\n", pwszLabel);
    ok(EndDoc(hdc) > 0, "%S EndDoc failed with %lu\n", pwszLabel, GetLastError());

    Watch = IppSub_WatchJobEx(hPrinter, (DWORD)iJob, IPP3_JOB_WAIT_MS, &dwLastStatus);
    ok(Watch == Ipp3WatchVanished,
       "%S job %d did not leave the queue, watch %d status 0x%lx\n",
       pwszLabel, iJob, (int)Watch, dwLastStatus);
    bResult = (Watch == Ipp3WatchVanished);

Cleanup:
    if (hdc)
        DeleteDC(hdc);
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (pdm)
        HeapFree(GetProcessHeap(), 0, pdm);
    return bResult;
}

/* Exercise one transport failure surface: point the port at the failing
 * endpoint, prove the job reaches a terminal error state with no false
 * completion, delete it, restore the working endpoint and prove a subsequent
 * job succeeds. */
static VOID
IppSub_TestFailureSurface(PCWSTR pwszPrinter, PCWSTR pwszPort, PCWSTR pwszFailUri,
                          PCWSTR pwszGoodUri, PCWSTR pwszLabel, DWORD dwTimeoutMs,
                          DWORD dwNonce)
{
    HANDLE hPrinter = NULL;
    WCHAR wszDocName[128];
    DWORD dwJobId;
    DWORD dwStatus;
    BYTE abJob[2048];
    DWORD cbNeeded = 0;

    dwStatus = IppSub_ConfigurePort(pwszPort, pwszFailUri);
    ok(dwStatus == ERROR_SUCCESS, "%S configure failing endpoint status %lu\n", pwszLabel, dwStatus);
    if (dwStatus != ERROR_SUCCESS)
        return;

    if (!OpenPrinterW((PWSTR)pwszPrinter, &hPrinter, NULL))
    {
        ok(0, "%S OpenPrinterW failed with %lu\n", pwszLabel, GetLastError());
        goto Restore;
    }

    StringCchPrintfW(wszDocName, ARRAYSIZE(wszDocName), L"P3 %s job %06lx", pwszLabel, (unsigned long)dwNonce);
    dwJobId = IppSub_PrintRawJob(hPrinter, pwszLabel, wszDocName, FALSE, dwTimeoutMs);
    if (!dwJobId)
    {
        ok(0, "%S submission did not produce a job\n", pwszLabel);
        ClosePrinter(hPrinter);
        goto Restore;
    }

    /* No false completion: the terminal state carries the error bits, and the
     * job is still in the queue where the user can see it */
    if (GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded))
    {
        PJOB_INFO_1W pJobInfo = (PJOB_INFO_1W)abJob;

        ok(pJobInfo->Status & JOB_STATUS_ERROR,
           "%S terminal job %lu status 0x%lx misses JOB_STATUS_ERROR\n",
           pwszLabel, dwJobId, pJobInfo->Status);
        ok(!(pJobInfo->Status & (JOB_STATUS_PRINTING | JOB_STATUS_SPOOLING)),
           "%S terminal job %lu status 0x%lx still in flight\n",
           pwszLabel, dwJobId, pJobInfo->Status);
    }
    else
    {
        ok(0, "%S job %lu vanished: a failed submission must not look complete\n",
           pwszLabel, dwJobId);
    }

    /* A temporary document of a failed submission must be reclaimed */
    ok(IppSub_CountIppTemporaryFiles() == 0,
       "%S ippmon temporary file count %lu\n", pwszLabel, IppSub_CountIppTemporaryFiles());

    /* The failed job's printing thread has already exited. Deleting it must
     * still reclaim the job: no asynchronous owner remains that could do it
     * later. */
    SetLastError(ERROR_SUCCESS);
    ok(SetJobW(hPrinter, dwJobId, 0, NULL, JOB_CONTROL_DELETE),
       "%S deleting the error job failed with %lu\n", pwszLabel, GetLastError());
    ok(IppSub_WaitJobGone(hPrinter, dwJobId, 5000),
       "%S delete-requested terminal error job %lu was never reclaimed\n",
       pwszLabel, dwJobId);

    ClosePrinter(hPrinter);
    hPrinter = NULL;

Restore:
    dwStatus = IppSub_ConfigurePort(pwszPort, pwszGoodUri);
    ok(dwStatus == ERROR_SUCCESS, "%S restoring endpoint status %lu\n", pwszLabel, dwStatus);

    /* Restoring the endpoint permits a subsequent job */
    if (dwStatus == ERROR_SUCCESS && OpenPrinterW((PWSTR)pwszPrinter, &hPrinter, NULL))
    {
        StringCchPrintfW(wszDocName, ARRAYSIZE(wszDocName), L"P3 %s recovery %06lx", pwszLabel, (unsigned long)dwNonce);
        if (!IppSub_PrintRawJob(hPrinter, pwszLabel, wszDocName, TRUE, IPP3_JOB_WAIT_MS))
            ok(0, "%S recovery job failed\n", pwszLabel);
        ClosePrinter(hPrinter);
    }
    else if (dwStatus == ERROR_SUCCESS)
    {
        ok(0, "%S reopening printer failed with %lu\n", pwszLabel, GetLastError());
    }
}

/* RFC 8011 B.1.5.8: on server-error-busy the client retries the unmodified
 * request, because the busy response is a definitive rejection — no remote
 * job exists, so resubmission cannot duplicate one. The hostile endpoint
 * rejects the first requests with server-error-busy and accepts a later one;
 * the job must still leave the queue. */
static VOID
IppSub_TestBusySurface(PCWSTR pwszPrinter, PCWSTR pwszPort, PCWSTR pwszBusyUri,
                       PCWSTR pwszGoodUri, DWORD dwNonce)
{
    HANDLE hPrinter = NULL;
    WCHAR wszDocName[128];
    DWORD dwStatus;

    dwStatus = IppSub_ConfigurePort(pwszPort, pwszBusyUri);
    ok(dwStatus == ERROR_SUCCESS, "busy configure endpoint status %lu\n", dwStatus);
    if (dwStatus != ERROR_SUCCESS)
        return;

    if (!OpenPrinterW((PWSTR)pwszPrinter, &hPrinter, NULL))
    {
        ok(0, "busy OpenPrinterW failed with %lu\n", GetLastError());
        goto Restore;
    }

    StringCchPrintfW(wszDocName, ARRAYSIZE(wszDocName), L"P3 busy job %06lx", (unsigned long)dwNonce);
    if (!IppSub_PrintRawJob(hPrinter, L"busy", wszDocName, TRUE, IPP3_JOB_WAIT_MS))
        ok(0, "busy job did not complete: server-error-busy must be retried, not fatal\n");

    ok(IppSub_CountIppTemporaryFiles() == 0,
       "busy ippmon temporary file count %lu\n", IppSub_CountIppTemporaryFiles());

    ClosePrinter(hPrinter);
    hPrinter = NULL;

Restore:
    dwStatus = IppSub_ConfigurePort(pwszPort, pwszGoodUri);
    ok(dwStatus == ERROR_SUCCESS, "busy restoring endpoint status %lu\n", dwStatus);
}

START_TEST(IppSubmitDocument)
{
    MONITOR_INFO_2W MonitorInfo;
    HANDLE hMonitorXcv = NULL;
    HANDLE hPrinter = NULL;
    WCHAR wszUri1[256];
    WCHAR wszOfflineUri[256] = {0};
    WCHAR wszCloseUri[256] = {0};
    WCHAR wszSilentUri[256] = {0};
    WCHAR wszBusyUri[256] = {0};
    WCHAR wszDocName[128];
    WCHAR wszNonce1[64];
    WCHAR wszNonce2[64];
    DWORD dwNonce = (GetTickCount() ^ (GetCurrentProcessId() << 16)) & 0xFFFFFF;
    DWORD dwStatus;
    DWORD dwNeeded;
    BOOL bApi;

    if (!IppSub_GetEnvironment(L"IPPTEST_URI1", wszUri1, ARRAYSIZE(wszUri1)))
    {
        skip("IPPTEST_URI1 is not set\n");
        return;
    }
    IppSub_GetEnvironment(L"IPPTEST_OFFLINE_URI", wszOfflineUri, ARRAYSIZE(wszOfflineUri));
    IppSub_GetEnvironment(L"IPPTEST_CLOSE_URI", wszCloseUri, ARRAYSIZE(wszCloseUri));
    IppSub_GetEnvironment(L"IPPTEST_SILENT_URI", wszSilentUri, ARRAYSIZE(wszSilentUri));
    IppSub_GetEnvironment(L"IPPTEST_BUSY_URI", wszBusyUri, ARRAYSIZE(wszBusyUri));

    if (!IppSub_MonitorPresent())
    {
        ZeroMemory(&MonitorInfo, sizeof(MonitorInfo));
        MonitorInfo.pName = (PWSTR)IPP3_MONITOR_NAME;
        MonitorInfo.pDLLName = (PWSTR)L"ippmon.dll";
        ok(AddMonitorW(NULL, 2, (PBYTE)&MonitorInfo), "AddMonitorW failed with %lu\n", GetLastError());
    }
    ok(IppSub_MonitorPresent(), "IPP monitor is not registered\n");
    if (!IppSub_MonitorPresent())
        return;

    if (!IppSub_OpenXcvMonitor(&hMonitorXcv, SERVER_ACCESS_ADMINISTER))
    {
        ok(0, "OpenPrinterW XcvMonitor failed with %lu\n", GetLastError());
        return;
    }

    /* Clean slate: leftovers of an interrupted run must not break this one */
    IppSub_DeletePrinterIfPresent(IPP3_QUEUE);
    dwStatus = IppSub_Xcv(hMonitorXcv, L"PortExists", (PVOID)IPP3_PORT,
                          (DWORD)((wcslen(IPP3_PORT) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    if (dwStatus == ERROR_SUCCESS)
        IppSub_Xcv(hMonitorXcv, L"DeletePort", (PVOID)IPP3_PORT,
                   (DWORD)((wcslen(IPP3_PORT) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);

    dwStatus = IppSub_Xcv(hMonitorXcv, L"AddPort", (PVOID)IPP3_PORT,
                          (DWORD)((wcslen(IPP3_PORT) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    ok(dwStatus == ERROR_SUCCESS, "AddPort %S status %lu\n", IPP3_PORT, dwStatus);
    if (dwStatus != ERROR_SUCCESS)
        goto Cleanup;

    dwStatus = IppSub_ConfigurePort(IPP3_PORT, wszUri1);
    ok(dwStatus == ERROR_SUCCESS, "ConfigAPPort fixture URI status %lu\n", dwStatus);
    if (dwStatus != ERROR_SUCCESS)
        goto Cleanup;

    {
        PRINTER_INFO_2W Info2;

        ZeroMemory(&Info2, sizeof(Info2));
        Info2.pPrinterName = (PWSTR)IPP3_QUEUE;
        Info2.pPortName = (PWSTR)IPP3_PORT;
        Info2.pDriverName = (PWSTR)IPP3_DRIVER_NAME;
        Info2.pPrintProcessor = (PWSTR)L"winprint";
        Info2.pDatatype = (PWSTR)L"RAW";

        hPrinter = AddPrinterW(NULL, 2, (PBYTE)&Info2);
        ok(hPrinter != NULL, "AddPrinterW %S failed with %lu\n", IPP3_QUEUE, GetLastError());
        if (!hPrinter)
            goto Cleanup;
    }

    /* RAW success path: the captured payload must match the golden bytes */
    StringCchPrintfW(wszDocName, ARRAYSIZE(wszDocName), L"P3 RAW job %06lx", (unsigned long)dwNonce);
    if (!IppSub_PrintRawJob(hPrinter, L"raw-success", wszDocName, TRUE, IPP3_JOB_WAIT_MS))
        ok(0, "raw-success job failed\n");

    /* GDI success path: the captured payload must render the fixture pages */
    StringCchPrintfW(wszDocName, ARRAYSIZE(wszDocName), L"P3 GDI job %06lx", (unsigned long)dwNonce);
    StringCchPrintfW(wszNonce1, ARRAYSIZE(wszNonce1), L"P3N1-%06lx", (unsigned long)dwNonce);
    StringCchPrintfW(wszNonce2, ARRAYSIZE(wszNonce2), L"P3N2-%06lx", (unsigned long)(dwNonce ^ 0x5A5A5A));
    trace("gdi-success submit name=%ls nonce1=%ls nonce2=%ls\n", wszDocName, wszNonce1, wszNonce2);
    if (!IppSub_PrintGdiFixture(IPP3_QUEUE, L"gdi-success", wszDocName, wszNonce1, wszNonce2))
        ok(0, "gdi-success job failed\n");

    ok(IppSub_CountIppTemporaryFiles() == 0,
       "ippmon temporary file count after success jobs %lu\n", IppSub_CountIppTemporaryFiles());

    ClosePrinter(hPrinter);
    hPrinter = NULL;

    /* Transport failure surfaces: no false completion, recovery after restore.
     * The watch returns as soon as the terminal error surfaces, so the longer
     * ceiling below costs nothing on a correct run; it only absorbs the
     * transport timeout the monitor is allowed to take (30 s). */
    if (wszOfflineUri[0])
        IppSub_TestFailureSurface(IPP3_QUEUE, IPP3_PORT, wszOfflineUri, wszUri1, L"offline", IPP3_SILENT_WAIT_MS, dwNonce);
    else
        skip("IPPTEST_OFFLINE_URI is not set\n");

    if (wszCloseUri[0])
        IppSub_TestFailureSurface(IPP3_QUEUE, IPP3_PORT, wszCloseUri, wszUri1, L"close", IPP3_SILENT_WAIT_MS, dwNonce);
    else
        skip("IPPTEST_CLOSE_URI is not set\n");

    /* The silent surface (an endpoint that accepts and never answers) is the
     * network-timeout surface. It is deliberately not exercised: the timeout
     * depends on SO_RCVTIMEO/SO_SNDTIMEO, which winhttp sets but the socket
     * layer (msafd) stores without ever consuming, so a blocking receive never
     * times out and the submission thread hangs forever. That is a network
     * stack defect outside the printing subsystem; the close surface above
     * covers the transport-failure handling that IS in scope here. */
    if (wszSilentUri[0])
        skip("silent surface disabled: msafd never consumes SO_RCVTIMEO, receive cannot time out\n");
    else
        skip("IPPTEST_SILENT_URI is not set\n");

    if (wszBusyUri[0])
        IppSub_TestBusySurface(IPP3_QUEUE, IPP3_PORT, wszBusyUri, wszUri1, dwNonce);
    else
        skip("IPPTEST_BUSY_URI is not set\n");

Cleanup:
    if (hPrinter)
    {
        DeletePrinter(hPrinter);
        ClosePrinter(hPrinter);
    }
    else
    {
        IppSub_DeletePrinterIfPresent(IPP3_QUEUE);
    }
    if (hMonitorXcv)
    {
        IppSub_Xcv(hMonitorXcv, L"DeletePort", (PVOID)IPP3_PORT,
                   (DWORD)((wcslen(IPP3_PORT) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
        ClosePrinter(hMonitorXcv);
    }

    ok(IppSub_CountIppTemporaryFiles() == 0,
       "ippmon temporary file count at cleanup %lu\n", IppSub_CountIppTemporaryFiles());
}
