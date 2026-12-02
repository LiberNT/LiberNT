/*
 * PROJECT:     LiberNT unit tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test how first-boot setup detects a component and confirms its installation
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <windows.h>
#include <apitest.h>
#include <strsafe.h>

#include "oobe.h"

#define TEST_KEY L"SOFTWARE\\LiberNT Tests\\oobeapps"

#ifndef STATUS_DLL_NOT_FOUND
#define STATUS_DLL_NOT_FOUND 0xC0000135
#endif

static WCHAR PresentFile[MAX_PATH];
static WCHAR MissingFile[MAX_PATH];

static void InitApp(OOBE_APP* App, PCWSTR Detect, PCWSTR DetectReg)
{
    ZeroMemory(App, sizeof(*App));
    StringCchCopyW(App->Section, ARRAYSIZE(App->Section), L"Test.arm64");
    if (Detect)
        StringCchCopyW(App->Detect, ARRAYSIZE(App->Detect), Detect);
    if (DetectReg)
        StringCchCopyW(App->DetectReg, ARRAYSIZE(App->DetectReg), DetectReg);
}

static BOOL CreateFiles(void)
{
    WCHAR Dir[MAX_PATH];
    HANDLE hFile;

    if (!GetTempPathW(ARRAYSIZE(Dir), Dir) ||
        FAILED(StringCchPrintfW(PresentFile, ARRAYSIZE(PresentFile), L"%soobeapps_present_%lu.exe", Dir, GetCurrentProcessId())) ||
        FAILED(StringCchPrintfW(MissingFile, ARRAYSIZE(MissingFile), L"%soobeapps_missing_%lu.exe", Dir, GetCurrentProcessId())))
        return FALSE;

    DeleteFileW(MissingFile);
    hFile = CreateFileW(PresentFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(hFile);
    return TRUE;
}

static void TestFailurePassesThrough(void)
{
    static const DWORD Codes[] = { STATUS_DLL_NOT_FOUND, ERROR_INSTALL_FAILURE, ERROR_ACCESS_DENIED, 1 };
    OOBE_APP App;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Codes); i++)
    {
        ok(!IsOobeInstallSuccess(Codes[i]), "0x%lx: counted as success\n", Codes[i]);

        InitApp(&App, NULL, NULL);
        ok(ConfirmOobeInstall(&App, Codes[i]) == Codes[i], "0x%lx without detection: changed\n", Codes[i]);

        InitApp(&App, PresentFile, NULL);
        ok(ConfirmOobeInstall(&App, Codes[i]) == Codes[i], "0x%lx with the file present: changed\n", Codes[i]);

        InitApp(&App, MissingFile, NULL);
        ok(ConfirmOobeInstall(&App, Codes[i]) == Codes[i], "0x%lx with the file missing: changed\n", Codes[i]);
    }
}

static void TestFileDetection(void)
{
    static const DWORD Checked[] = { ERROR_SUCCESS, ERROR_PRODUCT_VERSION };
    static const DWORD Reboot[] = { ERROR_SUCCESS_REBOOT_REQUIRED, ERROR_SUCCESS_REBOOT_INITIATED };
    OOBE_APP App, Saved;
    DWORD Result;
    ULONG i;

    InitApp(&App, NULL, NULL);
    ok(!HasOobeAppDetection(&App), "no rule: reported a detection rule\n");
    ok(!IsOobeAppDetected(&App), "no rule: detected\n");

    InitApp(&App, PresentFile, NULL);
    ok(HasOobeAppDetection(&App), "file rule: no detection rule\n");
    ok(IsOobeAppDetected(&App), "present file: not detected\n");

    InitApp(&App, MissingFile, NULL);
    ok(IsOobeAppDetected(&App) == FALSE, "missing file: detected\n");

    for (i = 0; i < ARRAYSIZE(Checked); i++)
    {
        ok(IsOobeInstallSuccess(Checked[i]), "%lu: not counted as success\n", Checked[i]);

        InitApp(&App, NULL, NULL);
        Result = ConfirmOobeInstall(&App, Checked[i]);
        ok(Result == ERROR_SUCCESS, "%lu without detection: %lu\n", Checked[i], Result);

        InitApp(&App, PresentFile, NULL);
        Result = ConfirmOobeInstall(&App, Checked[i]);
        ok(Result == ERROR_SUCCESS, "%lu with the file present: %lu\n", Checked[i], Result);

        InitApp(&App, MissingFile, NULL);
        Saved = App;
        Result = ConfirmOobeInstall(&App, Checked[i]);
        ok(Result == ERROR_INSTALL_FAILURE, "%lu with the file missing: %lu\n", Checked[i], Result);
        ok(memcmp(&App, &Saved, sizeof(App)) == 0, "%lu with the file missing: component changed\n", Checked[i]);
        ok(GetFileAttributesW(MissingFile) == INVALID_FILE_ATTRIBUTES, "missing file was created\n");
    }

    for (i = 0; i < ARRAYSIZE(Reboot); i++)
    {
        ok(IsOobeInstallSuccess(Reboot[i]), "%lu: not counted as success\n", Reboot[i]);

        InitApp(&App, MissingFile, NULL);
        Result = ConfirmOobeInstall(&App, Reboot[i]);
        ok(Result == ERROR_SUCCESS, "%lu with the file missing: %lu\n", Reboot[i], Result);

        InitApp(&App, PresentFile, NULL);
        Result = ConfirmOobeInstall(&App, Reboot[i]);
        ok(Result == ERROR_SUCCESS, "%lu with the file present: %lu\n", Reboot[i], Result);
    }
}

static BOOL CreateTestKey(REGSAM View, PCWSTR Name, const DWORD* Installed)
{
    WCHAR Path[160];
    HKEY hKey;
    LONG Error;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", TEST_KEY, Name);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_SET_VALUE | View, NULL, &hKey, NULL);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    if (Installed)
        Error = RegSetValueExW(hKey, L"Installed", 0, REG_DWORD, (const BYTE*)Installed, sizeof(*Installed));
    RegCloseKey(hKey);
    return Error == ERROR_SUCCESS;
}

static void DeleteTestKeys(void)
{
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY L"\\Installed", KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY L"\\NotInstalled", KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY L"\\NoValue", KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY L"\\Wow32", KEY_WOW64_32KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY, KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, TEST_KEY, KEY_WOW64_32KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\LiberNT Tests", KEY_WOW64_64KEY, 0);
    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\LiberNT Tests", KEY_WOW64_32KEY, 0);
}

static void TestRegistryDetection(void)
{
    static const DWORD One = 1, Zero = 0;
    OOBE_APP App;
    DWORD Result;

    DeleteTestKeys();
    if (!CreateTestKey(KEY_WOW64_64KEY, L"Installed", &One) ||
        !CreateTestKey(KEY_WOW64_64KEY, L"NotInstalled", &Zero) ||
        !CreateTestKey(KEY_WOW64_64KEY, L"NoValue", NULL) ||
        !CreateTestKey(KEY_WOW64_32KEY, L"Wow32", &One))
    {
        skip("Cannot write the test keys under HKLM, run as an administrator\n");
        DeleteTestKeys();
        return;
    }

    InitApp(&App, NULL, TEST_KEY L"\\Installed");
    ok(HasOobeAppDetection(&App), "registry rule: no detection rule\n");
    ok(IsOobeAppDetected(&App), "Installed=1: not detected\n");
    Result = ConfirmOobeInstall(&App, ERROR_SUCCESS);
    ok(Result == ERROR_SUCCESS, "Installed=1: %lu\n", Result);

    InitApp(&App, NULL, TEST_KEY L"\\NotInstalled");
    ok(!IsOobeAppDetected(&App), "Installed=0: detected\n");
    Result = ConfirmOobeInstall(&App, ERROR_SUCCESS);
    ok(Result == ERROR_INSTALL_FAILURE, "Installed=0: %lu\n", Result);

    InitApp(&App, NULL, TEST_KEY L"\\NoValue");
    ok(IsOobeAppDetected(&App), "key without Installed: not detected\n");

    InitApp(&App, NULL, TEST_KEY L"\\Wow32");
    ok(IsOobeAppDetected(&App), "key in the 32-bit view only: not detected\n");

    InitApp(&App, NULL, TEST_KEY L"\\Absent");
    ok(!IsOobeAppDetected(&App), "absent key: detected\n");
    Result = ConfirmOobeInstall(&App, ERROR_PRODUCT_VERSION);
    ok(Result == ERROR_INSTALL_FAILURE, "absent key after ERROR_PRODUCT_VERSION: %lu\n", Result);

    InitApp(&App, MissingFile, TEST_KEY L"\\Installed");
    ok(!IsOobeAppDetected(&App), "missing file and installed key: the key overrode the file\n");
    Result = ConfirmOobeInstall(&App, ERROR_SUCCESS);
    ok(Result == ERROR_INSTALL_FAILURE, "missing file and installed key: %lu\n", Result);

    DeleteTestKeys();
}

START_TEST(detect)
{
    if (!CreateFiles())
    {
        skip("Cannot create the test files: %lu\n", GetLastError());
        return;
    }

    TestFailurePassesThrough();
    TestFileDetection();
    TestRegistryDetection();

    DeleteFileW(PresentFile);
}
