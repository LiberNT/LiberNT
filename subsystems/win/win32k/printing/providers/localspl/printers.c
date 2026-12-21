/*
 * PROJECT:     ReactOS Local Spooler
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Functions related to Printers and printing
 * COPYRIGHT:   Copyright 2015-2017 Colin Finck (colin@reactos.org)
 */

#include "precomp.h"
#include "../../drivers/lntfile/lntfile.h"

// Global Variables
SKIPLIST PrinterList;
CRITICAL_SECTION PrinterListLock;

// Local Variables
static LONG _lNextNotifyID = 0;

// Forward Declarations
static void _LocalGetPrinterLevel0(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_STRESS* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);
static void _LocalGetPrinterLevel1(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_1W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);
static void _LocalGetPrinterLevel2(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_2W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);
static void _LocalGetPrinterLevel3(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_3* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);
static void _LocalGetPrinterLevel4(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_4W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);
static void _LocalGetPrinterLevel5(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_5W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);
static void _LocalGetPrinterLevel6(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_6* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);
static void _LocalGetPrinterLevel7(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_7W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);
static void _LocalGetPrinterLevel8(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_8W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);
static void _LocalGetPrinterLevel9(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_9W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName);

// Local Constants
typedef void (*PLocalGetPrinterLevelFunc)(PLOCAL_PRINTER, PVOID, PBYTE*, PDWORD, DWORD, PCWSTR);

static const PLocalGetPrinterLevelFunc pfnGetPrinterLevels[] = {
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel0,
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel1,
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel2,
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel3,
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel4,
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel5,
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel6,
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel7,
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel8,
    (PLocalGetPrinterLevelFunc)&_LocalGetPrinterLevel9
};

static DWORD dwPrinterInfo0Offsets[] = {
    FIELD_OFFSET(PRINTER_INFO_STRESS, pPrinterName),
    MAXDWORD
};

static DWORD dwPrinterInfo1Offsets[] = {
    FIELD_OFFSET(PRINTER_INFO_1W, pName),
    FIELD_OFFSET(PRINTER_INFO_1W, pComment),
    FIELD_OFFSET(PRINTER_INFO_1W, pDescription),
    MAXDWORD
};

static DWORD dwPrinterInfo2Offsets[] = {
    FIELD_OFFSET(PRINTER_INFO_2W, pPrinterName),
    FIELD_OFFSET(PRINTER_INFO_2W, pShareName),
    FIELD_OFFSET(PRINTER_INFO_2W, pPortName),
    FIELD_OFFSET(PRINTER_INFO_2W, pDriverName),
    FIELD_OFFSET(PRINTER_INFO_2W, pComment),
    FIELD_OFFSET(PRINTER_INFO_2W, pLocation),
    FIELD_OFFSET(PRINTER_INFO_2W, pSepFile),
    FIELD_OFFSET(PRINTER_INFO_2W, pPrintProcessor),
    FIELD_OFFSET(PRINTER_INFO_2W, pDatatype),
    FIELD_OFFSET(PRINTER_INFO_2W, pParameters),
    MAXDWORD
};

static DWORD dwPrinterInfo4Offsets[] = {
    FIELD_OFFSET(PRINTER_INFO_4W, pPrinterName),
    MAXDWORD
};

static DWORD dwPrinterInfo5Offsets[] = {
    FIELD_OFFSET(PRINTER_INFO_5W, pPrinterName),
    FIELD_OFFSET(PRINTER_INFO_5W, pPortName),
    MAXDWORD
};

/** These values serve no purpose anymore, but are still used in PRINTER_INFO_5 and
    HKEY_CURRENT_USER\Software\Microsoft\Windows NT\CurrentVersion\PrinterPorts */
static const DWORD dwDeviceNotSelectedTimeout = 15000;
static const DWORD dwTransmissionRetryTimeout = 45000;

static const WCHAR wszDeletedPrintersKeyPath[] =
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Print\\DeletedPrinters";
static ULONG ulNextDeletedPrinterKey;


/**
 * @name _PrinterListCompareRoutine
 *
 * SKIPLIST_COMPARE_ROUTINE for the Printer List.
 * Does a case-insensitive comparison, because e.g. LocalOpenPrinter doesn't match the case when looking for Printers.
 */
static int WINAPI
_PrinterListCompareRoutine(PVOID FirstStruct, PVOID SecondStruct)
{
    PLOCAL_PRINTER A = (PLOCAL_PRINTER)FirstStruct;
    PLOCAL_PRINTER B = (PLOCAL_PRINTER)SecondStruct;

    return _wcsicmp(A->pwszPrinterName, B->pwszPrinterName);
}

/**
 * @name InitializePrinterList
 *
 * Initializes a list of locally available Printers.
 * The list is searchable by name and returns information about the printers, including their job queues.
 * During this process, the job queues are also initialized.
 */
BOOL
InitializePrinterList(VOID)
{
    DWORD cbData;
    DWORD cchPrinterName;
    DWORD dwErrorCode;
    DWORD dwSubKeys;
    DWORD i;
    HKEY hSubKey = NULL;
    PLOCAL_PORT pPort;
    PLOCAL_PRINTER pPrinter = NULL;
    PLOCAL_PRINT_PROCESSOR pPrintProcessor;
    PWSTR pwszPort = NULL;
    PWSTR pwszPrintProcessor = NULL;
    WCHAR wszPrinterName[MAX_PRINTER_NAME + 1];

    TRACE("InitializePrinterList()\n");

    // Initialize an empty list for our printers.
    InitializeCriticalSection(&PrinterListLock);
    InitializeSkiplist(&PrinterList, DllAllocSplMem, _PrinterListCompareRoutine, (PSKIPLIST_FREE_ROUTINE)DllFreeSplMem);

    /* Zombie printer data only lives as long as a spooler object.  No object
     * survives a spooler restart, so remove any tree left by an abnormal exit. */
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, wszDeletedPrintersKeyPath);

    // Get the number of subkeys of the printers registry key. Each subkey is a local printer there.
    dwErrorCode = (DWORD)RegQueryInfoKeyW(hPrintersKey, NULL, NULL, NULL, &dwSubKeys, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    if (dwErrorCode != ERROR_SUCCESS)
    {
        ERR("RegQueryInfoKeyW failed with status %lu!\n", dwErrorCode);
        goto Cleanup;
    }

    // Loop through all available local printers.
    for (i = 0; i < dwSubKeys; i++)
    {
        // Cleanup tasks from the previous run
        if (hSubKey)
        {
            RegCloseKey(hSubKey);
            hSubKey = NULL;
        }

        if (pPrinter)
        {
            if (pPrinter->pDefaultDevMode)
                DllFreeSplMem(pPrinter->pDefaultDevMode);

            if (pPrinter->pwszDefaultDatatype)
                DllFreeSplStr(pPrinter->pwszDefaultDatatype);

            if (pPrinter->pwszDescription)
                DllFreeSplStr(pPrinter->pwszDescription);

            if (pPrinter->pwszPrinterDriver)
                DllFreeSplStr(pPrinter->pwszPrinterDriver);

            if (pPrinter->pwszPrinterName)
                DllFreeSplStr(pPrinter->pwszPrinterName);

            DllFreeSplMem(pPrinter);
            pPrinter = NULL;
        }

        if (pwszPrintProcessor)
        {
            DllFreeSplStr(pwszPrintProcessor);
            pwszPrintProcessor = NULL;
        }

        // Get the name of this printer.
        cchPrinterName = _countof(wszPrinterName);
        dwErrorCode = (DWORD)RegEnumKeyExW(hPrintersKey, i, wszPrinterName, &cchPrinterName, NULL, NULL, NULL, NULL);
        if (dwErrorCode == ERROR_MORE_DATA)
        {
            // This printer name exceeds the maximum length and is invalid.
            continue;
        }
        else if (dwErrorCode != ERROR_SUCCESS)
        {
            ERR("RegEnumKeyExW failed for iteration %lu with status %lu!\n", i, dwErrorCode);
            continue;
        }

        // Open this Printer's registry key.
        dwErrorCode = (DWORD)RegOpenKeyExW(hPrintersKey, wszPrinterName, 0, KEY_READ | KEY_WRITE, &hSubKey);
        if (dwErrorCode != ERROR_SUCCESS)
        {
            ERR("RegOpenKeyExW failed for Printer \"%S\" with status %lu!\n", wszPrinterName, dwErrorCode);
            continue;
        }

        // Get the Print Processor.
        pwszPrintProcessor = AllocAndRegQueryWSZ(hSubKey, L"Print Processor");
        if (!pwszPrintProcessor)
            continue;

        // Try to find it in the Print Processor List.
        pPrintProcessor = FindPrintProcessor(pwszPrintProcessor);
        if (!pPrintProcessor)
        {
            ERR("Invalid Print Processor \"%S\" for Printer \"%S\"!\n", pwszPrintProcessor, wszPrinterName);
            continue;
        }

        // Get the Port.
        pwszPort = AllocAndRegQueryWSZ(hSubKey, L"Port");
        if (!pwszPort)
            continue;

        // Try to find it in the Port List.
        pPort = FindPort(pwszPort);
        if (!pPort)
        {
            ERR("Invalid Port \"%S\" for Printer \"%S\"!\n", pwszPort, wszPrinterName);
            continue;
        }

        // Create a new LOCAL_PRINTER structure for it.
        pPrinter = DllAllocSplMem(sizeof(LOCAL_PRINTER));
        if (!pPrinter)
        {
            dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
            ERR("DllAllocSplMem failed!\n");
            goto Cleanup;
        }

        pPrinter->dwReferences = 1;
        pPrinter->pwszPrinterName = AllocSplStr(wszPrinterName);
        pPrinter->pPrintProcessor = pPrintProcessor;
        pPrinter->pPort = pPort;
        InitializePrinterJobList(pPrinter);
        pPrinter->dwNotifyID = (DWORD)InterlockedIncrement(&_lNextNotifyID) - 1;

        // Get the location.
        pPrinter->pwszLocation = AllocAndRegQueryWSZ(hSubKey, L"Location");
        if (!pPrinter->pwszLocation)
            continue;

        // Get the printer driver.
        pPrinter->pwszPrinterDriver = AllocAndRegQueryWSZ(hSubKey, L"Printer Driver");
        if (!pPrinter->pwszPrinterDriver)
            continue;

        // Get the description.
        pPrinter->pwszDescription = AllocAndRegQueryWSZ(hSubKey, L"Description");
        if (!pPrinter->pwszDescription)
            continue;

        // Get the default datatype.
        pPrinter->pwszDefaultDatatype = AllocAndRegQueryWSZ(hSubKey, L"Datatype");
        if (!pPrinter->pwszDefaultDatatype)
            continue;

        // Verify that it's valid.
        if (!FindDatatype(pPrintProcessor, pPrinter->pwszDefaultDatatype))
        {
            ERR("Invalid default datatype \"%S\" for Printer \"%S\"!\n", pPrinter->pwszDefaultDatatype, wszPrinterName);
            continue;
        }

        // Determine the size of the DevMode.
        dwErrorCode = (DWORD)RegQueryValueExW(hSubKey, L"Default DevMode", NULL, NULL, NULL, &cbData);
        if (dwErrorCode != ERROR_SUCCESS)
        {
            ERR("Couldn't query the size of the DevMode for Printer \"%S\", status is %lu, cbData is %lu!\n", wszPrinterName, dwErrorCode, cbData);
            continue;
        }

        // Allocate enough memory for the DevMode.
        pPrinter->pDefaultDevMode = DllAllocSplMem(cbData);
        if (!pPrinter->pDefaultDevMode)
        {
            dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
            ERR("DllAllocSplMem failed!\n");
            goto Cleanup;
        }

        // Get the default DevMode.
        dwErrorCode = (DWORD)RegQueryValueExW(hSubKey, L"Default DevMode", NULL, NULL, (PBYTE)pPrinter->pDefaultDevMode, &cbData);
        if (dwErrorCode != ERROR_SUCCESS)
        {
            ERR("Couldn't query a DevMode for Printer \"%S\", status is %lu, cbData is %lu!\n", wszPrinterName, dwErrorCode, cbData);
            continue;
        }

        // Get the Attributes.
        cbData = sizeof(DWORD);
        dwErrorCode = (DWORD)RegQueryValueExW(hSubKey, L"Attributes", NULL, NULL, (PBYTE)&pPrinter->dwAttributes, &cbData);
        if (dwErrorCode != ERROR_SUCCESS)
        {
            ERR("Couldn't query Attributes for Printer \"%S\", status is %lu!\n", wszPrinterName, dwErrorCode);
            continue;
        }

        // Get the Status.
        cbData = sizeof(DWORD);
        dwErrorCode = (DWORD)RegQueryValueExW(hSubKey, L"Status", NULL, NULL, (PBYTE)&pPrinter->dwStatus, &cbData);
        if (dwErrorCode != ERROR_SUCCESS)
        {
            ERR("Couldn't query Status for Printer \"%S\", status is %lu!\n", wszPrinterName, dwErrorCode);
            continue;
        }

        // Add this printer to the printer list.
        if (!InsertElementSkiplist(&PrinterList, pPrinter))
        {
            ERR("InsertElementSkiplist failed for Printer \"%S\"!\n", pPrinter->pwszPrinterName);
            goto Cleanup;
        }
        pPrinter->bInPrinterList = TRUE;

        /* Keep the registry key object open for the printer lifetime.  When
         * the printer is deleted, the key is removed from the namespace while
         * existing printer handles continue to use this isolated key object. */
        pPrinter->hPrinterKey = hSubKey;
        hSubKey = NULL;

        // Don't let the cleanup routines free this.
        pPrinter = NULL;
    }

    dwErrorCode = ERROR_SUCCESS;

Cleanup:
    // Inside the loop
    if (hSubKey)
        RegCloseKey(hSubKey);

    if (pPrinter)
    {
        if (pPrinter->pDefaultDevMode)
            DllFreeSplMem(pPrinter->pDefaultDevMode);

        if (pPrinter->pwszDefaultDatatype)
            DllFreeSplStr(pPrinter->pwszDefaultDatatype);

        if (pPrinter->pwszDescription)
            DllFreeSplStr(pPrinter->pwszDescription);

        if (pPrinter->pwszPrinterDriver)
            DllFreeSplStr(pPrinter->pwszPrinterDriver);

        if (pPrinter->pwszPrinterName)
            DllFreeSplStr(pPrinter->pwszPrinterName);

        DllFreeSplMem(pPrinter);
    }

    if (pwszPrintProcessor)
        DllFreeSplStr(pwszPrintProcessor);

    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

static VOID
_DeleteZombiePrinterTree(PCWSTR pwszKeyName)
{
    DWORD dwErrorCode;
    HKEY hParentKey;

    if (!pwszKeyName)
        return;

    dwErrorCode = (DWORD)RegOpenKeyExW(HKEY_LOCAL_MACHINE, wszDeletedPrintersKeyPath, 0,
                                       KEY_READ | KEY_WRITE, &hParentKey);
    if (dwErrorCode == ERROR_SUCCESS)
    {
        RegDeleteTreeW(hParentKey, pwszKeyName);
        RegCloseKey(hParentKey);
    }
}

static VOID
_FreeLocalPrinter(PLOCAL_PRINTER pPrinter)
{
    if (!pPrinter)
        return;

    if (pPrinter->pwszZombieKeyName)
    {
        _DeleteZombiePrinterTree(pPrinter->pwszZombieKeyName);
        DllFreeSplStr(pPrinter->pwszZombieKeyName);
    }

    if (pPrinter->hPrinterKey)
        RegCloseKey(pPrinter->hPrinterKey);

    DllFreeSplMem(pPrinter->pDefaultDevMode);
    DllFreeSplStr(pPrinter->pwszDefaultDatatype);
    DllFreeSplStr(pPrinter->pwszDescription);
    DllFreeSplStr(pPrinter->pwszPrinterDriver);
    DllFreeSplStr(pPrinter->pwszLocation);
    DllFreeSplStr(pPrinter->pwszPrinterName);
    DllFreeSplMem(pPrinter);
}

VOID
ReferencePrinter(PLOCAL_PRINTER pPrinter)
{
    InterlockedIncrement(&pPrinter->dwReferences);
}

VOID
ReleasePrinter(PLOCAL_PRINTER pPrinter)
{
    if (!InterlockedDecrement(&pPrinter->dwReferences))
        _FreeLocalPrinter(pPrinter);
}

static LONG
_RegSetPrinterString(HKEY hKey, PCWSTR pwszValueName, PCWSTR pwszValue)
{
    if (!pwszValue)
        pwszValue = L"";

    return RegSetValueExW(hKey, pwszValueName, 0, REG_SZ, (const BYTE*)pwszValue, (DWORD)((wcslen(pwszValue) + 1) * sizeof(WCHAR)));
}

static LONG
_RegSetPrinterDword(HKEY hKey, PCWSTR pwszValueName, DWORD dwValue)
{
    return RegSetValueExW(hKey, pwszValueName, 0, REG_DWORD, (const BYTE*)&dwValue, sizeof(dwValue));
}

static DWORD
_WritePrinterKey(HKEY hKey, PPRINTER_INFO_2W pInfo2, PCWSTR pwszDatatype, PDEVMODEW pDevMode)
{
    LONG lStatus = ERROR_SUCCESS;
    DWORD dwPriority = pInfo2->Priority ? pInfo2->Priority : DEF_PRIORITY;

    ASSERT(pDevMode);

    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Name", pInfo2->pPrinterName);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Share Name", pInfo2->pShareName);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Port", pInfo2->pPortName);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Printer Driver", pInfo2->pDriverName);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Description", pInfo2->pComment);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Location", pInfo2->pLocation);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Separator File", pInfo2->pSepFile);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Print Processor", pInfo2->pPrintProcessor);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Datatype", pwszDatatype);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterString(hKey, L"Parameters", pInfo2->pParameters);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterDword(hKey, L"Attributes", pInfo2->Attributes);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterDword(hKey, L"Priority", dwPriority);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterDword(hKey, L"Default Priority", pInfo2->DefaultPriority);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterDword(hKey, L"StartTime", pInfo2->StartTime);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterDword(hKey, L"UntilTime", pInfo2->UntilTime);
    if (lStatus == ERROR_SUCCESS)
        lStatus = _RegSetPrinterDword(hKey, L"Status", 0);
    if (lStatus == ERROR_SUCCESS)
        lStatus = RegSetValueExW(hKey, L"Default DevMode", 0, REG_BINARY, (const BYTE*)pDevMode, pDevMode->dmSize + pDevMode->dmDriverExtra);

    return (DWORD)lStatus;
}

static VOID
_ApplyIppPaper(PLOCAL_PORT Port, PDEVMODEW Mode)
{
    static const struct
    {
        PCWSTR Name;
        WORD Paper;
    } Media[] =
    {
        { L"na_letter_8.5x11in", DMPAPER_LETTER },
        { L"na_legal_8.5x14in", DMPAPER_LEGAL },
        { L"iso_a3_297x420mm", DMPAPER_A3 },
        { L"iso_a4_210x297mm", DMPAPER_A4 },
        { L"iso_a5_148x210mm", DMPAPER_A5 }
    };
    WCHAR Path[280];
    WCHAR Values[256];
    DWORD Size = sizeof(Values);
    DWORD i;

    if (!Port || !Port->pPrintMonitor || !LNTFILE_DM_HAS(Mode, dmFormName) ||
        _wcsicmp(Port->pPrintMonitor->pwszName, L"Internet Printing Port") ||
        FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"Ports\\%s", Port->pwszName)) ||
        RegGetValueW(Port->pPrintMonitor->hRegistryKey, Path, L"MediaIntersect",
                     RRF_RT_REG_MULTI_SZ, NULL, Values, &Size) != ERROR_SUCCESS ||
        Size < 2 * sizeof(WCHAR) || Size % sizeof(WCHAR) || Values[Size / sizeof(WCHAR) - 1])
        return;

    for (i = 0; i < ARRAYSIZE(Media); ++i)
    {
        if (!_wcsicmp(Values, Media[i].Name))
        {
            const LNTFILE_PAPER *Paper = LntFileFindPaper(Media[i].Paper);
            if (!Paper)
                return;

            Mode->dmFields |= DM_PAPERSIZE | DM_FORMNAME;
            Mode->dmPaperSize = Paper->wPaperSize;
            Mode->dmPaperWidth = Paper->cx;
            Mode->dmPaperLength = Paper->cy;
            StringCchCopyW(Mode->dmFormName, ARRAYSIZE(Mode->dmFormName), Paper->pwszName);
            return;
        }
    }
}

static PDEVMODEW
_CreatePrinterDevMode(PPRINTER_INFO_2W pInfo2, PLOCAL_PORT Port)
{
    DWORD cbDevMode;
    PDEVMODEW pDevMode;

    if (pInfo2->pDevMode)
    {
        cbDevMode = pInfo2->pDevMode->dmSize + pInfo2->pDevMode->dmDriverExtra;
        pDevMode = DllAllocSplMem(cbDevMode);
        if (pDevMode)
            CopyMemory(pDevMode, pInfo2->pDevMode, cbDevMode);
    }
    else
    {
        pDevMode = GetPrinterDriverDefaultDevMode(pInfo2->pPrinterName, pInfo2->pDriverName);
    }

    if (!pDevMode)
    {
        /* FIXME: a driver without DrvConvertDevMode gets a public-only DEVMODE */
        pDevMode = DllAllocSplMem(sizeof(DEVMODEW));
        if (!pDevMode)
            return NULL;

        pDevMode->dmSpecVersion = DM_SPECVERSION;
        pDevMode->dmSize = sizeof(DEVMODEW);
    }

    if (!pInfo2->pDevMode && !_wcsicmp(pInfo2->pDriverName, L"LiberNT Print to File"))
        _ApplyIppPaper(Port, pDevMode);

    ASSERT(pDevMode->dmSize >= FIELD_OFFSET(DEVMODEW, dmFields));
    StringCchCopyW(pDevMode->dmDeviceName, _countof(pDevMode->dmDeviceName), pInfo2->pPrinterName);
    return pDevMode;
}

static DWORD
_ValidateAddPrinterInfo(PPRINTER_INFO_2W pInfo2, PLOCAL_PORT* ppPort, PLOCAL_PRINT_PROCESSOR* ppPrintProcessor, PCWSTR* ppwszDatatype)
{
    PCWSTR pwszName = pInfo2->pPrinterName;

    if (!pwszName || !pwszName[0] || wcslen(pwszName) > MAX_PRINTER_NAME ||
        wcschr(pwszName, L'\\') || wcschr(pwszName, L','))
    {
        return ERROR_INVALID_PRINTER_NAME;
    }

    /* A printer stays in the visible list while job handles pin its pending
     * deletion.  Once deletion is finalized it is removed from the list, so
     * any object found here conflicts with the new printer. */
    if (LookupElementSkiplist(&PrinterList, &pwszName, NULL))
        return ERROR_PRINTER_ALREADY_EXISTS;

    if (!pInfo2->pPortName || !(*ppPort = FindPort(pInfo2->pPortName)))
        return ERROR_UNKNOWN_PORT;

    if (!pInfo2->pDriverName || !IsPrinterDriverInstalled(pInfo2->pDriverName))
        return ERROR_UNKNOWN_PRINTER_DRIVER;

    if (!pInfo2->pPrintProcessor || !(*ppPrintProcessor = FindPrintProcessor(pInfo2->pPrintProcessor)))
        return ERROR_UNKNOWN_PRINTPROCESSOR;

    *ppwszDatatype = (pInfo2->pDatatype && pInfo2->pDatatype[0]) ? pInfo2->pDatatype : L"RAW";
    if (!FindDatatype(*ppPrintProcessor, *ppwszDatatype))
        return ERROR_INVALID_DATATYPE;

    if (pInfo2->pDevMode &&
        (pInfo2->pDevMode->dmSize < FIELD_OFFSET(DEVMODEW, dmFields) ||
         pInfo2->pDevMode->dmSize > sizeof(DEVMODEW)))
    {
        return ERROR_INVALID_PARAMETER;
    }

    return ERROR_SUCCESS;
}

static DWORD
_AllocateLocalPrinter(PPRINTER_INFO_2W pInfo2, PLOCAL_PORT pPort, PLOCAL_PRINT_PROCESSOR pPrintProcessor, PCWSTR pwszDatatype, PLOCAL_PRINTER* ppPrinter)
{
    PLOCAL_PRINTER pPrinter;

    pPrinter = DllAllocSplMem(sizeof(LOCAL_PRINTER));
    if (!pPrinter)
        return ERROR_NOT_ENOUGH_MEMORY;

    pPrinter->dwReferences = 1;
    InitializePrinterJobList(pPrinter);
    pPrinter->dwNotifyID = (DWORD)InterlockedIncrement(&_lNextNotifyID) - 1;
    pPrinter->pwszPrinterName = AllocSplStr(pInfo2->pPrinterName);
    pPrinter->pwszLocation = AllocSplStr(pInfo2->pLocation ? pInfo2->pLocation : L"");
    pPrinter->pwszPrinterDriver = AllocSplStr(pInfo2->pDriverName);
    pPrinter->pwszDescription = AllocSplStr(pInfo2->pComment ? pInfo2->pComment : L"");
    pPrinter->pwszDefaultDatatype = AllocSplStr(pwszDatatype);
    pPrinter->pDefaultDevMode = _CreatePrinterDevMode(pInfo2, pPort);
    pPrinter->dwAttributes = pInfo2->Attributes;
    pPrinter->dwStatus = 0;
    pPrinter->pPrintProcessor = pPrintProcessor;
    pPrinter->pPort = pPort;

    if (!pPrinter->pwszPrinterName || !pPrinter->pwszLocation || !pPrinter->pwszPrinterDriver ||
        !pPrinter->pwszDescription || !pPrinter->pwszDefaultDatatype || !pPrinter->pDefaultDevMode)
    {
        _FreeLocalPrinter(pPrinter);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    *ppPrinter = pPrinter;
    return ERROR_SUCCESS;
}

static DWORD
_CreatePrinterKey(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_2W pInfo2, PCWSTR pwszDatatype)
{
    DWORD dwErrorCode;

    ASSERT(!pPrinter->hPrinterKey);

    dwErrorCode = (DWORD)RegCreateKeyExW(hPrintersKey, pPrinter->pwszPrinterName, 0, NULL,
                                         REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &pPrinter->hPrinterKey, NULL);
    if (dwErrorCode != ERROR_SUCCESS)
        return dwErrorCode;

    dwErrorCode = _WritePrinterKey(pPrinter->hPrinterKey, pInfo2, pwszDatatype, pPrinter->pDefaultDevMode);

    if (dwErrorCode != ERROR_SUCCESS)
        RegDeleteTreeW(hPrintersKey, pPrinter->pwszPrinterName);

    return dwErrorCode;
}

static DWORD
_CreateLocalPrinter(PPRINTER_INFO_2W pInfo2, PLOCAL_PORT pPort, PLOCAL_PRINT_PROCESSOR pPrintProcessor, PCWSTR pwszDatatype)
{
    DWORD dwErrorCode;
    PLOCAL_PRINTER pPrinter;

    dwErrorCode = _AllocateLocalPrinter(pInfo2, pPort, pPrintProcessor, pwszDatatype, &pPrinter);
    if (dwErrorCode != ERROR_SUCCESS)
        return dwErrorCode;

    dwErrorCode = _CreatePrinterKey(pPrinter, pInfo2, pwszDatatype);
    if (dwErrorCode == ERROR_SUCCESS)
    {
        if (InsertElementSkiplist(&PrinterList, pPrinter))
        {
            pPrinter->bInPrinterList = TRUE;
        }
        else
        {
            RegDeleteTreeW(hPrintersKey, pPrinter->pwszPrinterName);
            dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        }
    }

    if (dwErrorCode != ERROR_SUCCESS)
    {
        _FreeLocalPrinter(pPrinter);
    }
    else
    {
        NotifyChange(PRINTER_CHANGE_ADD_PRINTER, pPrinter, NOTIFY_ALL_FIELDS, NULL, 0);
    }

    return dwErrorCode;
}

/**
 * Copies a printer registry tree into private zombie storage.  The copy lets
 * handles to a finalized printer retain private printer data after the same
 * printer name has been recreated.  PrinterListLock serializes the counter.
 */
static DWORD
_CreateZombiePrinterKeyCopy(PLOCAL_PRINTER pPrinter, PHKEY phZombieKey, PWSTR* ppwszKeyName)
{
    DWORD dwDisposition;
    DWORD dwErrorCode;
    DWORD i;
    HKEY hParentKey = NULL;
    HKEY hZombieKey = NULL;
    PWSTR pwszKeyNameCopy = NULL;
    WCHAR wszKeyName[32];

    *phZombieKey = NULL;
    *ppwszKeyName = NULL;

    dwErrorCode = (DWORD)RegCreateKeyExW(HKEY_LOCAL_MACHINE, wszDeletedPrintersKeyPath, 0, NULL,
                                         REG_OPTION_NON_VOLATILE, KEY_READ | KEY_WRITE, NULL, &hParentKey, NULL);
    if (dwErrorCode != ERROR_SUCCESS)
        return dwErrorCode;

    for (i = 0; i < 100; i++)
    {
        StringCchPrintfW(wszKeyName, _countof(wszKeyName), L"DeletedPrinter%08lx", ulNextDeletedPrinterKey++);
        dwErrorCode = (DWORD)RegCreateKeyExW(hParentKey, wszKeyName, 0, NULL,
                                             REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &hZombieKey, &dwDisposition);
        if (dwErrorCode != ERROR_SUCCESS)
            goto Cleanup;

        if (dwDisposition == REG_CREATED_NEW_KEY)
            break;

        RegCloseKey(hZombieKey);
        hZombieKey = NULL;
    }

    if (!hZombieKey)
    {
        dwErrorCode = ERROR_ALREADY_EXISTS;
        goto Cleanup;
    }

    dwErrorCode = (DWORD)RegCopyTreeW(pPrinter->hPrinterKey, NULL, hZombieKey);
    if (dwErrorCode != ERROR_SUCCESS)
        goto DeleteCopiedKey;

    pwszKeyNameCopy = AllocSplStr(wszKeyName);
    if (!pwszKeyNameCopy)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        goto DeleteCopiedKey;
    }

    *phZombieKey = hZombieKey;
    *ppwszKeyName = pwszKeyNameCopy;
    RegCloseKey(hParentKey);
    return ERROR_SUCCESS;

DeleteCopiedKey:
    RegDeleteTreeW(hParentKey, wszKeyName);

Cleanup:
    if (hZombieKey)
        RegCloseKey(hZombieKey);
    RegCloseKey(hParentKey);
    return dwErrorCode;
}

/**
 * Marks all jobs of a delete-pending printer and requests deletion of the
 * jobs that have no open job handle.  PrinterListLock must be held.  The
 * printing thread reclaims those jobs so that it never loses its job object
 * while it is still using it.
 */
static VOID
_RequestUnreferencedJobDeletionLocked(PLOCAL_PRINTER pPrinter)
{
    PLOCAL_JOB pJob;
    PSKIPLIST_NODE pNode;

    ASSERT(pPrinter->bDeletePending);

    for (pNode = pPrinter->JobList.Head.Next[0]; pNode; pNode = pNode->Next[0])
    {
        pJob = (PLOCAL_JOB)pNode->Element;
        InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_DELETING);
        if (!InterlockedCompareExchange(&pJob->dwJobHandleCount, 0, 0))
            InterlockedOr(&pJob->dwDeleteRequested, 1);
    }
}

/**
 * Finalizes a pending printer deletion while PrinterListLock is held.
 *
 * A printer whose deletion has been finalized disappears from the printer
 * namespace.  The object itself can stay alive as a zombie for handles that
 * were already open when the deletion completed.
 */
DWORD
FinalizeDeletePendingPrinterLocked(PLOCAL_PRINTER pPrinter, PBOOL pbReleaseListReference)
{
    DWORD dwErrorCode;
    HKEY hZombieKey = NULL;
    LONG lStatus;
    PVOID pRemoved;
    PWSTR pwszZombieKeyName = NULL;

    ASSERT(pPrinter->bDeletePending);
    ASSERT(!pPrinter->bDeleteFinalized);
    ASSERT(!pPrinter->pwszZombieKeyName);
    ASSERT(pbReleaseListReference);

    *pbReleaseListReference = FALSE;

    /* Copy the printer key before removing it.  Unlike the original key,
     * the copied key remains usable after the visible key is deleted and
     * does not become visible again through a same-named replacement. */
    dwErrorCode = _CreateZombiePrinterKeyCopy(pPrinter, &hZombieKey, &pwszZombieKeyName);
    if (dwErrorCode != ERROR_SUCCESS)
        return dwErrorCode;

    lStatus = RegDeleteTreeW(hPrintersKey, pPrinter->pwszPrinterName);
    if (lStatus != ERROR_SUCCESS && lStatus != ERROR_FILE_NOT_FOUND)
    {
        _DeleteZombiePrinterTree(pwszZombieKeyName);
        RegCloseKey(hZombieKey);
        DllFreeSplStr(pwszZombieKeyName);
        return (DWORD)lStatus;
    }

    RegCloseKey(pPrinter->hPrinterKey);
    pPrinter->hPrinterKey = hZombieKey;
    pPrinter->pwszZombieKeyName = pwszZombieKeyName;
    pPrinter->bDeleteFinalized = TRUE;

    if (pPrinter->bInPrinterList)
    {
        /* Hidden jobs may still be present while their printing threads are
         * being cancelled, but they no longer need the printer namespace.
         * Remove the object unconditionally; existing handles and jobs keep
         * the object itself alive through their references. */
        pRemoved = DeleteElementSkiplist(&PrinterList, pPrinter);
        ASSERT(pRemoved == pPrinter);
        if (pRemoved != pPrinter)
            return ERROR_INVALID_DATA;

        pPrinter->bInPrinterList = FALSE;
        *pbReleaseListReference = TRUE;
    }

    return ERROR_SUCCESS;
}

HANDLE WINAPI
LocalAddPrinter(LPWSTR pName, DWORD Level, LPBYTE pPrinter)
{
    DWORD dwErrorCode;
    HANDLE hPrinter = NULL;
    PCWSTR pwszDatatype = NULL;
    PLOCAL_PORT pPort = NULL;
    PLOCAL_PRINT_PROCESSOR pPrintProcessor = NULL;
    PPRINTER_INFO_2W pInfo2 = (PPRINTER_INFO_2W)pPrinter;

    TRACE("LocalAddPrinter(%S, %lu, %p)\n", pName, Level, pPrinter);

    if (pName && pName[0])
    {
        SetLastError(ERROR_INVALID_NAME);
        return NULL;
    }

    if (Level != 2)
    {
        SetLastError(ERROR_INVALID_LEVEL);
        return NULL;
    }

    if (!pInfo2)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    EnterCriticalSection(&PrinterListLock);
    dwErrorCode = _ValidateAddPrinterInfo(pInfo2, &pPort, &pPrintProcessor, &pwszDatatype);
    if (dwErrorCode == ERROR_SUCCESS)
    {
        ASSERT(pPort);
        ASSERT(pPrintProcessor);
        ASSERT(pwszDatatype);
        dwErrorCode = _CreateLocalPrinter(pInfo2, pPort, pPrintProcessor, pwszDatatype);
    }
    LeaveCriticalSection(&PrinterListLock);

    if (dwErrorCode == ERROR_SUCCESS && !LocalOpenPrinter(pInfo2->pPrinterName, &hPrinter, NULL))
        dwErrorCode = GetLastError();

    SetLastError(dwErrorCode);
    return hPrinter;
}

BOOL WINAPI
LocalDeletePrinter(HANDLE hPrinter)
{
    DWORD dwErrorCode;
    DWORD dwOldStatus;
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_PRINTER pPrinter;
    PLOCAL_PRINTER_HANDLE pPrinterHandle;
    BOOL bReleaseListReference = FALSE;

    TRACE("LocalDeletePrinter(%p)\n", hPrinter);

    if (!pHandle || pHandle->HandleType != HandleType_Printer)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    pPrinterHandle = (PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle;
    pPrinter = pPrinterHandle->pPrinter;

    EnterCriticalSection(&PrinterListLock);
    if (!pPrinter->bDeletePending)
    {
        dwOldStatus = pPrinter->dwStatus;
        pPrinter->bDeletePending = TRUE;
        pPrinter->dwStatus |= PRINTER_STATUS_PENDING_DELETION;

        /* Jobs without an open job handle disappear from the deleting
         * printer immediately.  Their printing threads reclaim the job
         * objects asynchronously, so the printer namespace never has to wait
         * for a thread that is still inside a print monitor. */
        _RequestUnreferencedJobDeletionLocked(pPrinter);

        if (!CountVisibleJobs(pPrinter))
        {
            dwErrorCode = FinalizeDeletePendingPrinterLocked(pPrinter, &bReleaseListReference);
            if (dwErrorCode != ERROR_SUCCESS)
            {
                pPrinter->bDeletePending = FALSE;
                pPrinter->dwStatus = dwOldStatus;
            }
        }
        else
        {
            dwErrorCode = ERROR_SUCCESS;
        }
    }
    else if (!pPrinter->bDeleteFinalized && !CountVisibleJobs(pPrinter))
    {
        dwErrorCode = FinalizeDeletePendingPrinterLocked(pPrinter, &bReleaseListReference);
    }
    else
    {
        dwErrorCode = ERROR_SUCCESS;
    }
    LeaveCriticalSection(&PrinterListLock);

    if (bReleaseListReference)
        ReleasePrinter(pPrinter);

Cleanup:
    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

VOID
BroadcastChange(PLOCAL_HANDLE pHandle)
{
    PLOCAL_PRINTER pPrinter;
    PSKIPLIST_NODE pNode;
    DWORD cchMachineName = 0;
    WCHAR wszMachineName[MAX_PATH] = {0}; // if not local, use Machine Name then Printer Name... pPrinter->pJob->pwszMachineName?

    EnterCriticalSection(&PrinterListLock);
    for (pNode = PrinterList.Head.Next[0]; pNode; pNode = pNode->Next[0])
    {
        pPrinter = (PLOCAL_PRINTER)pNode->Element;
        if (pPrinter->bDeleteFinalized)
            continue;

        StringCchCopyW( &wszMachineName[cchMachineName], sizeof(wszMachineName), pPrinter->pwszPrinterName );

        PostMessageW( HWND_BROADCAST, WM_DEVMODECHANGE, 0, (LPARAM)&wszMachineName );
    }
    LeaveCriticalSection(&PrinterListLock);
}

/**
 * @name _LocalEnumPrintersCheckName
 *
 * Checks the Name parameter supplied to a call to EnumPrinters.
 *
 * @param Flags
 * Flags parameter of EnumPrinters.
 *
 * @param Name
 * Name parameter of EnumPrinters to check.
 *
 * @param pwszComputerName
 * Pointer to a string able to hold 2 + MAX_COMPUTERNAME_LENGTH + 1 + 1 characters.
 * On return, it may contain a computer name to prepend in EnumPrinters depending on the case.
 *
 * @param pcchComputerName
 * If a string to prepend is returned, this pointer receives its length in characters.
 *
 * @return
 * ERROR_SUCCESS if processing in EnumPrinters can be continued.
 * ERROR_INVALID_NAME if the Name parameter is invalid for the given flags and this Print Provider.
 * Any other error code if GetComputerNameW fails. Error codes indicating failure should then be returned by EnumPrinters.
 */
static DWORD
_LocalEnumPrintersCheckName(DWORD Flags, PCWSTR Name, PWSTR pwszComputerName, PDWORD pcchComputerName)
{
    PCWSTR pName;
    PCWSTR pComputerName;

    // If there is no Name parameter to check, we can just continue in EnumPrinters.
    if (!Name)
        return ERROR_SUCCESS;

    // Check if Name does not begin with two backslashes (required for specifying Computer Names).
    if (Name[0] != L'\\' || Name[1] != L'\\')
    {
        if (Flags & PRINTER_ENUM_NAME)
        {
            // If PRINTER_ENUM_NAME is specified, any given Name parameter may only contain the
            // Print Provider Name or the local Computer Name.

            // Compare with the Print Provider Name.
            if (_wcsicmp(Name, wszPrintProviderInfo[0]) == 0)
                return ERROR_SUCCESS;

            // Dismiss anything else.
            return ERROR_INVALID_NAME;
        }
        else
        {
            // If PRINTER_ENUM_NAME is not specified, we just ignore anything that is not a Computer Name.
            return ERROR_SUCCESS;
        }
    }

    // Prepend the backslashes to the output computer name.
    pwszComputerName[0] = L'\\';
    pwszComputerName[1] = L'\\';

    // Get the local computer name for comparison.
    *pcchComputerName = MAX_COMPUTERNAME_LENGTH + 1;
    if (!GetComputerNameW(&pwszComputerName[2], pcchComputerName))
    {
        ERR("GetComputerNameW failed with error %lu!\n", GetLastError());
        return GetLastError();
    }

    // Add the leading slashes to the total length.
    *pcchComputerName += 2;

    // Compare both names.
    pComputerName = &pwszComputerName[2];
    pName = &Name[2];
    for (;;)
    {
        // Are we at the end of the local Computer Name string?
        if (!*pComputerName)
        {
            // Are we also at the end of the supplied Name parameter?
            // A terminating NUL character and a backslash are both treated as the end, but they are treated differently.
            if (!*pName)
            {
                // If both names match and Name ends with a NUL character, the computer name will be prepended in EnumPrinters.
                // Add a trailing backslash for that.
                pwszComputerName[(*pcchComputerName)++] = L'\\';
                pwszComputerName[*pcchComputerName] = 0;
                return ERROR_SUCCESS;
            }
            else if (*pName == L'\\')
            {
                if (Flags & PRINTER_ENUM_NAME)
                {
                    // If PRINTER_ENUM_NAME is specified and a Name parameter is given, it must be exactly the local
                    // Computer Name with two backslashes prepended. Anything else (like "\\COMPUTERNAME\") is dismissed.
                    return ERROR_INVALID_NAME;
                }
                else
                {
                    // If PRINTER_ENUM_NAME is not specified and a Name parameter is given, it may also end with a backslash.
                    // Only the Computer Name between the backslashes is checked then.
                    // This is largely undocumented, but verified by tests (see winspool_apitest).
                    // In this case, no computer name is prepended in EnumPrinters though.
                    *pwszComputerName = 0;
                    *pcchComputerName = 0;
                    return ERROR_SUCCESS;
                }
            }
        }

        // Compare both Computer Names case-insensitively and reject with ERROR_INVALID_NAME if they don't match.
        if (towlower(*pName) != towlower(*pComputerName))
            return ERROR_INVALID_NAME;

        pName++;
        pComputerName++;
    }
}

static DWORD
_DumpLevel1PrintProviderInformation(PBYTE pPrinterEnum, DWORD cbBuf, PDWORD pcbNeeded, PDWORD pcReturned)
{
    int i;

    // Count the needed bytes for Print Provider information.
    *pcbNeeded = sizeof(PRINTER_INFO_1W);

    for (i = 0; i < 3; i++)
        *pcbNeeded += (wcslen(wszPrintProviderInfo[i]) + 1) * sizeof(WCHAR);

    // Check if the supplied buffer is large enough.
    if (cbBuf < *pcbNeeded)
        return ERROR_INSUFFICIENT_BUFFER;

    // Copy over the Print Provider information.
    ((PPRINTER_INFO_1W)pPrinterEnum)->Flags = 0;
    PackStrings(wszPrintProviderInfo, pPrinterEnum, dwPrinterInfo1Offsets, &pPrinterEnum[*pcbNeeded]);
    *pcReturned = 1;

    return ERROR_SUCCESS;
}

static void
_LocalGetPrinterLevel0(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_STRESS* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    size_t cbName;
    PWSTR p, Allocation;
    PCWSTR pwszStrings[1];
    SYSTEM_INFO SystemInfo;

    // Calculate the string lengths.
    cbName = (cchComputerName + wcslen(pPrinter->pwszPrinterName) + 1) * sizeof(WCHAR);

    if (!ppPrinterInfo)
    {
        *pcbNeeded += sizeof(PRINTER_INFO_STRESS) + cbName;
        return;
    }

    // Set the general fields.
    ZeroMemory(*ppPrinterInfo, sizeof(PRINTER_INFO_STRESS));
    (*ppPrinterInfo)->cJobs = CountVisibleJobs(pPrinter);
    (*ppPrinterInfo)->dwGetVersion = GetVersion();
    (*ppPrinterInfo)->Status = pPrinter->dwStatus;

#if !DBG
    (*ppPrinterInfo)->fFreeBuild = 1;
#endif

    GetSystemInfo(&SystemInfo);
    (*ppPrinterInfo)->dwNumberOfProcessors = SystemInfo.dwNumberOfProcessors;
    (*ppPrinterInfo)->dwProcessorType = SystemInfo.dwProcessorType;
    (*ppPrinterInfo)->wProcessorArchitecture = SystemInfo.wProcessorArchitecture;
    (*ppPrinterInfo)->wProcessorLevel = SystemInfo.wProcessorLevel;

    // Copy the Printer Name.
    p = Allocation = DllAllocSplMem(cbName);
    pwszStrings[0] = Allocation;
    StringCbCopyExW(p, cbName, wszComputerName, &p, &cbName, 0);
    StringCbCopyExW(p, cbName, pPrinter->pwszPrinterName, &p, &cbName, 0);

    // Finally copy the structure and advance to the next one in the output buffer.
    *ppPrinterInfoEnd = PackStrings(pwszStrings, (PBYTE)(*ppPrinterInfo), dwPrinterInfo0Offsets, *ppPrinterInfoEnd);
    (*ppPrinterInfo)++;

    // Free the memory for temporary strings.
    DllFreeSplMem(Allocation);
}

static void
_LocalGetPrinterLevel1(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_1W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    const WCHAR wszComma[] = L",";

    size_t cbName;
    size_t cbComment;
    size_t cbDescription;
    PWSTR p, Allocation1, Allocation2;
    PCWSTR pwszStrings[3];

    // Calculate the string lengths.
    // Attention: pComment equals the "Description" registry value while pDescription is concatenated out of several strings.
    // On top of this, the computer name is prepended to the printer name if the user supplied the local computer name during the query.
    cbName = (cchComputerName + wcslen(pPrinter->pwszPrinterName) + 1) * sizeof(WCHAR);
    cbComment = (wcslen(pPrinter->pwszDescription) + 1) * sizeof(WCHAR);
    cbDescription = cbName + (wcslen(pPrinter->pwszPrinterDriver) + 1 + wcslen(pPrinter->pwszLocation) + 1) * sizeof(WCHAR);

    if (!ppPrinterInfo)
    {
        *pcbNeeded += sizeof(PRINTER_INFO_1W) + cbName + cbComment + cbDescription;
        return;
    }

    // Indicate that this is a Printer.
    (*ppPrinterInfo)->Flags = PRINTER_ENUM_ICON8;

    // Copy the Printer Name.
    p = Allocation1 = DllAllocSplMem(cbName);
    pwszStrings[0] = Allocation1;
    StringCbCopyExW(p, cbName, wszComputerName, &p, &cbName, 0);
    StringCbCopyExW(p, cbName, pPrinter->pwszPrinterName, &p, &cbName, 0);

    // Copy the Printer comment (equals the "Description" registry value).
    pwszStrings[1] = pPrinter->pwszDescription;

    // Copy the description, which for PRINTER_INFO_1W has the form "Name,Printer Driver,Location"
    p = Allocation2 = DllAllocSplMem(cbDescription);
    pwszStrings[2] = Allocation2;
    StringCbCopyExW(p, cbDescription, wszComputerName, &p, &cbDescription, 0);
    StringCbCopyExW(p, cbDescription, pPrinter->pwszPrinterName, &p, &cbDescription, 0);
    StringCbCopyExW(p, cbDescription, wszComma, &p, &cbDescription, 0);
    StringCbCopyExW(p, cbDescription, pPrinter->pwszPrinterDriver, &p, &cbDescription, 0);
    StringCbCopyExW(p, cbDescription, wszComma, &p, &cbDescription, 0);
    StringCbCopyExW(p, cbDescription, pPrinter->pwszLocation, &p, &cbDescription, 0);

    // Finally copy the structure and advance to the next one in the output buffer.
    *ppPrinterInfoEnd = PackStrings(pwszStrings, (PBYTE)(*ppPrinterInfo), dwPrinterInfo1Offsets, *ppPrinterInfoEnd);
    (*ppPrinterInfo)++;

    // Free the memory for temporary strings.
    DllFreeSplMem(Allocation1);
    DllFreeSplMem(Allocation2);
}

static void
_LocalGetPrinterLevel2(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_2W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    WCHAR wszEmpty[] = L"";

    size_t cbDevMode;
    size_t cbPrinterName;
    size_t cbShareName;
    size_t cbPortName;
    size_t cbDriverName;
    size_t cbComment;
    size_t cbLocation;
    size_t cbSepFile;
    size_t cbPrintProcessor;
    size_t cbDatatype;
    size_t cbParameters;
    PWSTR p, Allocation;
    PCWSTR pwszStrings[10];
    FIXME("LocalGetPrinterLevel2\n");
    // Calculate the string lengths.
    cbDevMode = pPrinter->pDefaultDevMode->dmSize + pPrinter->pDefaultDevMode->dmDriverExtra;
    cbPrinterName = (cchComputerName + wcslen(pPrinter->pwszPrinterName) + 1) * sizeof(WCHAR);

    if (!ppPrinterInfo)
    {
        // Attention: pComment equals the "Description" registry value.
        cbShareName = sizeof(wszEmpty);
        cbPortName = (wcslen(pPrinter->pPort->pwszName) + 1) * sizeof(WCHAR);
        cbDriverName = (wcslen(pPrinter->pwszPrinterDriver) + 1) * sizeof(WCHAR);
        cbComment = (wcslen(pPrinter->pwszDescription) + 1) * sizeof(WCHAR);
        cbLocation = (wcslen(pPrinter->pwszLocation) + 1) * sizeof(WCHAR);
        cbSepFile = sizeof(wszEmpty);
        cbPrintProcessor = (wcslen(pPrinter->pPrintProcessor->pwszName) + 1) * sizeof(WCHAR);
        cbDatatype = (wcslen(pPrinter->pwszDefaultDatatype) + 1) * sizeof(WCHAR);
        cbParameters = sizeof(wszEmpty);

        *pcbNeeded += sizeof(PRINTER_INFO_2W) + cbDevMode + cbPrinterName + cbShareName + cbPortName + cbDriverName + cbComment + cbLocation + cbSepFile + cbPrintProcessor + cbDatatype + cbParameters;
        FIXME("LocalGetPrinterLevel2 Needed %d\n",*pcbNeeded);
        return;
    }

    // Set the general fields.
    ZeroMemory(*ppPrinterInfo, sizeof(PRINTER_INFO_2W));
    (*ppPrinterInfo)->Attributes = pPrinter->dwAttributes;
    (*ppPrinterInfo)->cJobs = CountVisibleJobs(pPrinter);
    (*ppPrinterInfo)->Status = pPrinter->dwStatus;

    // Set the pDevMode field (and copy the DevMode).
    *ppPrinterInfoEnd -= cbDevMode;
    CopyMemory(*ppPrinterInfoEnd, pPrinter->pDefaultDevMode, cbDevMode);
    (*ppPrinterInfo)->pDevMode = (PDEVMODEW)(*ppPrinterInfoEnd);

    // Set the pPrinterName field.
    p = Allocation = DllAllocSplMem(cbPrinterName);
    pwszStrings[0] = Allocation;
    StringCbCopyExW(p, cbPrinterName, wszComputerName, &p, &cbPrinterName, 0);
    StringCbCopyExW(p, cbPrinterName, pPrinter->pwszPrinterName, &p, &cbPrinterName, 0);

    // Set the pShareName field.
    pwszStrings[1] = wszEmpty;

    // Set the pPortName field.
    pwszStrings[2] = pPrinter->pPort->pwszName;

    // Set the pDriverName field.
    pwszStrings[3] = pPrinter->pwszPrinterDriver;

    // Set the pComment field ((equals the "Description" registry value).
    pwszStrings[4] = pPrinter->pwszDescription;

    // Set the pLocation field.
    pwszStrings[5] = pPrinter->pwszLocation;

    // Set the pSepFile field.
    pwszStrings[6] = wszEmpty;

    // Set the pPrintProcessor field.
    pwszStrings[7] = pPrinter->pPrintProcessor->pwszName;

    // Set the pDatatype field.
    pwszStrings[8] = pPrinter->pwszDefaultDatatype;

    // Set the pParameters field.
    pwszStrings[9] = wszEmpty;

    // Finally copy the structure and advance to the next one in the output buffer.
    *ppPrinterInfoEnd = PackStrings(pwszStrings, (PBYTE)(*ppPrinterInfo), dwPrinterInfo2Offsets, *ppPrinterInfoEnd);
    (*ppPrinterInfo)++;

    // Free the memory for temporary strings.
    DllFreeSplMem(Allocation);
}

static void
_LocalGetPrinterLevel3(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_3* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    SECURITY_DESCRIPTOR SecurityDescriptor;
    DWORD cbSecurityDescriptor = 0;

    InitializeSecurityDescriptor(&SecurityDescriptor, SECURITY_DESCRIPTOR_REVISION);
    MakeSelfRelativeSD(&SecurityDescriptor, NULL, &cbSecurityDescriptor);

    if (!ppPrinterInfo)
    {
        *pcbNeeded += sizeof(PRINTER_INFO_3) + cbSecurityDescriptor;
        return;
    }

    FIXME("Return a valid security descriptor for PRINTER_INFO_3\n");

    // Set the pSecurityDescriptor field (and copy the Security Descriptor).
    *ppPrinterInfoEnd -= cbSecurityDescriptor;
    MakeSelfRelativeSD(&SecurityDescriptor, *ppPrinterInfoEnd, &cbSecurityDescriptor);
    (*ppPrinterInfo)->pSecurityDescriptor = (PSECURITY_DESCRIPTOR)(*ppPrinterInfoEnd);

    // Advance to the next structure.
    (*ppPrinterInfo)++;
}

static void
_LocalGetPrinterLevel4(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_4W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    size_t cbPrinterName;
    PWSTR p, Allocation;
    PCWSTR pwszStrings[1];

    // Calculate the string lengths.
    cbPrinterName = (cchComputerName + wcslen(pPrinter->pwszPrinterName) + 1) * sizeof(WCHAR);

    if (!ppPrinterInfo)
    {
        *pcbNeeded += sizeof(PRINTER_INFO_4W) + cbPrinterName;
        return;
    }

    // Set the general fields.
    (*ppPrinterInfo)->pServerName = NULL;
    (*ppPrinterInfo)->Attributes = pPrinter->dwAttributes;

    // Set the pPrinterName field.
    p = Allocation = DllAllocSplMem(cbPrinterName);
    pwszStrings[0] = Allocation;
    StringCbCopyExW(p, cbPrinterName, wszComputerName, &p, &cbPrinterName, 0);
    StringCbCopyExW(p, cbPrinterName, pPrinter->pwszPrinterName, &p, &cbPrinterName, 0);

    // Finally copy the structure and advance to the next one in the output buffer.
    *ppPrinterInfoEnd = PackStrings(pwszStrings, (PBYTE)(*ppPrinterInfo), dwPrinterInfo4Offsets, *ppPrinterInfoEnd);
    (*ppPrinterInfo)++;

    // Free the memory for temporary strings.
    DllFreeSplMem(Allocation);
}

static void
_LocalGetPrinterLevel5(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_5W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    size_t cbPrinterName;
    size_t cbPortName;
    PWSTR p, Allocation;
    PCWSTR pwszStrings[2];

    // Calculate the string lengths.
    cbPrinterName = (cchComputerName + wcslen(pPrinter->pwszPrinterName) + 1) * sizeof(WCHAR);

    if (!ppPrinterInfo)
    {
        cbPortName = (wcslen(pPrinter->pPort->pwszName) + 1) * sizeof(WCHAR);

        *pcbNeeded += sizeof(PRINTER_INFO_5W) + cbPrinterName + cbPortName;
        return;
    }

    // Set the general fields.
    (*ppPrinterInfo)->Attributes = pPrinter->dwAttributes;
    (*ppPrinterInfo)->DeviceNotSelectedTimeout = dwDeviceNotSelectedTimeout;
    (*ppPrinterInfo)->TransmissionRetryTimeout = dwTransmissionRetryTimeout;

    // Set the pPrinterName field.
    p = Allocation = DllAllocSplMem(cbPrinterName);
    pwszStrings[0] = Allocation;
    StringCbCopyExW(p, cbPrinterName, wszComputerName, &p, &cbPrinterName, 0);
    StringCbCopyExW(p, cbPrinterName, pPrinter->pwszPrinterName, &p, &cbPrinterName, 0);

    // Set the pPortName field.
    pwszStrings[1] = pPrinter->pPort->pwszName;

    // Finally copy the structure and advance to the next one in the output buffer.
    *ppPrinterInfoEnd = PackStrings(pwszStrings, (PBYTE)(*ppPrinterInfo), dwPrinterInfo5Offsets, *ppPrinterInfoEnd);
    (*ppPrinterInfo)++;

    // Free the memory for temporary strings.
    DllFreeSplMem(Allocation);
}

static void
_LocalGetPrinterLevel6(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_6* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    if (!ppPrinterInfo)
    {
        *pcbNeeded += sizeof(PRINTER_INFO_6);
        return;
    }

    // Set the general fields.
    (*ppPrinterInfo)->dwStatus = pPrinter->dwStatus;

    // Advance to the next structure.
    (*ppPrinterInfo)++;
}

static void
_LocalGetPrinterLevel7(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_7W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    if (!ppPrinterInfo)
    {
        *pcbNeeded += sizeof(PRINTER_INFO_7W);
        return;
    }

    FIXME("No Directory Support, returning DSPRINT_UNPUBLISH for PRINTER_INFO_7 all the time!\n");

    // Set the general fields.
    (*ppPrinterInfo)->dwAction = DSPRINT_UNPUBLISH;
    (*ppPrinterInfo)->pszObjectGUID = NULL;

    // Advance to the next structure.
    (*ppPrinterInfo)++;
}

static void
_LocalGetPrinterLevel8(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_8W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    DWORD cbDevMode;

    // Calculate the string lengths.
    cbDevMode = pPrinter->pDefaultDevMode->dmSize + pPrinter->pDefaultDevMode->dmDriverExtra;

    if (!ppPrinterInfo)
    {
        *pcbNeeded += sizeof(PRINTER_INFO_8W) + cbDevMode;
        return;
    }

    // Set the pDevMode field (and copy the DevMode).
    *ppPrinterInfoEnd -= cbDevMode;
    CopyMemory(*ppPrinterInfoEnd, pPrinter->pDefaultDevMode, cbDevMode);
    (*ppPrinterInfo)->pDevMode = (PDEVMODEW)(*ppPrinterInfoEnd);

    // Advance to the next structure.
    (*ppPrinterInfo)++;
}

static void
_LocalGetPrinterLevel9(PLOCAL_PRINTER pPrinter, PPRINTER_INFO_9W* ppPrinterInfo, PBYTE* ppPrinterInfoEnd, PDWORD pcbNeeded, DWORD cchComputerName, PCWSTR wszComputerName)
{
    DWORD cbDevMode;

    // Calculate the string lengths.
    cbDevMode = pPrinter->pDefaultDevMode->dmSize + pPrinter->pDefaultDevMode->dmDriverExtra;

    if (!ppPrinterInfo)
    {
        *pcbNeeded += sizeof(PRINTER_INFO_9W) + cbDevMode;
        return;
    }

    FIXME("Per-user settings are not yet implemented, returning the global DevMode for PRINTER_INFO_9!\n");

    // Set the pDevMode field (and copy the DevMode).
    *ppPrinterInfoEnd -= cbDevMode;
    CopyMemory(*ppPrinterInfoEnd, pPrinter->pDefaultDevMode, cbDevMode);
    (*ppPrinterInfo)->pDevMode = (PDEVMODEW)(*ppPrinterInfoEnd);

    // Advance to the next structure.
    (*ppPrinterInfo)++;
}

BOOL WINAPI
LocalEnumPrinters(DWORD Flags, LPWSTR Name, DWORD Level, LPBYTE pPrinterEnum, DWORD cbBuf, LPDWORD pcbNeeded, LPDWORD pcReturned)
{
    DWORD cchComputerName = 0;
    DWORD dwErrorCode;
    PBYTE pPrinterInfoEnd;
    PSKIPLIST_NODE pNode;
    WCHAR wszComputerName[2 + MAX_COMPUTERNAME_LENGTH + 1 + 1] = { 0 };
    PLOCAL_PRINTER pPrinter;

    FIXME("LocalEnumPrinters(%lu, %S, %lu, %p, %lu, %p, %p)\n", Flags, Name, Level, pPrinterEnum, cbBuf, pcbNeeded, pcReturned);

    // Do no sanity checks or assertions for pcbNeeded and pcReturned here.
    // This is verified and required by localspl_apitest!

    // Begin counting.
    *pcbNeeded = 0;
    *pcReturned = 0;

    /* TODO: enumerate the user's printer connections; there is no network print provider */
    if ((Flags & PRINTER_ENUM_CONNECTIONS || Flags & PRINTER_ENUM_REMOTE || Flags & PRINTER_ENUM_NETWORK) &&
        !(Flags & PRINTER_ENUM_LOCAL))
    {
        // If the flags for the Network Print Provider are given, bail out with ERROR_INVALID_NAME.
        // This is the internal way for a Print Provider to signal that it doesn't handle this request.
        dwErrorCode = ERROR_INVALID_NAME;
        goto Cleanup;
    }

    if (!(Flags & PRINTER_ENUM_LOCAL || Flags & PRINTER_ENUM_NAME))
    {
        // The Local Print Provider is the right destination for the request, but without any of these flags,
        // there is no information that can be returned.
        // So just signal a successful request.
        dwErrorCode = ERROR_SUCCESS;
        goto Cleanup;
    }

    if (Level > 7)
    {
        // The caller supplied an invalid level for EnumPrinters.
        SetLastError(ERROR_SUCCESS);
        return FALSE;
    }

    if (Level == 1 && Flags & PRINTER_ENUM_NAME && !Name)
    {
        // The caller wants information about this Print Provider.
        // spoolss packs this into an array of information about all Print Providers.
        dwErrorCode = _DumpLevel1PrintProviderInformation(pPrinterEnum, cbBuf, pcbNeeded, pcReturned);
        goto Cleanup;
    }

    // Check the supplied Name parameter (if any).
    // This may return a Computer Name string we later prepend to the output.
    dwErrorCode = _LocalEnumPrintersCheckName(Flags, Name, wszComputerName, &cchComputerName);
    if (dwErrorCode != ERROR_SUCCESS)
        goto Cleanup;

    EnterCriticalSection(&PrinterListLock);

    // Count the required buffer size and the number of printers.
    for (pNode = PrinterList.Head.Next[0]; pNode; pNode = pNode->Next[0])
    {
        pPrinter = (PLOCAL_PRINTER)pNode->Element;
        if (pPrinter->bDeleteFinalized)
            continue;

        // TODO: If PRINTER_ENUM_SHARED is given, add this Printer if it's shared instead of just ignoring it.
        if (Flags & PRINTER_ENUM_SHARED)
        {
            FIXME("Printer Sharing is not supported yet, returning no printers!\n");
            continue;
        }

        pfnGetPrinterLevels[Level](pPrinter, NULL, NULL, pcbNeeded, cchComputerName, wszComputerName);
    }

    // Check if the supplied buffer is large enough.
    if (cbBuf < *pcbNeeded)
    {
        LeaveCriticalSection(&PrinterListLock);
        dwErrorCode = ERROR_INSUFFICIENT_BUFFER;
        goto Cleanup;
    }

    // Copy over the Printer information.
    pPrinterInfoEnd = &pPrinterEnum[*pcbNeeded];
    SetLastError(ERROR_SUCCESS);

    for (pNode = PrinterList.Head.Next[0]; pNode; pNode = pNode->Next[0])
    {
        pPrinter = (PLOCAL_PRINTER)pNode->Element;
        if (pPrinter->bDeleteFinalized)
            continue;

        // TODO: If PRINTER_ENUM_SHARED is given, add this Printer if it's shared instead of just ignoring it.
        if (Flags & PRINTER_ENUM_SHARED)
            continue;

        pfnGetPrinterLevels[Level](pPrinter, &pPrinterEnum, &pPrinterInfoEnd, NULL, cchComputerName, wszComputerName);
        (*pcReturned)++;
    }

    LeaveCriticalSection(&PrinterListLock);
    return TRUE;

Cleanup:
    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

BOOL WINAPI
LocalGetPrinter(HANDLE hPrinter, DWORD Level, LPBYTE pPrinter, DWORD cbBuf, LPDWORD pcbNeeded)
{
    // We never prepend a Computer Name to the output, but need to provide an empty string,
    // because this variable is passed to StringCbCopyExW.
    const WCHAR wszDummyComputerName[] = L"";

    DWORD dwErrorCode;
    PBYTE pPrinterEnd;
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_PRINTER_HANDLE pPrinterHandle;

    TRACE("LocalGetPrinter(%p, %lu, %p, %lu, %p)\n", hPrinter, Level, pPrinter, cbBuf, pcbNeeded);

    // Sanity checks.
    if (!pHandle)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    // Check if this is a printer handle.
    if (pHandle->HandleType != HandleType_Printer)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    pPrinterHandle = (PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle;

    if (Level > 9)
    {
        // The caller supplied an invalid level for GetPrinter.
        dwErrorCode = ERROR_INVALID_LEVEL;
        goto Cleanup;
    }

    EnterCriticalSection(&PrinterListLock);

    // Count the required buffer size.
    *pcbNeeded = 0;
    pfnGetPrinterLevels[Level](pPrinterHandle->pPrinter, NULL, NULL, pcbNeeded, 0, wszDummyComputerName);

    // Check if the supplied buffer is large enough.
    if (cbBuf < *pcbNeeded)
    {
        LeaveCriticalSection(&PrinterListLock);
        dwErrorCode = ERROR_INSUFFICIENT_BUFFER;
        goto Cleanup;
    }

    // Copy over the Printer information.
    pPrinterEnd = &pPrinter[*pcbNeeded];
    pfnGetPrinterLevels[Level](pPrinterHandle->pPrinter, &pPrinter, &pPrinterEnd, NULL, 0, wszDummyComputerName);
    dwErrorCode = ERROR_SUCCESS;
    LeaveCriticalSection(&PrinterListLock);

Cleanup:
    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

static DWORD
_LocalOpenPortHandle(PWSTR pwszPortName, PHANDLE phPrinter)
{
    BOOL bReturnValue;
    DWORD dwErrorCode;
    HANDLE hPort;
    PLOCAL_HANDLE pHandle = NULL;
    PLOCAL_PORT pPort;
    PLOCAL_PORT_HANDLE pPortHandle = NULL;
    PLOCAL_PRINT_MONITOR pPrintMonitor;

    // Look for this port in our Print Monitor Port list.
    pPort = FindPort(pwszPortName);
    if (!pPort)
    {
        // The supplied port is unknown to all our Print Monitors.
        dwErrorCode = ERROR_INVALID_NAME;
        goto Failure;
    }

    pPrintMonitor = pPort->pPrintMonitor;

    // Call the monitor's OpenPort function.
    if (pPrintMonitor->bIsLevel2)
        bReturnValue = ((PMONITOR2)pPrintMonitor->pMonitor)->pfnOpenPort(pPrintMonitor->hMonitor, pwszPortName, &hPort);
    else
        bReturnValue = ((LPMONITOREX)pPrintMonitor->pMonitor)->Monitor.pfnOpenPort(pwszPortName, &hPort);

    if (!bReturnValue)
    {
        // The OpenPort function failed. Return its last error.
        dwErrorCode = GetLastError();
        goto Failure;
    }

    // Create a new generic handle.
    pHandle = DllAllocSplMem(sizeof(LOCAL_HANDLE));
    if (!pHandle)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed!\n");
        goto Failure;
    }

    // Create a new LOCAL_PORT_HANDLE.
    pPortHandle = DllAllocSplMem(sizeof(LOCAL_PORT_HANDLE));
    if (!pPortHandle)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed!\n");
        goto Failure;
    }

    pPortHandle->hPort = hPort;
    pPortHandle->pPort = pPort;

    // Make the generic handle a Port handle.
    pHandle->HandleType = HandleType_Port;
    pHandle->pSpecificHandle = pPortHandle;

    // Return it.
    *phPrinter = (HANDLE)pHandle;
    return ERROR_SUCCESS;

Failure:
    if (pHandle)
        DllFreeSplMem(pHandle);

    if (pPortHandle)
        DllFreeSplMem(pPortHandle);

    return dwErrorCode;
}

static DWORD
_LocalOpenPrinterHandle(PWSTR pwszPrinterName, PWSTR pwszJobParameter, PHANDLE phPrinter, PPRINTER_DEFAULTSW pDefault)
{
    DWORD dwErrorCode;
    DWORD dwJobID;
    PLOCAL_HANDLE pHandle = NULL;
    PLOCAL_JOB pJob;
    PLOCAL_PRINTER pPrinter = NULL;
    PLOCAL_PRINTER_HANDLE pPrinterHandle = NULL;
    WCHAR wszFullPath[MAX_PATH];
    BOOL bPrinterReferenced = FALSE;

    EnterCriticalSection(&PrinterListLock);
    pPrinter = LookupElementSkiplist(&PrinterList, &pwszPrinterName, NULL);
    if (pPrinter)
    {
        if (!pPrinter->bDeleteFinalized)
        {
            ReferencePrinter(pPrinter);
            bPrinterReferenced = TRUE;
        }
        else
        {
            pPrinter = NULL;
        }
    }

    if (!pPrinter)
    {
        // The printer does not exist.
        dwErrorCode = ERROR_INVALID_NAME;
        goto Failure;
    }

    // Create a new generic handle.
    pHandle = DllAllocSplMem(sizeof(LOCAL_HANDLE));
    if (!pHandle)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed!\n");
        goto Failure;
    }

    // Create a new LOCAL_PRINTER_HANDLE.
    pPrinterHandle = DllAllocSplMem(sizeof(LOCAL_PRINTER_HANDLE));
    if (!pPrinterHandle)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed!\n");
        goto Failure;
    }

    pPrinterHandle->hSPLFile = INVALID_HANDLE_VALUE;
    pPrinterHandle->pPrinter = pPrinter;
    pPrinterHandle->DesiredAccess = pDefault ? pDefault->DesiredAccess : PRINTER_ACCESS_USE;

    // Check if a datatype was given.
    if (pDefault && pDefault->pDatatype)
    {
        // Use the datatype if it's valid.
        if (!FindDatatype(pPrinter->pPrintProcessor, pDefault->pDatatype))
        {
            dwErrorCode = ERROR_INVALID_DATATYPE;
            goto Failure;
        }

        pPrinterHandle->pwszDatatype = AllocSplStr(pDefault->pDatatype);
    }
    else
    {
        // Use the default datatype.
        pPrinterHandle->pwszDatatype = AllocSplStr(pPrinter->pwszDefaultDatatype);
    }

    // Check if a DevMode was given, otherwise use the default.
    if (pDefault && pDefault->pDevMode)
        pPrinterHandle->pDevMode = DuplicateDevMode(pDefault->pDevMode);
    else
        pPrinterHandle->pDevMode = DuplicateDevMode(pPrinter->pDefaultDevMode);

    // Check if the caller wants a handle to an existing Print Job.
    if (pwszJobParameter)
    {
        // The "Job " string has to follow now.
        if (wcsncmp(pwszJobParameter, L"Job ", 4) != 0)
        {
            dwErrorCode = ERROR_INVALID_NAME;
            goto Failure;
        }

        // Skip the "Job " string.
        pwszJobParameter += 4;

        // Skip even more whitespace.
        while (*pwszJobParameter == ' ')
            ++pwszJobParameter;

        // Finally extract the desired Job ID.
        dwJobID = wcstoul(pwszJobParameter, NULL, 10);
        if (!IS_VALID_JOB_ID(dwJobID))
        {
            // The user supplied an invalid Job ID.
            dwErrorCode = ERROR_INVALID_NAME;
            goto Failure;
        }

        // Look for this job in the Global Job List.
        pJob = LookupElementSkiplist(&GlobalJobList, &dwJobID, NULL);
        if (!pJob || pJob->pPrinter != pPrinter || IsJobHiddenForDeletion(pJob))
        {
            // The user supplied a non-existing Job ID, a hidden deleting job,
            // or a Job ID that does not belong to the supplied printer name.
            dwErrorCode = ERROR_INVALID_PRINTER_NAME;
            goto Failure;
        }

        // Try to open its SPL file.
        GetJobFilePath(L"SPL", dwJobID, wszFullPath);
        pPrinterHandle->hSPLFile = CreateFileW(wszFullPath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (pPrinterHandle->hSPLFile == INVALID_HANDLE_VALUE)
        {
            dwErrorCode = GetLastError();
            ERR("CreateFileW failed with error %lu for \"%S\"!\n", dwErrorCode, wszFullPath);
            goto Failure;
        }

        // Associate the job to our Printer Handle, but don't set bStartedDoc.
        // This prevents the caller from doing further StartDocPrinter, WritePrinter, etc. calls on it.
        pPrinterHandle->pJob = pJob;

        /* PrinterListLock is held for the whole open operation, so a
         * concurrent DeletePrinter either sees this handle or finalizes the
         * printer before the lookup above. */
        if (pPrinter->bDeleteFinalized)
        {
            dwErrorCode = ERROR_INVALID_NAME;
            goto Failure;
        }
        pPrinter->dwOpenJobHandles++;
        InterlockedIncrement(&pJob->dwJobHandleCount);
        ReferenceJob(pJob);
        pPrinterHandle->bJobHandle = TRUE;
    }

    // Make the generic handle a Printer handle.
    pHandle->HandleType = HandleType_Printer;
    pHandle->pSpecificHandle = pPrinterHandle;

    // Return it.
    *phPrinter = (HANDLE)pHandle;
    LeaveCriticalSection(&PrinterListLock);
    return ERROR_SUCCESS;

Failure:
    LeaveCriticalSection(&PrinterListLock);

    if (pHandle)
        DllFreeSplMem(pHandle);

    if (pPrinterHandle)
    {
        if (pPrinterHandle->hSPLFile != INVALID_HANDLE_VALUE)
            CloseHandle(pPrinterHandle->hSPLFile);

        if (pPrinterHandle->pwszDatatype)
            DllFreeSplStr(pPrinterHandle->pwszDatatype);

        if (pPrinterHandle->pDevMode)
            DllFreeSplMem(pPrinterHandle->pDevMode);

        DllFreeSplMem(pPrinterHandle);
    }

    if (bPrinterReferenced)
        ReleasePrinter(pPrinter);

    return dwErrorCode;
}

static DWORD
_LocalOpenPrintServerHandle(PHANDLE phPrinter)
{
    PLOCAL_HANDLE pHandle;

    // Create a new generic handle.
    pHandle = DllAllocSplMem(sizeof(LOCAL_HANDLE));
    if (!pHandle)
    {
        ERR("DllAllocSplMem failed!\n");
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    // Make the generic handle a Print Server handle.
    pHandle->HandleType = HandleType_PrintServer;
    pHandle->pSpecificHandle = NULL;

    // Return it.
    *phPrinter = (HANDLE)pHandle;
    return ERROR_SUCCESS;
}

static DWORD
_LocalOpenXcvHandle(PWSTR pwszParameter, PHANDLE phPrinter, PPRINTER_DEFAULTSW pDefault)
{
    BOOL bReturnValue;
    DWORD dwErrorCode;
    HANDLE hXcv;
    PLOCAL_HANDLE pHandle = NULL;
    PLOCAL_PORT pPort;
    PLOCAL_PRINT_MONITOR pPrintMonitor;
    PLOCAL_XCV_HANDLE pXcvHandle = NULL;
    ACCESS_MASK GrantedAccess;

    // Skip the "Xcv" string.
    pwszParameter += 3;

    // Is XcvMonitor or XcvPort requested?
    if (wcsncmp(pwszParameter, L"Monitor ", 8) == 0)
    {
        // Skip the "Monitor " string.
        pwszParameter += 8;

        // Look for this monitor in our Print Monitor list.
        pPrintMonitor = FindPrintMonitor(pwszParameter);
        if (!pPrintMonitor)
        {
            // The caller supplied a non-existing Monitor name.
            dwErrorCode = ERROR_INVALID_NAME;
            ERR("OpenXcvHandle failed on Monitor name! %lu\n", dwErrorCode);
            goto Failure;
        }
    }
    else if (wcsncmp(pwszParameter, L"Port ", 5) == 0)
    {
        // Skip the "Port " string.
        pwszParameter += 5;

        // Look for this port in our Print Monitor Port list.
        pPort = FindPort(pwszParameter);
        if (!pPort)
        {
            // The supplied port is unknown to all our Print Monitors.
            dwErrorCode = ERROR_INVALID_NAME;
            ERR("OpenXcvHandle failed on Port name! %lu\n", dwErrorCode);
            goto Failure;
        }

        pPrintMonitor = pPort->pPrintMonitor;
    }
    else
    {
        dwErrorCode = ERROR_INVALID_NAME;
        ERR("OpenXcvHandle failed on bad name! %lu\n", dwErrorCode);
        goto Failure;
    }

    GrantedAccess = pDefault ? pDefault->DesiredAccess : SERVER_EXECUTE;

    // Call the monitor's XcvOpenPort function.
    if (pPrintMonitor->bIsLevel2)
        bReturnValue = ((PMONITOR2)pPrintMonitor->pMonitor)->pfnXcvOpenPort(pPrintMonitor->hMonitor, pwszParameter, GrantedAccess, &hXcv);
    else
        bReturnValue = ((LPMONITOREX)pPrintMonitor->pMonitor)->Monitor.pfnXcvOpenPort(pwszParameter, GrantedAccess, &hXcv);

    if (!bReturnValue)
    {
        // The XcvOpenPort function failed. Return its last error.
        dwErrorCode = GetLastError();
        ERR("XcvOpenPort function failed! %lu\n", dwErrorCode);
        goto Failure;
    }

    // Create a new generic handle.
    pHandle = DllAllocSplMem(sizeof(LOCAL_HANDLE));
    if (!pHandle)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed!\n");
        goto Failure;
    }

    // Create a new LOCAL_XCV_HANDLE.
    pXcvHandle = DllAllocSplMem(sizeof(LOCAL_XCV_HANDLE));
    if (!pXcvHandle)
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("DllAllocSplMem failed!\n");
        goto Failure;
    }

    pXcvHandle->hXcv = hXcv;
    pXcvHandle->pPrintMonitor = pPrintMonitor;

    // Make the generic handle a Xcv handle.
    pHandle->HandleType = HandleType_Xcv;
    pHandle->pSpecificHandle = pXcvHandle;

    // Return it.
    *phPrinter = (HANDLE)pHandle;
    ERR("OpenXcvHandle Success! %p\n", pXcvHandle);
    return ERROR_SUCCESS;

Failure:
    if (pHandle)
        DllFreeSplMem(pHandle);

    if (pXcvHandle)
        DllFreeSplMem(pXcvHandle);

    return dwErrorCode;
}

//
// Dead API
//
DWORD WINAPI
LocalPrinterMessageBox(HANDLE hPrinter, DWORD Error, HWND hWnd, LPWSTR pText, LPWSTR pCaption, DWORD dwType)
{
    SetLastError(ERROR_INVALID_HANDLE); // Yes....
    return 0;
}

BOOL WINAPI
LocalOpenPrinter(PWSTR lpPrinterName, HANDLE* phPrinter, PPRINTER_DEFAULTSW pDefault)
{
    DWORD cchComputerName;
    DWORD cchFirstParameter;
    DWORD dwErrorCode;
    PWSTR p = lpPrinterName;
    PWSTR pwszFirstParameter = NULL;
    PWSTR pwszSecondParameter;
    WCHAR wszComputerName[MAX_COMPUTERNAME_LENGTH + 1];

    TRACE("LocalOpenPrinter(%S, %p, %p)\n", lpPrinterName, phPrinter, pDefault);

    ASSERT(phPrinter);
    *phPrinter = NULL;

    if (!lpPrinterName)
    {
        // The caller wants a Print Server handle and provided a NULL string.
        dwErrorCode = _LocalOpenPrintServerHandle(phPrinter);
        goto Cleanup;
    }

    // Skip any server name in the first parameter.
    // Does lpPrinterName begin with two backslashes to indicate a server name?
    if (lpPrinterName[0] == L'\\' && lpPrinterName[1] == L'\\')
    {
        // Skip these two backslashes.
        lpPrinterName += 2;

        // Look for the terminating null character or closing backslash.
        p = lpPrinterName;
        while (*p != L'\0' && *p != L'\\')
            p++;

        // Get the local computer name for comparison.
        cchComputerName = _countof(wszComputerName);
        if (!GetComputerNameW(wszComputerName, &cchComputerName))
        {
            dwErrorCode = GetLastError();
            ERR("GetComputerNameW failed with error %lu!\n", dwErrorCode);
            goto Cleanup;
        }

        // Now compare this string excerpt with the local computer name.
        // The input parameter may not be writable, so we can't null-terminate the input string at this point.
        // This print provider only supports local printers, so both strings have to match.
        if (p - lpPrinterName != cchComputerName || _wcsnicmp(lpPrinterName, wszComputerName, cchComputerName) != 0)
        {
            dwErrorCode = ERROR_INVALID_NAME;
            goto Cleanup;
        }

        // If lpPrinterName is only "\\COMPUTERNAME" with nothing more, the caller wants a handle to the local Print Server.
        if (!*p)
        {
            // The caller wants a Print Server handle and provided a string like:
            //    "\\COMPUTERNAME"
            dwErrorCode = _LocalOpenPrintServerHandle(phPrinter);
            goto Cleanup;
        }

        // We have checked the server name and don't need it anymore.
        lpPrinterName = p + 1;
    }

    // Look for a comma. If it exists, it indicates the end of the first parameter.
    pwszSecondParameter = wcschr(lpPrinterName, L',');
    if (pwszSecondParameter)
        cchFirstParameter = pwszSecondParameter - p;
    else
        cchFirstParameter = wcslen(lpPrinterName);

    // We must have at least one parameter.
    if (!cchFirstParameter && !pwszSecondParameter)
    {
        dwErrorCode = ERROR_INVALID_NAME;
        goto Cleanup;
    }

    // Do we have a first parameter?
    if (cchFirstParameter)
    {
        // Yes, extract it.
        // No null-termination is necessary here, because DllAllocSplMem returns a zero-initialized buffer.
        pwszFirstParameter = DllAllocSplMem((cchFirstParameter + 1) * sizeof(WCHAR));
        CopyMemory(pwszFirstParameter, lpPrinterName, cchFirstParameter * sizeof(WCHAR));
    }

    // Do we have a second parameter?
    if (pwszSecondParameter)
    {
        // Yes, skip the comma at the beginning.
        ++pwszSecondParameter;

        // Skip whitespace as well.
        while (*pwszSecondParameter == L' ')
            ++pwszSecondParameter;
    }

    // Now we can finally check the type of handle actually requested.
    if (pwszFirstParameter && pwszSecondParameter && wcsncmp(pwszSecondParameter, L"Port", 4) == 0)
    {
        // The caller wants a port handle and provided a string like:
        //    "LPT1:, Port"
        //    "\\COMPUTERNAME\LPT1:, Port"
        dwErrorCode = _LocalOpenPortHandle(pwszFirstParameter, phPrinter);
    }
    else if (!pwszFirstParameter && pwszSecondParameter && wcsncmp(pwszSecondParameter, L"Xcv", 3) == 0)
    {
        // The caller wants an Xcv handle and provided a string like:
        //    ", XcvMonitor Local Port"
        //    "\\COMPUTERNAME\, XcvMonitor Local Port"
        //    ", XcvPort LPT1:"
        //    "\\COMPUTERNAME\, XcvPort LPT1:"
        FIXME("OpenXcvHandle : %S\n",pwszSecondParameter);
        dwErrorCode = _LocalOpenXcvHandle(pwszSecondParameter, phPrinter, pDefault);
    }
    else
    {
        // The caller wants a Printer or Printer Job handle and provided a string like:
        //    "HP DeskJet"
        //    "\\COMPUTERNAME\HP DeskJet"
        //    "HP DeskJet, Job 5"
        //    "\\COMPUTERNAME\HP DeskJet, Job 5"
        dwErrorCode = _LocalOpenPrinterHandle(pwszFirstParameter, pwszSecondParameter, phPrinter, pDefault);
    }

Cleanup:
    if (pwszFirstParameter)
        DllFreeSplMem(pwszFirstParameter);

    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

BOOL WINAPI
LocalReadPrinter(HANDLE hPrinter, PVOID pBuf, DWORD cbBuf, PDWORD pNoBytesRead)
{
    BOOL bReturnValue;
    DWORD dwErrorCode;
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_PORT_HANDLE pPortHandle;
    PLOCAL_PRINTER_HANDLE pPrinterHandle;

    TRACE("LocalReadPrinter(%p, %p, %lu, %p)\n", hPrinter, pBuf, cbBuf, pNoBytesRead);

    // Sanity checks.
    if (!pHandle)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    // Port handles are an entirely different thing.
    if (pHandle->HandleType == HandleType_Port)
    {
        pPortHandle = (PLOCAL_PORT_HANDLE)pHandle->pSpecificHandle;

        // Call the monitor's ReadPort function.
        if (pPortHandle->pPort->pPrintMonitor->bIsLevel2)
            bReturnValue = ((PMONITOR2)pPortHandle->pPort->pPrintMonitor->pMonitor)->pfnReadPort(pPortHandle->hPort, pBuf, cbBuf, pNoBytesRead);
        else
            bReturnValue = ((LPMONITOREX)pPortHandle->pPort->pPrintMonitor->pMonitor)->Monitor.pfnReadPort(pPortHandle->hPort, pBuf, cbBuf, pNoBytesRead);

        if (!bReturnValue)
        {
            // The ReadPort function failed. Return its last error.
            dwErrorCode = GetLastError();
            goto Cleanup;
        }

        // We were successful!
        dwErrorCode = ERROR_SUCCESS;
        goto Cleanup;
    }

    // The remaining function deals with Printer handles only.
    if (pHandle->HandleType != HandleType_Printer)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    pPrinterHandle = (PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle;

    // ReadPrinter needs an opened SPL file to work.
    // This only works if a Printer Job Handle was requested in OpenPrinter.
    if (pPrinterHandle->hSPLFile == INVALID_HANDLE_VALUE)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    // Pass the parameters to ReadFile.
    if (!ReadFile(pPrinterHandle->hSPLFile, pBuf, cbBuf, pNoBytesRead, NULL))
    {
        dwErrorCode = GetLastError();
        ERR("ReadFile failed with error %lu!\n", dwErrorCode);
        goto Cleanup;
    }

    dwErrorCode = ERROR_SUCCESS;

Cleanup:
    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

static VOID
_LocalDiscardStartedDoc(PLOCAL_PRINTER_HANDLE pPrinterHandle)
{
    ASSERT(pPrinterHandle->bStartedDoc);
    ASSERT(pPrinterHandle->pJob);

    if (pPrinterHandle->hSPLFile != INVALID_HANDLE_VALUE)
    {
        CloseHandle(pPrinterHandle->hSPLFile);
        pPrinterHandle->hSPLFile = INVALID_HANDLE_VALUE;
    }

    RemoveJob(pPrinterHandle->pJob);
    ReleaseJob(pPrinterHandle->pJob);
    pPrinterHandle->pJob = NULL;
    pPrinterHandle->bStartedDoc = FALSE;
}

DWORD WINAPI
LocalStartDocPrinter(HANDLE hPrinter, DWORD Level, PBYTE pDocInfo)
{
    BOOL bCreatedJob = FALSE;
    BOOL bReturnValue;
    DWORD dwErrorCode;
    DWORD dwReturnValue = 0;
    PDOC_INFO_1W pDocInfo1 = (PDOC_INFO_1W)pDocInfo;
    PLOCAL_JOB pJob;
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_PORT_HANDLE pPortHandle;
    PLOCAL_PRINTER_HANDLE pPrinterHandle;
    WCHAR wszFullPath[MAX_PATH];

    TRACE("LocalStartDocPrinter(%p, %lu, %p)\n", hPrinter, Level, pDocInfo);

    // Sanity checks.
    if (!pHandle)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    // Port handles are an entirely different thing.
    if (pHandle->HandleType == HandleType_Port)
    {
        pPortHandle = (PLOCAL_PORT_HANDLE)pHandle->pSpecificHandle;

        // This call should come from a Print Processor and the job this port is going to print was assigned to us before opening the Print Processor.
        // Claim it exclusively for this port handle.
        EnterCriticalSection(&PrinterListLock);
        pJob = pPortHandle->pPort->pNextJobToProcess;
        pPortHandle->pPort->pNextJobToProcess = NULL;
        LeaveCriticalSection(&PrinterListLock);
        ASSERT(pJob);

        // Call the monitor's StartDocPort function.
        if (pPortHandle->pPort->pPrintMonitor->bIsLevel2)
            bReturnValue = ((PMONITOR2)pPortHandle->pPort->pPrintMonitor->pMonitor)->pfnStartDocPort(pPortHandle->hPort, pJob->pPrinter->pwszPrinterName, pJob->dwJobID, Level, pDocInfo);
        else
            bReturnValue = ((LPMONITOREX)pPortHandle->pPort->pPrintMonitor->pMonitor)->Monitor.pfnStartDocPort(pPortHandle->hPort, pJob->pPrinter->pwszPrinterName, pJob->dwJobID, Level, pDocInfo);

        if (!bReturnValue)
        {
            // The StartDocPort function failed. Return its last error.
            dwErrorCode = GetLastError();
            goto Cleanup;
        }

        // We were successful!
        dwErrorCode = ERROR_SUCCESS;
        dwReturnValue = pJob->dwJobID;
        goto Cleanup;
    }

    // The remaining function deals with Printer handles only.
    if (pHandle->HandleType != HandleType_Printer)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    if (!pDocInfo1)
    {
        dwErrorCode = ERROR_INVALID_PARAMETER;
        goto Cleanup;
    }

    pPrinterHandle = (PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle;

    // pJob may already be occupied if this is a Print Job handle. In this case, StartDocPrinter has to fail.
    if (pPrinterHandle->pJob)
    {
        dwErrorCode = ERROR_INVALID_PARAMETER;
        goto Cleanup;
    }

    // Check the validity of the datatype if we got one.
    if (pDocInfo1->pDatatype && !FindDatatype(pPrinterHandle->pPrinter->pPrintProcessor, pDocInfo1->pDatatype))
    {
        dwErrorCode = ERROR_INVALID_DATATYPE;
        goto Cleanup;
    }

    // Check if this is the right document information level.
    if (Level != 1)
    {
        dwErrorCode = ERROR_INVALID_LEVEL;
        goto Cleanup;
    }

    /* An explicit output file is validated now, not when the job reaches the
     * port: Windows 11 refuses a job to an unwritable destination right here
     * with ERROR_PATH_NOT_FOUND, and the caller must not be left believing in
     * a print that can never appear. The destination is unwritable when its
     * parent directory does not exist or when the target itself is a
     * directory. */
    if (pDocInfo1->pOutputFile)
    {
        DWORD dwAttr;
        WCHAR wszParent[MAX_PATH];
        PWSTR pwszSlash;

        if (wcslen(pDocInfo1->pOutputFile) < MAX_PATH)
        {
            wcscpy(wszParent, pDocInfo1->pOutputFile);
            pwszSlash = wcsrchr(wszParent, L'\\');
            if (pwszSlash && pwszSlash != wszParent)
            {
                *pwszSlash = 0;
                dwAttr = GetFileAttributesW(wszParent);
                if (dwAttr == INVALID_FILE_ATTRIBUTES || !(dwAttr & FILE_ATTRIBUTE_DIRECTORY))
                {
                    dwErrorCode = ERROR_PATH_NOT_FOUND;
                    goto Cleanup;
                }
            }

            dwAttr = GetFileAttributesW(pDocInfo1->pOutputFile);
            if (dwAttr != INVALID_FILE_ATTRIBUTES && (dwAttr & FILE_ATTRIBUTE_DIRECTORY))
            {
                dwErrorCode = ERROR_PATH_NOT_FOUND;
                goto Cleanup;
            }
        }
    }

    // All requirements are met - create a new job.
    dwErrorCode = CreateJob(pPrinterHandle);
    if (dwErrorCode != ERROR_SUCCESS)
        goto Cleanup;

    bCreatedJob = TRUE;

    // Use any given datatype.
    if (pDocInfo1->pDatatype && !ReallocSplStr(&pPrinterHandle->pJob->pwszDatatype, pDocInfo1->pDatatype))
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("ReallocSplStr failed, last error is %lu!\n", GetLastError());
        goto Cleanup;
    }

    // Use any given document name.
    if (pDocInfo1->pDocName && !ReallocSplStr(&pPrinterHandle->pJob->pwszDocumentName, pDocInfo1->pDocName))
    {
        dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
        ERR("ReallocSplStr failed, last error is %lu!\n", GetLastError());
        goto Cleanup;
    }

    if (pDocInfo1->pOutputFile)
    {
        pPrinterHandle->pJob->pwszOutputFile = AllocSplStr(pDocInfo1->pOutputFile);
        if (!pPrinterHandle->pJob->pwszOutputFile)
        {
            dwErrorCode = ERROR_NOT_ENOUGH_MEMORY;
            ERR("AllocSplStr failed!\n");
            goto Cleanup;
        }
    }

    ASSERT(pPrinterHandle->hSPLFile == INVALID_HANDLE_VALUE);
    GetJobFilePath(L"SPL", pPrinterHandle->pJob->dwJobID, wszFullPath);
    pPrinterHandle->hSPLFile = CreateFileW(wszFullPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (pPrinterHandle->hSPLFile == INVALID_HANDLE_VALUE)
    {
        dwErrorCode = GetLastError();
        ERR("CreateFileW failed with error %lu for \"%S\"!\n", dwErrorCode, wszFullPath);
        goto Cleanup;
    }

    NotifyChange(PRINTER_CHANGE_ADD_JOB | PRINTER_CHANGE_SET_PRINTER, pPrinterHandle->pPrinter, NOTIFY_JOB_COUNT, pPrinterHandle->pJob, NOTIFY_ALL_FIELDS);

    // We were successful!
    dwErrorCode = ERROR_SUCCESS;
    dwReturnValue = pPrinterHandle->pJob->dwJobID;

Cleanup:
    if (dwErrorCode != ERROR_SUCCESS && bCreatedJob)
        _LocalDiscardStartedDoc(pPrinterHandle);

    SetLastError(dwErrorCode);
    return dwReturnValue;
}

BOOL WINAPI
LocalStartPagePrinter(HANDLE hPrinter)
{
    DWORD dwErrorCode;
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_PRINTER_HANDLE pPrinterHandle;

    TRACE("LocalStartPagePrinter(%p)\n", hPrinter);

    // Sanity checks.
    if (!pHandle || pHandle->HandleType != HandleType_Printer)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    pPrinterHandle = (PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle;

    // We require StartDocPrinter or AddJob to be called first.
    if (!pPrinterHandle->bStartedDoc)
    {
        dwErrorCode = ERROR_SPL_NO_STARTDOC;
        goto Cleanup;
    }

    // Increase the page count.
    ++pPrinterHandle->pJob->dwTotalPages;
    dwErrorCode = ERROR_SUCCESS;

Cleanup:
    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

BOOL WINAPI
LocalWritePrinter(HANDLE hPrinter, PVOID pBuf, DWORD cbBuf, PDWORD pcWritten)
{
    BOOL bReturnValue;
    DWORD dwErrorCode;
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_PORT_HANDLE pPortHandle;
    PLOCAL_PRINTER_HANDLE pPrinterHandle;

    TRACE("LocalWritePrinter(%p, %p, %lu, %p)\n", hPrinter, pBuf, cbBuf, pcWritten);

    // Sanity checks.
    if (!pHandle)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    // Port handles are an entirely different thing.
    if (pHandle->HandleType == HandleType_Port)
    {
        pPortHandle = (PLOCAL_PORT_HANDLE)pHandle->pSpecificHandle;

        // Call the monitor's WritePort function.
        if (pPortHandle->pPort->pPrintMonitor->bIsLevel2)
            bReturnValue = ((PMONITOR2)pPortHandle->pPort->pPrintMonitor->pMonitor)->pfnWritePort(pPortHandle->hPort, pBuf, cbBuf, pcWritten);
        else
            bReturnValue = ((LPMONITOREX)pPortHandle->pPort->pPrintMonitor->pMonitor)->Monitor.pfnWritePort(pPortHandle->hPort, pBuf, cbBuf, pcWritten);

        if (!bReturnValue)
        {
            // The WritePort function failed. Return its last error.
            dwErrorCode = GetLastError();
            goto Cleanup;
        }

        // We were successful!
        dwErrorCode = ERROR_SUCCESS;
        goto Cleanup;
    }

    // The remaining function deals with Printer handles only.
    if (pHandle->HandleType != HandleType_Printer)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    pPrinterHandle = (PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle;

    // We require StartDocPrinter or AddJob to be called first.
    if (!pPrinterHandle->bStartedDoc)
    {
        dwErrorCode = ERROR_SPL_NO_STARTDOC;
        goto Cleanup;
    }

    ASSERT(pPrinterHandle->pJob);
    ASSERT(pPrinterHandle->hSPLFile != INVALID_HANDLE_VALUE);

    if (!WriteFile(pPrinterHandle->hSPLFile, pBuf, cbBuf, pcWritten, NULL))
    {
        dwErrorCode = GetLastError();
        ERR("WriteFile failed with error %lu!\n", dwErrorCode);
        goto Cleanup;
    }

    NotifyChange(PRINTER_CHANGE_WRITE_JOB, pPrinterHandle->pPrinter, 0, pPrinterHandle->pJob, NOTIFY_JOB_SIZE);

    dwErrorCode = ERROR_SUCCESS;

Cleanup:
    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

BOOL WINAPI
LocalEndPagePrinter(HANDLE hPrinter)
{
    DWORD dwErrorCode;
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;

    TRACE("LocalEndPagePrinter(%p)\n", hPrinter);

    // Sanity checks.
    if (!pHandle || pHandle->HandleType != HandleType_Printer)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    // This function doesn't do anything else for now.
    dwErrorCode = ERROR_SUCCESS;

Cleanup:
    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

BOOL WINAPI
LocalEndDocPrinter(HANDLE hPrinter)
{
    BOOL bReturnValue;
    DWORD dwErrorCode;
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_PORT_HANDLE pPortHandle;
    PLOCAL_PRINTER_HANDLE pPrinterHandle;

    TRACE("LocalEndDocPrinter(%p)\n", hPrinter);

    // Sanity checks.
    if (!pHandle)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    // Port handles are an entirely different thing.
    if (pHandle->HandleType == HandleType_Port)
    {
        pPortHandle = (PLOCAL_PORT_HANDLE)pHandle->pSpecificHandle;

        // Call the monitor's EndDocPort function.
        if (pPortHandle->pPort->pPrintMonitor->bIsLevel2)
            bReturnValue = ((PMONITOR2)pPortHandle->pPort->pPrintMonitor->pMonitor)->pfnEndDocPort(pPortHandle->hPort);
        else
            bReturnValue = ((LPMONITOREX)pPortHandle->pPort->pPrintMonitor->pMonitor)->Monitor.pfnEndDocPort(pPortHandle->hPort);

        if (!bReturnValue)
        {
            // The EndDocPort function failed. Return its last error.
            dwErrorCode = GetLastError();
            goto Cleanup;
        }

        // We were successful!
        dwErrorCode = ERROR_SUCCESS;
        goto Cleanup;
    }

    // The remaining function deals with Printer handles only.
    if (pHandle->HandleType != HandleType_Printer)
    {
        dwErrorCode = ERROR_INVALID_HANDLE;
        goto Cleanup;
    }

    pPrinterHandle = (PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle;

    // We require StartDocPrinter or AddJob to be called first.
    if (!pPrinterHandle->bStartedDoc)
    {
        dwErrorCode = ERROR_SPL_NO_STARTDOC;
        goto Cleanup;
    }

    ASSERT(pPrinterHandle->pJob);
    ASSERT(pPrinterHandle->hSPLFile != INVALID_HANDLE_VALUE);

    CloseHandle(pPrinterHandle->hSPLFile);
    pPrinterHandle->hSPLFile = INVALID_HANDLE_VALUE;

    NotifyChange(PRINTER_CHANGE_WRITE_JOB, pPrinterHandle->pPrinter, 0, pPrinterHandle->pJob, NOTIFY_JOB_SIZE);

    dwErrorCode = ScheduleSpooledJob(pPrinterHandle->pJob);
    if (dwErrorCode != ERROR_SUCCESS)
    {
        _LocalDiscardStartedDoc(pPrinterHandle);
        goto Cleanup;
    }

    // The started-document reference moves to the printing thread.
    ReleaseJob(pPrinterHandle->pJob);
    pPrinterHandle->bStartedDoc = FALSE;
    pPrinterHandle->pJob = NULL;

Cleanup:
    SetLastError(dwErrorCode);
    return (dwErrorCode == ERROR_SUCCESS);
}

BOOL WINAPI
LocalAbortPrinter(HANDLE hPrinter)
{
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_PRINTER_HANDLE pPrinterHandle;

    TRACE("LocalAbortPrinter(%p)\n", hPrinter);

    if (!pHandle || pHandle->HandleType != HandleType_Printer)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    pPrinterHandle = (PLOCAL_PRINTER_HANDLE)pHandle->pSpecificHandle;
    if (!pPrinterHandle->bStartedDoc)
    {
        SetLastError(ERROR_SPL_NO_STARTDOC);
        return FALSE;
    }

    _LocalDiscardStartedDoc(pPrinterHandle);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
}

static void
_LocalClosePortHandle(PLOCAL_PORT_HANDLE pPortHandle)
{
    FIXME("LocalClosePortHandle\n");
    // Call the monitor's ClosePort function.
    if (pPortHandle->pPort->pPrintMonitor->bIsLevel2)
        ((PMONITOR2)pPortHandle->pPort->pPrintMonitor->pMonitor)->pfnClosePort(pPortHandle->hPort);
    else
        ((LPMONITOREX)pPortHandle->pPort->pPrintMonitor->pMonitor)->Monitor.pfnClosePort(pPortHandle->hPort);
}

static void
_LocalClosePrinterHandle(PLOCAL_PRINTER_HANDLE pPrinterHandle)
{
    BOOL bReleaseListReference = FALSE;
    DWORD dwErrorCode;
    PLOCAL_JOB pJob;
    PLOCAL_PRINTER pPrinter = pPrinterHandle->pPrinter;

    FIXME("LocalClosePrinterHandle\n");
    // Terminate any started job.
    if (pPrinterHandle->bStartedDoc)
        _LocalDiscardStartedDoc(pPrinterHandle);

    pJob = pPrinterHandle->pJob;

    if (pPrinterHandle->hSPLFile != INVALID_HANDLE_VALUE)
        CloseHandle(pPrinterHandle->hSPLFile);

    if (pPrinterHandle->bJobHandle)
    {
        ASSERT(pJob);

        EnterCriticalSection(&PrinterListLock);
        ASSERT(pPrinter->dwOpenJobHandles > 0);
        ASSERT(pJob->dwJobHandleCount > 0);
        if (pPrinter->dwOpenJobHandles > 0)
            pPrinter->dwOpenJobHandles--;
        if (pJob->dwJobHandleCount > 0)
            InterlockedDecrement(&pJob->dwJobHandleCount);

        /* A job surviving a printer deletion only remains visible while a job
         * handle references it.  Hide it synchronously when the last handle
         * closes and let its printing thread reclaim the object. */
        if (!InterlockedCompareExchange(&pJob->dwJobHandleCount, 0, 0) && pPrinter->bDeletePending)
        {
            InterlockedOr(&pJob->dwDeleteRequested, 1);

            if (!pPrinter->bDeleteFinalized && !CountVisibleJobs(pPrinter))
            {
                dwErrorCode = FinalizeDeletePendingPrinterLocked(pPrinter, &bReleaseListReference);
                if (dwErrorCode != ERROR_SUCCESS)
                    ERR("Failed to finalize deletion of printer \"%S\" with error %lu!\n",
                        pPrinter->pwszPrinterName, dwErrorCode);
            }
        }
        LeaveCriticalSection(&PrinterListLock);
        ReleaseJob(pJob);
    }

    // Free memory for the fields.
    DllFreeSplMem(pPrinterHandle->pDevMode);
    DllFreeSplStr(pPrinterHandle->pwszDatatype);

    if (bReleaseListReference)
        ReleasePrinter(pPrinter);
    ReleasePrinter(pPrinter);
}

static void
_LocalCloseXcvHandle(PLOCAL_XCV_HANDLE pXcvHandle)
{
    // Call the monitor's XcvClosePort function.
    if (pXcvHandle->pPrintMonitor->bIsLevel2)
        ((PMONITOR2)pXcvHandle->pPrintMonitor->pMonitor)->pfnXcvClosePort(pXcvHandle->hXcv);
    else
        ((LPMONITOREX)pXcvHandle->pPrintMonitor->pMonitor)->Monitor.pfnXcvClosePort(pXcvHandle->hXcv);
}

BOOL WINAPI
LocalClosePrinter(HANDLE hPrinter)
{
    PLOCAL_HANDLE pHandle = (PLOCAL_HANDLE)hPrinter;

    FIXME("LocalClosePrinter(%p)\n", hPrinter);

    if (!pHandle)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }

    if (pHandle->HandleType == HandleType_Port)
    {
        _LocalClosePortHandle(pHandle->pSpecificHandle);
    }
    else if (pHandle->HandleType == HandleType_Printer)
    {
        _LocalClosePrinterHandle(pHandle->pSpecificHandle);
    }
    else if (pHandle->HandleType == HandleType_PrintServer)
    {
        // Nothing to do.
    }
    else if (pHandle->HandleType == HandleType_Xcv)
    {
        _LocalCloseXcvHandle(pHandle->pSpecificHandle);
    }
    FIXME("LocalClosePrinter 1\n");
    // Free memory for the handle and the specific handle (if any).
    if (pHandle->pSpecificHandle)
        DllFreeSplMem(pHandle->pSpecificHandle);
    FIXME("LocalClosePrinter 2\n");
    DllFreeSplMem(pHandle);
    FIXME("LocalClosePrinter 3\n");
    return TRUE;
}

BOOL WINAPI
LocalSetPrinter(HANDLE hPrinter, DWORD Level, PBYTE Info, DWORD Command)
{
    PLOCAL_HANDLE Handle = (PLOCAL_HANDLE)hPrinter;
    PLOCAL_PRINTER_HANDLE Open;
    PLOCAL_PRINTER Printer;
    BYTE Admin[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Admin);
    DWORD Previous;
    BOOL Member;

    if (!Handle || Handle->HandleType != HandleType_Printer)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    if (Level || Info || (Command != PRINTER_CONTROL_PAUSE && Command != PRINTER_CONTROL_RESUME))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Open = (PLOCAL_PRINTER_HANDLE)Handle->pSpecificHandle;
    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Admin, &Size) ||
        !CheckTokenMembership(NULL, Admin, &Member))
        return FALSE;
    if (!Member || Open->bJobHandle ||
        !(Open->DesiredAccess & (PRINTER_ACCESS_ADMINISTER | GENERIC_ALL)))
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }

    Printer = Open->pPrinter;
    EnterCriticalSection(&PrinterListLock);
    if (Printer->bDeletePending)
    {
        LeaveCriticalSection(&PrinterListLock);
        SetLastError(ERROR_PRINTER_DELETED);
        return FALSE;
    }

    Previous = Printer->dwStatus;
    if (Command == PRINTER_CONTROL_PAUSE)
        Printer->dwStatus |= PRINTER_STATUS_PAUSED;
    else
        Printer->dwStatus &= ~PRINTER_STATUS_PAUSED;
    LeaveCriticalSection(&PrinterListLock);

    if (!!(Previous & PRINTER_STATUS_PAUSED) != (Command == PRINTER_CONTROL_PAUSE))
        NotifyChange(PRINTER_CHANGE_SET_PRINTER, Printer, NOTIFY_FIELD(PRINTER_NOTIFY_FIELD_STATUS), NULL, 0);
    return TRUE;
}
