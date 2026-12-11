/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Printing output-contract probe: enumeration, GDI fixture printing,
 *              RAW passthrough, cancellation, refusal and DEVMODE probes.
 *              Runs unmodified on Windows 11 and LiberNT; output is machine-readable.
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winnls.h>
#include <winuser.h>
#include <winspool.h>
#include <winsvc.h>
#include <strsafe.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "prtfixture.h"
#include "rawpdf.h"

/* NUMCOPIES (GetDeviceCaps index 18 per the Windows SDK) is missing from
 * LiberNT's wingdi.h; recorded as a defect in the P0 evidence. */
#ifndef NUMCOPIES
#define NUMCOPIES 18
#endif

#define PRTP_WAIT_MS     45000
#define PRTP_POLL_MS     100

static void
prtp_line(const char* pszKey, const char* pszFmt, ...)
{
    va_list args;
    char szValue[768];

    va_start(args, pszFmt);
    vsnprintf(szValue, sizeof(szValue), pszFmt, args);
    va_end(args);
    szValue[sizeof(szValue) - 1] = 0;
    printf("%s=%s\n", pszKey, szValue);
    fflush(stdout);
}

static void
prtp_wline(const char* pszKey, const WCHAR* pwsz)
{
    char szUtf[1024];
    int cch = WideCharToMultiByte(CP_UTF8, 0, pwsz ? pwsz : L"(null)", -1, szUtf, sizeof(szUtf), NULL, NULL);

    if (cch <= 0)
        strcpy(szUtf, "?");
    printf("%s=%s\n", pszKey, szUtf);
    fflush(stdout);
}

static void
prtp_mark(const char* pszName)
{
    printf("MARK %s\n", pszName);
    fflush(stdout);
}

/* ------------------------------------------------------------------ helpers */

static BOOL
prtp_GetDefaultPrinterName(PWSTR pwszName, DWORD* pcch)
{
    *pcch = MAX_PATH;
    return GetDefaultPrinterW(pwszName, pcch);
}

/* Poll the queue until the job vanishes (spooler deletes completed jobs in the
 * default configuration) or the timeout expires. Records every status change
 * as a dot-separated hex chain in pszChain. Returns the last status seen and
 * whether the job vanished. */
static BOOL
prtp_WatchJob(HANDLE hPrinter, DWORD dwJobId, DWORD dwTimeoutMs, char* pszChain, size_t cbChain, DWORD* pdwLastStatus, long* plElapsedMs)
{
    DWORD dwStart = GetTickCount();
    DWORD dwLastReported = 0xFFFFFFFF;
    BOOL bSeen = FALSE;
    char* pszEnd = pszChain;
    size_t cbLeft = cbChain;

    pszChain[0] = 0;
    *pdwLastStatus = 0;

    for (;;)
    {
        BYTE abJob[2048];
        DWORD cbNeeded = 0;
        DWORD dwStatus = 0;
        BOOL bThere = FALSE;

        if (GetJobW(hPrinter, dwJobId, 1, abJob, sizeof(abJob), &cbNeeded))
        {
            PJOB_INFO_1W pji = (PJOB_INFO_1W)abJob;
            bThere = TRUE;
            bSeen = TRUE;
            dwStatus = pji->Status;
        }

        if (bThere && dwStatus != dwLastReported)
        {
            int n = snprintf(pszEnd, cbLeft, "%s%lx", dwLastReported == 0xFFFFFFFF ? "" : ".", (unsigned long)dwStatus);
            if (n > 0 && (size_t)n < cbLeft)
            {
                pszEnd += n;
                cbLeft -= n;
            }
            dwLastReported = dwStatus;
        }

        *pdwLastStatus = dwLastReported == 0xFFFFFFFF ? 0 : dwLastReported;

        if (!bThere)
        {
            *plElapsedMs = (long)(GetTickCount() - dwStart);
            return TRUE;    /* vanished: spooler considers it finished */
        }

        if ((long)(GetTickCount() - dwStart) > (long)dwTimeoutMs)
        {
            *plElapsedMs = (long)(GetTickCount() - dwStart);
            return FALSE;
        }

        Sleep(PRTP_POLL_MS);
    }
}

static long long
prtp_FileSize(PCWSTR pwszPath)
{
    WIN32_FILE_ATTRIBUTE_DATA data;

    if (!GetFileAttributesExW(pwszPath, GetFileExInfoStandard, &data))
        return -1;
    return ((long long)data.nFileSizeHigh << 32) | data.nFileSizeLow;
}

/* Read up to cbBuf bytes at the start and end of the file for the metadata record */
static void
prtp_FileDigestLite(PCWSTR pwszPath, const char* pszKeyPrefix)
{
    HANDLE hFile;
    BYTE abHead[16];
    DWORD cbRead = 0;
    LARGE_INTEGER liSize;
    char szKey[128];

    hFile = CreateFileW(pwszPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
    {
        snprintf(szKey, sizeof(szKey), "%s.head", pszKeyPrefix);
        prtp_line(szKey, "unopenable gle=%lu", GetLastError());
        return;
    }

    liSize.QuadPart = 0;
    GetFileSizeEx(hFile, &liSize);

    memset(abHead, 0, sizeof(abHead));
    ReadFile(hFile, abHead, sizeof(abHead), &cbRead, NULL);

    snprintf(szKey, sizeof(szKey), "%s.head", pszKeyPrefix);
    prtp_line(szKey, "%02x%02x%02x%02x%02x%02x%02x%02x", abHead[0], abHead[1], abHead[2], abHead[3], abHead[4], abHead[5], abHead[6], abHead[7]);

    if (liSize.QuadPart >= 8)
    {
        BYTE abTail[8];
        LARGE_INTEGER liPos;
        DWORD cbTail = 0;

        memset(abTail, 0, sizeof(abTail));
        liPos.QuadPart = liSize.QuadPart - 8;
        SetFilePointerEx(hFile, liPos, NULL, FILE_BEGIN);
        if (ReadFile(hFile, abTail, sizeof(abTail), &cbTail, NULL) && cbTail == 8)
        {
            snprintf(szKey, sizeof(szKey), "%s.tail", pszKeyPrefix);
            prtp_line(szKey, "%02x%02x%02x%02x%02x%02x%02x%02x", abTail[0], abTail[1], abTail[2], abTail[3], abTail[4], abTail[5], abTail[6], abTail[7]);
        }
    }

    CloseHandle(hFile);
}

/* -------------------------------------------------------------- enumeration */

static void
prtp_EnumPrinterDetailed(PCWSTR pwszPrinter)
{
    HANDLE hPrinter = NULL;
    DWORD cbNeeded = 0;
    DWORD i;
    char szKey[96];

    prtp_mark("printer-detail-begin");
    prtp_wline("detail.printer", pwszPrinter);

    SetLastError(0);
    if (!OpenPrinterW((LPWSTR)pwszPrinter, &hPrinter, NULL))
    {
        prtp_line("detail.openprinter", "fail gle=%lu", GetLastError());
        return;
    }
    prtp_line("detail.openprinter", "ok");

    /* Level 2: the full configuration line */
    GetPrinterW(hPrinter, 2, NULL, 0, &cbNeeded);
    if (cbNeeded)
    {
        PBYTE pb = HeapAlloc(GetProcessHeap(), 0, cbNeeded);

        if (pb && GetPrinterW(hPrinter, 2, pb, cbNeeded, &cbNeeded))
        {
            PPRINTER_INFO_2W pi2 = (PPRINTER_INFO_2W)pb;

            prtp_wline("detail.pi2.server", pi2->pServerName ? pi2->pServerName : L"(null)");
            prtp_wline("detail.pi2.printername", pi2->pPrinterName);
            prtp_wline("detail.pi2.sharename", pi2->pShareName ? pi2->pShareName : L"(null)");
            prtp_wline("detail.pi2.portname", pi2->pPortName);
            prtp_wline("detail.pi2.drivername", pi2->pDriverName);
            prtp_wline("detail.pi2.location", pi2->pLocation ? pi2->pLocation : L"(null)");
            prtp_wline("detail.pi2.printprocessor", pi2->pPrintProcessor ? pi2->pPrintProcessor : L"(null)");
            prtp_wline("detail.pi2.datatype", pi2->pDatatype ? pi2->pDatatype : L"(null)");
            prtp_line("detail.pi2.attributes", "0x%lx", (unsigned long)pi2->Attributes);
            prtp_line("detail.pi2.priority", "%lu", (unsigned long)pi2->Priority);
            prtp_line("detail.pi2.defaultpriority", "%lu", (unsigned long)pi2->DefaultPriority);
            prtp_line("detail.pi2.status", "0x%lx", (unsigned long)pi2->Status);
            prtp_line("detail.pi2.cjobs", "%lu", (unsigned long)pi2->cJobs);
            prtp_line("detail.pi2.averageppm", "%lu", (unsigned long)pi2->AveragePPM);
            if (pi2->pDevMode)
            {
                prtp_line("detail.pi2.devmode.dmfields", "0x%lx", (unsigned long)pi2->pDevMode->dmFields);
                prtp_line("detail.pi2.devmode.dmorient", "%d", (int)pi2->pDevMode->dmOrientation);
                prtp_line("detail.pi2.devmode.dmpapersize", "%d", (int)pi2->pDevMode->dmPaperSize);
                prtp_line("detail.pi2.devmode.dmpaperlen", "%d", (int)pi2->pDevMode->dmPaperLength);
                prtp_line("detail.pi2.devmode.dmpaperwidth", "%d", (int)pi2->pDevMode->dmPaperWidth);
                prtp_line("detail.pi2.devmode.dmcopies", "%d", (int)pi2->pDevMode->dmCopies);
                prtp_line("detail.pi2.devmode.dmprintquality", "%d", (int)pi2->pDevMode->dmPrintQuality);
                prtp_line("detail.pi2.devmode.dmyres", "%d", (int)pi2->pDevMode->dmYResolution);
                prtp_line("detail.pi2.devmode.dmscale", "%d", (int)pi2->pDevMode->dmScale);
                prtp_line("detail.pi2.devmode.dmsize", "%u", (unsigned)pi2->pDevMode->dmSize);
                prtp_line("detail.pi2.devmode.dmdriverextra", "%u", (unsigned)pi2->pDevMode->dmDriverExtra);
                prtp_wline("detail.pi2.devmode.dmformname", pi2->pDevMode->dmFormName);
            }
            else
                prtp_line("detail.pi2.devmode", "null");
        }
        else
            prtp_line("detail.pi2", "fail gle=%lu", GetLastError());

        if (pb)
            HeapFree(GetProcessHeap(), 0, pb);
    }

    /* Driver info level 2: which binary is registered */
    cbNeeded = 0;
    GetPrinterDriverW(hPrinter, NULL, 2, NULL, 0, &cbNeeded);
    if (cbNeeded)
    {
        PBYTE pb = HeapAlloc(GetProcessHeap(), 0, cbNeeded);

        if (pb && GetPrinterDriverW(hPrinter, NULL, 2, pb, cbNeeded, &cbNeeded))
        {
            PDRIVER_INFO_2W pdi = (PDRIVER_INFO_2W)pb;

            prtp_wline("detail.drv2.name", pdi->pName);
            prtp_wline("detail.drv2.environment", pdi->pEnvironment ? pdi->pEnvironment : L"(null)");
            prtp_wline("detail.drv2.driverpath", pdi->pDriverPath ? pdi->pDriverPath : L"(null)");
            prtp_wline("detail.drv2.datafile", pdi->pDataFile ? pdi->pDataFile : L"(null)");
            prtp_wline("detail.drv2.configfile", pdi->pConfigFile ? pdi->pConfigFile : L"(null)");
            prtp_line("detail.drv2.version", "%lu", (unsigned long)pdi->cVersion);
        }
        else
            prtp_line("detail.drv2", "fail gle=%lu cbneeded=%lu", GetLastError(), cbNeeded);

        if (pb)
            HeapFree(GetProcessHeap(), 0, pb);
    }
    else
        prtp_line("detail.drv2", "sizequery gle=%lu", GetLastError());

    ClosePrinter(hPrinter);
    prtp_mark("printer-detail-end");
    (void)i;
    (void)szKey;
}

static int
cmd_enum(void)
{
    DWORD cbNeeded = 0, cReturned = 0;
    static const DWORD adwLevels[] = { 1, 2, 4, 5 };
    unsigned int iLevel;
    WCHAR wszDefault[MAX_PATH];
    DWORD cchDefault;

    prtp_mark("enum-begin");

    /* Spooler service state: the first boundary of the printing pipeline */
    {
        SC_HANDLE hScm;
        SC_HANDLE hSvc;

        SetLastError(0);
        hScm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | GENERIC_READ);
        prtp_line("enum.openscmanager", "%s gle=%lu", hScm ? "ok" : "fail", GetLastError());
        if (hScm)
        {
            SetLastError(0);
            hSvc = OpenServiceW(hScm, L"Spooler", SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);
            prtp_line("enum.openservice-spooler", "%s gle=%lu", hSvc ? "ok" : "fail", GetLastError());
            if (hSvc)
            {
                SERVICE_STATUS_PROCESS ssp;
                DWORD cbNeeded = 0;

                if (QueryServiceStatusEx(hSvc, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &cbNeeded))
                {
                    prtp_line("enum.spooler.state", "%lu", (unsigned long)ssp.dwCurrentState);
                    prtp_line("enum.spooler.controlsaccepted", "0x%lx", (unsigned long)ssp.dwControlsAccepted);
                    prtp_line("enum.spooler.win32exitcode", "%lu", (unsigned long)ssp.dwWin32ExitCode);
                }
                else
                    prtp_line("enum.spooler.querystatus", "fail gle=%lu", GetLastError());

                {
                    LPQUERY_SERVICE_CONFIGW pcfg;
                    DWORD cbCfg = 0;

                    QueryServiceConfigW(hSvc, NULL, 0, &cbCfg);
                    if (cbCfg)
                    {
                        pcfg = HeapAlloc(GetProcessHeap(), 0, cbCfg);
                        if (pcfg && QueryServiceConfigW(hSvc, pcfg, cbCfg, &cbCfg))
                        {
                            prtp_line("enum.spooler.starttype", "%lu", (unsigned long)pcfg->dwStartType);
                            prtp_wline("enum.spooler.binarypath", pcfg->lpBinaryPathName ? pcfg->lpBinaryPathName : L"(null)");
                            prtp_wline("enum.spooler.dependencies", pcfg->lpDependencies && pcfg->lpDependencies[0] ? pcfg->lpDependencies : L"(none)");
                        }
                        if (pcfg)
                            HeapFree(GetProcessHeap(), 0, pcfg);
                    }
                }
                CloseServiceHandle(hSvc);
            }
            CloseServiceHandle(hScm);
        }
    }

    /* Default printer */
    cchDefault = _countof(wszDefault);
    SetLastError(0);
    if (GetDefaultPrinterW(wszDefault, &cchDefault))
        prtp_wline("enum.defaultprinter", wszDefault);
    else
        prtp_line("enum.defaultprinter", "fail gle=%lu", GetLastError());

    /* Queue enumeration at several levels, local + name-null */
    for (iLevel = 0; iLevel < _countof(adwLevels); iLevel++)
    {
        DWORD dwLevel = adwLevels[iLevel];
        PBYTE pb;
        char szKey[64];

        cbNeeded = 0;
        cReturned = 0;
        SetLastError(0);
        EnumPrintersW(PRINTER_ENUM_LOCAL, NULL, dwLevel, NULL, 0, &cbNeeded, &cReturned);
        snprintf(szKey, sizeof(szKey), "enum.level%lu.sizequery", (unsigned long)dwLevel);
        prtp_line(szKey, "gle=%lu needed=%lu", GetLastError(), cbNeeded);

        if (!cbNeeded)
            continue;

        pb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbNeeded);
        if (!pb)
            continue;

        if (EnumPrintersW(PRINTER_ENUM_LOCAL, NULL, dwLevel, pb, cbNeeded, &cbNeeded, &cReturned))
        {
            DWORD i;

            snprintf(szKey, sizeof(szKey), "enum.level%lu.count", (unsigned long)dwLevel);
            prtp_line(szKey, "%lu", cReturned);

            for (i = 0; i < cReturned; i++)
            {
                PCWSTR pwszName = NULL;

                if (dwLevel == 1)
                {
                    PPRINTER_INFO_1W pi = (PPRINTER_INFO_1W)pb + i;
                    snprintf(szKey, sizeof(szKey), "enum.level1.%lu", (unsigned long)i);
                    prtp_wline(szKey, pi->pName);
                }
                else if (dwLevel == 2)
                {
                    PPRINTER_INFO_2W pi = (PPRINTER_INFO_2W)pb + i;
                    snprintf(szKey, sizeof(szKey), "enum.level2.%lu", (unsigned long)i);
                    prtp_wline(szKey, pi->pPrinterName);
                }
                else if (dwLevel == 4)
                {
                    PPRINTER_INFO_4W pi = (PPRINTER_INFO_4W)pb + i;
                    pwszName = pi->pPrinterName;
                    snprintf(szKey, sizeof(szKey), "enum.level4.%lu", (unsigned long)i);
                    prtp_wline(szKey, pwszName);
                }
                else if (dwLevel == 5)
                {
                    PPRINTER_INFO_5W pi = (PPRINTER_INFO_5W)pb + i;
                    snprintf(szKey, sizeof(szKey), "enum.level5.%lu", (unsigned long)i);
                    prtp_wline(szKey, pi->pPrinterName);
                }
            }
        }
        else
        {
            snprintf(szKey, sizeof(szKey), "enum.level%lu.run", (unsigned long)dwLevel);
            prtp_line(szKey, "fail gle=%lu", GetLastError());
        }

        HeapFree(GetProcessHeap(), 0, pb);
    }

    /* Same enumeration with PRINTER_ENUM_LOCAL|PRINTER_ENUM_CONNECTIONS combined */
    cbNeeded = 0;
    cReturned = 0;
    EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 2, NULL, 0, &cbNeeded, &cReturned);
    prtp_line("enum.combined.sizequery", "gle=%lu needed=%lu", GetLastError(), cbNeeded);
    if (cbNeeded)
    {
        PBYTE pb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbNeeded);

        if (pb)
        {
            if (EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 2, pb, cbNeeded, &cbNeeded, &cReturned))
                prtp_line("enum.combined.count", "%lu", cReturned);
            else
                prtp_line("enum.combined.run", "fail gle=%lu", GetLastError());
            HeapFree(GetProcessHeap(), 0, pb);
        }
    }

    /* Ports, processors, datatypes */
    cbNeeded = 0;
    cReturned = 0;
    EnumPortsW(NULL, 1, NULL, 0, &cbNeeded, &cReturned);
    prtp_line("enum.ports.sizequery", "gle=%lu needed=%lu", GetLastError(), cbNeeded);
    if (cbNeeded)
    {
        PBYTE pb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbNeeded);

        if (pb && EnumPortsW(NULL, 1, pb, cbNeeded, &cbNeeded, &cReturned))
        {
            DWORD i;

            prtp_line("enum.ports.count", "%lu", cReturned);
            for (i = 0; i < cReturned && i < 24; i++)
            {
                PPORT_INFO_1W pi = (PPORT_INFO_1W)pb + i;
                char szKey[64];

                snprintf(szKey, sizeof(szKey), "enum.ports.%lu", (unsigned long)i);
                prtp_wline(szKey, pi->pName);
            }
        }
        else
            prtp_line("enum.ports.run", "fail gle=%lu", GetLastError());

        if (pb)
            HeapFree(GetProcessHeap(), 0, pb);
    }

    cbNeeded = 0;
    cReturned = 0;
    EnumPrintProcessorsW(NULL, NULL, 1, NULL, 0, &cbNeeded, &cReturned);
    prtp_line("enum.processors.sizequery", "gle=%lu needed=%lu", GetLastError(), cbNeeded);
    if (cbNeeded)
    {
        PBYTE pb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbNeeded);

        if (pb && EnumPrintProcessorsW(NULL, NULL, 1, pb, cbNeeded, &cbNeeded, &cReturned))
        {
            DWORD i;

            prtp_line("enum.processors.count", "%lu", cReturned);
            for (i = 0; i < cReturned; i++)
            {
                PPRINTPROCESSOR_INFO_1W pi = (PPRINTPROCESSOR_INFO_1W)pb + i;
                char szKey[64];

                snprintf(szKey, sizeof(szKey), "enum.processors.%lu", (unsigned long)i);
                prtp_wline(szKey, pi->pName);
            }
        }
        else
            prtp_line("enum.processors.run", "fail gle=%lu", GetLastError());

        if (pb)
            HeapFree(GetProcessHeap(), 0, pb);
    }

    cbNeeded = 0;
    cReturned = 0;
    EnumPrintProcessorDatatypesW(NULL, L"WinPrint", 1, NULL, 0, &cbNeeded, &cReturned);
    prtp_line("enum.datatypes.sizequery", "gle=%lu needed=%lu", GetLastError(), cbNeeded);
    if (cbNeeded)
    {
        PBYTE pb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbNeeded);

        if (pb && EnumPrintProcessorDatatypesW(NULL, L"WinPrint", 1, pb, cbNeeded, &cbNeeded, &cReturned))
        {
            DWORD i;

            prtp_line("enum.datatypes.count", "%lu", cReturned);
            for (i = 0; i < cReturned; i++)
            {
                PDATATYPES_INFO_1W pi = (PDATATYPES_INFO_1W)pb + i;
                char szKey[64];

                snprintf(szKey, sizeof(szKey), "enum.datatypes.%lu", (unsigned long)i);
                prtp_wline(szKey, pi->pName);
            }
        }
        else
            prtp_line("enum.datatypes.run", "fail gle=%lu", GetLastError());

        if (pb)
            HeapFree(GetProcessHeap(), 0, pb);
    }

    /* Detailed dump of the default queue */
    cchDefault = _countof(wszDefault);
    if (GetDefaultPrinterW(wszDefault, &cchDefault))
        prtp_EnumPrinterDetailed(wszDefault);
    prtp_EnumPrinterDetailed(L"LiberNT Print to File");

    prtp_mark("enum-end");
    return 0;
}

/* ------------------------------------------------------------- GDI printing */

/* Print the two-page fixture through a GDI device context.
 * Records every step's return code and watches the job to completion. */
static int
cmd_gdi(PCWSTR pwszPrinter, PCWSTR pwszOutFile, WORD wPaper, SHORT sOrient, PCWSTR pwszTag)
{
    DEVMODEW dm;
    PDEVMODEW pdm = NULL;
    HDC hdc = NULL;
    HANDLE hPrinter = NULL;
    DOCINFOW di;
    int iJob = 0;
    int rc = 1;
    char szChain[256];
    DWORD dwLastStatus = 0;
    long lElapsed = -1;
    BOOL bVanished = FALSE;
    long long llSize;
    char szKey[128];
    WCHAR wszNonce1[64], wszNonce2[64];
    DWORD dwNonce = (GetTickCount() ^ (GetCurrentProcessId() << 16)) & 0xFFFFFF;
    int iDevCaps[8];
    PRTF_PAGE_INFO pi;

    snprintf(szKey, sizeof(szKey), "%s.tag", "gdi");
    prtp_mark("gdi-begin");
    prtp_wline("gdi.printer", pwszPrinter);
    prtp_wline("gdi.outfile", pwszOutFile);
    prtp_line("gdi.paper", "%u", (unsigned)wPaper);
    prtp_line("gdi.orient", "%d", (int)sOrient);

    if (wPaper || sOrient)
    {
        PrtFixture_SetupDevmode(&dm, wPaper, sOrient);
        pdm = &dm;
    }

    /* Device capability record before printing */
    SetLastError(0);
    hdc = CreateDCW(NULL, pwszPrinter, NULL, pdm);
    prtp_line("gdi.createdc", "%s gle=%lu", hdc ? "ok" : "fail", GetLastError());
    if (!hdc)
        goto Cleanup;

    iDevCaps[0] = GetDeviceCaps(hdc, HORZRES);
    iDevCaps[1] = GetDeviceCaps(hdc, VERTRES);
    iDevCaps[2] = GetDeviceCaps(hdc, HORZSIZE);
    iDevCaps[3] = GetDeviceCaps(hdc, VERTSIZE);
    iDevCaps[4] = GetDeviceCaps(hdc, LOGPIXELSX);
    iDevCaps[5] = GetDeviceCaps(hdc, LOGPIXELSY);
    iDevCaps[6] = GetDeviceCaps(hdc, PHYSICALWIDTH);
    iDevCaps[7] = GetDeviceCaps(hdc, PHYSICALHEIGHT);
    prtp_line("gdi.caps.horzres", "%d", iDevCaps[0]);
    prtp_line("gdi.caps.vertres", "%d", iDevCaps[1]);
    prtp_line("gdi.caps.horzsize-mm", "%d", iDevCaps[2]);
    prtp_line("gdi.caps.vertsize-mm", "%d", iDevCaps[3]);
    prtp_line("gdi.caps.logpixelsx", "%d", iDevCaps[4]);
    prtp_line("gdi.caps.logpixelsy", "%d", iDevCaps[5]);
    prtp_line("gdi.caps.physicalwidth", "%d", iDevCaps[6]);
    prtp_line("gdi.caps.physicalheight", "%d", iDevCaps[7]);
    prtp_line("gdi.caps.physicaloffsetx", "%d", GetDeviceCaps(hdc, PHYSICALOFFSETX));
    prtp_line("gdi.caps.physicaloffsety", "%d", GetDeviceCaps(hdc, PHYSICALOFFSETY));
    prtp_line("gdi.caps.scalingfactorx", "%d", GetDeviceCaps(hdc, SCALINGFACTORX));
    prtp_line("gdi.caps.scalingfactory", "%d", GetDeviceCaps(hdc, SCALINGFACTORY));
    prtp_line("gdi.caps.technology", "0x%x", GetDeviceCaps(hdc, TECHNOLOGY));
    prtp_line("gdi.caps.numcopies", "%d", GetDeviceCaps(hdc, NUMCOPIES));

    PrtFixture_QueryPageInfo(hdc, &pi);

    StringCchPrintfW(wszNonce1, _countof(wszNonce1), L"PRTP1-%06lx", (unsigned long)dwNonce);
    StringCchPrintfW(wszNonce2, _countof(wszNonce2), L"PRTP2-%06lx", (unsigned long)(dwNonce ^ 0x5A5A5A));
    prtp_wline("gdi.nonce1", wszNonce1);
    prtp_wline("gdi.nonce2", wszNonce2);

    ZeroMemory(&di, sizeof(di));
    di.cbSize = sizeof(di);
    di.lpszDocName = L"prtprobe two-page fixture";
    di.lpszOutput = pwszOutFile;

    SetLastError(0);
    iJob = StartDocW(hdc, &di);
    prtp_line("gdi.startdoc", "%d gle=%lu", iJob, GetLastError());
    if (iJob <= 0)
        goto Cleanup;
    prtp_line("gdi.jobid", "%d", iJob);

    SetLastError(0);
    prtp_line("gdi.startpage1", "%d gle=%lu", StartPage(hdc), GetLastError());
    prtp_line("gdi.renderpage1", "%d", PrtFixture_RenderPage1(hdc, wszNonce1));
    prtp_line("gdi.endpage1", "%d gle=%lu", EndPage(hdc), GetLastError());

    prtp_line("gdi.startpage2", "%d gle=%lu", StartPage(hdc), GetLastError());
    prtp_line("gdi.renderpage2", "%d", PrtFixture_RenderPage2(hdc, wszNonce2));
    prtp_line("gdi.endpage2", "%d gle=%lu", EndPage(hdc), GetLastError());

    prtp_line("gdi.enddoc", "%d gle=%lu", EndDoc(hdc), GetLastError());

    /* Watch the job through the spooler */
    if (OpenPrinterW((LPWSTR)pwszPrinter, &hPrinter, NULL))
    {
        szChain[0] = 0;
        bVanished = prtp_WatchJob(hPrinter, (DWORD)iJob, PRTP_WAIT_MS, szChain, sizeof(szChain), &dwLastStatus, &lElapsed);
        prtp_line("gdi.jobwatch", "vanished=%d elapsedms=%ld laststatus=0x%lx", (int)bVanished, lElapsed, (unsigned long)dwLastStatus);
        prtp_line("gdi.jobstatuschain", "%s", szChain);
        ClosePrinter(hPrinter);
        hPrinter = NULL;
    }
    else
        prtp_line("gdi.jobwatch", "openprinter-fail gle=%lu", GetLastError());

    /* Artifact record */
    llSize = prtp_FileSize(pwszOutFile);
    prtp_line("gdi.outfile.size", "%lld", llSize);
    if (llSize > 0)
        prtp_FileDigestLite(pwszOutFile, "gdi.outfile");

    rc = 0;

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (hdc)
    {
        if (!DeleteDC(hdc))
            prtp_line("gdi.deletedc", "fail gle=%lu", GetLastError());
    }
    prtp_mark("gdi-end");
    (void)szKey;
    return rc;
}

/* ---------------------------------------------------------- RAW passthrough */

static int
cmd_raw(PCWSTR pwszPrinter, PCWSTR pwszOutFile, PCWSTR pwszRefFile)
{
    static const DWORD adwChunks[] = { 7, 4096, 65536, 1, 13 };
    HANDLE hPrinter = NULL;
    DOC_INFO_1W di1;
    DWORD dwJobId = 0;
    int rc = 1;
    PBYTE pbPdf = NULL;
    DWORD cbPdf = 0;
    DWORD cbOff;
    DWORD cbWrittenTotal = 0;
    unsigned int uChunk;
    BOOL bWriteFail = FALSE;
    char szChain[256];
    DWORD dwLastStatus = 0;
    long lElapsed = -1;
    HANDLE hRef;
    DWORD cbWrote = 0;
    long long llSize;

    prtp_mark("raw-begin");
    prtp_wline("raw.printer", pwszPrinter);
    prtp_wline("raw.outfile", pwszOutFile);

    cbPdf = RawPdf_Build(&pbPdf);
    prtp_line("raw.refpdf.size", "%lu", cbPdf);
    if (!cbPdf)
        goto Cleanup;

    /* Save the reference bytes for the host-side byte comparison */
    hRef = CreateFileW(pwszRefFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (hRef != INVALID_HANDLE_VALUE)
    {
        WriteFile(hRef, pbPdf, cbPdf, &cbWrote, NULL);
        CloseHandle(hRef);
        prtp_line("raw.refpdf.saved", "%lu", cbWrote);
    }

    SetLastError(0);
    if (!OpenPrinterW((LPWSTR)pwszPrinter, &hPrinter, NULL))
    {
        prtp_line("raw.openprinter", "fail gle=%lu", GetLastError());
        goto Cleanup;
    }
    prtp_line("raw.openprinter", "ok");

    di1.pDocName = L"prtprobe raw passthrough";
    di1.pOutputFile = (LPWSTR)pwszOutFile;
    di1.pDatatype = L"RAW";

    SetLastError(0);
    dwJobId = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di1);
    prtp_line("raw.startdocprinter", "%lu gle=%lu", dwJobId, GetLastError());
    if (!dwJobId)
        goto Cleanup;

    /* Write the PDF in odd-sized chunks, so a partial-write or reassembly bug
     * is visible in the output bytes */
    cbOff = 0;
    uChunk = 0;
    while (cbOff < cbPdf)
    {
        DWORD cbNow = adwChunks[uChunk % _countof(adwChunks)];
        DWORD cbWritten = 0;
        BOOL bOk;

        if (cbNow > cbPdf - cbOff)
            cbNow = cbPdf - cbOff;

        SetLastError(0);
        bOk = WritePrinter(hPrinter, pbPdf + cbOff, cbNow, &cbWritten);
        if (!bOk || cbWritten != cbNow)
        {
            prtp_line("raw.writeprinter", "fail off=%lu chunk=%lu wrote=%lu gle=%lu",
                      cbOff, cbNow, cbWritten, GetLastError());
            bWriteFail = TRUE;
            break;
        }

        cbOff += cbNow;
        cbWrittenTotal += cbWritten;
        uChunk++;
    }
    prtp_line("raw.byteswritten", "%lu of %lu fail=%d", cbWrittenTotal, cbPdf, (int)bWriteFail);

    SetLastError(0);
    prtp_line("raw.enddocprinter", "%d gle=%lu", EndDocPrinter(hPrinter), GetLastError());

    szChain[0] = 0;
    prtp_line("raw.jobwatch", "vanished=%d elapsedms=%ld laststatus=0x%lx",
              (int)prtp_WatchJob(hPrinter, dwJobId, PRTP_WAIT_MS, szChain, sizeof(szChain), &dwLastStatus, &lElapsed),
              lElapsed, (unsigned long)dwLastStatus);
    prtp_line("raw.jobstatuschain", "%s", szChain);

    llSize = prtp_FileSize(pwszOutFile);
    prtp_line("raw.outfile.size", "%lld", llSize);
    if (llSize > 0)
        prtp_FileDigestLite(pwszOutFile, "raw.outfile");

    if (!bWriteFail && llSize == (long long)cbPdf)
        rc = 0;

Cleanup:
    if (hPrinter)
        ClosePrinter(hPrinter);
    if (pbPdf)
        HeapFree(GetProcessHeap(), 0, pbPdf);
    prtp_mark("raw-end");
    return rc;
}

/* ------------------------------------------------------------- cancellation */

/* Probe 1: abort while still spooling (before EndDocPrinter).
 * Probe 2: pause the queue, submit the job, cancel it with SetJob, resume.
 * Both record the exact API results and the artifact outcome. */
static int
cmd_cancel(PCWSTR pwszPrinter, PCWSTR pwszOutDir)
{
    HANDLE hPrinter = NULL;
    DOC_INFO_1W di1;
    DWORD dwJobId;
    WCHAR wszPath[MAX_PATH];
    long long llSize;
    DWORD cbNeeded;
    BOOL bPauseOk = FALSE;
    int i;

    prtp_mark("cancel-begin");

    if (!OpenPrinterW((LPWSTR)pwszPrinter, &hPrinter, NULL))
    {
        prtp_line("cancel.openprinter", "fail gle=%lu", GetLastError());
        return 1;
    }

    /* --- probe 1: AbortPrinter mid-spool --- */
    StringCchPrintfW(wszPath, _countof(wszPath), L"%s\\cancel-abort.pdf", pwszOutDir);
    DeleteFileW(wszPath);

    di1.pDocName = L"prtprobe cancel abort";
    di1.pOutputFile = wszPath;
    di1.pDatatype = L"RAW";

    SetLastError(0);
    dwJobId = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di1);
    prtp_line("cancel.abort.startdoc", "%lu gle=%lu", dwJobId, GetLastError());
    if (dwJobId)
    {
        PBYTE pbPdf = NULL;
        DWORD cbPdf = RawPdf_Build(&pbPdf);
        DWORD cbWritten = 0;

        if (cbPdf)
        {
            WritePrinter(hPrinter, pbPdf, cbPdf / 2, &cbWritten);
            HeapFree(GetProcessHeap(), 0, pbPdf);
        }
        prtp_line("cancel.abort.wrote", "%lu", cbWritten);

        SetLastError(0);
        prtp_line("cancel.abort.abortprinter", "%d gle=%lu", AbortPrinter(hPrinter), GetLastError());

        /* EndDocPrinter must now fail: the document no longer exists */
        SetLastError(0);
        prtp_line("cancel.abort.enddoc-after-abort", "%d gle=%lu", EndDocPrinter(hPrinter), GetLastError());

        Sleep(2000);
        llSize = prtp_FileSize(wszPath);
        prtp_line("cancel.abort.outfile.size", "%lld", llSize);
        if (llSize > 0)
            prtp_FileDigestLite(wszPath, "cancel.abort.outfile");
    }

    /* --- probe 2: pause, submit, cancel, resume --- */
    cbNeeded = 0;
    GetPrinterW(hPrinter, 2, NULL, 0, &cbNeeded);
    if (cbNeeded)
    {
        PBYTE pb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbNeeded + sizeof(PRINTER_INFO_2W));

        if (pb && GetPrinterW(hPrinter, 2, pb, cbNeeded, &cbNeeded))
        {
            PPRINTER_INFO_2W pi2 = (PPRINTER_INFO_2W)pb;

            pi2->pSecurityDescriptor = NULL;
            SetLastError(0);
            bPauseOk = SetPrinterW(hPrinter, 2, pb, PRINTER_CONTROL_PAUSE);
            prtp_line("cancel.pause.setprinter", "%d gle=%lu", (int)bPauseOk, GetLastError());
        }
        else if (!pb)
            prtp_line("cancel.pause", "alloc fail");
        else
            prtp_line("cancel.pause.getprinter", "fail gle=%lu", GetLastError());
    }

    StringCchPrintfW(wszPath, _countof(wszPath), L"%s\\cancel-setjob.pdf", pwszOutDir);
    DeleteFileW(wszPath);

    di1.pDocName = L"prtprobe cancel setjob";
    di1.pOutputFile = wszPath;
    di1.pDatatype = L"RAW";

    dwJobId = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di1);
    prtp_line("cancel.setjob.startdoc", "%lu gle=%lu", dwJobId, GetLastError());
    if (dwJobId)
    {
        PBYTE pbPdf = NULL;
        DWORD cbPdf = RawPdf_Build(&pbPdf);
        DWORD cbWritten = 0;
        char szChain[256];
        DWORD dwLastStatus = 0;
        long lElapsed = -1;
        BOOL bVanished;

        if (cbPdf)
        {
            WritePrinter(hPrinter, pbPdf, cbPdf, &cbWritten);
            HeapFree(GetProcessHeap(), 0, pbPdf);
        }
        prtp_line("cancel.setjob.enddoc", "%d gle=%lu", EndDocPrinter(hPrinter), GetLastError());

        /* The job is spooled but cannot print while paused (if pause worked).
         * Cancel it now. */
        SetLastError(0);
        prtp_line("cancel.setjob.canceljob", "%d gle=%lu",
                  SetJobW(hPrinter, dwJobId, 0, NULL, JOB_CONTROL_CANCEL), GetLastError());

        /* Resume; the cancelled job must never reach the port */
        if (bPauseOk)
        {
            cbNeeded = 0;
            GetPrinterW(hPrinter, 2, NULL, 0, &cbNeeded);
            if (cbNeeded)
            {
                PBYTE pb2 = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbNeeded + sizeof(PRINTER_INFO_2W));

                if (pb2 && GetPrinterW(hPrinter, 2, pb2, cbNeeded, &cbNeeded))
                {
                    ((PPRINTER_INFO_2W)pb2)->pSecurityDescriptor = NULL;
                    prtp_line("cancel.resume", "%d gle=%lu",
                              SetPrinterW(hPrinter, 2, pb2, PRINTER_CONTROL_RESUME), GetLastError());
                }
                if (pb2)
                    HeapFree(GetProcessHeap(), 0, pb2);
            }
        }

        szChain[0] = 0;
        bVanished = prtp_WatchJob(hPrinter, dwJobId, 15000, szChain, sizeof(szChain), &dwLastStatus, &lElapsed);
        prtp_line("cancel.setjob.jobwatch", "vanished=%d elapsedms=%ld laststatus=0x%lx",
                  (int)bVanished, lElapsed, (unsigned long)dwLastStatus);
        prtp_line("cancel.setjob.jobstatuschain", "%s", szChain);

        llSize = prtp_FileSize(wszPath);
        prtp_line("cancel.setjob.outfile.size", "%lld", llSize);
        if (llSize > 0)
            prtp_FileDigestLite(wszPath, "cancel.setjob.outfile");
    }

    ClosePrinter(hPrinter);
    prtp_mark("cancel-end");
    (void)i;
    return 0;
}

/* --------------------------------------------------------------- refusals */

/* Submit tiny RAW jobs to output paths that must be refused, recording how the
 * failure surfaces: at StartDocPrinter, at WritePrinter/EndDocPrinter, or
 * asynchronously in the job status. */
static int
cmd_refuse(PCWSTR pwszPrinter, BOOL bIncludeNoOutput)
{
    static const struct
    {
        PCWSTR pwszName;
        PCWSTR pwszPath;    /* NULL means no output file at all */
    } Cases[] =
    {
        { L"dir-as-file", L"SEP_DIR" },
        { L"missing-dir", L"SEP_DIR\\no-such-dir-here\\out.pdf" },
        { L"missing-drive", L"Q:\\no-such-drive\\out.pdf" },
        { L"no-output", NULL },
    };
    HANDLE hPrinter = NULL;
    unsigned int i;
    WCHAR wszTemp[MAX_PATH];
    DWORD cchTemp;
    unsigned int cCases = bIncludeNoOutput ? _countof(Cases) : _countof(Cases) - 1;

    prtp_mark("refuse-begin");

    if (!OpenPrinterW((LPWSTR)pwszPrinter, &hPrinter, NULL))
    {
        prtp_line("refuse.openprinter", "fail gle=%lu", GetLastError());
        return 1;
    }

    cchTemp = GetTempPathW(_countof(wszTemp), wszTemp);
    if (!cchTemp)
        lstrcpyW(wszTemp, L"C:\\");

    for (i = 0; i < cCases; i++)
    {
        DOC_INFO_1W di1;
        DWORD dwJobId;
        WCHAR wszPath[MAX_PATH];
        PCWSTR pwszOut;
        char szKey[128];
        char szChain[256];
        DWORD dwLastStatus = 0;
        long lElapsed = -1;
        DWORD cbWritten = 0;

        if (Cases[i].pwszPath == NULL)
            pwszOut = NULL;
        else if (wcsncmp(Cases[i].pwszPath, L"SEP_DIR", 7) == 0)
        {
            if (wcscmp(Cases[i].pwszPath, L"SEP_DIR") == 0)
                lstrcpyW(wszPath, wszTemp);     /* the directory itself as output path */
            else
                StringCchPrintfW(wszPath, _countof(wszPath), L"%s%s", wszTemp, Cases[i].pwszPath + 8);
            pwszOut = wszPath;
        }
        else
            pwszOut = Cases[i].pwszPath;

        di1.pDocName = L"prtprobe refusal";
        di1.pOutputFile = (LPWSTR)pwszOut;
        di1.pDatatype = L"RAW";

        snprintf(szKey, sizeof(szKey), "refuse.%ls.startdoc", Cases[i].pwszName);
        SetLastError(0);
        dwJobId = StartDocPrinterW(hPrinter, 1, (LPBYTE)&di1);
        prtp_line(szKey, "%lu gle=%lu", dwJobId, GetLastError());
        if (!dwJobId)
            continue;

        snprintf(szKey, sizeof(szKey), "refuse.%ls.writeprinter", Cases[i].pwszName);
        SetLastError(0);
        prtp_line(szKey, "%d gle=%lu", WritePrinter(hPrinter, "ABC", 3, &cbWritten), GetLastError());

        snprintf(szKey, sizeof(szKey), "refuse.%ls.enddoc", Cases[i].pwszName);
        SetLastError(0);
        prtp_line(szKey, "%d gle=%lu", EndDocPrinter(hPrinter), GetLastError());

        /* The write to the port happens asynchronously in the printing thread;
         * watch how the job ends */
        szChain[0] = 0;
        snprintf(szKey, sizeof(szKey), "refuse.%ls.jobwatch", Cases[i].pwszName);
        prtp_line(szKey, "vanished=%d elapsedms=%ld laststatus=0x%lx",
                  (int)prtp_WatchJob(hPrinter, dwJobId, 12000, szChain, sizeof(szChain), &dwLastStatus, &lElapsed),
                  lElapsed, (unsigned long)dwLastStatus);
        snprintf(szKey, sizeof(szKey), "refuse.%ls.jobstatuschain", Cases[i].pwszName);
        prtp_line(szKey, "%s", szChain);
    }

    ClosePrinter(hPrinter);
    prtp_mark("refuse-end");
    return 0;
}

/* ----------------------------------------------------------------- DEVMODE */

static int
cmd_devmode(PCWSTR pwszPrinter)
{
    HANDLE hPrinter = NULL;
    LONG lRet;
    DWORD cbNeeded;

    prtp_mark("devmode-begin");

    if (!OpenPrinterW((LPWSTR)pwszPrinter, &hPrinter, NULL))
    {
        prtp_line("devmode.openprinter", "fail gle=%lu", GetLastError());
        return 1;
    }

    /* Default devmode size and content */
    SetLastError(0);
    lRet = DocumentPropertiesW(NULL, hPrinter, (LPWSTR)pwszPrinter, NULL, NULL, 0);
    prtp_line("devmode.sizequery", "%ld gle=%lu", lRet, GetLastError());
    if (lRet > 0)
    {
        PDEVMODEW pdm = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, lRet);

        SetLastError(0);
        cbNeeded = DocumentPropertiesW(NULL, hPrinter, (LPWSTR)pwszPrinter, pdm, NULL, DM_OUT_BUFFER);
        prtp_line("devmode.outbuffer", "%lu gle=%lu", cbNeeded, GetLastError());
        if (cbNeeded == IDOK && pdm)
        {
            prtp_wline("devmode.dmdevicename", pdm->dmDeviceName);
            prtp_line("devmode.dmspecversion", "0x%x", (unsigned)pdm->dmSpecVersion);
            prtp_line("devmode.dmdriverversion", "0x%x", (unsigned)pdm->dmDriverVersion);
            prtp_line("devmode.dmsize", "%u", (unsigned)pdm->dmSize);
            prtp_line("devmode.dmdriverextra", "%u", (unsigned)pdm->dmDriverExtra);
            prtp_line("devmode.dmfields", "0x%lx", (unsigned long)pdm->dmFields);
            prtp_line("devmode.dmorientation", "%d", (int)pdm->dmOrientation);
            prtp_line("devmode.dmpapersize", "%d", (int)pdm->dmPaperSize);
            prtp_line("devmode.dmpaperlength", "%d", (int)pdm->dmPaperLength);
            prtp_line("devmode.dmpaperwidth", "%d", (int)pdm->dmPaperWidth);
            prtp_line("devmode.dmscale", "%d", (int)pdm->dmScale);
            prtp_line("devmode.dmcopies", "%d", (int)pdm->dmCopies);
            prtp_line("devmode.dmdefaultsource", "%d", (int)pdm->dmDefaultSource);
            prtp_line("devmode.dmprintquality", "%d", (int)pdm->dmPrintQuality);
            prtp_line("devmode.dmcolor", "%d", (int)pdm->dmColor);
            prtp_line("devmode.dmyresolution", "%d", (int)pdm->dmYResolution);
            prtp_line("devmode.dmttoption", "%d", (int)pdm->dmTTOption);
            prtp_line("devmode.dmcollate", "%d", (int)pdm->dmCollate);
            prtp_wline("devmode.dmformname", pdm->dmFormName);
        }
        if (pdm)
            HeapFree(GetProcessHeap(), 0, pdm);
    }

    /* DeviceCapabilities: paper sizes and names the driver advertises */
    {
        DWORD cPapers;
        LPWORD pwPapers;
        char szKey[96];
        DWORD i;

        SetLastError(0);
        cPapers = DeviceCapabilitiesW(pwszPrinter, NULL, DC_PAPERS, NULL, NULL);
        prtp_line("devmode.dc-papers.count", "%lu gle=%lu", cPapers, GetLastError());
        if ((long)cPapers > 0 && cPapers < 512)
        {
            pwPapers = HeapAlloc(GetProcessHeap(), 0, cPapers * sizeof(WORD));
            if (pwPapers)
            {
                if (DeviceCapabilitiesW(pwszPrinter, NULL, DC_PAPERS, (LPWSTR)pwPapers, NULL) == cPapers)
                {
                    for (i = 0; i < cPapers; i++)
                    {
                        snprintf(szKey, sizeof(szKey), "devmode.dc-papers.%lu", (unsigned long)i);
                        prtp_line(szKey, "%u", (unsigned)pwPapers[i]);
                    }
                }
                HeapFree(GetProcessHeap(), 0, pwPapers);
            }
        }

        /* Paper dimensions in tenths of mm */
        {
            LPPOINT pPts;
            DWORD cSizes = DeviceCapabilitiesW(pwszPrinter, NULL, DC_PAPERSIZE, NULL, NULL);

            prtp_line("devmode.dc-papersize.count", "%lu", cSizes);
            if ((long)cSizes > 0 && cSizes < 512)
            {
                pPts = HeapAlloc(GetProcessHeap(), 0, cSizes * sizeof(POINT) * 2);
                if (pPts)
                {
                    if (DeviceCapabilitiesW(pwszPrinter, NULL, DC_PAPERSIZE, (LPWSTR)pPts, NULL) == cSizes)
                    {
                        for (i = 0; i < cSizes; i++)
                        {
                            snprintf(szKey, sizeof(szKey), "devmode.dc-papersize.%lu", (unsigned long)i);
                            prtp_line(szKey, "%ldx%ld", (long)pPts[i].x, (long)pPts[i].y);
                        }
                    }
                    HeapFree(GetProcessHeap(), 0, pPts);
                }
            }
        }

        prtp_line("devmode.dc-copies", "%ld", (long)DeviceCapabilitiesW(pwszPrinter, NULL, DC_COPIES, NULL, NULL));
        prtp_line("devmode.dc-orient", "%ld", (long)DeviceCapabilitiesW(pwszPrinter, NULL, DC_ORIENTATION, NULL, NULL));
        prtp_line("devmode.dc-bins", "%ld", (long)DeviceCapabilitiesW(pwszPrinter, NULL, DC_BINS, NULL, NULL));
    }

    ClosePrinter(hPrinter);
    prtp_mark("devmode-end");
    return 0;
}

/* -------------------------------------------------------------------- main */

static void
usage(void)
{
    printf("prtprobe — printing output contract probe\n");
    printf("  prtprobe enum\n");
    printf("  prtprobe gdi <printer|default> <outfile.pdf> [a4|letter|default] [portrait|landscape|default]\n");
    printf("  prtprobe raw <printer|default> <outfile.pdf> <reffile.pdf>\n");
    printf("  prtprobe cancel <printer|default> <outdir>\n");
    printf("  prtprobe refuse <printer|default> [skip-nooutput]\n");
    printf("  prtprobe devmode <printer|default>\n");
}

int
wmain(int argc, wchar_t** argv)
{
    WCHAR wszDefault[MAX_PATH];
    DWORD cchDefault;
    PCWSTR pwszPrinter;

    if (argc < 2)
    {
        usage();
        return 2;
    }

    cchDefault = _countof(wszDefault);
    if (!prtp_GetDefaultPrinterName(wszDefault, &cchDefault))
        wszDefault[0] = 0;
    prtp_wline("probe.defaultprinter-at-start", wszDefault[0] ? wszDefault : L"(none)");
    prtp_line("probe.version", "10-p0p1");

    if (!wcscmp(argv[1], L"enum"))
        return cmd_enum();

    if (argc < 3)
    {
        usage();
        return 2;
    }

    pwszPrinter = argv[2];
    if (!wcscmp(pwszPrinter, L"default"))
    {
        if (!wszDefault[0])
        {
            prtp_line("probe.error", "no default printer");
            return 1;
        }
        pwszPrinter = wszDefault;
    }

    if (!wcscmp(argv[1], L"gdi"))
    {
        WORD wPaper = 0;
        SHORT sOrient = 0;

        if (argc < 4)
        {
            usage();
            return 2;
        }
        if (argc > 4 && !wcscmp(argv[4], L"a4"))
            wPaper = DMPAPER_A4;
        else if (argc > 4 && !wcscmp(argv[4], L"letter"))
            wPaper = DMPAPER_LETTER;
        if (argc > 5 && !wcscmp(argv[5], L"landscape"))
            sOrient = DMORIENT_LANDSCAPE;
        else if (argc > 5 && !wcscmp(argv[5], L"portrait"))
            sOrient = DMORIENT_PORTRAIT;

        return cmd_gdi(pwszPrinter, argv[3], wPaper, sOrient, NULL);
    }

    if (!wcscmp(argv[1], L"raw"))
    {
        if (argc < 5)
        {
            usage();
            return 2;
        }
        return cmd_raw(pwszPrinter, argv[3], argv[4]);
    }

    if (!wcscmp(argv[1], L"cancel"))
    {
        if (argc < 4)
        {
            usage();
            return 2;
        }
        return cmd_cancel(pwszPrinter, argv[3]);
    }

    if (!wcscmp(argv[1], L"refuse"))
        return cmd_refuse(pwszPrinter, argc < 4 || wcscmp(argv[3], L"skip-nooutput") != 0);

    if (!wcscmp(argv[1], L"devmode"))
        return cmd_devmode(pwszPrinter);

    usage();
    return 2;
}
