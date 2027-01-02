/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Removal of an installed file while another handle denies delete sharing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <msi.h>
#include <msidefs.h>
#include <msiquery.h>
#include <strsafe.h>

#define PRODUCT_CODE L"{04D82688-C603-4BEA-8D85-6752E5B57E9C}"

static const PCWSTR Tables[] =
{
    L"CREATE TABLE `Property` (`Property` CHAR(72) NOT NULL, `Value` CHAR(0) NOT NULL PRIMARY KEY `Property`)",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductName', 'msi_apitest removeinuse')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductVersion', '1.0.0')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductLanguage', '1033')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('Manufacturer', 'LiberNT')",
    L"INSERT INTO `Property` (`Property`, `Value`) VALUES ('ProductCode', '" PRODUCT_CODE L"')",
    L"CREATE TABLE `Directory` (`Directory` CHAR(72) NOT NULL, `Directory_Parent` CHAR(72), `DefaultDir` CHAR(255) NOT NULL LOCALIZABLE PRIMARY KEY `Directory`)",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('TARGETDIR', '', 'SourceDir')",
    L"INSERT INTO `Directory` (`Directory`, `Directory_Parent`, `DefaultDir`) VALUES ('INSTALLDIR', 'TARGETDIR', '.')",
    L"CREATE TABLE `Feature` (`Feature` CHAR(38) NOT NULL, `Feature_Parent` CHAR(38), `Title` CHAR(64), `Description` CHAR(255), `Display` SHORT, `Level` SHORT NOT NULL, `Directory_` CHAR(72), `Attributes` SHORT NOT NULL PRIMARY KEY `Feature`)",
    L"INSERT INTO `Feature` (`Feature`, `Feature_Parent`, `Title`, `Description`, `Display`, `Level`, `Directory_`, `Attributes`) VALUES ('f', '', '', '', 0, 1, '', 0)",
    L"CREATE TABLE `Component` (`Component` CHAR(72) NOT NULL, `ComponentId` CHAR(38), `Directory_` CHAR(72) NOT NULL, `Attributes` SHORT NOT NULL, `Condition` CHAR(255), `KeyPath` CHAR(72) PRIMARY KEY `Component`)",
    L"INSERT INTO `Component` (`Component`, `ComponentId`, `Directory_`, `Attributes`, `Condition`, `KeyPath`) VALUES ('c', '{76DFE0D4-45C5-4F39-82DF-0281BD23EF37}', 'INSTALLDIR', 0, '', 'file')",
    L"CREATE TABLE `FeatureComponents` (`Feature_` CHAR(38) NOT NULL, `Component_` CHAR(72) NOT NULL PRIMARY KEY `Feature_`, `Component_`)",
    L"INSERT INTO `FeatureComponents` (`Feature_`, `Component_`) VALUES ('f', 'c')",
    L"CREATE TABLE `File` (`File` CHAR(72) NOT NULL, `Component_` CHAR(72) NOT NULL, `FileName` CHAR(255) NOT NULL LOCALIZABLE, `FileSize` LONG NOT NULL, `Version` CHAR(72), `Language` CHAR(20), `Attributes` SHORT, `Sequence` LONG NOT NULL PRIMARY KEY `File`)",
    L"INSERT INTO `File` (`File`, `Component_`, `FileName`, `FileSize`, `Version`, `Language`, `Attributes`, `Sequence`) VALUES ('file', 'c', 'held.dll', 5, '', '', 8192, 1)",
    L"CREATE TABLE `Media` (`DiskId` SHORT NOT NULL, `LastSequence` LONG NOT NULL, `DiskPrompt` CHAR(64), `Cabinet` CHAR(255), `VolumeLabel` CHAR(32), `Source` CHAR(72) PRIMARY KEY `DiskId`)",
    L"INSERT INTO `Media` (`DiskId`, `LastSequence`, `DiskPrompt`, `Cabinet`, `VolumeLabel`, `Source`) VALUES (1, 1, '', '', 'DISK1', '')",
    L"CREATE TABLE `InstallExecuteSequence` (`Action` CHAR(72) NOT NULL, `Condition` CHAR(255), `Sequence` SHORT PRIMARY KEY `Action`)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostInitialize', 100)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('FileCost', 200)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('CostFinalize', 300)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallValidate', 400)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallInitialize', 500)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('ProcessComponents', 550)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RemoveFiles', 580)",
    L"CREATE TABLE `CustomAction` (`Action` CHAR(72) NOT NULL, `Type` SHORT NOT NULL, `Source` CHAR(72), "
        L"`Target` CHAR(255) PRIMARY KEY `Action`)",
    L"INSERT INTO `CustomAction` (`Action`, `Type`, `Target`) VALUES ('AbortRemoval', 19, 'Rollback requested')",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('InstallExecute', 'ABORTREMOVAL', 585)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Condition`, `Sequence`) VALUES ('AbortRemoval', 'ABORTREMOVAL', 590)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFiles', 600)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('RegisterProduct', 650)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishFeatures', 655)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('PublishProduct', 660)",
    L"INSERT INTO `InstallExecuteSequence` (`Action`, `Sequence`) VALUES ('InstallFinalize', 700)",
    NULL
};

static WCHAR Package[MAX_PATH];

static PCWSTR PackageTemplate(void)
{
    SYSTEM_INFO info;

    GetSystemInfo(&info);
    switch (info.wProcessorArchitecture)
    {
        case PROCESSOR_ARCHITECTURE_INTEL: return L"Intel;1033";
        case PROCESSOR_ARCHITECTURE_AMD64: return L"x64;1033";
        case PROCESSOR_ARCHITECTURE_ARM64: return L"Arm64;1033";
        default: return NULL;
    }
}

static BOOL RunQueries(MSIHANDLE db, const PCWSTR *queries)
{
    MSIHANDLE view;
    UINT r;

    for (; *queries; queries++)
    {
        r = MsiDatabaseOpenViewW(db, *queries, &view);
        if (r != ERROR_SUCCESS)
            return FALSE;
        r = MsiViewExecute(view, 0);
        MsiViewClose(view);
        MsiCloseHandle(view);
        if (r != ERROR_SUCCESS)
            return FALSE;
    }
    return TRUE;
}

static BOOL CreatePackage(PCWSTR template)
{
    MSIHANDLE db, summary;
    BOOL res;

    DeleteFileW(Package);
    if (MsiOpenDatabaseW(Package, (LPCWSTR)MSIDBOPEN_CREATE, &db) != ERROR_SUCCESS)
        return FALSE;
    res = RunQueries(db, Tables);
    if (res && MsiGetSummaryInformationW(db, NULL, 5, &summary) == ERROR_SUCCESS)
    {
        res = MsiSummaryInfoSetPropertyW(summary, PID_TEMPLATE, VT_LPSTR, 0, NULL, template) == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_REVNUMBER, VT_LPSTR, 0, NULL,
                                         L"{8DD0828B-CBAF-4BAD-A3A5-11A8C7E99B38}") == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_PAGECOUNT, VT_I4, 200, NULL, NULL) == ERROR_SUCCESS &&
              MsiSummaryInfoSetPropertyW(summary, PID_WORDCOUNT, VT_I4, 8, NULL, NULL) == ERROR_SUCCESS &&
              MsiSummaryInfoPersist(summary) == ERROR_SUCCESS;
        MsiCloseHandle(summary);
    }
    else
    {
        res = FALSE;
    }
    res = res && MsiDatabaseCommit(db) == ERROR_SUCCESS;
    MsiCloseHandle(db);
    return res;
}

enum use_mode { Unused, HeldOpen, LoadedImage, RollbackImage };

static void TestRemove(PCWSTR directory, PCWSTR source, enum use_mode mode)
{
    WCHAR args[MAX_PATH + 80], path[MAX_PATH];
    HANDLE file = INVALID_HANDLE_VALUE;
    HMODULE module = NULL;
    UINT r;

    StringCbPrintfW(path, sizeof(path), L"%ls\\held.dll", directory);
    StringCbPrintfW(args, sizeof(args), L"INSTALLDIR=\"%ls\" REBOOT=ReallySuppress", directory);
    r = MsiInstallProductW(Package, args);
    ok(r == ERROR_SUCCESS, "Install returned %u\n", r);
    if (r != ERROR_SUCCESS)
        return;

    ok(GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES, "Installed file missing\n");
    if (mode == LoadedImage || mode == RollbackImage)
    {
        module = LoadLibraryExW(path, NULL, DONT_RESOLVE_DLL_REFERENCES);
        ok(module != NULL, "Load failed %lu\n", GetLastError());
    }
    else if (mode == HeldOpen)
    {
        file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        ok(file != INVALID_HANDLE_VALUE, "Cannot open installed file, error %lu\n", GetLastError());
    }

    StringCbCatW(args, sizeof(args), L" REMOVE=ALL");
    if (mode == RollbackImage)
    {
        WCHAR abort_args[MAX_PATH + 100];
        WIN32_FILE_ATTRIBUTE_DATA before, after;

        if (module && GetFileAttributesExW(path, GetFileExInfoStandard, &before) && DeleteFileW(source))
        {
            StringCbPrintfW(abort_args, sizeof(abort_args), L"%ls ABORTREMOVAL=1", args);
            r = MsiInstallProductW(Package, abort_args);
            ok(r == ERROR_INSTALL_FAILURE, "Aborted removal returned %u\n", r);
            ok(GetFileAttributesExW(path, GetFileExInfoStandard, &after) &&
               after.nFileSizeLow == before.nFileSizeLow, "Rollback lost the installed image\n");
            ok(MsiQueryProductStateW(PRODUCT_CODE) == INSTALLSTATE_DEFAULT, "Rollback lost registration\n");
        }
        else
            ok(FALSE, "Cannot prepare source-free rollback, error %lu\n", GetLastError());
        if (module)
            FreeLibrary(module);
        goto cleanup;
    }
    r = MsiInstallProductW(Package, args);
    /* LiberNT leaves a share-locked file in place and returns success.
     * Windows 11 can also request a restart for that file. */
    trace("Mode %u uninstall returned %u\n", mode, r);
    if (mode == HeldOpen && is_reactos())
        ok(r == ERROR_SUCCESS, "LiberNT share-locked uninstall returned %u\n", r);
    else
        ok(r == ERROR_SUCCESS || (mode != Unused && r == ERROR_SUCCESS_REBOOT_REQUIRED),
           "Mode %u uninstall returned %u\n", mode, r);
    if (mode == HeldOpen)
    {
        ok(GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES, "Share-locked file disappeared\n");
        if (file != INVALID_HANDLE_VALUE)
            CloseHandle(file);
    }
    else
    {
        DWORD attrs = GetFileAttributesW(path);
        DWORD error = GetLastError();
        BOOL missing = attrs == INVALID_FILE_ATTRIBUTES &&
                       (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND);

        ok(missing, "Mode %u returned attributes 0x%08lx, error %lu\n", mode, attrs, error);
        if (module)
        {
            BOOL replaced = FALSE;

            if (missing)
            {
                BOOL directory_ready = error != ERROR_PATH_NOT_FOUND || CreateDirectoryW(directory, NULL);

                ok(directory_ready, "Could not recreate the installation directory: %lu\n", GetLastError());
                if (directory_ready)
                {
                    replaced = CopyFileW(source, path, TRUE);
                    ok(replaced, "Could not reuse the installed path while the image was loaded: %lu\n", GetLastError());
                }
            }
            ok(FreeLibrary(module), "Could not release the old image: %lu\n", GetLastError());
            if (replaced)
                ok(GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES, "Replacement disappeared after unload\n");
        }
    }
cleanup:
    if (MsiQueryProductStateW(PRODUCT_CODE) != INSTALLSTATE_UNKNOWN)
        MsiInstallProductW(Package, args);
    ok(MsiQueryProductStateW(PRODUCT_CODE) == INSTALLSTATE_UNKNOWN, "Product still registered\n");
    DeleteFileW(path);
}

START_TEST(removeinuse)
{
    WCHAR temp[MAX_PATH], work[MAX_PATH], source[MAX_PATH], target[MAX_PATH];
    PCWSTR platform = PackageTemplate();
    INSTALLUILEVEL ui;
    WCHAR image[MAX_PATH];

    if (!platform || MsiQueryProductStateW(PRODUCT_CODE) != INSTALLSTATE_UNKNOWN)
    {
        skip("Unsupported platform or test package already installed\n");
        return;
    }
    if (!GetTempPathW(ARRAYSIZE(temp), temp) || !GetTempFileNameW(temp, L"msi", 0, work) ||
        !DeleteFileW(work) || !CreateDirectoryW(work, NULL))
    {
        skip("Cannot create temporary directory\n");
        return;
    }
    StringCbPrintfW(Package, sizeof(Package), L"%ls\\remove.msi", work);
    StringCbPrintfW(source, sizeof(source), L"%ls\\held.dll", work);
    StringCbPrintfW(target, sizeof(target), L"%ls\\target", work);
    if (GetModuleFileNameW(NULL, image, ARRAYSIZE(image)) && CopyFileW(image, source, TRUE) && CreatePackage(platform))
    {
        ui = MsiSetInternalUI(INSTALLUILEVEL_NONE, NULL);
        TestRemove(target, source, Unused);
        TestRemove(target, source, HeldOpen);
        TestRemove(target, source, LoadedImage);
        TestRemove(target, source, RollbackImage);
        MsiSetInternalUI(ui, NULL);
    }
    else
        skip("Cannot create test package\n");

    DeleteFileW(source);
    DeleteFileW(Package);
    RemoveDirectoryW(target);
    RemoveDirectoryW(work);
}
