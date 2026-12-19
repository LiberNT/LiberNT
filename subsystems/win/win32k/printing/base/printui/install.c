/*
 * PROJECT:     LiberNT Printer User Interface
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Printer driver and printer installation from an INF file
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "winreg.h"
#include "winspool.h"
#include "setupapi.h"
#include "strsafe.h"

#include "wine/debug.h"
#include "printui_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(printui);

#define MAX_DEPENDENT_CHARS 4096

typedef struct _PRINTUI_DRIVER
{
    WCHAR wszDriverFile[MAX_PATH];
    WCHAR wszConfigFile[MAX_PATH];
    WCHAR wszDataFile[MAX_PATH];
    WCHAR wszHelpFile[MAX_PATH];
    WCHAR wszMonitor[MAX_PATH];
    WCHAR wszDatatype[MAX_PATH];
    WCHAR wszDependentFiles[MAX_DEPENDENT_CHARS];
    DWORD cchDependentFiles;
} PRINTUI_DRIVER, *PPRINTUI_DRIVER;

static BOOL
get_inf_directive(HINF hInf, PCWSTR pwszSection, PCWSTR pwszKey, PWSTR pwszValue, DWORD cchValue)
{
    INFCONTEXT Context;

    pwszValue[0] = L'\0';

    if (!SetupFindFirstLineW(hInf, pwszSection, pwszKey, &Context))
        return FALSE;

    return SetupGetStringFieldW(&Context, 1, pwszValue, cchValue, NULL);
}

static BOOL
find_install_section(HINF hInf, PCWSTR pwszModel, PWSTR pwszSection, DWORD cchSection)
{
    INFCONTEXT Manufacturer;
    INFCONTEXT Model;
    WCHAR wszModels[MAX_PATH];
    WCHAR wszSection[MAX_PATH];

    if (!SetupFindFirstLineW(hInf, L"Manufacturer", NULL, &Manufacturer))
        return FALSE;

    do
    {
        if (SetupGetFieldCount(&Manufacturer) < 2)
        {
            if (!SetupGetStringFieldW(&Manufacturer, 1, wszModels, ARRAYSIZE(wszModels), NULL))
                continue;
        }
        else if (!SetupDiGetActualModelsSectionW(&Manufacturer, NULL, wszModels, ARRAYSIZE(wszModels), NULL, NULL))
        {
            continue;
        }

        if (!SetupFindFirstLineW(hInf, wszModels, pwszModel, &Model))
            continue;

        if (!SetupGetStringFieldW(&Model, 1, wszSection, ARRAYSIZE(wszSection), NULL))
            continue;

        return SetupDiGetActualSectionToInstallW(hInf, wszSection, pwszSection, cchSection, NULL, NULL);
    }
    while (SetupFindNextLine(&Manufacturer, &Manufacturer));

    SetLastError(ERROR_UNKNOWN_PRINTER_DRIVER);
    return FALSE;
}

static BOOL
is_main_driver_file(const PRINTUI_DRIVER *pDriver, PCWSTR pwszFile)
{
    return !_wcsicmp(pwszFile, pDriver->wszDriverFile) ||
           !_wcsicmp(pwszFile, pDriver->wszConfigFile) ||
           !_wcsicmp(pwszFile, pDriver->wszDataFile) ||
           (pDriver->wszHelpFile[0] && !_wcsicmp(pwszFile, pDriver->wszHelpFile));
}

static BOOL
add_dependent_file(PPRINTUI_DRIVER pDriver, PCWSTR pwszFile)
{
    DWORD cchFile;

    if (is_main_driver_file(pDriver, pwszFile))
        return TRUE;

    cchFile = wcslen(pwszFile) + 1;
    if (pDriver->cchDependentFiles + cchFile + 1 > ARRAYSIZE(pDriver->wszDependentFiles))
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    CopyMemory(&pDriver->wszDependentFiles[pDriver->cchDependentFiles], pwszFile, cchFile * sizeof(WCHAR));
    pDriver->cchDependentFiles += cchFile;
    pDriver->wszDependentFiles[pDriver->cchDependentFiles] = L'\0';
    return TRUE;
}

static BOOL
stage_driver_file(PCWSTR pwszSourceDir, PCWSTR pwszDriverDir, PCWSTR pwszFile)
{
    WCHAR wszSource[MAX_PATH];
    WCHAR wszTarget[MAX_PATH];

    if (!pwszFile[0])
        return TRUE;

    if (FAILED(StringCchPrintfW(wszSource, ARRAYSIZE(wszSource), L"%s\\%s", pwszSourceDir, pwszFile)) ||
        FAILED(StringCchPrintfW(wszTarget, ARRAYSIZE(wszTarget), L"%s\\%s", pwszDriverDir, pwszFile)))
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return FALSE;
    }

    if (GetFileAttributesW(wszSource) != INVALID_FILE_ATTRIBUTES && _wcsicmp(wszSource, wszTarget))
        return CopyFileW(wszSource, wszTarget, FALSE);

    if (GetFileAttributesW(wszTarget) != INVALID_FILE_ATTRIBUTES)
        return TRUE;

    ERR("driver file %s is neither in %s nor in %s\n", debugstr_w(pwszFile), debugstr_w(pwszSourceDir), debugstr_w(pwszDriverDir));
    SetLastError(ERROR_FILE_NOT_FOUND);
    return FALSE;
}

static BOOL
read_copy_files(HINF hInf, PCWSTR pwszSection, PPRINTUI_DRIVER pDriver)
{
    DWORD i;
    DWORD cFields;
    INFCONTEXT CopyFiles;
    INFCONTEXT FileLine;
    WCHAR wszList[MAX_PATH];
    WCHAR wszFile[MAX_PATH];

    if (!SetupFindFirstLineW(hInf, pwszSection, L"CopyFiles", &CopyFiles))
        return TRUE;

    do
    {
        cFields = SetupGetFieldCount(&CopyFiles);
        for (i = 1; i <= cFields; i++)
        {
            if (!SetupGetStringFieldW(&CopyFiles, i, wszList, ARRAYSIZE(wszList), NULL) || !wszList[0])
                continue;

            if (wszList[0] == L'@')
            {
                if (!add_dependent_file(pDriver, &wszList[1]))
                    return FALSE;
                continue;
            }

            if (!SetupFindFirstLineW(hInf, wszList, NULL, &FileLine))
                continue;

            do
            {
                if (SetupGetStringFieldW(&FileLine, 1, wszFile, ARRAYSIZE(wszFile), NULL) && wszFile[0] &&
                    !add_dependent_file(pDriver, wszFile))
                {
                    return FALSE;
                }
            }
            while (SetupFindNextLine(&FileLine, &FileLine));
        }
    }
    while (SetupFindNextMatchLineW(&CopyFiles, L"CopyFiles", &CopyFiles));

    return TRUE;
}

static BOOL
get_inf_directory(HINF hInf, PWSTR pwszDirectory, DWORD cchDirectory)
{
    BYTE Buffer[sizeof(SP_INF_INFORMATION) + MAX_PATH * sizeof(WCHAR)];
    PSP_INF_INFORMATION pInfo = (PSP_INF_INFORMATION)Buffer;
    PWSTR pwszSlash;

    if (!SetupGetInfInformationW(hInf, INFINFO_INF_SPEC_IS_HINF, pInfo, sizeof(Buffer), NULL) ||
        !SetupQueryInfFileInformationW(pInfo, 0, pwszDirectory, cchDirectory, NULL))
    {
        return FALSE;
    }

    pwszSlash = wcsrchr(pwszDirectory, L'\\');
    if (!pwszSlash)
    {
        SetLastError(ERROR_PATH_NOT_FOUND);
        return FALSE;
    }

    *pwszSlash = L'\0';
    return TRUE;
}

static BOOL
install_driver_from_inf(PCWSTR pwszInf, PCWSTR pwszModel, PWSTR pwszDatatype, DWORD cchDatatype)
{
    BOOL bResult = FALSE;
    DRIVER_INFO_3W DriverInfo;
    DWORD cbDriverDir;
    HINF hInf;
    PPRINTUI_DRIVER pDriver;
    WCHAR wszSection[MAX_PATH];
    WCHAR wszSourceDir[MAX_PATH];
    WCHAR wszDriverDir[MAX_PATH];
    PCWSTR pwszFile;

    if (!pwszInf || !pwszModel)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    hInf = SetupOpenInfFileW(pwszInf, NULL, INF_STYLE_WIN4, NULL);
    if (hInf == INVALID_HANDLE_VALUE)
        return FALSE;

    pDriver = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*pDriver));
    if (!pDriver)
    {
        SetupCloseInfFile(hInf);
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    cbDriverDir = sizeof(wszDriverDir);
    if (find_install_section(hInf, pwszModel, wszSection, ARRAYSIZE(wszSection)) &&
        get_inf_directive(hInf, wszSection, L"DriverFile", pDriver->wszDriverFile, ARRAYSIZE(pDriver->wszDriverFile)) &&
        get_inf_directive(hInf, wszSection, L"ConfigFile", pDriver->wszConfigFile, ARRAYSIZE(pDriver->wszConfigFile)) &&
        get_inf_directive(hInf, wszSection, L"DataFile", pDriver->wszDataFile, ARRAYSIZE(pDriver->wszDataFile)) &&
        get_inf_directory(hInf, wszSourceDir, ARRAYSIZE(wszSourceDir)) &&
        GetPrinterDriverDirectoryW(NULL, NULL, 1, (PBYTE)wszDriverDir, cbDriverDir, &cbDriverDir))
    {
        get_inf_directive(hInf, wszSection, L"HelpFile", pDriver->wszHelpFile, ARRAYSIZE(pDriver->wszHelpFile));
        get_inf_directive(hInf, wszSection, L"LanguageMonitor", pDriver->wszMonitor, ARRAYSIZE(pDriver->wszMonitor));
        get_inf_directive(hInf, wszSection, L"DefaultDataType", pDriver->wszDatatype, ARRAYSIZE(pDriver->wszDatatype));

        bResult = read_copy_files(hInf, wszSection, pDriver) &&
                  stage_driver_file(wszSourceDir, wszDriverDir, pDriver->wszDriverFile) &&
                  stage_driver_file(wszSourceDir, wszDriverDir, pDriver->wszConfigFile) &&
                  stage_driver_file(wszSourceDir, wszDriverDir, pDriver->wszDataFile) &&
                  stage_driver_file(wszSourceDir, wszDriverDir, pDriver->wszHelpFile);

        for (pwszFile = pDriver->wszDependentFiles; bResult && *pwszFile; pwszFile += wcslen(pwszFile) + 1)
            bResult = stage_driver_file(wszSourceDir, wszDriverDir, pwszFile);
    }

    if (bResult)
    {
        ZeroMemory(&DriverInfo, sizeof(DriverInfo));
        DriverInfo.cVersion = 3;
        DriverInfo.pName = (PWSTR)pwszModel;
        DriverInfo.pDriverPath = pDriver->wszDriverFile;
        DriverInfo.pDataFile = pDriver->wszDataFile;
        DriverInfo.pConfigFile = pDriver->wszConfigFile;
        DriverInfo.pHelpFile = pDriver->wszHelpFile[0] ? pDriver->wszHelpFile : NULL;
        DriverInfo.pDependentFiles = pDriver->cchDependentFiles ? pDriver->wszDependentFiles : NULL;
        DriverInfo.pMonitorName = pDriver->wszMonitor[0] ? pDriver->wszMonitor : NULL;
        DriverInfo.pDefaultDataType = pDriver->wszDatatype[0] ? pDriver->wszDatatype : NULL;

        bResult = AddPrinterDriverExW(NULL, 3, (PBYTE)&DriverInfo, APD_COPY_NEW_FILES);
        if (bResult && pwszDatatype)
            StringCchCopyW(pwszDatatype, cchDatatype, pDriver->wszDatatype);
    }

    HeapFree(GetProcessHeap(), 0, pDriver);
    SetupCloseInfFile(hInf);
    return bResult;
}

static BOOL
install_printer_from_inf(context_t *cx)
{
    HANDLE hPrinter;
    PRINTER_INFO_2W PrinterInfo;
    WCHAR wszDatatype[MAX_PATH];

    if (!cx->options[OPT_B] || !cx->options[OPT_R])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!install_driver_from_inf(cx->options[OPT_F], cx->options[OPT_M], wszDatatype, ARRAYSIZE(wszDatatype)))
        return FALSE;

    ZeroMemory(&PrinterInfo, sizeof(PrinterInfo));
    PrinterInfo.pPrinterName = cx->options[OPT_B];
    PrinterInfo.pPortName = cx->options[OPT_R];
    PrinterInfo.pDriverName = cx->options[OPT_M];
    PrinterInfo.pPrintProcessor = (PWSTR)L"winprint";
    PrinterInfo.pDatatype = wszDatatype[0] ? wszDatatype : (PWSTR)L"RAW";

    hPrinter = AddPrinterW(NULL, 2, (PBYTE)&PrinterInfo);
    if (!hPrinter)
        return FALSE;

    ClosePrinter(hPrinter);
    return TRUE;
}

BOOL
printui_install(context_t *cx)
{
    BOOL bResult = FALSE;

    switch (cx->subcommand)
    {
        case 'a':
            bResult = install_driver_from_inf(cx->options[OPT_F], cx->options[OPT_M], NULL, 0);
            break;

        case 'f':
            bResult = install_printer_from_inf(cx);
            break;

        default:
            /* TODO: the other /i subcommands */
            SetLastError(ERROR_NOT_SUPPORTED);
            break;
    }

    if (bResult && cx->flags[FLAG_Y] && cx->subcommand == 'f')
        bResult = SetDefaultPrinterW(cx->options[OPT_B]);

    if (!bResult)
        ERR("/i%c failed with error %lu\n", cx->subcommand, GetLastError());

    return bResult;
}

BOOL
printui_set_default(context_t *cx)
{
    if (!cx->options[OPT_N])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    return SetDefaultPrinterW(cx->options[OPT_N]);
}
