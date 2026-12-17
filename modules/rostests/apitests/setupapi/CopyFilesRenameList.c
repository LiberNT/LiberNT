/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every line of a CopyFiles list is copied, also from a source path longer than 128 characters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <winreg.h>
#include <winsvc.h>
#include <setupapi.h>
#include <strsafe.h>

#define TEST_DIRID 32768

static const char TestInf[] =
    "[Version]\r\n"
    "Signature   = \"$WINDOWS NT$\"\r\n"
    "Class=Bluetooth\r\n"
    "\r\n"
    "[SourceDisksNames]\r\n"
    "1 = %DiskId1%,,,\"\"\r\n"
    "\r\n"
    "[SourceDisksFiles]\r\n"
    "PidVid_List.dat         = 1\r\n"
    "first_chip_rom_patch_new.dat             =   1\r\n"
    "second_chip_rom_patch_new.dat             =   1\r\n"
    "\r\n"
    "[DestinationDirs]\r\n"
    "Patch.CopyList = 32768\r\n"
    "\r\n"
    "[Install]\r\n"
    "CopyFiles=Patch.CopyList\r\n"
    "\r\n"
    "[Patch.CopyList]\r\n"
    "PidVid_List,PidVid_List.dat,,0x00002000\r\n"
    "first_chip_rom_patch_new,first_chip_rom_patch_new.dat,,0x00002000\r\n"
    "second_chip_rom_patch_new,second_chip_rom_patch_new.dat,,0x00002000\r\n"
    "\r\n"
    "[Strings]\r\n"
    "DiskId1 = \"Test Disk\"\r\n";

static const PCWSTR Sources[] = { L"PidVid_List.dat", L"first_chip_rom_patch_new.dat", L"second_chip_rom_patch_new.dat" };
static const PCWSTR Targets[] = { L"PidVid_List", L"first_chip_rom_patch_new", L"second_chip_rom_patch_new" };

/* A directory that no other run uses: GetTempFileNameW creates a file of a new name, which makes room for it */
static BOOL
CreateOwnDirectory(PWSTR Directory)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length = GetTempPathW(ARRAYSIZE(Temp), Temp);

    if (Length == 0 || Length >= ARRAYSIZE(Temp) || !GetTempFileNameW(Temp, L"lnt", 0, Directory) ||
        !DeleteFileW(Directory) || !CreateDirectoryW(Directory, NULL))
    {
        ok(FALSE, "No directory for the test: %lu\n", GetLastError());
        return FALSE;
    }
    return TRUE;
}

static BOOL WriteFileData(PCWSTR Path, const void *Data, DWORD Length)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Cannot create %ls: %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Data, Length, &Written, NULL);
    ok(Result && Written == Length, "Cannot write %ls: %lu\n", Path, GetLastError());
    CloseHandle(File);
    return Result && Written == Length;
}

static void CheckCopy(PCWSTR Directory, PCWSTR Name, PCWSTR Expected)
{
    WCHAR Path[MAX_PATH];
    CHAR Data[64] = { 0 }, Wanted[64];
    HANDLE File;
    DWORD Read = 0;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Directory, Name);
    StringCchPrintfA(Wanted, ARRAYSIZE(Wanted), "%ls", Expected);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls was not copied: %lu\n", Name, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(ReadFile(File, Data, sizeof(Data) - 1, &Read, NULL) && Read == strlen(Wanted) && !memcmp(Data, Wanted, Read),
       "%ls holds '%s', not '%s'\n", Name, Data, Wanted);
    CloseHandle(File);
    DeleteFileW(Path);
}

START_TEST(CopyFilesRenameList)
{
    WCHAR Temp[MAX_PATH], Source[MAX_PATH], Target[MAX_PATH], Path[MAX_PATH];
    PVOID Context;
    HINF Inf;
    BOOL Result;
    ULONG Index;

    if (!CreateOwnDirectory(Temp))
        return;
    StringCchPrintfW(Source, ARRAYSIZE(Source), L"%s\\CopyFilesRenameSource", Temp);
    CreateDirectoryW(Source, NULL);
    StringCchCatW(Source, ARRAYSIZE(Source), L"\\a_driver_package_folder.inf_amd64_0123456789abcdef0123456789abcdef");
    CreateDirectoryW(Source, NULL);
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\CopyFilesRenameTarget", Temp);
    CreateDirectoryW(Target, NULL);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Source, Sources[2]);
    ok(wcslen(Path) > 128, "The source path %ls is not longer than OpenFile accepts\n", Path);

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\test.inf", Source);
    if (!WriteFileData(Path, TestInf, sizeof(TestInf) - 1))
        return;
    for (Index = 0; Index < ARRAYSIZE(Sources); Index++)
    {
        CHAR Data[64];
        WCHAR File[MAX_PATH];

        StringCchPrintfA(Data, ARRAYSIZE(Data), "%ls", Sources[Index]);
        StringCchPrintfW(File, ARRAYSIZE(File), L"%s\\%s", Source, Sources[Index]);
        WriteFileData(File, Data, (DWORD)strlen(Data));
    }

    Inf = SetupOpenInfFileW(Path, NULL, INF_STYLE_WIN4, NULL);
    ok(Inf != INVALID_HANDLE_VALUE, "SetupOpenInfFileW failed: %lu\n", GetLastError());
    if (Inf == INVALID_HANDLE_VALUE)
        return;
    ok(SetupSetDirectoryIdW(Inf, TEST_DIRID, Target), "SetupSetDirectoryIdW failed: %lu\n", GetLastError());

    Context = SetupInitDefaultQueueCallbackEx(NULL, INVALID_HANDLE_VALUE, 0, 0, NULL);
    ok(Context != NULL, "SetupInitDefaultQueueCallbackEx failed: %lu\n", GetLastError());
    Result = SetupInstallFromInfSectionW(NULL, Inf, L"Install", SPINST_FILES, NULL, Source,
                                         SP_COPY_NOSKIP, SetupDefaultQueueCallbackW, Context, NULL, NULL);
    ok(Result, "SetupInstallFromInfSectionW failed: %lu\n", GetLastError());
    SetupTermDefaultQueueCallback(Context);
    SetupCloseInfFile(Inf);

    for (Index = 0; Index < ARRAYSIZE(Targets); Index++)
        CheckCopy(Target, Targets[Index], Sources[Index]);

    for (Index = 0; Index < ARRAYSIZE(Sources); Index++)
    {
        WCHAR File[MAX_PATH];

        StringCchPrintfW(File, ARRAYSIZE(File), L"%s\\%s", Source, Sources[Index]);
        DeleteFileW(File);
    }
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\test.inf", Source);
    DeleteFileW(Path);
    RemoveDirectoryW(Source);
    *wcsrchr(Source, L'\\') = UNICODE_NULL;
    RemoveDirectoryW(Source);
    RemoveDirectoryW(Target);
    RemoveDirectoryW(Temp);
}
