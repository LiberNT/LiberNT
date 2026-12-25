/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPP job cancellation, queue-isolation, disconnect and spooler-restart tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>
#include <winsvc.h>
#include <strsafe.h>

#include <rawpdf.h>

#define IPP4_MONITOR_NAME L"Internet Printing Port"
#define IPP4_PORT_A L"IPPP4A:"
#define IPP4_PORT_B L"IPPP4B:"
#define IPP4_QUEUE_A L"P4 IPP A"
#define IPP4_QUEUE_B L"P4 IPP B"
#define IPP4_DRIVER_NAME L"LiberNT Print to File"
#define IPP4_JOB_WAIT_MS 20000
#define IPP4_SERVICE_WAIT_MS 15000
#define IPP4_LARGE_JOB_BYTES (32 * 1024 * 1024)

typedef struct _IPP4_APPORT_DATA_1
{
    DWORD Version;
    DWORD Protocol;
    WCHAR DeviceOrServiceUrl[260];
} IPP4_APPORT_DATA_1;

typedef enum _IPP4_WATCH_RESULT
{
    Ipp4WatchVanished,
    Ipp4WatchTerminalError,
    Ipp4WatchTimeout
} IPP4_WATCH_RESULT;

static DWORD
Ipp4_Xcv(HANDLE hXcv, PCWSTR pwszCommand, PVOID pvInput, DWORD cbInput,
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
Ipp4_OpenXcvMonitor(PHANDLE phXcv, DWORD dwAccess)
{
    WCHAR wszName[256];
    PRINTER_DEFAULTSW Defaults;

    wcscpy(wszName, L", XcvMonitor ");
    wcscat(wszName, IPP4_MONITOR_NAME);
    ZeroMemory(&Defaults, sizeof(Defaults));
    Defaults.DesiredAccess = dwAccess;
    return OpenPrinterW(wszName, phXcv, &Defaults);
}

static BOOL
Ipp4_OpenXcvPort(PCWSTR pwszPort, PHANDLE phXcv, DWORD dwAccess)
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
Ipp4_GetEnvironment(PCWSTR pwszName, PWSTR pwszValue, DWORD cchValue)
{
    DWORD dwLength = GetEnvironmentVariableW(pwszName, pwszValue, cchValue);
    return dwLength != 0 && dwLength < cchValue;
}

static DWORD
Ipp4_ConfigurePort(PCWSTR pwszPort, PCWSTR pwszUri)
{
    HANDLE hPortXcv = NULL;
    IPP4_APPORT_DATA_1 PortData;
    DWORD dwStatus;
    DWORD dwNeeded;
    BOOL bApi;

    if (!Ipp4_OpenXcvPort(pwszPort, &hPortXcv, SERVER_ACCESS_ADMINISTER))
        return GetLastError();

    ZeroMemory(&PortData, sizeof(PortData));
    PortData.Version = 1;
    PortData.Protocol = 2;
    wcscpy(PortData.DeviceOrServiceUrl, pwszUri);

    dwStatus = Ipp4_Xcv(hPortXcv, L"ConfigAPPort", &PortData, sizeof(PortData),
                        NULL, 0, &dwNeeded, &bApi);
    ClosePrinter(hPortXcv);
    return dwStatus;
}

static VOID
Ipp4_DeletePrinterIfPresent(PCWSTR pwszPrinter)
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
Ipp4_MonitorPresent(VOID)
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
        if (!_wcsicmp(pInfo->pName, IPP4_MONITOR_NAME))
            return TRUE;
    }
    return FALSE;
}

static BOOL
Ipp4_DeletePortIfPresent(HANDLE hMonitorXcv, PCWSTR pwszPort)
{
    DWORD dwNeeded;
    DWORD dwStatus;
    BOOL bApi;

    dwStatus = Ipp4_Xcv(hMonitorXcv, L"PortExists", (PVOID)pwszPort,
                        (DWORD)((wcslen(pwszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    if (dwStatus != ERROR_SUCCESS)
        return FALSE;
    Ipp4_Xcv(hMonitorXcv, L"DeletePort", (PVOID)pwszPort,
             (DWORD)((wcslen(pwszPort) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    return TRUE;
}

static BOOL
Ipp4_AddQueue(PCWSTR pwszQueue, PCWSTR pwszPort)
{
    PRINTER_INFO_2W Info2;
    HANDLE hPrinter;

    ZeroMemory(&Info2, sizeof(Info2));
    Info2.pPrinterName = (PWSTR)pwszQueue;
    Info2.pPortName = (PWSTR)pwszPort;
    Info2.pDriverName = (PWSTR)IPP4_DRIVER_NAME;
    Info2.pPrintProcessor = (PWSTR)L"winprint";
    Info2.pDatatype = (PWSTR)L"RAW";

    hPrinter = AddPrinterW(NULL, 2, (PBYTE)&Info2);
    if (!hPrinter)
        return FALSE;
    ClosePrinter(hPrinter);
    return TRUE;
}

static IPP4_WATCH_RESULT
Ipp4_WatchJob(HANDLE hPrinter, DWORD dwJobId, DWORD dwTimeoutMs, PDWORD pdwLastStatus)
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
                return Ipp4WatchTerminalError;
            }
        }
        else
        {
            *pdwLastStatus = dwLastStatus;
            return Ipp4WatchVanished;
        }

        if ((long)(GetTickCount() - dwStart) > (long)dwTimeoutMs)
        {
            *pdwLastStatus = dwLastStatus;
            return Ipp4WatchTimeout;
        }

        Sleep(100);
    }
}

static BOOL
Ipp4_WaitJobGone(HANDLE hPrinter, DWORD dwJobId, DWORD dwTimeoutMs)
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

static DWORD
Ipp4_StartRawJob(HANDLE hPrinter, PCWSTR pwszDocumentName, const BYTE* pbData, DWORD cbData)
{
    DOC_INFO_1W DocInfo;
    DWORD cbWrittenTotal = 0;
    DWORD dwJobId;

    ZeroMemory(&DocInfo, sizeof(DocInfo));
    DocInfo.pDocName = (PWSTR)pwszDocumentName;
    DocInfo.pDatatype = (PWSTR)L"RAW";

    dwJobId = StartDocPrinterW(hPrinter, 1, (PBYTE)&DocInfo);
    if (!dwJobId)
        return 0;

    while (cbWrittenTotal < cbData)
    {
        DWORD cbWritten = 0;

        if (!WritePrinter(hPrinter, (PBYTE)pbData + cbWrittenTotal,
                          cbData - cbWrittenTotal, &cbWritten) || !cbWritten)
        {
            return 0;
        }
        cbWrittenTotal += cbWritten;
    }

    return dwJobId;
}

static DWORD
Ipp4_SubmitPdfJob(HANDLE hPrinter, PCWSTR pwszDocumentName)
{
    PBYTE pbPdf = NULL;
    DWORD cbPdf;
    DWORD dwJobId = 0;

    cbPdf = RawPdf_Build(&pbPdf);
    if (!cbPdf)
        return 0;

    dwJobId = Ipp4_StartRawJob(hPrinter, pwszDocumentName, pbPdf, cbPdf);
    if (dwJobId && !EndDocPrinter(hPrinter))
        dwJobId = 0;

    HeapFree(GetProcessHeap(), 0, pbPdf);
    return dwJobId;
}

static BOOL
Ipp4_WaitJobStatus(HANDLE hPrinter, DWORD dwJobId, DWORD dwStatusMask, DWORD dwTimeoutMs)
{
    DWORD dwStart = GetTickCount();

    for (;;)
    {
        BYTE abJob[2048];
        DWORD cbNeeded = 0;

        if (GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded))
        {
            PJOB_INFO_1W pJobInfo = (PJOB_INFO_1W)abJob;
            if (pJobInfo->Status & dwStatusMask)
                return TRUE;
        }
        if ((long)(GetTickCount() - dwStart) > (long)dwTimeoutMs)
            return FALSE;
        Sleep(100);
    }
}

static BOOL
Ipp4_GetJobStatus(HANDLE hPrinter, DWORD dwJobId, PDWORD pdwStatus)
{
    BYTE abJob[2048];
    DWORD cbNeeded = 0;

    if (!GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded))
        return FALSE;
    *pdwStatus = ((PJOB_INFO_1W)abJob)->Status;
    return TRUE;
}

static PBYTE
Ipp4_BuildLargePayload(DWORD cbData)
{
    static const BYTE abHeader[] = "%PDF-1.4\n% LiberNT P4 transfer fixture\n";
    PBYTE pbData;
    DWORD i;

    pbData = HeapAlloc(GetProcessHeap(), 0, cbData);
    if (!pbData)
        return NULL;

    CopyMemory(pbData, abHeader, sizeof(abHeader) - 1);
    for (i = sizeof(abHeader) - 1; i < cbData; i++)
        pbData[i] = (BYTE)('A' + ((i / 64) % 26));
    if (cbData > 8)
        CopyMemory(pbData + cbData - 8, "\n%%EOF\n", 7);
    return pbData;
}

static DWORD
Ipp4_SubmitBufferJob(HANDLE hPrinter, PCWSTR pwszDocumentName, const BYTE* pbData, DWORD cbData)
{
    DWORD dwJobId;

    dwJobId = Ipp4_StartRawJob(hPrinter, pwszDocumentName, pbData, cbData);
    if (dwJobId && !EndDocPrinter(hPrinter))
        dwJobId = 0;
    return dwJobId;
}

static DWORD
Ipp4_CountJobs(HANDLE hPrinter)
{
    BYTE abJobs[8192];
    DWORD cbNeeded = 0;
    DWORD cReturned = 0;

    if (!EnumJobsW(hPrinter, 0, 32, 1, abJobs, sizeof(abJobs), &cbNeeded, &cReturned))
        return 0xffffffff;
    return cReturned;
}

static VOID
Ipp4_CountSpoolFiles(PDWORD pdwSpl, PDWORD pdwShd)
{
    WCHAR wszPattern[MAX_PATH];
    WIN32_FIND_DATAW FindData;
    HANDLE hFind;
    DWORD cchBase;

    *pdwSpl = 0;
    *pdwShd = 0;
    if (!GetSystemDirectoryW(wszPattern, ARRAYSIZE(wszPattern) - 32))
        return;
    wcscat(wszPattern, L"\\spool\\PRINTERS\\?????.SPL");
    cchBase = wcslen(wszPattern);

    hFind = FindFirstFileW(wszPattern, &FindData);
    if (hFind != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!(FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                (*pdwSpl)++;
        } while (FindNextFileW(hFind, &FindData));
        FindClose(hFind);
    }

    wcscpy(wszPattern + cchBase - 3, L"SHD");
    hFind = FindFirstFileW(wszPattern, &FindData);
    if (hFind != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!(FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                (*pdwShd)++;
        } while (FindNextFileW(hFind, &FindData));
        FindClose(hFind);
    }
}

static BOOL
Ipp4_WaitServiceState(SC_HANDLE hService, DWORD dwState, DWORD dwTimeoutMs)
{
    DWORD dwStart = GetTickCount();

    for (;;)
    {
        SERVICE_STATUS_PROCESS Status;
        DWORD cbNeeded = 0;

        if (QueryServiceStatusEx(hService, SC_STATUS_PROCESS_INFO, (PBYTE)&Status,
                                 sizeof(Status), &cbNeeded) &&
            Status.dwCurrentState == dwState)
        {
            return TRUE;
        }
        if ((long)(GetTickCount() - dwStart) > (long)dwTimeoutMs)
            return FALSE;
        Sleep(100);
    }
}

static BOOL
Ipp4_StopSpooler(VOID)
{
    SC_HANDLE hScm = NULL;
    SC_HANDLE hService = NULL;
    SERVICE_STATUS Status;
    BOOL bResult = FALSE;

    hScm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hScm)
        goto Cleanup;
    hService = OpenServiceW(hScm, L"Spooler", SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (!hService)
        goto Cleanup;
    ZeroMemory(&Status, sizeof(Status));
    if (!ControlService(hService, SERVICE_CONTROL_STOP, &Status) &&
        GetLastError() != ERROR_SERVICE_NOT_ACTIVE)
    {
        goto Cleanup;
    }
    bResult = Ipp4_WaitServiceState(hService, SERVICE_STOPPED, IPP4_SERVICE_WAIT_MS);

Cleanup:
    if (hService)
        CloseServiceHandle(hService);
    if (hScm)
        CloseServiceHandle(hScm);
    return bResult;
}

static BOOL
Ipp4_StartSpooler(VOID)
{
    SC_HANDLE hScm = NULL;
    SC_HANDLE hService = NULL;
    BOOL bResult = FALSE;

    hScm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hScm)
        goto Cleanup;
    hService = OpenServiceW(hScm, L"Spooler", SERVICE_START | SERVICE_QUERY_STATUS);
    if (!hService)
        goto Cleanup;
    if (!StartServiceW(hService, 0, NULL) && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING)
        goto Cleanup;
    bResult = Ipp4_WaitServiceState(hService, SERVICE_RUNNING, IPP4_SERVICE_WAIT_MS);

Cleanup:
    if (hService)
        CloseServiceHandle(hService);
    if (hScm)
        CloseServiceHandle(hScm);
    return bResult;
}

static VOID
Ipp4_LeakDocumentHelper(VOID)
{
    WCHAR wszPrinter[256];
    WCHAR wszDocument[128];
    HANDLE hPrinter = NULL;
    DOC_INFO_1W DocInfo;
    DWORD cbWritten = 0;
    static const BYTE abPartial[] = "%PDF-1.4 partial";

    if (!Ipp4_GetEnvironment(L"IPP4_LEAK_PRINTER", wszPrinter, ARRAYSIZE(wszPrinter)))
        ExitProcess(2);
    if (!Ipp4_GetEnvironment(L"IPP4_LEAK_DOCUMENT", wszDocument, ARRAYSIZE(wszDocument)))
        ExitProcess(3);
    if (!OpenPrinterW(wszPrinter, &hPrinter, NULL))
        ExitProcess(4);

    ZeroMemory(&DocInfo, sizeof(DocInfo));
    DocInfo.pDocName = wszDocument;
    DocInfo.pDatatype = (PWSTR)L"RAW";
    if (!StartDocPrinterW(hPrinter, 1, (PBYTE)&DocInfo))
        ExitProcess(5);
    WritePrinter(hPrinter, (PBYTE)abPartial, sizeof(abPartial), &cbWritten);
    ExitProcess(0);
}

static VOID
Ipp4_TestDisconnectedHandle(PCWSTR pwszQueue, DWORD dwNonce)
{
    WCHAR wszExe[MAX_PATH];
    WCHAR wszCommandLine[MAX_PATH + 64];
    WCHAR wszDocument[128];
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    HANDLE hPrinter = NULL;
    DWORD cbNeeded;
    DWORD cSplBefore = 0;
    DWORD cShdBefore = 0;
    DWORD cSplAfter = 0xffffffff;
    DWORD cShdAfter = 0xffffffff;
    BOOL bCreated = FALSE;

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 disconnect %06lx", (unsigned long)dwNonce);
    Ipp4_CountSpoolFiles(&cSplBefore, &cShdBefore);

    GetModuleFileNameW(NULL, wszExe, ARRAYSIZE(wszExe));
    StringCchPrintfW(wszCommandLine, ARRAYSIZE(wszCommandLine), L"\"%s\" IppJobLifetime", wszExe);

    SetEnvironmentVariableW(L"IPP4_LEAK_HELPER", L"1");
    SetEnvironmentVariableW(L"IPP4_LEAK_PRINTER", pwszQueue);
    SetEnvironmentVariableW(L"IPP4_LEAK_DOCUMENT", wszDocument);
    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    ZeroMemory(&ProcessInfo, sizeof(ProcessInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    bCreated = CreateProcessW(wszExe, wszCommandLine, NULL, NULL, FALSE, 0, NULL, NULL,
                              &StartupInfo, &ProcessInfo);
    SetEnvironmentVariableW(L"IPP4_LEAK_HELPER", NULL);
    SetEnvironmentVariableW(L"IPP4_LEAK_PRINTER", NULL);
    SetEnvironmentVariableW(L"IPP4_LEAK_DOCUMENT", NULL);

    ok(bCreated, "disconnect helper CreateProcessW failed with %lu\n", GetLastError());
    if (!bCreated)
        return;

    ok(WaitForSingleObject(ProcessInfo.hProcess, 30000) == WAIT_OBJECT_0,
       "disconnect helper did not exit\n");
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);

    if (!OpenPrinterW((PWSTR)pwszQueue, &hPrinter, NULL))
    {
        ok(0, "disconnect OpenPrinterW failed with %lu\n", GetLastError());
        return;
    }

    /* RPC rundown is asynchronous on the server side. Wait for the externally
     * visible state it is required to release: the unfinished job and its
     * spool artifacts. */
    {
        DWORD dwStart = GetTickCount();
        DWORD cJobs;

        for (;;)
        {
            cJobs = Ipp4_CountJobs(hPrinter);
            Ipp4_CountSpoolFiles(&cSplAfter, &cShdAfter);
            if (cJobs == 0 && cSplAfter == cSplBefore && cShdAfter == cShdBefore)
                break;
            if ((long)(GetTickCount() - dwStart) > 5000)
                break;
            Sleep(100);
        }
        ok(cJobs == 0, "disconnect left %lu jobs in the queue\n", cJobs);
        ok(cSplAfter == cSplBefore, "disconnect SPL count %lu, baseline %lu\n", cSplAfter, cSplBefore);
        ok(cShdAfter == cShdBefore, "disconnect SHD count %lu, baseline %lu\n", cShdAfter, cShdBefore);
    }

    ClosePrinter(hPrinter);
    (void)cbNeeded;
}

static VOID
Ipp4_TestCancelBeforeTransfer(PCWSTR pwszGoodUri, DWORD dwNonce)
{
    HANDLE hPrinter = NULL;
    PBYTE pbPdf = NULL;
    DWORD cbPdf;
    DWORD dwJobCancelled = 0;
    DWORD dwJobIndependent = 0;
    DWORD dwLastStatus = 0;
    DWORD cbNeeded = 0;
    IPP4_WATCH_RESULT Watch;
    WCHAR wszDocument[128];

    ok(Ipp4_ConfigurePort(IPP4_PORT_A, pwszGoodUri) == ERROR_SUCCESS,
       "cancel-before configure good endpoint failed with %lu\n", GetLastError());

    cbPdf = RawPdf_Build(&pbPdf);
    ok(cbPdf != 0, "cancel-before RawPdf_Build failed\n");
    if (!cbPdf)
        return;

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_A, &hPrinter, NULL))
    {
        ok(0, "cancel-before OpenPrinterW failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 cancel before %06lx", (unsigned long)dwNonce);
    dwJobCancelled = Ipp4_StartRawJob(hPrinter, wszDocument, pbPdf, cbPdf);
    ok(dwJobCancelled != 0, "cancel-before StartRawJob failed\n");
    if (!dwJobCancelled)
        goto Cleanup;

    ok(SetJobW(hPrinter, dwJobCancelled, 0, NULL, JOB_CONTROL_PAUSE),
       "cancel-before pause failed with %lu\n", GetLastError());
    ok(EndDocPrinter(hPrinter), "cancel-before EndDocPrinter failed with %lu\n", GetLastError());

    {
        BYTE abJob[2048];
        PJOB_INFO_1W pJobInfo = (PJOB_INFO_1W)abJob;

        cbNeeded = 0;
        ok(GetJobW(hPrinter, dwJobCancelled, 1, abJob, sizeof(abJob), &cbNeeded) &&
           (pJobInfo->Status & JOB_STATUS_PAUSED),
           "cancel-before job did not remain paused\n");
    }

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 cancel sibling %06lx", (unsigned long)dwNonce);
    dwJobIndependent = Ipp4_SubmitPdfJob(hPrinter, wszDocument);
    ok(dwJobIndependent != 0, "cancel-before independent job submission failed\n");

    ok(SetJobW(hPrinter, dwJobCancelled, 0, NULL, JOB_CONTROL_DELETE),
       "cancel-before delete failed with %lu\n", GetLastError());
    ok(Ipp4_WaitJobGone(hPrinter, dwJobCancelled, 5000),
       "cancel-before cancelled job was not reclaimed\n");

    if (dwJobIndependent)
    {
        Watch = Ipp4_WatchJob(hPrinter, dwJobIndependent, IPP4_JOB_WAIT_MS, &dwLastStatus);
        ok(Watch == Ipp4WatchVanished,
           "cancel-before independent job did not finish, watch %d status 0x%lx\n",
           (int)Watch, dwLastStatus);
    }

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (pbPdf)
        HeapFree(GetProcessHeap(), 0, pbPdf);
}

static VOID
Ipp4_TestCancelDuringTransfer(PCWSTR pwszSlowUri, PCWSTR pwszGoodUri, DWORD dwNonce)
{
    HANDLE hPrinter = NULL;
    PBYTE pbPayload = NULL;
    DWORD dwJobId = 0;
    DWORD dwRecoveryJob = 0;
    DWORD dwLastStatus = 0;
    IPP4_WATCH_RESULT Watch;
    WCHAR wszDocument[128];

    ok(Ipp4_ConfigurePort(IPP4_PORT_B, pwszSlowUri) == ERROR_SUCCESS,
       "cancel-transfer configure slow endpoint failed with %lu\n", GetLastError());

    pbPayload = Ipp4_BuildLargePayload(IPP4_LARGE_JOB_BYTES);
    ok(pbPayload != NULL, "cancel-transfer payload allocation failed\n");
    if (!pbPayload)
        return;

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_B, &hPrinter, NULL))
    {
        ok(0, "cancel-transfer OpenPrinterW failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 cancel transfer %06lx", (unsigned long)dwNonce);
    trace("cancel-transfer submit bytes=%lu name=%ls\n", (unsigned long)IPP4_LARGE_JOB_BYTES, wszDocument);
    dwJobId = Ipp4_SubmitBufferJob(hPrinter, wszDocument, pbPayload, IPP4_LARGE_JOB_BYTES);
    ok(dwJobId != 0, "cancel-transfer large job submission failed\n");
    if (!dwJobId)
        goto Cleanup;

    ok(Ipp4_WaitJobStatus(hPrinter, dwJobId, JOB_STATUS_PRINTING, 5000),
       "cancel-transfer job never entered PRINTING\n");

    /* The throttled fixture keeps the network request body in transfer here. */
    Sleep(3000);
    ok(SetJobW(hPrinter, dwJobId, 0, NULL, JOB_CONTROL_DELETE),
       "cancel-transfer delete failed with %lu\n", GetLastError());
    ok(Ipp4_WaitJobGone(hPrinter, dwJobId, 7000),
       "cancel-transfer job was not reclaimed before the upload could complete\n");

    ok(Ipp4_ConfigurePort(IPP4_PORT_B, pwszGoodUri) == ERROR_SUCCESS,
       "cancel-transfer restore good endpoint failed with %lu\n", GetLastError());
    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 transfer recovery %06lx", (unsigned long)dwNonce);
    dwRecoveryJob = Ipp4_SubmitPdfJob(hPrinter, wszDocument);
    ok(dwRecoveryJob != 0, "cancel-transfer recovery job submission failed\n");
    if (dwRecoveryJob)
    {
        Watch = Ipp4_WatchJob(hPrinter, dwRecoveryJob, IPP4_JOB_WAIT_MS, &dwLastStatus);
        ok(Watch == Ipp4WatchVanished,
           "cancel-transfer next valid job did not finish, watch %d status 0x%lx\n",
           (int)Watch, dwLastStatus);
        if (Watch != Ipp4WatchVanished)
        {
            SetJobW(hPrinter, dwRecoveryJob, 0, NULL, JOB_CONTROL_DELETE);
            Ipp4_WaitJobGone(hPrinter, dwRecoveryJob, 3000);
        }
    }

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (pbPayload)
        HeapFree(GetProcessHeap(), 0, pbPayload);
}

static VOID
Ipp4_TestRestartDuringTransfer(PCWSTR pwszSlowUri, PCWSTR pwszGoodUri, DWORD dwNonce)
{
    HANDLE hPrinter = NULL;
    PBYTE pbPayload = NULL;
    DWORD dwJobId = 0;
    DWORD dwRecoveryJob = 0;
    DWORD dwLastStatus = 0;
    DWORD dwStatus = 0;
    DWORD dwStart;
    BOOL bRestarted = FALSE;
    BOOL bTerminalError = FALSE;
    IPP4_WATCH_RESULT Watch;
    WCHAR wszDocument[128];

    ok(Ipp4_ConfigurePort(IPP4_PORT_B, pwszSlowUri) == ERROR_SUCCESS,
       "restart-transfer configure slow endpoint failed with %lu\n", GetLastError());

    pbPayload = Ipp4_BuildLargePayload(IPP4_LARGE_JOB_BYTES);
    ok(pbPayload != NULL, "restart-transfer payload allocation failed\n");
    if (!pbPayload)
        return;

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_B, &hPrinter, NULL))
    {
        ok(0, "restart-transfer OpenPrinterW failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 restart transfer %06lx", (unsigned long)dwNonce);
    trace("restart-transfer submit bytes=%lu name=%ls\n", (unsigned long)IPP4_LARGE_JOB_BYTES, wszDocument);
    dwJobId = Ipp4_SubmitBufferJob(hPrinter, wszDocument, pbPayload, IPP4_LARGE_JOB_BYTES);
    ok(dwJobId != 0, "restart-transfer large job submission failed\n");
    if (!dwJobId)
        goto Cleanup;

    ok(Ipp4_WaitJobStatus(hPrinter, dwJobId, JOB_STATUS_PRINTING, 5000),
       "restart-transfer job never entered PRINTING\n");
    Sleep(1000);

    ClosePrinter(hPrinter);
    hPrinter = NULL;
    ok(Ipp4_StopSpooler(), "restart-transfer stopping the spooler failed with %lu\n", GetLastError());
    ok(Ipp4_StartSpooler(), "restart-transfer starting the spooler failed with %lu\n", GetLastError());
    bRestarted = TRUE;

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_B, &hPrinter, NULL))
    {
        ok(0, "restart-transfer reopening the queue failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    dwStart = GetTickCount();
    for (;;)
    {
        if (!Ipp4_GetJobStatus(hPrinter, dwJobId, &dwStatus))
            break;
        if ((dwStatus & JOB_STATUS_ERROR) &&
            !(dwStatus & (JOB_STATUS_PRINTING | JOB_STATUS_SPOOLING)))
        {
            bTerminalError = TRUE;
            break;
        }
        if ((long)(GetTickCount() - dwStart) > 7000)
            break;
        Sleep(100);
    }

    ok(bTerminalError,
       "restart-transfer ambiguous job was not retained as a terminal error; last status 0x%lx\n",
       dwStatus);
    if (bTerminalError)
    {
        ok(!(dwStatus & JOB_STATUS_PRINTING),
           "restart-transfer error status 0x%lx still says PRINTING\n", dwStatus);
    }

    if (Ipp4_GetJobStatus(hPrinter, dwJobId, &dwStatus))
    {
        ok(SetJobW(hPrinter, dwJobId, 0, NULL, JOB_CONTROL_DELETE),
           "restart-transfer deleting retained job failed with %lu\n", GetLastError());
        ok(Ipp4_WaitJobGone(hPrinter, dwJobId, 7000),
           "restart-transfer retained job was not reclaimed\n");
    }
    else
    {
        ok(0, "restart-transfer job vanished instead of remaining visibly uncertain\n");
    }

    ok(Ipp4_ConfigurePort(IPP4_PORT_B, pwszGoodUri) == ERROR_SUCCESS,
       "restart-transfer restore good endpoint failed with %lu\n", GetLastError());
    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 restart recovery %06lx", (unsigned long)dwNonce);
    dwRecoveryJob = Ipp4_SubmitPdfJob(hPrinter, wszDocument);
    ok(dwRecoveryJob != 0, "restart-transfer recovery job submission failed\n");
    if (dwRecoveryJob)
    {
        Watch = Ipp4_WatchJob(hPrinter, dwRecoveryJob, IPP4_JOB_WAIT_MS, &dwLastStatus);
        ok(Watch == Ipp4WatchVanished,
           "restart-transfer next valid job did not finish, watch %d status 0x%lx\n",
           (int)Watch, dwLastStatus);
        if (Watch != Ipp4WatchVanished)
        {
            SetJobW(hPrinter, dwRecoveryJob, 0, NULL, JOB_CONTROL_DELETE);
            Ipp4_WaitJobGone(hPrinter, dwRecoveryJob, 3000);
        }
    }

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (!bRestarted)
        Ipp4_StartSpooler();
    if (pbPayload)
        HeapFree(GetProcessHeap(), 0, pbPayload);
}

static VOID
Ipp4_TestCancelAfterAcceptance(PCWSTR pwszAcceptDelayUri, DWORD dwNonce)
{
    HANDLE hPrinter = NULL;
    DWORD dwJobId = 0;
    DWORD dwSecondJob = 0;
    DWORD dwLastStatus = 0;
    IPP4_WATCH_RESULT Watch;
    WCHAR wszDocument[128];

    ok(Ipp4_ConfigurePort(IPP4_PORT_A, pwszAcceptDelayUri) == ERROR_SUCCESS,
       "cancel-accept configure endpoint failed with %lu\n", GetLastError());

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_A, &hPrinter, NULL))
    {
        ok(0, "cancel-accept OpenPrinterW failed with %lu\n", GetLastError());
        return;
    }

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 cancel accepted %06lx", (unsigned long)dwNonce);
    trace("cancel-accept submit name=%ls\n", wszDocument);
    dwJobId = Ipp4_SubmitPdfJob(hPrinter, wszDocument);
    ok(dwJobId != 0, "cancel-accept first job submission failed\n");
    if (!dwJobId)
        goto Cleanup;

    ok(Ipp4_WaitJobStatus(hPrinter, dwJobId, JOB_STATUS_PRINTING, 5000),
       "cancel-accept job never entered PRINTING\n");

    /* The endpoint is inside its delayed successful Print-Job response here. */
    Sleep(700);
    ok(SetJobW(hPrinter, dwJobId, 0, NULL, JOB_CONTROL_DELETE),
       "cancel-accept delete failed with %lu\n", GetLastError());
    ok(Ipp4_WaitJobGone(hPrinter, dwJobId, 7000),
       "cancel-accept job was not reclaimed\n");

    /* The fixture rejects the second job unless the first remote job was cancelled. */
    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 accept sibling %06lx", (unsigned long)dwNonce);
    dwSecondJob = Ipp4_SubmitPdfJob(hPrinter, wszDocument);
    ok(dwSecondJob != 0, "cancel-accept second job submission failed\n");
    if (dwSecondJob)
    {
        Watch = Ipp4_WatchJob(hPrinter, dwSecondJob, IPP4_JOB_WAIT_MS, &dwLastStatus);
        ok(Watch == Ipp4WatchVanished,
           "cancel-accept second job did not finish; remote Cancel-Job was not observed, watch %d status 0x%lx\n",
           (int)Watch, dwLastStatus);
        if (Watch != Ipp4WatchVanished)
        {
            SetJobW(hPrinter, dwSecondJob, 0, NULL, JOB_CONTROL_DELETE);
            Ipp4_WaitJobGone(hPrinter, dwSecondJob, 3000);
        }
    }

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
}

static VOID
Ipp4_TestRestartLostAck(PCWSTR pwszDropAckUri, PCWSTR pwszGoodUri, DWORD dwNonce)
{
    HANDLE hPrinter = NULL;
    DWORD dwJobId = 0;
    DWORD dwRecoveryJob = 0;
    DWORD dwLastStatus = 0;
    DWORD dwStatus = 0;
    DWORD dwStart;
    BOOL bRestarted = FALSE;
    BOOL bTerminalError = FALSE;
    IPP4_WATCH_RESULT Watch;
    WCHAR wszDocument[128];

    ok(Ipp4_ConfigurePort(IPP4_PORT_A, pwszDropAckUri) == ERROR_SUCCESS,
       "restart-lostack configure endpoint failed with %lu\n", GetLastError());

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_A, &hPrinter, NULL))
    {
        ok(0, "restart-lostack OpenPrinterW failed with %lu\n", GetLastError());
        return;
    }

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 restart lostack %06lx", (unsigned long)dwNonce);
    trace("restart-lostack submit name=%ls\n", wszDocument);
    dwJobId = Ipp4_SubmitPdfJob(hPrinter, wszDocument);
    ok(dwJobId != 0, "restart-lostack job submission failed\n");
    if (!dwJobId)
        goto Cleanup;

    ok(Ipp4_WaitJobStatus(hPrinter, dwJobId, JOB_STATUS_PRINTING, 5000),
       "restart-lostack job never entered PRINTING\n");
    Sleep(700);

    ClosePrinter(hPrinter);
    hPrinter = NULL;
    ok(Ipp4_StopSpooler(), "restart-lostack stopping the spooler failed with %lu\n", GetLastError());
    ok(Ipp4_StartSpooler(), "restart-lostack starting the spooler failed with %lu\n", GetLastError());
    bRestarted = TRUE;

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_A, &hPrinter, NULL))
    {
        ok(0, "restart-lostack reopening the queue failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    dwStart = GetTickCount();
    for (;;)
    {
        if (!Ipp4_GetJobStatus(hPrinter, dwJobId, &dwStatus))
            break;
        if ((dwStatus & JOB_STATUS_ERROR) &&
            !(dwStatus & (JOB_STATUS_PRINTING | JOB_STATUS_SPOOLING)))
        {
            bTerminalError = TRUE;
            break;
        }
        if ((long)(GetTickCount() - dwStart) > 7000)
            break;
        Sleep(100);
    }

    ok(bTerminalError,
       "restart-lostack ambiguous job was not retained as a terminal error; last status 0x%lx\n",
       dwStatus);
    if (!Ipp4_GetJobStatus(hPrinter, dwJobId, &dwStatus))
    {
        ok(0, "restart-lostack job vanished after the lost acknowledgement\n");
        goto Recovery;
    }

    ok(SetJobW(hPrinter, dwJobId, 0, NULL, JOB_CONTROL_DELETE),
       "restart-lostack deleting retained job failed with %lu\n", GetLastError());
    ok(Ipp4_WaitJobGone(hPrinter, dwJobId, 7000),
       "restart-lostack retained job was not reclaimed\n");

Recovery:
    ok(Ipp4_ConfigurePort(IPP4_PORT_A, pwszGoodUri) == ERROR_SUCCESS,
       "restart-lostack restore good endpoint failed with %lu\n", GetLastError());
    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 lostack recovery %06lx", (unsigned long)dwNonce);
    dwRecoveryJob = Ipp4_SubmitPdfJob(hPrinter, wszDocument);
    ok(dwRecoveryJob != 0, "restart-lostack recovery job submission failed\n");
    if (dwRecoveryJob)
    {
        Watch = Ipp4_WatchJob(hPrinter, dwRecoveryJob, IPP4_JOB_WAIT_MS, &dwLastStatus);
        ok(Watch == Ipp4WatchVanished,
           "restart-lostack next valid job did not finish, watch %d status 0x%lx\n",
           (int)Watch, dwLastStatus);
        if (Watch != Ipp4WatchVanished)
        {
            SetJobW(hPrinter, dwRecoveryJob, 0, NULL, JOB_CONTROL_DELETE);
            Ipp4_WaitJobGone(hPrinter, dwRecoveryJob, 3000);
        }
    }

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (!bRestarted)
        Ipp4_StartSpooler();
}

static VOID
Ipp4_TestCrossQueueIsolation(PCWSTR pwszOfflineUri, PCWSTR pwszGoodUri, DWORD dwNonce)
{
    HANDLE hPrinterA = NULL;
    HANDLE hPrinterB = NULL;
    WCHAR wszDocument[128];
    DWORD dwJobA;
    DWORD dwJobB;
    DWORD dwStatusA = 0;
    DWORD dwStatusB = 0;
    IPP4_WATCH_RESULT WatchA;
    IPP4_WATCH_RESULT WatchB;

    ok(Ipp4_ConfigurePort(IPP4_PORT_A, pwszOfflineUri) == ERROR_SUCCESS,
       "cross-queue configure offline endpoint failed with %lu\n", GetLastError());
    ok(Ipp4_ConfigurePort(IPP4_PORT_B, pwszGoodUri) == ERROR_SUCCESS,
       "cross-queue configure good endpoint failed with %lu\n", GetLastError());

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_A, &hPrinterA, NULL) ||
        !OpenPrinterW((PWSTR)IPP4_QUEUE_B, &hPrinterB, NULL))
    {
        ok(0, "cross-queue OpenPrinterW failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 offline A %06lx", (unsigned long)dwNonce);
    dwJobA = Ipp4_SubmitPdfJob(hPrinterA, wszDocument);
    ok(dwJobA != 0, "cross-queue offline job submission failed\n");
    if (!dwJobA)
        goto Cleanup;

    WatchA = Ipp4_WatchJob(hPrinterA, dwJobA, IPP4_JOB_WAIT_MS, &dwStatusA);
    ok(WatchA == Ipp4WatchTerminalError,
       "cross-queue offline job watch %d status 0x%lx\n", (int)WatchA, dwStatusA);

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 independent B %06lx", (unsigned long)dwNonce);
    dwJobB = Ipp4_SubmitPdfJob(hPrinterB, wszDocument);
    ok(dwJobB != 0, "cross-queue independent job submission failed\n");
    if (dwJobB)
    {
        WatchB = Ipp4_WatchJob(hPrinterB, dwJobB, IPP4_JOB_WAIT_MS, &dwStatusB);
        ok(WatchB == Ipp4WatchVanished,
           "independent queue did not finish while the offline job was retained, watch %d status 0x%lx\n",
           (int)WatchB, dwStatusB);
    }

    ok(SetJobW(hPrinterA, dwJobA, 0, NULL, JOB_CONTROL_DELETE),
       "cross-queue deleting offline job failed with %lu\n", GetLastError());
    ok(Ipp4_WaitJobGone(hPrinterA, dwJobA, 5000),
       "cross-queue offline job was not reclaimed\n");

Cleanup:
    if (hPrinterA)
        ClosePrinter(hPrinterA);
    if (hPrinterB)
        ClosePrinter(hPrinterB);
}

static VOID
Ipp4_TestPausedRestart(PCWSTR pwszGoodUri, DWORD dwNonce)
{
    HANDLE hPrinter = NULL;
    PBYTE pbPdf = NULL;
    DWORD cbPdf;
    DWORD dwJobId = 0;
    DWORD dwLastStatus = 0;
    DWORD cbNeeded;
    IPP4_WATCH_RESULT Watch;
    BOOL bRestarted = FALSE;
    WCHAR wszDocument[128];

    ok(Ipp4_ConfigurePort(IPP4_PORT_A, pwszGoodUri) == ERROR_SUCCESS,
       "restart configure good endpoint failed with %lu\n", GetLastError());

    cbPdf = RawPdf_Build(&pbPdf);
    ok(cbPdf != 0, "restart RawPdf_Build failed\n");
    if (!cbPdf)
        return;

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_A, &hPrinter, NULL))
    {
        ok(0, "restart OpenPrinterW failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    StringCchPrintfW(wszDocument, ARRAYSIZE(wszDocument), L"P4 restart paused %06lx", (unsigned long)dwNonce);
    dwJobId = Ipp4_StartRawJob(hPrinter, wszDocument, pbPdf, cbPdf);
    ok(dwJobId != 0, "restart StartRawJob failed\n");
    if (!dwJobId)
        goto Cleanup;

    ok(SetJobW(hPrinter, dwJobId, 0, NULL, JOB_CONTROL_PAUSE),
       "restart pause failed with %lu\n", GetLastError());
    ok(EndDocPrinter(hPrinter), "restart EndDocPrinter failed with %lu\n", GetLastError());
    ClosePrinter(hPrinter);
    hPrinter = NULL;

    ok(Ipp4_StopSpooler(), "restart stopping the spooler failed with %lu\n", GetLastError());
    ok(Ipp4_StartSpooler(), "restart starting the spooler failed with %lu\n", GetLastError());
    bRestarted = TRUE;

    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_A, &hPrinter, NULL))
    {
        ok(0, "restart reopening the queue failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    {
        BYTE abJob[2048];
        PJOB_INFO_1W pJobInfo = (PJOB_INFO_1W)abJob;

        cbNeeded = 0;
        ok(GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded),
           "restart job %lu is not retained after the spooler restart, gle %lu\n",
           dwJobId, GetLastError());
        if (GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded))
        {
            ok(pJobInfo->Status & JOB_STATUS_PAUSED,
               "restart job status 0x%lx misses JOB_STATUS_PAUSED\n", pJobInfo->Status);
            ok_eq_wstr(pJobInfo->pDocument, wszDocument);
        }
    }

    ok(SetJobW(hPrinter, dwJobId, 0, NULL, JOB_CONTROL_RESUME),
       "restart resume failed with %lu\n", GetLastError());
    Watch = Ipp4_WatchJob(hPrinter, dwJobId, IPP4_JOB_WAIT_MS, &dwLastStatus);
    ok(Watch == Ipp4WatchVanished,
       "restart paused job did not finish after resume, watch %d status 0x%lx\n",
       (int)Watch, dwLastStatus);

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (!bRestarted)
        Ipp4_StartSpooler();
    if (pbPdf)
        HeapFree(GetProcessHeap(), 0, pbPdf);
}

static void
Ipp4_TestQueuePause(void)
{
    PRINTER_DEFAULTSW Defaults = {0};
    PRINTER_INFO_6 Info;
    DWORD Needed;
    HANDLE Printer;

    Defaults.DesiredAccess = PRINTER_ACCESS_USE;
    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_A, &Printer, &Defaults))
    {
        ok(0, "open use handle failed %lu\n", GetLastError());
        return;
    }
    SetLastError(0);
    ok(!SetPrinterW(Printer, 0, NULL, PRINTER_CONTROL_PAUSE) && GetLastError() == ERROR_ACCESS_DENIED,
       "a use-only handle must not pause the queue, error %lu\n", GetLastError());
    ClosePrinter(Printer);

    Defaults.DesiredAccess |= PRINTER_ACCESS_ADMINISTER;
    if (!OpenPrinterW((PWSTR)IPP4_QUEUE_A, &Printer, &Defaults))
    {
        ok(0, "open administer handle failed %lu\n", GetLastError());
        return;
    }
    ok(SetPrinterW(Printer, 0, NULL, PRINTER_CONTROL_PAUSE), "pause failed %lu\n", GetLastError());
    ok(GetPrinterW(Printer, 6, (PBYTE)&Info, sizeof(Info), &Needed) &&
       (Info.dwStatus & PRINTER_STATUS_PAUSED), "queue did not pause\n");
    ok(SetPrinterW(Printer, 0, NULL, PRINTER_CONTROL_RESUME), "resume failed %lu\n", GetLastError());
    ok(GetPrinterW(Printer, 6, (PBYTE)&Info, sizeof(Info), &Needed) &&
       !(Info.dwStatus & PRINTER_STATUS_PAUSED), "queue did not resume\n");
    ClosePrinter(Printer);
}

START_TEST(IppJobLifetime)
{
    MONITOR_INFO_2W MonitorInfo;
    HANDLE hMonitorXcv = NULL;
    WCHAR wszGoodUri[256];
    WCHAR wszOfflineUri[256] = {0};
    WCHAR wszSlowUri[256] = {0};
    WCHAR wszAcceptDelayUri[256] = {0};
    WCHAR wszDropAckUri[256] = {0};
    DWORD dwNonce = (GetTickCount() ^ (GetCurrentProcessId() << 16)) & 0xFFFFFF;
    DWORD dwNeeded;
    DWORD dwStatus;
    BOOL bApi;
    BOOL bHaveA = FALSE;
    BOOL bHaveB = FALSE;

    if (Ipp4_GetEnvironment(L"IPP4_LEAK_HELPER", wszGoodUri, ARRAYSIZE(wszGoodUri)))
        Ipp4_LeakDocumentHelper();

    if (!Ipp4_GetEnvironment(L"IPPTEST_URI1", wszGoodUri, ARRAYSIZE(wszGoodUri)))
    {
        skip("IPPTEST_URI1 is not set\n");
        return;
    }
    Ipp4_GetEnvironment(L"IPPTEST_OFFLINE_URI", wszOfflineUri, ARRAYSIZE(wszOfflineUri));
    Ipp4_GetEnvironment(L"IPPTEST_SLOW_URI", wszSlowUri, ARRAYSIZE(wszSlowUri));
    Ipp4_GetEnvironment(L"IPPTEST_ACCEPTDELAY_URI", wszAcceptDelayUri, ARRAYSIZE(wszAcceptDelayUri));
    Ipp4_GetEnvironment(L"IPPTEST_DROPACK_URI", wszDropAckUri, ARRAYSIZE(wszDropAckUri));

    if (!Ipp4_MonitorPresent())
    {
        ZeroMemory(&MonitorInfo, sizeof(MonitorInfo));
        MonitorInfo.pName = (PWSTR)IPP4_MONITOR_NAME;
        MonitorInfo.pDLLName = (PWSTR)L"ippmon.dll";
        ok(AddMonitorW(NULL, 2, (PBYTE)&MonitorInfo), "AddMonitorW failed with %lu\n", GetLastError());
    }
    ok(Ipp4_MonitorPresent(), "IPP monitor is not registered\n");
    if (!Ipp4_MonitorPresent())
        return;

    if (!Ipp4_OpenXcvMonitor(&hMonitorXcv, SERVER_ACCESS_ADMINISTER))
    {
        ok(0, "OpenPrinterW XcvMonitor failed with %lu\n", GetLastError());
        return;
    }

    Ipp4_DeletePrinterIfPresent(IPP4_QUEUE_A);
    Ipp4_DeletePrinterIfPresent(IPP4_QUEUE_B);
    Ipp4_DeletePortIfPresent(hMonitorXcv, IPP4_PORT_A);
    Ipp4_DeletePortIfPresent(hMonitorXcv, IPP4_PORT_B);

    dwStatus = Ipp4_Xcv(hMonitorXcv, L"AddPort", (PVOID)IPP4_PORT_A,
                        (DWORD)((wcslen(IPP4_PORT_A) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    ok(dwStatus == ERROR_SUCCESS, "AddPort %S status %lu\n", IPP4_PORT_A, dwStatus);
    dwStatus = Ipp4_Xcv(hMonitorXcv, L"AddPort", (PVOID)IPP4_PORT_B,
                        (DWORD)((wcslen(IPP4_PORT_B) + 1) * sizeof(WCHAR)), NULL, 0, &dwNeeded, &bApi);
    ok(dwStatus == ERROR_SUCCESS, "AddPort %S status %lu\n", IPP4_PORT_B, dwStatus);

    bHaveA = Ipp4_AddQueue(IPP4_QUEUE_A, IPP4_PORT_A);
    bHaveB = Ipp4_AddQueue(IPP4_QUEUE_B, IPP4_PORT_B);
    ok(bHaveA, "AddPrinterW %S failed with %lu\n", IPP4_QUEUE_A, GetLastError());
    ok(bHaveB, "AddPrinterW %S failed with %lu\n", IPP4_QUEUE_B, GetLastError());
    if (!bHaveA || !bHaveB)
        goto Cleanup;

    if (wszOfflineUri[0])
        Ipp4_TestCrossQueueIsolation(wszOfflineUri, wszGoodUri, dwNonce);
    else
        skip("IPPTEST_OFFLINE_URI is not set\n");

    Ipp4_TestQueuePause();
    Ipp4_TestCancelBeforeTransfer(wszGoodUri, dwNonce);
    Ipp4_TestDisconnectedHandle(IPP4_QUEUE_A, dwNonce);
    if (wszSlowUri[0])
    {
        Ipp4_TestCancelDuringTransfer(wszSlowUri, wszGoodUri, dwNonce);
        Ipp4_TestRestartDuringTransfer(wszSlowUri, wszGoodUri, dwNonce);
    }
    else
    {
        skip("IPPTEST_SLOW_URI is not set\n");
    }
    if (wszAcceptDelayUri[0])
        Ipp4_TestCancelAfterAcceptance(wszAcceptDelayUri, dwNonce);
    else
        skip("IPPTEST_ACCEPTDELAY_URI is not set\n");
    if (wszDropAckUri[0])
        Ipp4_TestRestartLostAck(wszDropAckUri, wszGoodUri, dwNonce);
    else
        skip("IPPTEST_DROPACK_URI is not set\n");
    Ipp4_TestPausedRestart(wszGoodUri, dwNonce);

Cleanup:
    Ipp4_DeletePrinterIfPresent(IPP4_QUEUE_A);
    Ipp4_DeletePrinterIfPresent(IPP4_QUEUE_B);
    Ipp4_DeletePortIfPresent(hMonitorXcv, IPP4_PORT_A);
    Ipp4_DeletePortIfPresent(hMonitorXcv, IPP4_PORT_B);
    if (hMonitorXcv)
        ClosePrinter(hMonitorXcv);
}
