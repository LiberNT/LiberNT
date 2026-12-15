/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test installing a driver catalog directly and with SP_COPY_OEMINF_CATALOG_ONLY
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <wincrypt.h>
#include <setupapi.h>
#include <wine/test.h>

typedef DWORD (WINAPI *PFN_INSTALL_CATALOG)(LPCWSTR, LPCWSTR, LPWSTR);

static const CHAR PackageInf[] =
    "[Version]\r\n"
    "Signature=\"$WINDOWS NT$\"\r\n"
    "Class=System\r\n"
    "ClassGuid={4d36e97d-e325-11ce-bfc1-08002be10318}\r\n"
    "Provider=%Lnt%\r\n"
    "DriverVer=12/13/2026,1.0.0.0\r\n"
    "CatalogFile=lntcatonly.cat\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Lnt%=Lnt,NTamd64,NTarm64,NTx86\r\n"
    "\r\n"
    "[Lnt.NTamd64]\r\n"
    "%Dev%=DevInstall,LNT_CATALOG_ONLY_TEST_DEVICE\r\n"
    "[Lnt.NTarm64]\r\n"
    "%Dev%=DevInstall,LNT_CATALOG_ONLY_TEST_DEVICE\r\n"
    "[Lnt.NTx86]\r\n"
    "%Dev%=DevInstall,LNT_CATALOG_ONLY_TEST_DEVICE\r\n"
    "\r\n"
    "[DevInstall.NT]\r\n"
    "\r\n"
    "[DevInstall.NT.Services]\r\n"
    "AddService=,2\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Lnt=\"LiberNT tests\"\r\n"
    "Dev=\"LiberNT catalog only test device\"\r\n";

static BOOL
WriteCatalog(const WCHAR *Path)
{
    static CHAR ListOid[] = "1.3.6.1.4.1.311.12.1.1";
    static CHAR MemberOid[] = "1.3.6.1.4.1.311.12.1.2";
    LPSTR Usage = ListOid;
    CMSG_SIGNED_ENCODE_INFO Sign = { sizeof(Sign) };
    CTL_INFO Info = { CTL_V1 };
    BYTE Buffer[1024];
    DWORD Size = sizeof(Buffer), Written = 0;
    HANDLE File;

    Info.SubjectUsage.cUsageIdentifier = 1;
    Info.SubjectUsage.rgpszUsageIdentifier = &Usage;
    Info.SubjectAlgorithm.pszObjId = MemberOid;
    GetSystemTimeAsFileTime(&Info.ThisUpdate);
    if (!CryptMsgEncodeAndSignCTL(PKCS_7_ASN_ENCODING | X509_ASN_ENCODING, &Info, &Sign, 0, Buffer, &Size))
        return FALSE;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Buffer, Size, &Written, NULL);
    CloseHandle(File);
    return Written == Size;
}

static VOID
GetCatalogPath(WCHAR *Path, const WCHAR *Name)
{
    GetSystemWindowsDirectoryW(Path, MAX_PATH);
    lstrcatW(Path, L"\\system32\\CatRoot\\{F750E6C3-38EE-11D1-85E5-00C04FC295EE}\\");
    lstrcatW(Path, Name);
}

static VOID
TestCatalogOnly(VOID)
{
    WCHAR Dir[MAX_PATH], Inf[MAX_PATH], Catalog[MAX_PATH], Published[MAX_PATH] = L"", Name[MAX_PATH], Installed[MAX_PATH];
    WCHAR *Component = NULL;
    DWORD Written = 0, Pass;
    HANDLE File;
    BOOL Ret;

    GetTempPathW(ARRAYSIZE(Dir), Dir);
    lstrcatW(Dir, L"lntcatonly");
    CreateDirectoryW(Dir, NULL);
    wsprintfW(Inf, L"%s\\lntcatonly.inf", Dir);
    wsprintfW(Catalog, L"%s\\lntcatonly.cat", Dir);

    File = CreateFileW(Inf, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The INF was not created, error %lu\n", GetLastError());
    WriteFile(File, PackageInf, sizeof(PackageInf) - 1, &Written, NULL);
    CloseHandle(File);
    ok(WriteCatalog(Catalog), "The catalog was not written, error 0x%lx\n", GetLastError());

    for (Pass = 0; Pass < 2; Pass++)
    {
        Published[0] = UNICODE_NULL;
        Component = NULL;
        Ret = SetupCopyOEMInfW(Inf, NULL, SPOST_NONE, SP_COPY_OEMINF_CATALOG_ONLY, Published, ARRAYSIZE(Published),
                               NULL, &Component);
        ok(Ret, "Pass %lu: SetupCopyOEMInfW failed, error 0x%lx\n", Pass, GetLastError());
        if (!Ret || !Component)
            break;
        ok(GetFileAttributesW(Published) != INVALID_FILE_ATTRIBUTES, "Pass %lu: %s was not published\n", Pass,
           wine_dbgstr_w(Published));
        ok(GetFileAttributesW(Inf) != INVALID_FILE_ATTRIBUTES, "Pass %lu: the source INF is gone\n", Pass);

        lstrcpyW(Name, Component);
        lstrcpyW(wcsrchr(Name, L'.'), L".cat");
        GetCatalogPath(Installed, Name);
        ok(GetFileAttributesW(Installed) != INVALID_FILE_ATTRIBUTES, "Pass %lu: %s was not installed\n", Pass,
           wine_dbgstr_w(Installed));
        SetFileAttributesW(Installed, FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(Installed);
    }

    if (Component)
        SetupUninstallOEMInfW(Component, SUOI_FORCEDELETE, NULL);
    DeleteFileW(Catalog);
    DeleteFileW(Inf);
    RemoveDirectoryW(Dir);
}

START_TEST(InstallCatalog)
{
    static const WCHAR Name[] = L"lnt_installcatalog_test.cat";
    PFN_INSTALL_CATALOG InstallCatalog;
    WCHAR Source[MAX_PATH], Expected[MAX_PATH], Installed[MAX_PATH];
    DWORD Error;

    InstallCatalog = (PFN_INSTALL_CATALOG)GetProcAddress(LoadLibraryW(L"setupapi.dll"), "pSetupInstallCatalog");
    ok(InstallCatalog != NULL, "pSetupInstallCatalog is not exported\n");
    if (!InstallCatalog)
        return;

    GetTempPathW(ARRAYSIZE(Source), Source);
    lstrcatW(Source, L"lnt_source.cat");
    ok(WriteCatalog(Source), "The catalog was not written, error 0x%lx\n", GetLastError());

    GetCatalogPath(Expected, Name);

    Error = InstallCatalog(Source, NULL, NULL);
    ok(Error == ERROR_INVALID_PARAMETER, "No name: got %lu\n", Error);

    Installed[0] = UNICODE_NULL;
    Error = InstallCatalog(Source, Name, Installed);
    ok(Error == NO_ERROR, "Install: got %lu\n", Error);
    ok(!lstrcmpiW(Installed, Expected), "Installed as %s\n", wine_dbgstr_w(Installed));
    ok(GetFileAttributesW(Expected) != INVALID_FILE_ATTRIBUTES, "%s does not exist\n", wine_dbgstr_w(Expected));

    Installed[0] = UNICODE_NULL;
    Error = InstallCatalog(Source, Name, Installed);
    ok(Error == NO_ERROR, "Second install: got %lu\n", Error);
    ok(!lstrcmpiW(Installed, Expected), "Second install as %s\n", wine_dbgstr_w(Installed));

    Error = InstallCatalog(Source, Name, NULL);
    ok(Error == NO_ERROR, "No buffer: got %lu\n", Error);

    SetFileAttributesW(Expected, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(Expected);
    DeleteFileW(Source);

    TestCatalogOnly();
}
