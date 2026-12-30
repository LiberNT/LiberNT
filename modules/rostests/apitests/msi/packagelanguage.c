/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The language of the messages and of the progress window of a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define CANCEL_JA L"\x30ad\x30e3\x30f3\x30bb\x30eb"
#define CANCEL_ZH L"\x53d6\x6d88"
#define COSTING_EN L"Computing space requirements"
#define COSTING_ZH L"\x6b63\x5728\x8ba1\x7b97\x7a7a\x95f4\x9700\x6c42"

typedef struct _TEXTS
{
    int Languages[4];
    UINT LanguageCount;
    WCHAR Costing[128];
    WCHAR LastCancel[64];
    WCHAR LastText[256];
} TEXTS;

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest language')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '{C4E1B7A9-3D52-4F68-9A0B-6E8D27F1534C}')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), "
    L"`Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) "
    L"VALUES ('SetWaiter', 51, 'WAITER', '[SystemFolder]ping.exe')",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) "
    L"VALUES ('Wait', 114, 'WAITER', '-n 2 127.0.0.1')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT "
    L"PRIMARY KEY `Action`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('SetWaiter', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('Wait', 300)",
};

static WCHAR Package[MAX_PATH];
static TEXTS Texts;
static UINT InstallResult;

static BOOL
Query(MSIHANDLE Database, PCWSTR Text)
{
    MSIHANDLE View;
    UINT Error;

    if (MsiDatabaseOpenViewW(Database, Text, &View))
        return FALSE;
    Error = MsiViewExecute(View, 0);
    MsiViewClose(View);
    MsiCloseHandle(View);
    return !Error;
}

static BOOL
CreatePackage(int SummaryLanguage, int ProductLanguage)
{
    MSIHANDLE Database, Summary;
    WCHAR Text[128];
    BOOL Result = TRUE;
    UINT i;

    DeleteFileW(Package);
    if (MsiOpenDatabaseW(Package, (LPCWSTR)MSIDBOPEN_CREATE, &Database))
        return FALSE;
    for (i = 0; Result && i < _countof(Tables); i++)
        Result = Query(Database, Tables[i]);
    StringCchPrintfW(Text, _countof(Text),
                     L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '%d')", ProductLanguage);
    Result = Result && Query(Database, Text);
    StringCchPrintfW(Text, _countof(Text), L"Intel;%d", SummaryLanguage);
    if (Result && !MsiGetSummaryInformationW(Database, NULL, 4, &Summary))
    {
        Result = !MsiSummaryInfoSetPropertyW(Summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, Text) &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_REVNUMBER, VT_LPSTR, 0, NULL,
                                             L"{58D0A3F6-B17E-4C29-8E45-F2C96B7A1D03}") &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL) &&
                 !MsiSummaryInfoSetPropertyW(Summary, PID_WORDCOUNT, VT_I4, 10, NULL, NULL) &&
                 !MsiSummaryInfoPersist(Summary);
        MsiCloseHandle(Summary);
    }
    else
    {
        Result = FALSE;
    }
    Result = Result && !MsiDatabaseCommit(Database);
    MsiCloseHandle(Database);
    return Result;
}

static INT CALLBACK
Handler(LPVOID Context, UINT Type, MSIHANDLE Record)
{
    WCHAR Action[64] = L"";
    DWORD Length = _countof(Action);

    if (!Record)
        return 0;
    if ((Type & 0xff000000) == INSTALLMESSAGE_COMMONDATA && MsiRecordGetInteger(Record, 1) == 0 &&
        Texts.LanguageCount < _countof(Texts.Languages))
    {
        Texts.Languages[Texts.LanguageCount++] = MsiRecordGetInteger(Record, 2);
    }
    if ((Type & 0xff000000) == INSTALLMESSAGE_ACTIONSTART && !MsiRecordGetStringW(Record, 1, Action, &Length) &&
        !wcscmp(Action, L"CostInitialize"))
    {
        Length = _countof(Texts.Costing);
        MsiRecordGetStringW(Record, 2, Texts.Costing, &Length);
    }
    return 0;
}

static BOOL CALLBACK
ReadWindow(HWND Window, LPARAM Context)
{
    WCHAR Text[256];
    DWORD Process;

    GetWindowThreadProcessId(Window, &Process);
    if (Process != GetCurrentProcessId() || !GetClassNameW(Window, Text, _countof(Text)) || wcscmp(Text, L"#32770") ||
        !GetDlgItem(Window, 8) || !GetDlgItem(Window, 10))
    {
        return TRUE;
    }
    if (GetDlgItemTextW(Window, IDCANCEL, Text, _countof(Text)))
        StringCchCopyW(Texts.LastCancel, _countof(Texts.LastCancel), Text);
    if (GetDlgItemTextW(Window, 8, Text, _countof(Text)))
        StringCchCopyW(Texts.LastText, _countof(Texts.LastText), Text);
    return FALSE;
}

static DWORD WINAPI
InstallThread(LPVOID Context)
{
    InstallResult = MsiInstallProductW(Package, L"");
    return 0;
}

static void
Install(int SummaryLanguage, int ProductLanguage)
{
    INSTALLUI_HANDLER_RECORD Previous;
    HANDLE Thread;

    ZeroMemory(&Texts, sizeof(Texts));
    ok(CreatePackage(SummaryLanguage, ProductLanguage), "Cannot create the package\n");

    MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
    MsiSetExternalUIRecord(Handler, INSTALLLOGMODE_COMMONDATA | INSTALLLOGMODE_ACTIONSTART, NULL, &Previous);
    InstallThread(NULL);
    ok(InstallResult == ERROR_SUCCESS, "The installation without a window returned %u\n", InstallResult);
    MsiSetExternalUIRecord(Previous, 0, NULL, NULL);

    MsiSetInternalUI(INSTALLUILEVEL_BASIC, NULL);
    InstallResult = ERROR_INSTALL_FAILURE;
    Thread = CreateThread(NULL, 0, InstallThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    while (WaitForSingleObject(Thread, 1) == WAIT_TIMEOUT)
        EnumWindows(ReadWindow, 0);
    CloseHandle(Thread);
    ok(InstallResult == ERROR_SUCCESS, "The installation with a window returned %u\n", InstallResult);
}

static void
Check(int SummaryLanguage, int ProductLanguage, PCWSTR Cancel, PCWSTR Costing)
{
    winetest_push_context("summary %d, product %d", SummaryLanguage, ProductLanguage);
    Install(SummaryLanguage, ProductLanguage);
    ok(Texts.LanguageCount >= 3, "The language was announced %u times\n", Texts.LanguageCount);
    ok(Texts.Languages[0] == SummaryLanguage, "The first language is %d\n", Texts.Languages[0]);
    ok(Texts.Languages[1] == SummaryLanguage, "The second language is %d\n", Texts.Languages[1]);
    ok(Texts.Languages[2] == ProductLanguage, "The third language is %d\n", Texts.Languages[2]);
    ok(!wcscmp(Texts.LastCancel, Cancel), "The button says %s, expected %s\n", wine_dbgstr_w(Texts.LastCancel),
       wine_dbgstr_w(Cancel));
    ok(wcsstr(Texts.LastText, L"msi_apitest language") != NULL, "The window says %s\n", wine_dbgstr_w(Texts.LastText));
    if (Costing)
    {
        ok(!wcscmp(Texts.Costing, Costing), "CostInitialize is described as %s, expected %s\n",
           wine_dbgstr_w(Texts.Costing), wine_dbgstr_w(Costing));
    }
    winetest_pop_context();
}

START_TEST(packagelanguage)
{
    INSTALLUILEVEL Level;
    TEXTS System;
    WCHAR Path[MAX_PATH];

    GetTempPathW(_countof(Path), Path);
    StringCchPrintfW(Package, _countof(Package), L"%lsmsi_apitest_language.msi", Path);
    Level = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);

    Check(1033, 1033, L"Cancel", COSTING_EN);
    Check(1041, 1041, CANCEL_JA, NULL);
    Check(2052, 2052, CANCEL_ZH, COSTING_ZH);
    Check(1033, 2052, CANCEL_ZH, COSTING_ZH);
    Check(2052, 1033, L"Cancel", COSTING_EN);
    Check(0, 2052, CANCEL_ZH, COSTING_ZH);

    /* The texts of the system are used for no language and for one without texts */
    Install(0, 0);
    System = Texts;
    ok(System.LastCancel[0] && System.Costing[0], "No texts without a language\n");
    Check(1076, 1076, System.LastCancel, System.Costing);

    MsiSetInternalUI(Level, NULL);
    DeleteFileW(Package);
}
