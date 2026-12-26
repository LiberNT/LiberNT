/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot components install a package with license terms only after the user accepts them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "setuphost.h"
#include "base/setup/libernt/apps.c"
#include "base/setup/libernt/license.c"

#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("line %d: check failed: %s\n", __LINE__, #e); } } while (0)
#define PAGE ((HWND)0x1234)
#define FOLDER L"C:\\cache\\key\\package.exe.d"

static unsigned Checks, Failures;
static BOOL Accept;
static ULONG Extracted, Asked, Installed, Discarded;
static DWORD ExtractResult;
static WCHAR InstalledPath[MAX_PATH];
static PCWSTR Present[3];

BOOL WINAPI CreateProcessW(LPCWSTR Name, LPWSTR Line, LPSECURITY_ATTRIBUTES Pa, LPSECURITY_ATTRIBUTES Ta, BOOL Inherit,
                           DWORD Flags, LPVOID Environment, LPCWSTR Directory, LPSTARTUPINFOW Startup,
                           LPPROCESS_INFORMATION Process)
{
    Extracted++;
    CHECK(wcsstr(Line, L"/q /x:\"" FOLDER L"\"") != NULL);
    Process->hProcess = Process->hThread = (HANDLE)1;
    return TRUE;
}
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Timeout) { return WAIT_OBJECT_0; }
BOOL WINAPI GetExitCodeProcess(HANDLE Process, LPDWORD Code) { *Code = ExtractResult; return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { return TRUE; }
VOID PkgqCacheDiscardFolder(PCWSTR Folder) { Discarded++; }
INSTALLUILEVEL WINAPI MsiSetInternalUI(INSTALLUILEVEL Level, HWND *Window) { return Level; }
UINT WINAPI MsiInstallProductW(LPCWSTR Path, LPCWSTR Line)
{
    Installed++;
    wcscpy(InstalledPath, Path);
    return ERROR_SUCCESS;
}
LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    POOBE_LICENSE License = (POOBE_LICENSE)lParam;

    Asked++;
    CHECK(Window == PAGE && Message == PM_COMPONENT_LICENSE);
    CHECK(Extracted == 1 && Discarded == 1 && Installed == 0);
    CHECK(!wcscmp(License->Folder, FOLDER) && !wcscmp(License->File, L"eula.rtf"));
    CHECK(!License->Accepted);
    License->Accepted = Accept;
    return 0;
}
DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Present); Index++)
        if (Present[Index] && !wcscmp(Path, Present[Index]))
            return FILE_ATTRIBUTE_NORMAL;
    return INVALID_FILE_ATTRIBUTES;
}

static DWORD Run(PCWSTR License, HWND Page, BOOL Answer, DWORD Extract)
{
    OOBE_APP App;

    memset(&App, 0, sizeof(App));
    wcscpy(App.Name, L"Package");
    wcscpy(App.Extract, L"/q /x:");
    wcscpy(App.Package, L"package.msi");
    wcscpy(App.WindowsLicense, License);
    App.Msi = TRUE;
    Accept = Answer;
    ExtractResult = Extract;
    Extracted = Asked = Installed = Discarded = 0;
    InstalledPath[0] = 0;
    return RunPackage(&App, L"C:\\cache\\key\\package.exe", Page);
}

static VOID CheckTerms(LANGID Language, PCWSTR Expected)
{
    WCHAR Path[MAX_PATH];
    BOOL Found = FindLicenseTerms(L"C:\\d", L"eula.rtf", Language, Path, ARRAYSIZE(Path));

    CHECK(Found == (Expected != NULL));
    CHECK(!wcscmp(Path, Expected ? Expected : L""));
}

int main(void)
{
    OOBE_APP App = {0};
    DWORD Result = Run(L"eula.rtf", PAGE, FALSE, 0);

    CHECK(Result == ERROR_INSTALL_USEREXIT);
    CHECK(Asked == 1 && Installed == 0 && Discarded == 2);
    CHECK(OobeNormalizeInstallResult(&App, Result) == ERROR_INSTALL_USEREXIT);
    CHECK(!App.RestartRequired);

    CHECK(Run(L"eula.rtf", PAGE, TRUE, 0) == ERROR_SUCCESS);
    CHECK(Asked == 1 && Installed == 1 && Discarded == 2);
    CHECK(!wcscmp(InstalledPath, FOLDER L"\\package.msi"));

    /* An unattended install has no page to accept the terms on */
    CHECK(Run(L"eula.rtf", NULL, TRUE, 0) == ERROR_INSTALL_USEREXIT);
    CHECK(Asked == 0 && Installed == 0 && Discarded == 2);

    CHECK(Run(L"eula.rtf", PAGE, TRUE, 5) == 5);
    CHECK(Asked == 0 && Installed == 0 && Discarded == 2);

    CHECK(Run(L"", PAGE, FALSE, 0) == ERROR_SUCCESS);
    CHECK(Asked == 0 && Installed == 1);

    Present[0] = L"C:\\d\\1033\\eula.rtf";
    Present[1] = L"C:\\d\\1036\\eula.rtf";
    Present[2] = L"C:\\d\\2070\\eula.rtf";
    CheckTerms(0x040C, L"C:\\d\\1036\\eula.rtf");
    CheckTerms(0x0C0C, L"C:\\d\\1036\\eula.rtf");
    CheckTerms(0x0816, L"C:\\d\\2070\\eula.rtf");
    CheckTerms(0x0421, L"C:\\d\\1033\\eula.rtf");
    Present[0] = NULL;
    CheckTerms(0x0421, NULL);
    return (printf("%u checks, %u failures\n", Checks, Failures), Failures != 0);
}
