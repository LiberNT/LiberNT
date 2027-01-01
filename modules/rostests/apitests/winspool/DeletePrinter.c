/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for DeletePrinter
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <winspool.h>
#include <strsafe.h>

static PCWSTR ProbePrinterName = L"winspool DeletePrinter probe";
static PCWSTR ProbePortName = L"LPT1:";

static HANDLE
AddProbePrinterWithDriver(PCWSTR pwszDriverName)
{
    PRINTER_INFO_2W PrinterInfo;

    ZeroMemory(&PrinterInfo, sizeof(PrinterInfo));
    PrinterInfo.pPrinterName = (PWSTR)ProbePrinterName;
    PrinterInfo.pPortName = (PWSTR)ProbePortName;
    PrinterInfo.pDriverName = (PWSTR)pwszDriverName;
    PrinterInfo.pPrintProcessor = (PWSTR)L"winprint";
    PrinterInfo.pDatatype = (PWSTR)L"RAW";
    return AddPrinterW(NULL, 2, (PBYTE)&PrinterInfo);
}

static HANDLE
AddProbePrinter(void)
{
    HANDLE hPrinter;

    hPrinter = AddProbePrinterWithDriver(L"Microsoft Print To PDF");
    if (!hPrinter)
        hPrinter = AddProbePrinterWithDriver(L"LiberNT Print to File");
    return hPrinter;
}

static void
DeleteProbePrinterIfPresent(void)
{
    HANDLE hPrinter;
    PRINTER_DEFAULTSW Defaults;

    ZeroMemory(&Defaults, sizeof(Defaults));
    Defaults.DesiredAccess = PRINTER_ACCESS_ADMINISTER;
    if (OpenPrinterW((PWSTR)ProbePrinterName, &hPrinter, &Defaults))
    {
        DeletePrinter(hPrinter);
        ClosePrinter(hPrinter);
    }
}

static DWORD
StartPausedJob(HANDLE hPrinter, PCWSTR pwszDocumentName)
{
    BYTE Data[] = { 'L', 'N', 'T' };
    DOC_INFO_1W DocInfo;
    DWORD cbWritten = 0;
    DWORD dwJobID;

    DocInfo.pDocName = (PWSTR)pwszDocumentName;
    DocInfo.pOutputFile = NULL;
    DocInfo.pDatatype = (PWSTR)L"RAW";

    dwJobID = StartDocPrinterW(hPrinter, 1, (PBYTE)&DocInfo);
    if (!dwJobID)
        return 0;

    if (!WritePrinter(hPrinter, Data, sizeof(Data), &cbWritten) ||
        !SetJobW(hPrinter, dwJobID, 0, NULL, JOB_CONTROL_PAUSE) ||
        !EndDocPrinter(hPrinter))
    {
        SetJobW(hPrinter, dwJobID, 0, NULL, JOB_CONTROL_CANCEL);
        return 0;
    }

    return dwJobID;
}

static DWORD
PrintJobState(HANDLE hPrinter, DWORD dwJobID, PCSTR pszTag, PDWORD pdwStatus)
{
    DWORD cbNeeded = 0;
    DWORD dwError;
    PJOB_INFO_1W pJobInfo;

    if (pdwStatus)
        *pdwStatus = 0;

    if (!GetJobW(hPrinter, dwJobID, 1, NULL, 0, &cbNeeded))
    {
        dwError = GetLastError();
        if (dwError != ERROR_INSUFFICIENT_BUFFER)
        {
            printf("%s GetJob size query failed error=%lu\n", pszTag, dwError);
            return dwError;
        }
    }

    pJobInfo = HeapAlloc(GetProcessHeap(), 0, cbNeeded);
    if (!pJobInfo)
    {
        printf("%s GetJob allocation failed\n", pszTag);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    if (GetJobW(hPrinter, dwJobID, 1, (PBYTE)pJobInfo, cbNeeded, &cbNeeded))
    {
        printf("%s GetJob status=0x%lx position=%lu\n", pszTag, pJobInfo->Status, pJobInfo->Position);
        if (pdwStatus)
            *pdwStatus = pJobInfo->Status;
        dwError = ERROR_SUCCESS;
    }
    else
    {
        dwError = GetLastError();
        printf("%s GetJob failed error=%lu\n", pszTag, dwError);
    }

    HeapFree(GetProcessHeap(), 0, pJobInfo);
    return dwError;
}

static DWORD
PrintSetJobResult(HANDLE hPrinter, DWORD dwJobID, DWORD dwCommand, PCSTR pszTag)
{
    BOOL bResult;
    DWORD dwError;

    SetLastError(ERROR_SUCCESS);
    bResult = SetJobW(hPrinter, dwJobID, 0, NULL, dwCommand);
    dwError = GetLastError();
    printf("%s command=%lu result=%d error=%lu\n", pszTag, dwCommand, bResult, dwError);
    return bResult ? ERROR_SUCCESS : dwError;
}

static DWORD
PrintPrinterInfoState(HANDLE hPrinter, PCSTR pszTag, PDWORD pdwStatus, PDWORD pcJobs)
{
    DWORD cbNeeded = 0;
    DWORD dwError;
    PPRINTER_INFO_2W pPrinterInfo;

    if (pdwStatus)
        *pdwStatus = 0;
    if (pcJobs)
        *pcJobs = 0;

    if (!GetPrinterW(hPrinter, 2, NULL, 0, &cbNeeded) && GetLastError() != ERROR_INSUFFICIENT_BUFFER)
    {
        dwError = GetLastError();
        printf("%s GetPrinter size query failed error=%lu\n", pszTag, dwError);
        return dwError;
    }

    pPrinterInfo = HeapAlloc(GetProcessHeap(), 0, cbNeeded);
    if (!pPrinterInfo)
    {
        printf("%s GetPrinter allocation failed\n", pszTag);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    if (GetPrinterW(hPrinter, 2, (PBYTE)pPrinterInfo, cbNeeded, &cbNeeded))
    {
        printf("%s GetPrinter status=0x%lx jobs=%lu\n", pszTag, pPrinterInfo->Status, pPrinterInfo->cJobs);
        if (pdwStatus)
            *pdwStatus = pPrinterInfo->Status;
        if (pcJobs)
            *pcJobs = pPrinterInfo->cJobs;
        dwError = ERROR_SUCCESS;
    }
    else
    {
        dwError = GetLastError();
        printf("%s GetPrinter failed error=%lu\n", pszTag, dwError);
    }

    HeapFree(GetProcessHeap(), 0, pPrinterInfo);
    return dwError;
}

static LONG
PrintPrinterKeyState(PCSTR pszTag)
{
    HKEY hKey;
    LONG lStatus;

    lStatus = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                            L"SYSTEM\\CurrentControlSet\\Control\\Print\\Printers\\winspool DeletePrinter probe",
                            0, KEY_READ, &hKey);
    printf("%s printer-key result=%ld\n", pszTag, lStatus);
    if (lStatus == ERROR_SUCCESS)
        RegCloseKey(hKey);
    return lStatus;
}

static HANDLE
OpenProbeJobHandle(DWORD dwJobID)
{
    HANDLE hJob = NULL;
    WCHAR wszJobName[MAX_PATH];

    StringCchPrintfW(wszJobName, _countof(wszJobName), L"%s, Job %lu", ProbePrinterName, dwJobID);
    if (!OpenPrinterW(wszJobName, &hJob, NULL))
        return NULL;

    return hJob;
}

static void
PrintJobHandleOpenResult(DWORD dwJobID, HANDLE hJob, PCSTR pszTag)
{
    if (hJob)
        printf("%s open-job-%lu succeeded\n", pszTag, dwJobID);
    else
        printf("%s open-job-%lu failed error=%lu\n", pszTag, dwJobID, GetLastError());
}

static void
PrintSpoolArtifactState(PCSTR pszTag)
{
    DWORD cShd = 0;
    DWORD cSpl = 0;
    DWORD cOther = 0;
    HANDLE hFind;
    UINT cchWindows;
    WCHAR wszPath[MAX_PATH];
    WIN32_FIND_DATAW FindData;

    cchWindows = GetWindowsDirectoryW(wszPath, _countof(wszPath));
    if (!cchWindows || cchWindows + 30 >= _countof(wszPath) ||
        FAILED(StringCchCatW(wszPath, _countof(wszPath), L"\\System32\\spool\\PRINTERS\\*")))
    {
        printf("%s spool-artifacts path failed\n", pszTag);
        return;
    }

    hFind = FindFirstFileW(wszPath, &FindData);
    if (hFind == INVALID_HANDLE_VALUE)
    {
        printf("%s spool-artifacts find failed error=%lu\n", pszTag, GetLastError());
        return;
    }

    do
    {
        DWORD cchName;

        if (FindData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;

        cchName = (DWORD)wcslen(FindData.cFileName);
        if (cchName >= 4 && !_wcsicmp(FindData.cFileName + cchName - 4, L".SHD"))
            cShd++;
        else if (cchName >= 4 && !_wcsicmp(FindData.cFileName + cchName - 4, L".SPL"))
            cSpl++;
        else
            cOther++;
    } while (FindNextFileW(hFind, &FindData));

    FindClose(hFind);
    printf("%s spool-artifacts shd=%lu spl=%lu other=%lu\n", pszTag, cShd, cSpl, cOther);
}

static DWORD
PrintClosePrinterResult(PHANDLE phPrinter, PCSTR pszTag)
{
    BOOL bResult;
    DWORD dwError;

    if (!*phPrinter)
    {
        printf("%s ClosePrinter skipped\n", pszTag);
        return ERROR_INVALID_HANDLE;
    }

    SetLastError(ERROR_SUCCESS);
    bResult = ClosePrinter(*phPrinter);
    dwError = GetLastError();
    printf("%s ClosePrinter result=%d error=%lu\n", pszTag, bResult, dwError);
    *phPrinter = NULL;
    return bResult ? ERROR_SUCCESS : dwError;
}

static DWORD
PrintOpenByNameResult(PCSTR pszTag)
{
    DWORD dwError;
    HANDLE hPrinter = NULL;

    SetLastError(ERROR_SUCCESS);
    if (OpenPrinterW((PWSTR)ProbePrinterName, &hPrinter, NULL))
    {
        printf("%s open-by-name succeeded\n", pszTag);
        ClosePrinter(hPrinter);
        return ERROR_SUCCESS;
    }

    dwError = GetLastError();
    printf("%s open-by-name failed error=%lu\n", pszTag, dwError);
    return dwError;
}

static BOOL
PrintEnumJobsState(HANDLE hPrinter, PCSTR pszTag, PDWORD pcJobs)
{
    DWORD cbNeeded = 0;
    DWORD cReturned = 0;
    DWORD dwFirstError;
    DWORD dwError;
    PBYTE pJobs = NULL;
    BOOL bResult;

    if (pcJobs)
        *pcJobs = 0;

    SetLastError(ERROR_SUCCESS);
    bResult = EnumJobsW(hPrinter, 0, 16, 1, NULL, 0, &cbNeeded, &cReturned);
    dwFirstError = GetLastError();
    if (!bResult && dwFirstError == ERROR_INSUFFICIENT_BUFFER && cbNeeded)
    {
        pJobs = HeapAlloc(GetProcessHeap(), 0, cbNeeded);
        if (pJobs)
        {
            cReturned = 0;
            SetLastError(ERROR_SUCCESS);
            bResult = EnumJobsW(hPrinter, 0, 16, 1, pJobs, cbNeeded, &cbNeeded, &cReturned);
        }
    }
    dwError = GetLastError();
    printf("%s EnumJobs result=%d error=%lu first-error=%lu needed=%lu returned=%lu\n",
           pszTag, bResult, dwError, dwFirstError, cbNeeded, cReturned);

    if (bResult && pJobs)
    {
        PJOB_INFO_1W pInfo = (PJOB_INFO_1W)pJobs;
        DWORD i;

        for (i = 0; i < cReturned; ++i)
            printf("%s EnumJobs id=%lu status=0x%lx\n", pszTag, pInfo[i].JobId, pInfo[i].Status);
    }
    if (pcJobs)
        *pcJobs = cReturned;
    if (pJobs)
        HeapFree(GetProcessHeap(), 0, pJobs);
    return bResult;
}

static BOOL
PrintEnumPrintersProbeState(PCSTR pszTag)
{
    DWORD cbNeeded = 0;
    DWORD cReturned = 0;
    DWORD dwFirstError;
    DWORD dwError;
    DWORD i;
    PBYTE pPrinters = NULL;
    PPRINTER_INFO_2W pPrinterInfo;
    BOOL bFound = FALSE;
    BOOL bResult;

    SetLastError(ERROR_SUCCESS);
    bResult = EnumPrintersW(PRINTER_ENUM_LOCAL, NULL, 2, NULL, 0, &cbNeeded, &cReturned);
    dwFirstError = GetLastError();
    if (!bResult && dwFirstError == ERROR_INSUFFICIENT_BUFFER && cbNeeded)
    {
        pPrinters = HeapAlloc(GetProcessHeap(), 0, cbNeeded);
        if (pPrinters)
        {
            cReturned = 0;
            SetLastError(ERROR_SUCCESS);
            bResult = EnumPrintersW(PRINTER_ENUM_LOCAL, NULL, 2, pPrinters, cbNeeded, &cbNeeded, &cReturned);
        }
    }
    dwError = GetLastError();

    if (bResult && pPrinters)
    {
        pPrinterInfo = (PPRINTER_INFO_2W)pPrinters;
        for (i = 0; i < cReturned; i++)
        {
            if (pPrinterInfo[i].pPrinterName && !_wcsicmp(pPrinterInfo[i].pPrinterName, ProbePrinterName))
            {
                bFound = TRUE;
                break;
            }
        }
    }

    printf("%s EnumPrinters result=%d error=%lu first-error=%lu needed=%lu returned=%lu probe-present=%d\n",
           pszTag, bResult, dwError, dwFirstError, cbNeeded, cReturned, bFound);

    if (pPrinters)
        HeapFree(GetProcessHeap(), 0, pPrinters);
    return bFound;
}

static DWORD
PrintStartDocState(HANDLE hPrinter, PCSTR pszTag)
{
    DOC_INFO_1W DocInfo;
    DWORD dwJobID;
    DWORD dwError;

    DocInfo.pDocName = (PWSTR)L"DeletePrinter startdoc probe";
    DocInfo.pOutputFile = NULL;
    DocInfo.pDatatype = (PWSTR)L"RAW";
    SetLastError(ERROR_SUCCESS);
    dwJobID = StartDocPrinterW(hPrinter, 1, (PBYTE)&DocInfo);
    dwError = GetLastError();
    printf("%s StartDoc id=%lu error=%lu\n", pszTag, dwJobID, dwError);
    if (dwJobID)
    {
        SetJobW(hPrinter, dwJobID, 0, NULL, JOB_CONTROL_CANCEL);
        EndDocPrinter(hPrinter);
    }
    return dwError;
}

static BOOL
PrintDeletePrinterResult(HANDLE hPrinter, PCSTR pszTag)
{
    BOOL bResult;
    DWORD dwError;

    SetLastError(ERROR_SUCCESS);
    bResult = DeletePrinter(hPrinter);
    dwError = GetLastError();
    printf("%s DeletePrinter result=%d error=%lu\n", pszTag, bResult, dwError);
    return bResult;
}

#define PROBE_PRINTER_DATA_BUFFER_SIZE 64
static const BYTE g_ProbePrinterData[] = "delete-probe\0";

static DWORD
PrintSetPrinterDataResult(HANDLE hPrinter, PCSTR pszTag)
{
    DWORD dwResult;

    dwResult = SetPrinterDataW(hPrinter, (PWSTR)L"DeletePrinterProbe", REG_SZ,
                               (PBYTE)g_ProbePrinterData, sizeof(g_ProbePrinterData));
    printf("%s SetPrinterData result=%lu\n", pszTag, dwResult);
    return dwResult;
}

static DWORD
PrintPrinterDataState(HANDLE hPrinter, PCSTR pszTag, PDWORD pdwType, PDWORD pcbNeeded, PBYTE pbData0)
{
    BYTE Data[PROBE_PRINTER_DATA_BUFFER_SIZE];
    DWORD cbNeeded = 0;
    DWORD dwType = 0;
    DWORD dwResult;

    ZeroMemory(Data, sizeof(Data));
    dwResult = GetPrinterDataW(hPrinter, (PWSTR)L"DeletePrinterProbe", &dwType,
                               Data, sizeof(Data), &cbNeeded);
    printf("%s GetPrinterData result=%lu type=%lu needed=%lu data0=%u\n",
           pszTag, dwResult, dwType, cbNeeded, Data[0]);
    if (pdwType)
        *pdwType = dwType;
    if (pcbNeeded)
        *pcbNeeded = cbNeeded;
    if (pbData0)
        *pbData0 = Data[0];
    return dwResult;
}

static void
Test_AddAndDeletePrinter(void)
{
    HANDLE hPrinter = NULL;
    HANDLE hStillOpen = NULL;
    HANDLE hRecreated = NULL;
    HANDLE hOpenAfterDelete = NULL;

    DeleteProbePrinterIfPresent();

    hPrinter = AddProbePrinter();
    ok(hPrinter != NULL, "AddPrinterW failed with error %lu\n", GetLastError());
    if (!hPrinter)
    {
        if (GetLastError() == ERROR_ACCESS_DENIED)
            skip("AddPrinterW needs administrative access\n");
        return;
    }

    ok(OpenPrinterW((PWSTR)ProbePrinterName, &hStillOpen, NULL), "second OpenPrinterW failed with error %lu\n", GetLastError());
    ok(DeletePrinter(hPrinter), "DeletePrinter failed with error %lu\n", GetLastError());
    ok(ClosePrinter(hPrinter), "ClosePrinter failed with error %lu\n", GetLastError());
    hPrinter = NULL;

    SetLastError(ERROR_SUCCESS);
    ok(!OpenPrinterW((PWSTR)ProbePrinterName, &hOpenAfterDelete, NULL), "deleted printer still opens\n");
    if (hOpenAfterDelete)
        ClosePrinter(hOpenAfterDelete);

    if (hStillOpen)
    {
        ok(ClosePrinter(hStillOpen), "closing a handle to a deleted printer failed with error %lu\n", GetLastError());
        hStillOpen = NULL;
    }

    hRecreated = AddProbePrinter();
    ok(hRecreated != NULL, "recreating a deleted printer failed with error %lu\n", GetLastError());
    if (hRecreated)
    {
        ok(DeletePrinter(hRecreated), "final DeletePrinter failed with error %lu\n", GetLastError());
        ok(ClosePrinter(hRecreated), "final ClosePrinter failed with error %lu\n", GetLastError());
    }

    if (hStillOpen)
        ClosePrinter(hStillOpen);
    if (hPrinter)
        ClosePrinter(hPrinter);
}

static void
Test_DeletePrinterWithPausedJob(void)
{
    BYTE bPrinterData0 = 0;
    DWORD cbPrinterDataNeeded = 0;
    DWORD cJobs;
    DWORD dwCancelBeforeJob;
    DWORD dwCancelAfterJob;
    DWORD dwDeleteAfterJob;
    DWORD dwError;
    DWORD dwJobStatus;
    DWORD dwPrinterDataType = 0;
    DWORD dwPrinterStatus;
    DWORD dwUnreferencedJob;
    HANDLE hPrinter = NULL;
    HANDLE hRecreated = NULL;
    HANDLE hJobCancelBefore = NULL;
    HANDLE hJobCancelBeforeDuplicate = NULL;
    HANDLE hJobCancelAfter = NULL;
    HANDLE hJobDeleteAfter = NULL;
    LONG lKeyStatus;

    DeleteProbePrinterIfPresent();

    hPrinter = AddProbePrinter();
    ok(hPrinter != NULL, "AddPrinterW for paused-job deletion failed with error %lu\n", GetLastError());
    if (!hPrinter)
        return;

    dwCancelBeforeJob = StartPausedJob(hPrinter, L"DeletePrinter cancel-before probe");
    ok(dwCancelBeforeJob != 0, "starting the cancel-before deletion probe job failed with error %lu\n", GetLastError());
    dwCancelAfterJob = StartPausedJob(hPrinter, L"DeletePrinter cancel-after probe");
    ok(dwCancelAfterJob != 0, "starting the cancel-after deletion probe job failed with error %lu\n", GetLastError());
    dwDeleteAfterJob = StartPausedJob(hPrinter, L"DeletePrinter delete-after probe");
    ok(dwDeleteAfterJob != 0, "starting the delete-after deletion probe job failed with error %lu\n", GetLastError());
    dwUnreferencedJob = StartPausedJob(hPrinter, L"DeletePrinter unreferenced probe");
    ok(dwUnreferencedJob != 0, "starting the unreferenced deletion probe job failed with error %lu\n", GetLastError());
    if (!dwCancelBeforeJob || !dwCancelAfterJob || !dwDeleteAfterJob || !dwUnreferencedJob)
        goto Cleanup;

    hJobCancelBefore = OpenProbeJobHandle(dwCancelBeforeJob);
    PrintJobHandleOpenResult(dwCancelBeforeJob, hJobCancelBefore, "before-delete");
    ok(hJobCancelBefore != NULL, "opening the cancel-before job handle failed with error %lu\n", GetLastError());
    hJobCancelBeforeDuplicate = OpenProbeJobHandle(dwCancelBeforeJob);
    PrintJobHandleOpenResult(dwCancelBeforeJob, hJobCancelBeforeDuplicate, "before-delete-duplicate");
    ok(hJobCancelBeforeDuplicate != NULL, "opening the duplicate job handle failed with error %lu\n", GetLastError());
    hJobCancelAfter = OpenProbeJobHandle(dwCancelAfterJob);
    PrintJobHandleOpenResult(dwCancelAfterJob, hJobCancelAfter, "before-delete");
    ok(hJobCancelAfter != NULL, "opening the cancel-after job handle failed with error %lu\n", GetLastError());
    hJobDeleteAfter = OpenProbeJobHandle(dwDeleteAfterJob);
    PrintJobHandleOpenResult(dwDeleteAfterJob, hJobDeleteAfter, "before-delete");
    ok(hJobDeleteAfter != NULL, "opening the delete-after job handle failed with error %lu\n", GetLastError());

    dwError = PrintJobState(hPrinter, dwCancelBeforeJob, "before-delete", &dwJobStatus);
    ok(dwError == ERROR_SUCCESS && dwJobStatus == JOB_STATUS_PAUSED,
       "unexpected pre-delete job state: error=%lu status=0x%lx\n", dwError, dwJobStatus);
    dwError = PrintPrinterInfoState(hPrinter, "before-delete", &dwPrinterStatus, &cJobs);
    ok(dwError == ERROR_SUCCESS && dwPrinterStatus == 0 && cJobs == 4,
       "unexpected pre-delete printer state: error=%lu status=0x%lx jobs=%lu\n", dwError, dwPrinterStatus, cJobs);
    ok(PrintEnumPrintersProbeState("before-delete"), "probe printer missing before deletion\n");
    PrintSpoolArtifactState("before-delete");

    ok(DeletePrinter(hPrinter), "DeletePrinter with paused jobs failed with error %lu\n", GetLastError());

    lKeyStatus = PrintPrinterKeyState("after-delete");
    ok(lKeyStatus == ERROR_SUCCESS, "delete-pending printer key missing while job handles pin it: %ld\n", lKeyStatus);
    dwError = PrintPrinterInfoState(hPrinter, "after-delete", &dwPrinterStatus, &cJobs);
    ok(dwError == ERROR_SUCCESS && dwPrinterStatus == PRINTER_STATUS_PENDING_DELETION && cJobs == 3,
       "unexpected delete-pending printer state: error=%lu status=0x%lx jobs=%lu\n", dwError, dwPrinterStatus, cJobs);
    ok(PrintEnumPrintersProbeState("after-delete"), "delete-pending printer missing while job handles pin it\n");
    ok(PrintEnumJobsState(hPrinter, "after-delete-old-handle", &cJobs) && cJobs == 3,
       "delete-pending printer did not enumerate its three pinned jobs (count %lu)\n", cJobs);
    dwError = PrintStartDocState(hPrinter, "after-delete-old-handle");
    ok(dwError == ERROR_PRINTER_DELETED, "StartDocPrinter on a deleting printer returned error %lu instead of %lu\n",
       dwError, (DWORD)ERROR_PRINTER_DELETED);
    ok(PrintDeletePrinterResult(hPrinter, "repeat-after-delete-old-handle"),
       "repeating DeletePrinter on a pinned deleting printer failed with error %lu\n", GetLastError());
    PrintSpoolArtifactState("after-delete");
    if (hJobCancelBefore)
    {
        dwError = PrintJobState(hJobCancelBefore, dwCancelBeforeJob, "after-delete-job-handle", &dwJobStatus);
        ok(dwError == ERROR_SUCCESS && dwJobStatus == (JOB_STATUS_PAUSED | JOB_STATUS_DELETING),
           "unexpected pinned job state: error=%lu status=0x%lx\n", dwError, dwJobStatus);
        dwError = PrintSetJobResult(hJobCancelBefore, dwCancelBeforeJob, JOB_CONTROL_CANCEL, "cancel-after-delete-job-handle");
        ok(dwError == ERROR_SUCCESS, "cancelling a pinned job through its job handle failed with error %lu\n", dwError);
        dwError = PrintJobState(hJobCancelBefore, dwCancelBeforeJob, "after-cancel-after-delete-job-handle", &dwJobStatus);
        ok(dwError == ERROR_SUCCESS && dwJobStatus == (JOB_STATUS_PAUSED | JOB_STATUS_DELETING | JOB_STATUS_PRINTED),
           "unexpected cancelled pinned job state: error=%lu status=0x%lx\n", dwError, dwJobStatus);
        PrintSpoolArtifactState("after-job-handle-cancel");
    }

    dwError = PrintOpenByNameResult("after-delete");
    ok(dwError == ERROR_SUCCESS, "opening a pinned delete-pending printer by name failed with error %lu\n", dwError);

    dwError = PrintJobState(hPrinter, dwCancelBeforeJob, "after-delete-old-handle", &dwJobStatus);
    ok(dwError == ERROR_SUCCESS && dwJobStatus == (JOB_STATUS_PAUSED | JOB_STATUS_DELETING | JOB_STATUS_PRINTED),
       "unexpected old-handle job state: error=%lu status=0x%lx\n", dwError, dwJobStatus);
    dwError = PrintSetJobResult(hPrinter, dwCancelBeforeJob, JOB_CONTROL_CANCEL, "cancel-before-recreate-old-handle");
    ok(dwError == ERROR_SUCCESS, "cancelling a pinned job through the printer handle failed with error %lu\n", dwError);
    dwError = PrintJobState(hPrinter, dwCancelBeforeJob, "after-cancel-before-recreate-old-handle", &dwJobStatus);
    ok(dwError == ERROR_SUCCESS && dwJobStatus == (JOB_STATUS_PAUSED | JOB_STATUS_DELETING | JOB_STATUS_PRINTED),
       "unexpected old-handle cancelled job state: error=%lu status=0x%lx\n", dwError, dwJobStatus);

    dwError = PrintClosePrinterResult(&hJobCancelBeforeDuplicate, "close-duplicate-job-handle");
    ok(dwError == ERROR_SUCCESS, "closing the duplicate job handle failed with error %lu\n", dwError);
    dwError = PrintPrinterInfoState(hPrinter, "after-close-duplicate-job-handle", &dwPrinterStatus, &cJobs);
    ok(dwError == ERROR_SUCCESS && cJobs == 3,
       "closing a duplicate job handle changed the visible job count to %lu\n", cJobs);

    dwError = PrintClosePrinterResult(&hJobDeleteAfter, "close-first-job-handle");
    ok(dwError == ERROR_SUCCESS, "closing the first unique job handle failed with error %lu\n", dwError);
    lKeyStatus = PrintPrinterKeyState("after-close-first-job-handle");
    ok(lKeyStatus == ERROR_SUCCESS, "printer key disappeared while two jobs remained pinned: %ld\n", lKeyStatus);
    dwError = PrintPrinterInfoState(hPrinter, "after-close-first-job-handle", &dwPrinterStatus, &cJobs);
    ok(dwError == ERROR_SUCCESS && cJobs == 2,
       "closing the first unique job handle did not reduce the visible job count to 2 (got %lu)\n", cJobs);
    ok(PrintEnumPrintersProbeState("after-close-first-job-handle"), "pinned printer missing after first unique job handle close\n");
    dwError = PrintOpenByNameResult("after-close-first-job-handle");
    ok(dwError == ERROR_SUCCESS, "opening the pinned printer after the first unique close failed with error %lu\n", dwError);

    dwError = PrintClosePrinterResult(&hJobCancelAfter, "close-second-job-handle");
    ok(dwError == ERROR_SUCCESS, "closing the second unique job handle failed with error %lu\n", dwError);
    lKeyStatus = PrintPrinterKeyState("after-close-second-job-handle");
    ok(lKeyStatus == ERROR_SUCCESS, "printer key disappeared while one job remained pinned: %ld\n", lKeyStatus);
    dwError = PrintPrinterInfoState(hPrinter, "after-close-second-job-handle", &dwPrinterStatus, &cJobs);
    ok(dwError == ERROR_SUCCESS && cJobs == 1,
       "expected one job after closing second handle, error=%lu status=0x%lx jobs=%lu\n",
       dwError, dwPrinterStatus, cJobs);
    if (dwError == ERROR_SUCCESS && cJobs == 0)
    {
        PrintEnumJobsState(hPrinter, "after-close-second-job-handle", NULL);
        printf("after-close-second-job-handle expected job id=%lu\n", dwCancelBeforeJob);
        PrintJobState(hPrinter, dwCancelBeforeJob, "after-close-second-job-handle", NULL);
    }

    SetLastError(ERROR_SUCCESS);
    hRecreated = AddProbePrinter();
    dwError = GetLastError();
    printf("while-job-handle-open AddPrinter result=%d error=%lu\n", hRecreated != NULL, dwError);
    ok(hRecreated == NULL && dwError == ERROR_PRINTER_ALREADY_EXISTS,
       "same-name AddPrinter while a job handle pins deletion: handle=%p error=%lu\n", hRecreated, dwError);

    dwError = PrintClosePrinterResult(&hJobCancelBefore, "close-last-job-handle");
    ok(dwError == ERROR_SUCCESS, "closing the last job handle failed with error %lu\n", dwError);
    lKeyStatus = PrintPrinterKeyState("after-close-job-handles");
    ok(lKeyStatus == ERROR_FILE_NOT_FOUND, "finalized printer key still exists: %ld\n", lKeyStatus);
    dwError = PrintPrinterInfoState(hPrinter, "after-close-job-handles", &dwPrinterStatus, &cJobs);
    ok(dwError == ERROR_SUCCESS && dwPrinterStatus == PRINTER_STATUS_PENDING_DELETION && cJobs == 0,
       "unexpected finalized printer state: error=%lu status=0x%lx jobs=%lu\n", dwError, dwPrinterStatus, cJobs);
    ok(!PrintEnumPrintersProbeState("after-close-job-handles"), "finalized printer still enumerates\n");
    ok(PrintEnumJobsState(hPrinter, "after-close-job-handles", &cJobs) && cJobs == 0,
       "finalized printer enumeration was not an empty success (count %lu)\n", cJobs);
    dwError = PrintJobState(hPrinter, dwCancelBeforeJob, "after-close-job-handles", NULL);
    ok(dwError == ERROR_INVALID_PARAMETER, "finalized job query returned error %lu instead of %lu\n",
       dwError, (DWORD)ERROR_INVALID_PARAMETER);
    dwError = PrintOpenByNameResult("after-close-job-handles");
    ok(dwError == ERROR_INVALID_PRINTER_NAME, "opening a finalized printer returned error %lu instead of %lu\n",
       dwError, (DWORD)ERROR_INVALID_PRINTER_NAME);
    Sleep(250);
    lKeyStatus = PrintPrinterKeyState("after-close-job-handles-delayed");
    ok(lKeyStatus == ERROR_FILE_NOT_FOUND, "finalized printer key reappeared after a delay: %ld\n", lKeyStatus);
    dwError = PrintPrinterInfoState(hPrinter, "after-close-job-handles-delayed", &dwPrinterStatus, &cJobs);
    ok(dwError == ERROR_SUCCESS && cJobs == 0,
       "finalized printer state changed after a delay: error=%lu jobs=%lu\n", dwError, cJobs);
    dwError = PrintOpenByNameResult("after-close-job-handles-delayed");
    ok(dwError == ERROR_INVALID_PRINTER_NAME, "opening a finalized printer after a delay returned error %lu\n", dwError);

    if (!hRecreated)
    {
        SetLastError(ERROR_SUCCESS);
        hRecreated = AddProbePrinter();
        dwError = GetLastError();
        printf("after-close-job-handles AddPrinter result=%d error=%lu\n", hRecreated != NULL, dwError);
    }
    ok(hRecreated != NULL, "recreating a delete-pending printer after closing job handles failed with error %lu\n", GetLastError());
    lKeyStatus = PrintPrinterKeyState("after-recreate");
    ok(lKeyStatus == ERROR_SUCCESS, "recreated printer key missing: %ld\n", lKeyStatus);
    ok(PrintEnumPrintersProbeState("after-recreate"), "recreated printer missing from EnumPrinters\n");
    ok(PrintEnumJobsState(hPrinter, "after-recreate-old-handle", &cJobs) && cJobs == 0,
       "old printer handle exposed jobs after finalization and recreation (count %lu)\n", cJobs);
    ok(PrintDeletePrinterResult(hPrinter, "repeat-after-recreate-old-handle"),
       "repeating DeletePrinter on a finalized old printer handle failed\n");
    lKeyStatus = PrintPrinterKeyState("after-repeat-delete");
    ok(lKeyStatus == ERROR_SUCCESS, "repeating DeletePrinter on the old handle deleted the replacement key: %ld\n", lKeyStatus);
    dwError = PrintSetPrinterDataResult(hPrinter, "after-recreate-old-handle");
    ok(dwError == ERROR_SUCCESS, "setting private printer data on the zombie handle failed with error %lu\n", dwError);
    dwError = PrintPrinterDataState(hPrinter, "after-recreate-old-handle",
                                    &dwPrinterDataType, &cbPrinterDataNeeded, &bPrinterData0);
    ok(dwError == ERROR_SUCCESS, "reading private printer data on the zombie handle failed with error %lu\n", dwError);
    ok(dwPrinterDataType == REG_SZ && cbPrinterDataNeeded == sizeof(g_ProbePrinterData) &&
       bPrinterData0 == g_ProbePrinterData[0],
       "unexpected zombie printer-data state: type=%lu needed=%lu data0=%u\n",
       dwPrinterDataType, cbPrinterDataNeeded, bPrinterData0);
    if (hRecreated)
    {
        dwPrinterDataType = 0;
        cbPrinterDataNeeded = 0;
        bPrinterData0 = 0;
        dwError = PrintPrinterDataState(hRecreated, "after-recreate-new-handle",
                                        &dwPrinterDataType, &cbPrinterDataNeeded, &bPrinterData0);
        ok(dwError == ERROR_FILE_NOT_FOUND, "replacement printer exposed zombie printer data, error=%lu\n", dwError);
        ok(dwPrinterDataType == 0 && cbPrinterDataNeeded == PROBE_PRINTER_DATA_BUFFER_SIZE && bPrinterData0 == 0,
           "unexpected missing replacement printer-data state: type=%lu needed=%lu data0=%u\n",
           dwPrinterDataType, cbPrinterDataNeeded, bPrinterData0);
    }
    PrintSpoolArtifactState("after-recreate");

    dwError = PrintOpenByNameResult("after-recreate");
    ok(dwError == ERROR_SUCCESS, "opening the recreated printer by name failed with error %lu\n", dwError);

    if (hRecreated)
    {
        dwError = PrintPrinterInfoState(hRecreated, "after-recreate-new-handle", &dwPrinterStatus, &cJobs);
        ok(dwError == ERROR_SUCCESS && dwPrinterStatus == 0 && cJobs == 0,
           "unexpected replacement printer state: error=%lu status=0x%lx jobs=%lu\n", dwError, dwPrinterStatus, cJobs);
        dwError = PrintJobState(hRecreated, dwCancelAfterJob, "after-recreate-new-handle", NULL);
        ok(dwError == ERROR_INVALID_PARAMETER, "replacement printer accepted an old job query, error=%lu\n", dwError);
        dwError = PrintSetJobResult(hRecreated, dwCancelAfterJob, JOB_CONTROL_CANCEL, "cancel-after-recreate-new-handle");
        ok(dwError == ERROR_INVALID_PARAMETER, "replacement printer accepted an old job cancel, error=%lu\n", dwError);
        dwError = PrintJobState(hRecreated, dwCancelAfterJob, "after-cancel-after-recreate-new-handle", NULL);
        ok(dwError == ERROR_INVALID_PARAMETER, "replacement printer still accepts an old job query, error=%lu\n", dwError);
        dwError = PrintSetJobResult(hRecreated, dwDeleteAfterJob, JOB_CONTROL_DELETE, "delete-after-recreate-new-handle");
        ok(dwError == ERROR_INVALID_PARAMETER, "replacement printer accepted an old job delete, error=%lu\n", dwError);
        dwError = PrintJobState(hRecreated, dwDeleteAfterJob, "after-delete-after-recreate-new-handle", NULL);
        ok(dwError == ERROR_INVALID_PARAMETER, "replacement printer still accepts the deleted old job, error=%lu\n", dwError);
    }

    dwError = PrintSetJobResult(hPrinter, dwCancelAfterJob, JOB_CONTROL_CANCEL, "cancel-after-recreate-old-handle");
    ok(dwError == ERROR_INVALID_PARAMETER, "old printer handle accepted a finalized job cancel, error=%lu\n", dwError);
    dwError = PrintJobState(hPrinter, dwCancelAfterJob, "after-cancel-after-recreate-old-handle", NULL);
    ok(dwError == ERROR_INVALID_PARAMETER, "old printer handle accepted a finalized job query, error=%lu\n", dwError);

    if (hJobCancelAfter)
    {
        PrintJobState(hJobCancelAfter, dwCancelAfterJob, "after-recreate-job-handle", NULL);
        PrintSetJobResult(hJobCancelAfter, dwCancelAfterJob, JOB_CONTROL_CANCEL, "cancel-after-recreate-job-handle");
        PrintJobState(hJobCancelAfter, dwCancelAfterJob, "after-cancel-after-recreate-job-handle", NULL);
    }
    PrintSpoolArtifactState("before-cleanup");

    if (hRecreated)
    {
        DeletePrinter(hRecreated);
        ClosePrinter(hRecreated);
    }

Cleanup:
    if (hJobCancelBefore)
        ClosePrinter(hJobCancelBefore);
    if (hJobCancelBeforeDuplicate)
        ClosePrinter(hJobCancelBeforeDuplicate);
    if (hJobCancelAfter)
        ClosePrinter(hJobCancelAfter);
    if (hJobDeleteAfter)
        ClosePrinter(hJobDeleteAfter);
    if (hPrinter)
        ClosePrinter(hPrinter);
}

static void
Test_DeletePrinterWithUnreferencedPausedJobs(void)
{
    DWORD cJobs;
    DWORD dwError;
    DWORD dwJobStatus;
    DWORD dwPrinterStatus;
    DWORD dwJobs[3];
    HANDLE hPrinter = NULL;
    HANDLE hRecreated = NULL;
    LONG lKeyStatus;
    int i;

    DeleteProbePrinterIfPresent();

    hPrinter = AddProbePrinter();
    ok(hPrinter != NULL, "AddPrinterW for unreferenced-job deletion failed with error %lu\n", GetLastError());
    if (!hPrinter)
        return;

    for (i = 0; i < 3; i++)
    {
        WCHAR wszDocument[64];

        StringCchPrintfW(wszDocument, _countof(wszDocument), L"DeletePrinter unreferenced-only probe %d", i);
        dwJobs[i] = StartPausedJob(hPrinter, wszDocument);
        ok(dwJobs[i] != 0, "starting unreferenced probe job %d failed with error %lu\n", i, GetLastError());
    }
    if (!dwJobs[0] || !dwJobs[1] || !dwJobs[2])
        goto Cleanup;

    dwError = PrintJobState(hPrinter, dwJobs[0], "unreferenced-before-delete", &dwJobStatus);
    ok(dwError == ERROR_SUCCESS && dwJobStatus == JOB_STATUS_PAUSED,
       "unexpected unreferenced pre-delete job state: error=%lu status=0x%lx\n", dwError, dwJobStatus);
    dwError = PrintPrinterInfoState(hPrinter, "unreferenced-before-delete", &dwPrinterStatus, &cJobs);
    ok(dwError == ERROR_SUCCESS && dwPrinterStatus == 0 && cJobs == 3,
       "unexpected unreferenced pre-delete printer state: error=%lu status=0x%lx jobs=%lu\n",
       dwError, dwPrinterStatus, cJobs);

    ok(DeletePrinter(hPrinter), "DeletePrinter with only unreferenced paused jobs failed with error %lu\n", GetLastError());

    lKeyStatus = PrintPrinterKeyState("unreferenced-after-delete");
    ok(lKeyStatus == ERROR_FILE_NOT_FOUND, "unreferenced printer key survived final deletion: %ld\n", lKeyStatus);
    dwError = PrintPrinterInfoState(hPrinter, "unreferenced-after-delete", &dwPrinterStatus, &cJobs);
    ok(dwError == ERROR_SUCCESS && dwPrinterStatus == PRINTER_STATUS_PENDING_DELETION && cJobs == 0,
       "unreferenced printer did not finalize synchronously: error=%lu status=0x%lx jobs=%lu\n",
       dwError, dwPrinterStatus, cJobs);
    ok(!PrintEnumPrintersProbeState("unreferenced-after-delete"), "unreferenced finalized printer still enumerates\n");
    ok(PrintEnumJobsState(hPrinter, "unreferenced-after-delete", &cJobs) && cJobs == 0,
       "unreferenced finalized printer did not enumerate an empty job list (count %lu)\n", cJobs);
    dwError = PrintJobState(hPrinter, dwJobs[0], "unreferenced-after-delete", NULL);
    ok(dwError == ERROR_INVALID_PARAMETER, "unreferenced finalized job query returned error %lu\n", dwError);
    dwError = PrintSetJobResult(hPrinter, dwJobs[0], JOB_CONTROL_CANCEL, "unreferenced-cancel-after-delete");
    ok(dwError == ERROR_INVALID_PARAMETER, "unreferenced finalized job cancel returned error %lu\n", dwError);
    dwError = PrintOpenByNameResult("unreferenced-after-delete");
    ok(dwError == ERROR_INVALID_PRINTER_NAME, "unreferenced finalized printer open returned error %lu\n", dwError);

    hRecreated = AddProbePrinter();
    ok(hRecreated != NULL, "recreating an immediately finalized printer failed with error %lu\n", GetLastError());
    if (hRecreated)
    {
        dwError = PrintPrinterInfoState(hRecreated, "unreferenced-after-recreate-new", &dwPrinterStatus, &cJobs);
        ok(dwError == ERROR_SUCCESS && dwPrinterStatus == 0 && cJobs == 0,
           "unexpected unreferenced replacement state: error=%lu status=0x%lx jobs=%lu\n",
           dwError, dwPrinterStatus, cJobs);
        dwError = PrintJobState(hRecreated, dwJobs[0], "unreferenced-after-recreate-new", NULL);
        ok(dwError == ERROR_INVALID_PARAMETER, "replacement printer accepted an unreferenced old job, error=%lu\n", dwError);
        DeletePrinter(hRecreated);
        ClosePrinter(hRecreated);
        hRecreated = NULL;
    }

Cleanup:
    if (hRecreated)
        ClosePrinter(hRecreated);
    if (hPrinter)
        ClosePrinter(hPrinter);
}


START_TEST(DeletePrinter)
{
    Test_AddAndDeletePrinter();
    Test_DeletePrinterWithUnreferencedPausedJobs();
    Test_DeletePrinterWithPausedJob();
}
