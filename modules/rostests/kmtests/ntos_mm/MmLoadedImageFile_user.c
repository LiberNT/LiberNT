/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the image file of a loaded driver stays in use until the driver unloads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <stdlib.h>
#include <strsafe.h>

static BOOL GetDriverSource(PWSTR Source, DWORD Count)
{
    DWORD Length, Slash, i;

    Length = GetModuleFileNameW(NULL, Source, Count);
    if (Length == 0 || Length >= Count)
        return FALSE;
    Slash = 0;
    for (i = 0; i < Length; i++)
    {
        if (Source[i] == L'\\')
            Slash = i + 1;
    }
    if (Slash == 0)
        return FALSE;
    Source[Slash] = UNICODE_NULL;
    return SUCCEEDED(StringCchCatW(Source, Count, L"example_drv.sys"));
}

static BOOL FindNtfsTestVolume(PWSTR Root, DWORD Count)
{
    WCHAR Label[MAX_PATH], FileSystem[MAX_PATH];
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        if (FAILED(StringCchPrintfW(Root, Count, L"%c:\\", Letter)))
            return FALSE;
        if (GetDriveTypeW(Root) != DRIVE_FIXED)
            continue;
        if (!GetVolumeInformationW(Root, Label, _countof(Label), NULL, NULL, NULL, FileSystem, _countof(FileSystem)))
            continue;
        if (_wcsicmp(Label, L"NTFSTEST") == 0 && _wcsicmp(FileSystem, L"NTFS") == 0)
            return TRUE;
    }
    return FALSE;
}

static BOOL CreateScratchDirectory(PCWSTR Base, PWSTR Directory, DWORD Count, PWSTR Service, DWORD ServiceCount)
{
    ULONG Index;

    for (Index = 0; Index < 100; Index++)
    {
        if (FAILED(StringCchPrintfW(Directory, Count, L"%sLoadedImage-%lu-%lu\\", Base, GetCurrentProcessId(), Index)) ||
            FAILED(StringCchPrintfW(Service, ServiceCount, L"Kmtest-LoadedImage-%lu-%lu", GetCurrentProcessId(), Index)))
            return FALSE;
        if (CreateDirectoryW(Directory, NULL))
            return TRUE;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return FALSE;
    }
    SetLastError(ERROR_ALREADY_EXISTS);
    return FALSE;
}

static VOID TestDirectory(SC_HANDLE Manager, PCWSTR Source, PCWSTR Base, PCSTR Label)
{
    WCHAR Directory[MAX_PATH], ServiceName[64], Image[MAX_PATH], Renamed[MAX_PATH];
    SERVICE_STATUS Status = { 0 };
    SC_HANDLE Service;
    PCWSTR Current;
    HANDLE File;
    DWORD Error;
    BOOL Result;

    if (!CreateScratchDirectory(Base, Directory, _countof(Directory), ServiceName, _countof(ServiceName)))
    {
        ok(FALSE, "%s: no scratch directory could be created: %lu\n", Label, GetLastError());
        return;
    }
    if (FAILED(StringCchPrintfW(Image, _countof(Image), L"%sLoadedImage_drv.sys", Directory)) ||
        FAILED(StringCchPrintfW(Renamed, _countof(Renamed), L"%sLoadedImage_drv.old", Directory)))
    {
        skip(FALSE, "%s: the directory name is too long\n", Label);
        ok(RemoveDirectoryW(Directory), "%s: RemoveDirectoryW failed with %lu\n", Label, GetLastError());
        return;
    }
    Result = CopyFileW(Source, Image, TRUE);
    ok(Result, "%s: CopyFileW failed with %lu\n", Label, GetLastError());
    if (!Result)
    {
        ok(RemoveDirectoryW(Directory), "%s: RemoveDirectoryW failed with %lu\n", Label, GetLastError());
        return;
    }

    Service = CreateServiceW(Manager, ServiceName, ServiceName, SERVICE_START | SERVICE_STOP | DELETE,
                             SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, Image,
                             NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "%s: CreateServiceW failed with %lu\n", Label, GetLastError());
    if (!Service)
    {
        ok(DeleteFileW(Image), "%s: DeleteFileW failed with %lu\n", Label, GetLastError());
        ok(RemoveDirectoryW(Directory), "%s: RemoveDirectoryW failed with %lu\n", Label, GetLastError());
        return;
    }
    Result = StartServiceW(Service, 0, NULL);
    ok(Result, "%s: StartServiceW failed with %lu\n", Label, GetLastError());
    if (!Result)
    {
        ok(DeleteService(Service), "%s: DeleteService failed with %lu\n", Label, GetLastError());
        CloseServiceHandle(Service);
        ok(DeleteFileW(Image), "%s: DeleteFileW failed with %lu\n", Label, GetLastError());
        ok(RemoveDirectoryW(Directory), "%s: RemoveDirectoryW failed with %lu\n", Label, GetLastError());
        return;
    }

    Current = Image;
    SetLastError(0xdeadbeef);
    Result = DeleteFileW(Image);
    Error = GetLastError();
    ok(!Result, "%s: The image file of a loaded driver was deleted\n", Label);
    ok(Error == ERROR_ACCESS_DENIED, "%s: DeleteFileW failed with %lu, expected %d\n", Label, Error,
       ERROR_ACCESS_DENIED);

    if (!Result)
    {
        SetLastError(0xdeadbeef);
        File = CreateFileW(Image, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        Error = GetLastError();
        ok(File == INVALID_HANDLE_VALUE, "%s: The image file of a loaded driver was opened for writing\n",
           Label);
        ok(Error == ERROR_SHARING_VIOLATION, "%s: CreateFileW failed with %lu, expected %d\n", Label, Error,
           ERROR_SHARING_VIOLATION);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);

        Result = MoveFileW(Image, Renamed);
        ok(Result, "%s: Renaming the image file of a loaded driver failed with %lu\n", Label, GetLastError());
        if (Result)
            Current = Renamed;
    }
    else
    {
        Current = NULL;
    }

    SetLastError(0xdeadbeef);
    Result = ControlService(Service, SERVICE_CONTROL_STOP, &Status);
    ok(Result, "%s: ControlService failed with %lu\n", Label, GetLastError());
    ok(Status.dwCurrentState == SERVICE_STOPPED, "%s: The service is in state %lu\n", Label,
       Status.dwCurrentState);
    ok(DeleteService(Service), "%s: DeleteService failed with %lu\n", Label, GetLastError());
    CloseServiceHandle(Service);

    if (Current)
    {
        Result = DeleteFileW(Current);
        ok(Result, "%s: The image file of an unloaded driver cannot be deleted: %lu\n", Label, GetLastError());
    }
    ok(RemoveDirectoryW(Directory), "%s: RemoveDirectoryW failed with %lu\n", Label, GetLastError());
}

START_TEST(MmLoadedImageFile)
{
    WCHAR Source[MAX_PATH], Directory[MAX_PATH];
    SC_HANDLE Manager;

    if (!GetDriverSource(Source, _countof(Source)) || GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES)
    {
        skip(FALSE, "example_drv.sys is not beside the test\n");
        return;
    }
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    ok(Manager != NULL, "OpenSCManagerW failed with %lu\n", GetLastError());
    if (!Manager)
        return;

    StringCchCopyW(Directory, _countof(Directory), Source);
    Directory[wcslen(Directory) - wcslen(L"example_drv.sys")] = UNICODE_NULL;
    TestDirectory(Manager, Source, Directory, "test directory");

    if (FindNtfsTestVolume(Directory, _countof(Directory)))
        TestDirectory(Manager, Source, Directory, "NTFS volume");
    else
        skip(FALSE, "No NTFS volume labeled NTFSTEST\n");

    CloseServiceHandle(Manager);
}
