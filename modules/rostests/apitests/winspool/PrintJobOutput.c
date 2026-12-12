/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Printing output-contract tests: RAW byte exactness, GDI page
 *              count/document boundaries, cancellation, output-path refusal
 *              and DEVMODE fidelity including the A4/Letter mismatch.
 *              Runs unmodified on Windows 11 and LiberNT; all checks compare
 *              per-check against the Windows 11 reference run.
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winnls.h>
#include <winuser.h>
#include <winspool.h>
#include <strsafe.h>

#include "prtfixture.h"
#include "prtcontract.h"
#include "rawpdf.h"

#define PJC_WAIT_MS 30000

static BOOL
Pjc_GetDefaultPrinter(PWSTR pwszName, DWORD* pcch)
{
    *pcch = MAX_PATH;
    return GetDefaultPrinterW(pwszName, pcch);
}

/* Wait until the job has left the queue and the output file size is stable
 * across two polls. Returns the final size or -1. */
static long long
Pjc_WaitStableOutput(HANDLE hPrinter, DWORD dwJobId, PCWSTR pwszOutFile, long* plElapsedMs, DWORD* pdwLastStatus)
{
    char szChain[128];
    long long llSize1, llSize2;
    int i;

    PrtContract_WatchJob(hPrinter, dwJobId, PJC_WAIT_MS, pdwLastStatus, plElapsedMs, szChain, sizeof(szChain));
    trace("job %lu watch: vanished-elapsed %ld ms, last status 0x%lx, chain %s\n",
          dwJobId, *plElapsedMs, (unsigned long)*pdwLastStatus, szChain);

    llSize1 = PrtContract_FileSize(pwszOutFile);
    for (i = 0; i < 10; i++)
    {
        Sleep(200);
        llSize2 = PrtContract_FileSize(pwszOutFile);
        if (llSize2 == llSize1)
            return llSize2;
        llSize1 = llSize2;
    }
    return llSize1;
}

static void
Pjc_MakeTempFileName(PWSTR pwszPath, size_t cchPath, PCWSTR pwszTag)
{
    WCHAR wszTemp[MAX_PATH];
    DWORD cchTemp;

    cchTemp = GetTempPathW(MAX_PATH, wszTemp);
    if (!cchTemp)
        lstrcpyW(wszTemp, L"C:\\");
    StringCchPrintfW(pwszPath, cchPath, L"%sprtcontract-%s-%lx.pdf", wszTemp, pwszTag,
                     (unsigned long)(GetCurrentProcessId() & 0xFFFF));
}

/* --------------------------------------------------------------------- RAW */

START_TEST(OutputContractRaw)
{
    WCHAR wszPrinter[MAX_PATH];
    DWORD cchPrinter;
    HANDLE hPrinter = NULL;
    PBYTE pbPdf = NULL;
    DWORD cbPdf;
    WCHAR wszOut[MAX_PATH];
    WCHAR wszRef[MAX_PATH];
    DOC_INFO_1W di1;
    DWORD dwJobId;
    DWORD cbWritten = 0;
    long long llOut;
    long lElapsed = -1;
    DWORD dwLastStatus = 0;
    PBYTE pbRefOut = NULL;
    DWORD cbRefOut = 0;
    BOOL bSame = FALSE;

    cchPrinter = _countof(wszPrinter);
    if (!Pjc_GetDefaultPrinter(wszPrinter, &cchPrinter))
    {
        skip("No default printer\n");
        return;
    }

    cbPdf = RawPdf_Build(&pbPdf);
    ok(cbPdf > 0, "RawPdf_Build failed\n");
    if (!cbPdf)
        return;

    Pjc_MakeTempFileName(wszOut, _countof(wszOut), L"raw");
    DeleteFileW(wszOut);

    SetLastError(0xDEADBEEF);
    ok(OpenPrinterW(wszPrinter, &hPrinter, NULL), "OpenPrinterW failed with %lu\n", GetLastError());
    if (!hPrinter)
        goto Cleanup;

    di1.pDocName = L"OutputContractRaw";
    di1.pOutputFile = wszOut;
    di1.pDatatype = L"RAW";

    SetLastError(0xDEADBEEF);
    dwJobId = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di1);
    ok(dwJobId != 0, "StartDocPrinterW failed with %lu\n", GetLastError());
    if (!dwJobId)
        goto Cleanup;

    SetLastError(0xDEADBEEF);
    ok(WritePrinter(hPrinter, pbPdf, cbPdf, &cbWritten), "WritePrinter failed with %lu\n", GetLastError());
    ok(cbWritten == cbPdf, "WritePrinter wrote %lu of %lu\n", cbWritten, cbPdf);

    SetLastError(0xDEADBEEF);
    ok(EndDocPrinter(hPrinter), "EndDocPrinter failed with %lu\n", GetLastError());

    llOut = Pjc_WaitStableOutput(hPrinter, dwJobId, wszOut, &lElapsed, &dwLastStatus);
    ok(llOut >= 0, "no output file produced (size %lld)\n", llOut);

    /* The byte-exactness of RAW passthrough is a property of the output
     * device behind the driver, not of the spooler: RAW hands the bytes to
     * the device untouched. A real printer or a file-output driver whose
     * device is the file itself emits them unchanged; a driver whose device
     * is a rendering pipeline (Microsoft Print to PDF prints through its
     * print processor output, not the client bytes) yields a zero-byte file
     * for foreign RAW content. Windows 11 reference: Microsoft Print to PDF
     * reports all 1009 bytes written, ends the job successfully and produces
     * a zero-byte output. Compare content only when the device actually
     * passed bytes through. */
    if (llOut == 0)
    {
        skip("driver device does not pass RAW bytes into the output file\n");
    }
    else
    {
        ok(llOut == (long long)cbPdf, "output size %lld, expected %lu\n", llOut, cbPdf);

        if (llOut == (long long)cbPdf)
        {
            pbRefOut = PrtContract_ReadFile(wszOut, &cbRefOut);
            ok(pbRefOut != NULL, "cannot read output file back\n");
            if (pbRefOut)
            {
                bSame = cbRefOut == cbPdf && !memcmp(pbRefOut, pbPdf, cbPdf);
                ok(bSame, "RAW passthrough bytes differ from the input\n");
            }
        }
    }

Cleanup:
    if (pbRefOut)
        HeapFree(GetProcessHeap(), 0, pbRefOut);
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (pbPdf)
        HeapFree(GetProcessHeap(), 0, pbPdf);
    (void)wszRef;
}

/* --------------------------------------------------------------------- GDI */

/* Print the two-page fixture through a printer DC with the given paper/orientation
 * (0 = driver default) and verify the output contract. */
static void
Pjc_TestGdiFixture(PCWSTR pwszPrinter, WORD wPaper, SHORT sOrient,
                   long lExpectWidthTenthMm, long lExpectHeightTenthMm,
                   PCWSTR pwszTag)
{
    HDC hdc = NULL;
    HANDLE hPrinter = NULL;
    PDEVMODEW pdm = NULL;
    DEVMODEW dmInit;
    LONG lDmSize;
    DOCINFOW di;
    int iJob = 0;
    WCHAR wszOut[MAX_PATH];
    WCHAR wszNonce1[32], wszNonce2[32];
    long long llOut;
    long lElapsed = -1;
    DWORD dwLastStatus = 0;
    PBYTE pbOut = NULL;
    DWORD cbOut = 0;
    int nPages = 0;
    long lWidthMilliPt = 0, lHeightMilliPt = 0;
    long lExpectWMilliPt = 0, lExpectHMilliPt = 0;
    int cxRes = 0, cyRes = 0;

    trace("--- %ls ---\n", pwszTag);
    Pjc_MakeTempFileName(wszOut, _countof(wszOut), pwszTag);
    DeleteFileW(wszOut);

    /* Fetch the full driver devmode so dmSize/dmDriverExtra are right, then
     * apply the paper/orientation selection */
    if (!OpenPrinterW((LPWSTR)pwszPrinter, &hPrinter, NULL))
    {
        ok(0, "OpenPrinterW failed with %lu\n", GetLastError());
        return;
    }

    lDmSize = DocumentPropertiesW(NULL, hPrinter, (LPWSTR)pwszPrinter, NULL, NULL, 0);
    ok(lDmSize > 0, "DocumentPropertiesW size query returned %ld\n", lDmSize);
    if (lDmSize <= 0)
        goto Cleanup;

    pdm = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, lDmSize);
    if (!pdm)
        goto Cleanup;
    if (DocumentPropertiesW(NULL, hPrinter, (LPWSTR)pwszPrinter, pdm, NULL, DM_OUT_BUFFER) != IDOK)
    {
        ok(0, "DocumentPropertiesW DM_OUT_BUFFER failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    if (wPaper)
    {
        pdm->dmPaperSize = wPaper;
        pdm->dmFields |= DM_PAPERSIZE;
    }
    if (sOrient)
    {
        pdm->dmOrientation = sOrient;
        pdm->dmFields |= DM_ORIENTATION;
    }

    ZeroMemory(&dmInit, sizeof(dmInit));
    hdc = CreateDCW(NULL, pwszPrinter, NULL, pdm);
    ok(hdc != NULL, "CreateDCW failed with %lu\n", GetLastError());
    if (!hdc)
        goto Cleanup;

    cxRes = GetDeviceCaps(hdc, HORZRES);
    cyRes = GetDeviceCaps(hdc, VERTRES);
    trace("DC geometry %dx%d device px, dpi %dx%d\n", cxRes, cyRes,
          GetDeviceCaps(hdc, LOGPIXELSX), GetDeviceCaps(hdc, LOGPIXELSY));

    /* The A4/Letter mismatch oracle: the device geometry must reflect the
     * selection. The pixel count is derived from the device's own resolution:
     * px = tenthmm * dpi / 254. Windows 11 reference note: Microsoft Print to
     * PDF renders at 600 dpi while the LiberNT driver renders at 300 dpi, so
     * only the dpi-relative form is comparable across drivers. */
    if (lExpectWidthTenthMm)
    {
        int cxDpi = GetDeviceCaps(hdc, LOGPIXELSX);
        int cyDpi = GetDeviceCaps(hdc, LOGPIXELSY);
        int cxExpect = (int)((lExpectWidthTenthMm * cxDpi + 127) / 254);
        int cyExpect = (int)((lExpectHeightTenthMm * cyDpi + 127) / 254);

        ok(cxRes >= cxExpect - 8 && cxRes <= cxExpect + 8,
           "HORZRES %d, expected %d +/-8 for paper %ldx%ld tenth-mm at %d dpi\n",
           cxRes, cxExpect, lExpectWidthTenthMm, lExpectHeightTenthMm, cxDpi);
        ok(cyRes >= cyExpect - 8 && cyRes <= cyExpect + 8,
           "VERTRES %d, expected %d +/-8 at %d dpi\n", cyRes, cyExpect, cyDpi);
    }

    StringCchPrintfW(wszNonce1, _countof(wszNonce1), L"PJC1-%lx", (unsigned long)(GetTickCount() & 0xFFFFFF));
    StringCchPrintfW(wszNonce2, _countof(wszNonce2), L"PJC2-%lx", (unsigned long)((GetTickCount() ^ 0xA5A5A5) & 0xFFFFFF));

    ZeroMemory(&di, sizeof(di));
    di.cbSize = sizeof(di);
    di.lpszDocName = L"OutputContractGdi";
    di.lpszOutput = wszOut;

    SetLastError(0xDEADBEEF);
    iJob = StartDocW(hdc, &di);
    ok(iJob > 0, "StartDocW failed with %lu\n", GetLastError());
    if (iJob <= 0)
        goto Cleanup;

    ok(StartPage(hdc) > 0, "StartPage 1 failed\n");
    ok(PrtFixture_RenderPage1(hdc, wszNonce1), "RenderPage1 failed\n");
    ok(EndPage(hdc) > 0, "EndPage 1 failed\n");
    ok(StartPage(hdc) > 0, "StartPage 2 failed\n");
    ok(PrtFixture_RenderPage2(hdc, wszNonce2), "RenderPage2 failed\n");
    ok(EndPage(hdc) > 0, "EndPage 2 failed\n");
    ok(EndDoc(hdc) > 0, "EndDoc failed with %lu\n", GetLastError());

    llOut = Pjc_WaitStableOutput(hPrinter, (DWORD)iJob, wszOut, &lElapsed, &dwLastStatus);
    ok(llOut > 100, "output size %lld, expected a real document\n", llOut);
    if (llOut <= 100)
        goto Cleanup;

    /* Independent structural verification of the emitted document */
    pbOut = PrtContract_ReadFile(wszOut, &cbOut);
    ok(pbOut != NULL, "cannot read output back\n");
    if (!pbOut)
        goto Cleanup;

    ok(!memcmp(pbOut, "%PDF-", 5), "output does not start with %%PDF-\n");

    if (PrtContract_PdfVerifyStructure(pbOut, cbOut, &nPages, &lWidthMilliPt, &lHeightMilliPt))
    {
        ok(nPages == 2, "page count %d, expected 2\n", nPages);

        /* MediaBox in milli-points: tenths-mm -> points = x 72/25.4/10 */
        if (lExpectWidthTenthMm && lWidthMilliPt)
        {
            lExpectWMilliPt = (long)((double)lExpectWidthTenthMm * 72.0 * 100.0 / 25.4 + 0.5);
            lExpectHMilliPt = (long)((double)lExpectHeightTenthMm * 72.0 * 100.0 / 25.4 + 0.5);
            ok(lWidthMilliPt >= lExpectWMilliPt - 3000 && lWidthMilliPt <= lExpectWMilliPt + 3000,
               "MediaBox width %ld milli-pt, expected %ld +/-3000\n", lWidthMilliPt, lExpectWMilliPt);
            ok(lHeightMilliPt >= lExpectHMilliPt - 3000 && lHeightMilliPt <= lExpectHMilliPt + 3000,
               "MediaBox height %ld milli-pt, expected %ld +/-3000\n", lHeightMilliPt, lExpectHMilliPt);
        }
    }
    else
    {
        ok(0, "output is not a structurally parseable PDF\n");
    }

Cleanup:
    if (pbOut)
        HeapFree(GetProcessHeap(), 0, pbOut);
    if (hdc)
        DeleteDC(hdc);
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (pdm)
        HeapFree(GetProcessHeap(), 0, pdm);
}

START_TEST(OutputContractGdi)
{
    WCHAR wszPrinter[MAX_PATH];
    DWORD cchPrinter;

    cchPrinter = _countof(wszPrinter);
    if (!Pjc_GetDefaultPrinter(wszPrinter, &cchPrinter))
    {
        skip("No default printer\n");
        return;
    }

    /* A4 portrait: the mismatch oracle — the queue default is Letter, so an
     * implementation that silently ignores the paper selection is caught here */
    Pjc_TestGdiFixture(wszPrinter, DMPAPER_A4, DMORIENT_PORTRAIT, 2100, 2970, L"a4p");

    /* Letter landscape: orientation swap must be real */
    Pjc_TestGdiFixture(wszPrinter, DMPAPER_LETTER, DMORIENT_LANDSCAPE, 2794, 2159, L"letl");
}

/* --------------------------------------------------------------- refusal */

static void
Pjc_TestRefusalOne(HANDLE hPrinter, PCWSTR pwszOutFile, PCWSTR pwszTag)
{
    DOC_INFO_1W di1;
    DWORD dwJobId;
    DWORD cbWritten = 0;
    long long llOut;
    long lElapsed = -1;
    DWORD dwLastStatus = 0;
    BOOL bAccepted;
    BOOL bWriteOk;
    BOOL bEndOk;

    trace("--- refusal %ls ---\n", pwszTag);

    di1.pDocName = L"OutputContractRefusal";
    di1.pOutputFile = (LPWSTR)pwszOutFile;
    di1.pDatatype = L"RAW";

    SetLastError(0xDEADBEEF);
    dwJobId = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di1);
    trace("StartDocPrinterW: job %lu, gle %lu\n", dwJobId, GetLastError());

    /* Windows 11 reference (Microsoft Print to PDF on its file port):
     * an unwritable output destination is refused synchronously — no job is
     * created and the caller sees ERROR_PATH_NOT_FOUND right at
     * StartDocPrinterW. Deferring the failure to print time leaves the user
     * believing in a print that can never appear. */
    ok(dwJobId == 0,
       "StartDocPrinterW to an invalid output destination must fail synchronously, got job %lu\n",
       dwJobId);
    if (dwJobId == 0)
    {
        DWORD dwGle = GetLastError();
        ok(dwGle == ERROR_PATH_NOT_FOUND,
           "refusal error %lu, expected ERROR_PATH_NOT_FOUND (%d)\n", dwGle, ERROR_PATH_NOT_FOUND);
        return;
    }

    SetLastError(0xDEADBEEF);
    bWriteOk = WritePrinter(hPrinter, "ABC", 3, &cbWritten);
    trace("WritePrinter: %d, gle %lu\n", bWriteOk, GetLastError());

    SetLastError(0xDEADBEEF);
    bEndOk = EndDocPrinter(hPrinter);
    trace("EndDocPrinter: %d, gle %lu\n", bEndOk, GetLastError());

    /* Watch the asynchronous end of the job */
    {
        char szChain[128];
        DWORD dwStartStatus = 0;
        long lEl2 = 0;

        PrtContract_WatchJob(hPrinter, dwJobId, 12000, &dwStartStatus, &lEl2, szChain, sizeof(szChain));
        trace("job watch: elapsed %ld, last status 0x%lx, chain %s\n", lEl2, dwStartStatus, szChain);
        lElapsed = lEl2;
        dwLastStatus = dwStartStatus;
    }

    if (pwszOutFile)
        llOut = PrtContract_FileSize(pwszOutFile);
    else
        llOut = -1;
    trace("output size: %lld\n", llOut);

    /* The contract oracle: no false completion. A job to an unwritable
     * destination must not silently end as a successful print. What exactly
     * surfaces (synchronous failure, error status, restart) is compared
     * per-check against the Windows 11 reference. */
    ok(dwLastStatus != 0 || llOut <= 0,
       "job to invalid destination vanished cleanly with output present — false completion\n");
}

START_TEST(OutputContractRefusal)
{
    WCHAR wszPrinter[MAX_PATH];
    DWORD cchPrinter;
    WCHAR wszTemp[MAX_PATH];
    WCHAR wszPath[MAX_PATH];
    HANDLE hPrinter = NULL;
    DWORD cchTemp;

    cchPrinter = _countof(wszPrinter);
    if (!Pjc_GetDefaultPrinter(wszPrinter, &cchPrinter))
    {
        skip("No default printer\n");
        return;
    }

    if (!OpenPrinterW(wszPrinter, &hPrinter, NULL))
    {
        skip("OpenPrinterW failed with %lu\n", GetLastError());
        return;
    }

    cchTemp = GetTempPathW(_countof(wszTemp), wszTemp);
    if (!cchTemp)
        lstrcpyW(wszTemp, L"C:\\");

    /* A directory as the output file */
    Pjc_TestRefusalOne(hPrinter, wszTemp, L"dir-as-file");

    /* A file in a directory that does not exist */
    StringCchPrintfW(wszPath, _countof(wszPath), L"%sprt-no-such-dir\\out.pdf", wszTemp);
    Pjc_TestRefusalOne(hPrinter, wszPath, L"missing-dir");

    /* A drive that does not exist */
    Pjc_TestRefusalOne(hPrinter, L"Q:\\no-such-drive\\out.pdf", L"missing-drive");

    ClosePrinter(hPrinter);
}

/* -------------------------------------------------------------- cancellation */

static void
Pjc_CheckSpoolFilesGone(DWORD dwJobId, const char* pszContext)
{
    /* The spooler keeps job data in <spooldir>\\%05lu.SPL/.SHD while the job
     * exists. Once the job is gone, both files must be gone as well: anything
     * else is an orphaned artifact. */
    WCHAR wszSpoolDir[MAX_PATH];
    WCHAR wszPath[MAX_PATH];
    BOOL bSplExists;
    BOOL bShdExists;

    if (!GetSystemWindowsDirectoryW(wszSpoolDir, _countof(wszSpoolDir)))
    {
        skip("GetSystemWindowsDirectoryW failed\n");
        return;
    }
    wcscat(wszSpoolDir, L"\\system32\\spool\\PRINTERS");

    wsprintfW(wszPath, L"%ls\\%05lu.SPL", wszSpoolDir, dwJobId);
    bSplExists = GetFileAttributesW(wszPath) != INVALID_FILE_ATTRIBUTES;
    wsprintfW(wszPath, L"%ls\\%05lu.SHD", wszSpoolDir, dwJobId);
    bShdExists = GetFileAttributesW(wszPath) != INVALID_FILE_ATTRIBUTES;

    ok(!bSplExists, "%s: spool file of job %lu still exists after the job vanished\n", pszContext, dwJobId);
    ok(!bShdExists, "%s: shadow file of job %lu still exists after the job vanished\n", pszContext, dwJobId);
}

START_TEST(OutputContractCancel)
{
    WCHAR wszPrinter[MAX_PATH];
    DWORD cchPrinter;
    HANDLE hPrinter = NULL;
    DOC_INFO_1W di1;
    DWORD dwJobId;
    WCHAR wszOut[MAX_PATH];
    PBYTE pbPdf = NULL;
    DWORD cbPdf;
    DWORD cbWritten = 0;
    long long llOut;
    DWORD dwLastStatus = 0;
    long lElapsed = -1;
    char szChain[128];
    BOOL bEndAfterAbort;
    DWORD dwGleAfterAbort = 0;

    cchPrinter = _countof(wszPrinter);
    if (!Pjc_GetDefaultPrinter(wszPrinter, &cchPrinter))
    {
        skip("No default printer\n");
        return;
    }

    cbPdf = RawPdf_Build(&pbPdf);
    if (!cbPdf)
    {
        skip("RawPdf_Build failed\n");
        return;
    }

    if (!OpenPrinterW(wszPrinter, &hPrinter, NULL))
    {
        skip("OpenPrinterW failed with %lu\n", GetLastError());
        goto Cleanup;
    }

    /* Abort during spooling: the contract says the partial document must not
     * appear as a completed print and the queue must stay usable */
    Pjc_MakeTempFileName(wszOut, _countof(wszOut), L"abort");
    DeleteFileW(wszOut);

    di1.pDocName = L"OutputContractCancel abort";
    di1.pOutputFile = wszOut;
    di1.pDatatype = L"RAW";

    dwJobId = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di1);
    ok(dwJobId != 0, "StartDocPrinterW failed with %lu\n", GetLastError());
    if (!dwJobId)
        goto Cleanup;

    WritePrinter(hPrinter, pbPdf, cbPdf / 2, &cbWritten);

    SetLastError(0xDEADBEEF);
    ok(AbortPrinter(hPrinter), "AbortPrinter failed with %lu\n", GetLastError());

    SetLastError(0xDEADBEEF);
    bEndAfterAbort = EndDocPrinter(hPrinter);
    dwGleAfterAbort = GetLastError();
    ok(!bEndAfterAbort, "EndDocPrinter after AbortPrinter succeeded\n");
    if (!bEndAfterAbort)
        ok(dwGleAfterAbort == ERROR_SPL_NO_STARTDOC,
           "EndDocPrinter after abort gle %lu, expected %d\n", dwGleAfterAbort, ERROR_SPL_NO_STARTDOC);

    Sleep(1500);
    llOut = PrtContract_FileSize(wszOut);
    ok(llOut < (long long)cbPdf,
       "aborted job output size %lld must not be the complete %lu-byte document\n", llOut, cbPdf);

    /* The queue must still print after the abort */
    {
        DOC_INFO_1W di2;
        DWORD dwJob2;
        WCHAR wszOut2[MAX_PATH];

        Pjc_MakeTempFileName(wszOut2, _countof(wszOut2), L"after-abort");
        DeleteFileW(wszOut2);

        di2.pDocName = L"OutputContractCancel control";
        di2.pOutputFile = wszOut2;
        di2.pDatatype = L"RAW";

        dwJob2 = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di2);
        ok(dwJob2 != 0, "control StartDocPrinterW failed with %lu\n", GetLastError());
        if (dwJob2)
        {
            cbWritten = 0;
            WritePrinter(hPrinter, pbPdf, cbPdf, &cbWritten);
            ok(EndDocPrinter(hPrinter), "control EndDocPrinter failed with %lu\n", GetLastError());

            szChain[0] = 0;
            PrtContract_WatchJob(hPrinter, dwJob2, PJC_WAIT_MS, &dwLastStatus, &lElapsed, szChain, sizeof(szChain));

            /* Queue usability is driver-independent only in the scheduling
             * sense: the job after an abort must process and leave the queue.
             * What output it produces is a property of the driver pipeline —
             * the Windows 11 reference driver consumes RAW input without
             * producing file bytes at all, so output size cannot be the
             * oracle here. */
            ok(lElapsed >= 0,
               "control job after abort never left the queue, last status 0x%lx — queue usability\n",
               dwLastStatus);
        }
    }

    /* Cancel of a job that is still spooling: fully deterministic, because no
     * printing thread exists yet. The cancelled job must never produce a
     * complete document. */
    {
        DOC_INFO_1W di3;
        DWORD dwJob3;
        WCHAR wszOut3[MAX_PATH];
        BOOL bCancelOk;
        DWORD dwGleCancel = 0;
        char szChain[128];

        Pjc_MakeTempFileName(wszOut3, _countof(wszOut3), L"cancelspool");
        DeleteFileW(wszOut3);

        di3.pDocName = L"OutputContractCancel cancel-spooling";
        di3.pOutputFile = wszOut3;
        di3.pDatatype = L"RAW";

        dwJob3 = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di3);
        ok(dwJob3 != 0, "cancel-spooling StartDocPrinterW failed with %lu\n", GetLastError());
        if (dwJob3)
        {
            cbWritten = 0;
            WritePrinter(hPrinter, pbPdf, cbPdf / 2, &cbWritten);

            SetLastError(0xDEADBEEF);
            bCancelOk = SetJobW(hPrinter, dwJob3, 0, NULL, JOB_CONTROL_CANCEL);
            dwGleCancel = GetLastError();
            ok(bCancelOk, "SetJobW JOB_CONTROL_CANCEL on a spooling job failed with %lu\n", dwGleCancel);

            EndDocPrinter(hPrinter);

            /* After everything settles, the job must be gone and the output
             * must not be the complete document. */
            szChain[0] = 0;
            PrtContract_WatchJob(hPrinter, dwJob3, PJC_WAIT_MS, &dwLastStatus, &lElapsed, szChain, sizeof(szChain));
            ok(lElapsed >= 0, "cancelled-while-spooling job never vanished, last status 0x%lx\n", dwLastStatus);

            Sleep(2000);
            if (lElapsed >= 0)
                Pjc_CheckSpoolFilesGone(dwJob3, "cancel-while-spooling");
            llOut = PrtContract_FileSize(wszOut3);
            ok(llOut < (long long)cbPdf,
               "cancelled-while-spooling output %lld must not be the complete %lu-byte document\n",
               llOut, cbPdf);
        }
    }

    /* Cancel of a job that is actively printing, using a payload large enough
     * for the pause-then-cancel sequence to land deterministically. */
    {
        DOC_INFO_1W di4;
        DWORD dwJob4;
        WCHAR wszOut4[MAX_PATH];
        PBYTE pbBig = NULL;
        const DWORD cbBig = 8 * 1024 * 1024;
        DWORD i;
        BOOL bCancelOk;
        BOOL bJobPaused = FALSE;
        DWORD cbLevel2;
        PJOB_INFO_2W pji2;
        char szChain[128];

        Pjc_MakeTempFileName(wszOut4, _countof(wszOut4), L"cancelprint");
        DeleteFileW(wszOut4);

        pbBig = HeapAlloc(GetProcessHeap(), 0, cbBig);
        if (pbBig)
        {
            for (i = 0; i < cbBig; i++)
                pbBig[i] = (BYTE)('A' + (i % 23));

            di4.pDocName = L"OutputContractCancel cancel-printing";
            di4.pOutputFile = wszOut4;
            di4.pDatatype = L"RAW";

            dwJob4 = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di4);
            ok(dwJob4 != 0, "cancel-printing StartDocPrinterW failed with %lu\n", GetLastError());
            if (dwJob4)
            {
                cbWritten = 0;
                WritePrinter(hPrinter, pbBig, cbBig, &cbWritten);
                ok(EndDocPrinter(hPrinter), "cancel-printing EndDocPrinter failed with %lu\n", GetLastError());

                /* Freeze the job first: cancellation of a paused printing job
                 * is the deterministic form of the mid-print cancel race. */
                if (SetJobW(hPrinter, dwJob4, 0, NULL, JOB_CONTROL_PAUSE))
                {
                    cbLevel2 = 0;
                    GetJobW(hPrinter, dwJob4, 2, NULL, 0, &cbLevel2);
                    pji2 = HeapAlloc(GetProcessHeap(), 0, cbLevel2);
                    if (pji2 && cbLevel2 && GetJobW(hPrinter, dwJob4, 2, (LPBYTE)pji2, cbLevel2, &cbLevel2))
                        bJobPaused = (pji2->Status & JOB_STATUS_PAUSED) != 0;
                    if (pji2)
                        HeapFree(GetProcessHeap(), 0, pji2);
                }

                if (!bJobPaused)
                {
                    /* The small window was lost; the job finished before the
                     * pause landed. Nothing deterministic can be asserted
                     * about the cancel anymore. */
                    skip("pause did not land on the printing job; mid-print cancel not testable this run\n");
                }
                else
                {
                    SetLastError(0xDEADBEEF);
                    bCancelOk = SetJobW(hPrinter, dwJob4, 0, NULL, JOB_CONTROL_CANCEL);
                    ok(bCancelOk, "SetJobW JOB_CONTROL_CANCEL on a paused printing job failed with %lu\n", GetLastError());

                    szChain[0] = 0;
                    PrtContract_WatchJob(hPrinter, dwJob4, PJC_WAIT_MS, &dwLastStatus, &lElapsed, szChain, sizeof(szChain));
                    ok(lElapsed >= 0, "cancelled printing job never vanished, last status 0x%lx\n", dwLastStatus);

                    Sleep(2000);
                    if (lElapsed >= 0)
                        Pjc_CheckSpoolFilesGone(dwJob4, "cancel-printing");
                    llOut = PrtContract_FileSize(wszOut4);
                    ok(llOut < (long long)cbBig,
                       "cancelled printing job output %lld must not be the complete %lu-byte document\n",
                       llOut, cbBig);
                }
            }

            HeapFree(GetProcessHeap(), 0, pbBig);
        }
    }

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (pbPdf)
        HeapFree(GetProcessHeap(), 0, pbPdf);
}

/* ---------------------------------------------------------------- DEVMODE */

START_TEST(OutputContractDevmode)
{
    WCHAR wszPrinter[MAX_PATH];
    DWORD cchPrinter;
    HANDLE hPrinter = NULL;
    LONG lDmSize;
    PDEVMODEW pdm = NULL;
    BOOL bFoundA4 = FALSE;
    BOOL bFoundLetter = FALSE;
    DWORD cPapers;
    LPWORD pwPapers = NULL;
    DWORD i;

    cchPrinter = _countof(wszPrinter);
    if (!Pjc_GetDefaultPrinter(wszPrinter, &cchPrinter))
    {
        skip("No default printer\n");
        return;
    }

    if (!OpenPrinterW(wszPrinter, &hPrinter, NULL))
    {
        skip("OpenPrinterW failed with %lu\n", GetLastError());
        return;
    }

    SetLastError(0xDEADBEEF);
    lDmSize = DocumentPropertiesW(NULL, hPrinter, wszPrinter, NULL, NULL, 0);
    ok(lDmSize > 0, "DocumentPropertiesW size query returned %ld, gle %lu\n", lDmSize, GetLastError());
    if (lDmSize <= 0)
        goto Cleanup;

    pdm = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, lDmSize);
    ok(pdm != NULL, "alloc failed\n");
    if (!pdm)
        goto Cleanup;

    SetLastError(0xDEADBEEF);
    ok(DocumentPropertiesW(NULL, hPrinter, wszPrinter, pdm, NULL, DM_OUT_BUFFER) == IDOK,
       "DocumentPropertiesW DM_OUT_BUFFER failed with %lu\n", GetLastError());

    trace("devmode: size %u extra %u fields 0x%lx orient %d paper %d len %d width %d scale %d copies %d quality %d yres %d form '%ls'\n",
          (unsigned)pdm->dmSize, (unsigned)pdm->dmDriverExtra, (unsigned long)pdm->dmFields,
          (int)pdm->dmOrientation, (int)pdm->dmPaperSize, (int)pdm->dmPaperLength, (int)pdm->dmPaperWidth,
          (int)pdm->dmScale, (int)pdm->dmCopies, (int)pdm->dmPrintQuality, (int)pdm->dmYResolution,
          pdm->dmFormName);

    /* Sanity of the fields the driver claims to support */
    if (pdm->dmFields & DM_PAPERSIZE)
        ok(pdm->dmPaperSize != 0, "DM_PAPERSIZE set but dmPaperSize is 0\n");
    if (pdm->dmFields & DM_ORIENTATION)
        ok(pdm->dmOrientation == DMORIENT_PORTRAIT || pdm->dmOrientation == DMORIENT_LANDSCAPE,
           "dmOrientation %d invalid\n", (int)pdm->dmOrientation);

    /* The paper table must carry real paper with correct dimensions */
    cPapers = DeviceCapabilitiesW(wszPrinter, NULL, DC_PAPERS, NULL, NULL);
    ok((long)cPapers > 0, "DC_PAPERS returned %lu\n", cPapers);
    if ((long)cPapers > 0 && cPapers < 512)
    {
        pwPapers = HeapAlloc(GetProcessHeap(), 0, cPapers * sizeof(WORD));
        if (pwPapers && DeviceCapabilitiesW(wszPrinter, NULL, DC_PAPERS, (LPWSTR)pwPapers, NULL) == cPapers)
        {
            for (i = 0; i < cPapers; i++)
            {
                if (pwPapers[i] == DMPAPER_A4)
                    bFoundA4 = TRUE;
                if (pwPapers[i] == DMPAPER_LETTER)
                    bFoundLetter = TRUE;
            }
        }
    }

    /* The fixture uses A4 and Letter for the mismatch test; the queue must
     * know both for the oracle to apply on either OS */
    ok(bFoundA4, "A4 not in DC_PAPERS\n");
    ok(bFoundLetter, "Letter not in DC_PAPERS\n");

Cleanup:
    if (pwPapers)
        HeapFree(GetProcessHeap(), 0, pwPapers);
    if (pdm)
        HeapFree(GetProcessHeap(), 0, pdm);
    if (hPrinter)
        ClosePrinter(hPrinter);
}
