/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for GetStorageDependencyInformation on disks that are not virtual
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <virtdisk.h>

#define FILL 0xCC
#define USED 0xDEADBEEF

typedef DWORD (WINAPI *PFN_DEPENDENCY)(HANDLE, GET_STORAGE_DEPENDENCY_FLAG, ULONG, PSTORAGE_DEPENDENCY_INFO, PULONG);

static PFN_DEPENDENCY pDependency;

static void Check(PCSTR What, HANDLE Handle, ULONG Flags, ULONG Version, ULONG Size, DWORD Expected, BOOL Cleared, ULONG ExpectedUsed)
{
    static UCHAR Buffer[4096];
    PSTORAGE_DEPENDENCY_INFO Info = (PSTORAGE_DEPENDENCY_INFO)Buffer;
    ULONG Used = USED, Index, Wrong = 0, First = 0;
    DWORD Error;

    memset(Buffer, FILL, sizeof(Buffer));
    Info->Version = Version;
    Error = pDependency(Handle, Flags, Size, Info, &Used);
    ok(Error == Expected, "%s flags %lu version %lu size %lu: error 0x%lx, expected 0x%lx\n", What, Flags, Version, Size, Error, Expected);
    ok(Used == ExpectedUsed, "%s flags %lu version %lu size %lu: used 0x%lx\n", What, Flags, Version, Size, Used);
    ok(Info->Version == (Cleared && Expected != ERROR_SUCCESS ? 0 : Version), "%s flags %lu version %lu size %lu: version now %d\n", What, Flags, Version, Size, Info->Version);
    for (Index = sizeof(Info->Version); Index < sizeof(Buffer); Index++)
    {
        if (Buffer[Index] != (Cleared && Index < Size ? 0 : FILL) && !Wrong++)
            First = Index;
    }
    ok(!Wrong, "%s flags %lu version %lu size %lu: %lu wrong bytes from %lu\n", What, Flags, Version, Size, Wrong, First);
}

static void TestDisk(PCSTR What, PCWSTR Name)
{
    static const ULONG Sizes[] = { sizeof(STORAGE_DEPENDENCY_INFO), sizeof(STORAGE_DEPENDENCY_INFO) + 1, 128, 4096 };
    HANDLE Handle = CreateFileW(Name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ULONG Flags, Version, Index;

    ok(Handle != INVALID_HANDLE_VALUE, "%s: open %ls error %lu\n", What, Name, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    for (Flags = 0; Flags < 4; Flags++)
    {
        for (Version = 0; Version < 4; Version++)
        {
            Check(What, Handle, Flags, Version, 0, ERROR_INVALID_PARAMETER, FALSE, USED);
            Check(What, Handle, Flags, Version, sizeof(STORAGE_DEPENDENCY_INFO) - 1, ERROR_INVALID_PARAMETER, FALSE, USED);
            for (Index = 0; Index < RTL_NUMBER_OF(Sizes); Index++)
            {
                if (Version != STORAGE_DEPENDENCY_INFO_VERSION_1 && Version != STORAGE_DEPENDENCY_INFO_VERSION_2)
                    Check(What, Handle, Flags, Version, Sizes[Index], ERROR_INVALID_LEVEL, FALSE, USED);
                else if (Flags == GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE)
                    Check(What, Handle, Flags, Version, Sizes[Index], ERROR_INVALID_PARAMETER, FALSE, USED);
                else if (Flags == GET_STORAGE_DEPENDENCY_FLAG_NONE)
                    Check(What, Handle, Flags, Version, Sizes[Index], ERROR_SUCCESS, TRUE, sizeof(STORAGE_DEPENDENCY_INFO));
                else
                    Check(What, Handle, Flags, Version, Sizes[Index], ERROR_VIRTDISK_NOT_VIRTUAL_DISK, TRUE, USED);
            }
        }
    }
    CloseHandle(Handle);
}

static void TestArguments(PCWSTR Name)
{
    static const ULONG Flags[] = { 4, 5, 6, 7, 0x80000000 };
    STORAGE_DEPENDENCY_INFO Info;
    HANDLE Handle = CreateFileW(Name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ULONG Index, Used = USED;
    DWORD Error;

    ok(Handle != INVALID_HANDLE_VALUE, "open %ls error %lu\n", Name, GetLastError());
    for (Index = 0; Index < RTL_NUMBER_OF(Flags); Index++)
        Check("other flags", Handle, Flags[Index], 2, 4096, ERROR_INVALID_PARAMETER, FALSE, USED);
    Check("other flags", Handle, 4, 3, 4096, ERROR_INVALID_LEVEL, FALSE, USED);

    Error = pDependency(Handle, 0, sizeof(Info), NULL, &Used);
    ok(Error == ERROR_INVALID_PARAMETER, "no buffer: error 0x%lx\n", Error);
    ok(Used == USED, "no buffer: used 0x%lx\n", Used);
    memset(&Info, FILL, sizeof(Info));
    Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_2;
    Error = pDependency(Handle, 0, sizeof(Info), &Info, NULL);
    ok(Error == ERROR_SUCCESS, "no size: error 0x%lx\n", Error);
    ok(Info.NumberEntries == 0, "no size: %lu entries\n", Info.NumberEntries);
    ok(Info.Version2Entries[0].HostVolumeName == NULL, "no size: host volume %p\n", Info.Version2Entries[0].HostVolumeName);
    memset(&Info, FILL, sizeof(Info));
    Info.Version = STORAGE_DEPENDENCY_INFO_VERSION_2;
    Error = pDependency(Handle, GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES, sizeof(Info), &Info, NULL);
    ok(Error == ERROR_VIRTDISK_NOT_VIRTUAL_DISK, "no size, host volumes: error 0x%lx\n", Error);
    ok(Info.Version2Entries[0].HostVolumeName == NULL, "no size, host volumes: host volume %p\n", Info.Version2Entries[0].HostVolumeName);
    CloseHandle(Handle);

    Check("no handle", NULL, 0, 2, 4096, ERROR_INVALID_HANDLE, FALSE, USED);
    Check("no handle", INVALID_HANDLE_VALUE, 0, 2, 4096, ERROR_INVALID_HANDLE, FALSE, USED);
    Check("no handle", NULL, 1, 1, 4096, ERROR_INVALID_HANDLE, TRUE, USED);
    Check("no handle", NULL, 0, 3, 4096, ERROR_INVALID_LEVEL, FALSE, USED);
    Check("no handle", NULL, 0, 2, 8, ERROR_INVALID_PARAMETER, FALSE, USED);
    Check("no handle", NULL, 2, 2, 4096, ERROR_INVALID_PARAMETER, FALSE, USED);
    Check("no handle", NULL, 4, 2, 4096, ERROR_INVALID_PARAMETER, FALSE, USED);
}

static void TestFile(PCWSTR Name)
{
    HANDLE Handle = CreateFileW(Name, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ULONG Version;

    ok(Handle != INVALID_HANDLE_VALUE, "file: open %ls error %lu\n", Name, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    for (Version = 1; Version <= 2; Version++)
    {
        Check("file", Handle, GET_STORAGE_DEPENDENCY_FLAG_NONE, Version, 4096, ERROR_SUCCESS, TRUE, sizeof(STORAGE_DEPENDENCY_INFO));
        Check("file", Handle, GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES, Version, 4096, ERROR_VIRTDISK_NOT_VIRTUAL_DISK, FALSE, USED);
        Check("file", Handle, GET_STORAGE_DEPENDENCY_FLAG_HOST_VOLUMES | GET_STORAGE_DEPENDENCY_FLAG_DISK_HANDLE, Version, 4096,
              Version == 1 ? ERROR_VIRTDISK_NOT_VIRTUAL_DISK : ERROR_INVALID_PARAMETER, TRUE, USED);
    }
    CloseHandle(Handle);
}

START_TEST(StorageDependency)
{
    WCHAR File[MAX_PATH], Volume[] = L"\\\\.\\C:";
    HMODULE Module = LoadLibraryW(L"virtdisk.dll");

    pDependency = Module ? (PFN_DEPENDENCY)GetProcAddress(Module, "GetStorageDependencyInformation") : NULL;
    if (!pDependency)
    {
        win_skip("virtdisk.dll is not available\n");
        return;
    }
    GetModuleFileNameW(NULL, File, RTL_NUMBER_OF(File));
    Volume[4] = File[0];
    TestDisk("volume", Volume);
    TestDisk("disk", L"\\\\.\\PhysicalDrive0");
    TestFile(File);
    TestArguments(Volume);
    FreeLibrary(Module);
}
