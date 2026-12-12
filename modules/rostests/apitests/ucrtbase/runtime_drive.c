/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for drive query and selection functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <string.h>
#include <windows.h>

typedef int (__cdecl *GETDRIVE_FN)(void);
typedef int (__cdecl *CHDRIVE_FN)(int);
typedef unsigned long (__cdecl *GETDRIVES_FN)(void);
typedef unsigned (__cdecl *GETDISKFREE_FN)(unsigned, struct _diskfree_t *);

static GETDRIVE_FN GetDriveFn;
static CHDRIVE_FN ChDriveFn;
static GETDRIVES_FN GetDrivesFn;
static GETDISKFREE_FN GetDiskFreeFn;

static int DriveNumberFromCwd(void)
{
    wchar_t cwd[MAX_PATH];
    DWORD length = GetCurrentDirectoryW(MAX_PATH, cwd);

    if (length == 0 || length >= MAX_PATH || length < 2 || cwd[1] != L':')
        return 0;
    if (cwd[0] >= L'a' && cwd[0] <= L'z')
        return cwd[0] - L'a' + 1;
    return cwd[0] - L'A' + 1;
}

static unsigned MissingDrive(unsigned long Mask)
{
    unsigned n;

    for (n = 1; n <= 26; ++n)
    {
        if (!(Mask & (1UL << (n - 1))))
            return n;
    }
    return 0;
}

static void CheckDiskFree(unsigned Drive, const char *Name)
{
    struct _diskfree_t Info;
    DWORD SectorsPerCluster = 0, BytesPerSector = 0, AvailClusters = 0, TotalClusters = 0;
    wchar_t Root[] = L"_:\\";
    const wchar_t *Path = NULL;
    BOOL ApiResult;
    int Result;
    int Error;

    if (Drive != 0)
    {
        Root[0] = (wchar_t)(L'A' + Drive - 1);
        Path = Root;
    }

    memset(&Info, 0xcc, sizeof(Info));
    errno = 7;
    Result = GetDiskFreeFn(Drive, &Info);
    Error = errno;
    ApiResult = GetDiskFreeSpaceW(Path, &SectorsPerCluster, &BytesPerSector, &AvailClusters, &TotalClusters);
    ok(Result == 0 && ApiResult && Error == 7,
       "%s: expected success/error 7, got result %d/api %d/error %d\n",
       Name, Result, ApiResult, Error);
    ok(Info.sectors_per_cluster == SectorsPerCluster && Info.bytes_per_sector == BytesPerSector &&
       Info.avail_clusters == AvailClusters && Info.total_clusters == TotalClusters,
       "%s: CRT fields do not match GetDiskFreeSpaceW\n", Name);
    ok(Info.sectors_per_cluster != 0 && Info.bytes_per_sector != 0 && Info.total_clusters != 0,
       "%s: expected nonzero sectors, sector size, and cluster count\n", Name);
    ok(Info.avail_clusters <= Info.total_clusters,
       "%s: available clusters %u exceed total clusters %u\n",
       Name, Info.avail_clusters, Info.total_clusters);
}

START_TEST(runtime_drive)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    unsigned long DriveMask;
    unsigned long KernelDriveMask;
    unsigned long DosError = 0;
    struct _diskfree_t Info;
    int CurrentDrive;
    int TargetDrive;
    int Missing;
    int Result;
    int Error;
    int After;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    GetDriveFn = (GETDRIVE_FN)GetProcAddress(Ucrtbase, "_getdrive");
    ChDriveFn = (CHDRIVE_FN)GetProcAddress(Ucrtbase, "_chdrive");
    GetDrivesFn = (GETDRIVES_FN)GetProcAddress(Ucrtbase, "_getdrives");
    GetDiskFreeFn = (GETDISKFREE_FN)GetProcAddress(Ucrtbase, "_getdiskfree");
    ok(GetDriveFn != NULL, "_getdrive is not exported\n");
    ok(ChDriveFn != NULL, "_chdrive is not exported\n");
    ok(GetDrivesFn != NULL, "_getdrives is not exported\n");
    ok(GetDiskFreeFn != NULL, "_getdiskfree is not exported\n");
    if (!GetDriveFn || !ChDriveFn || !GetDrivesFn || !GetDiskFreeFn)
        return;

    errno = 7;
    CurrentDrive = GetDriveFn();
    Error = errno;
    ok(CurrentDrive >= 1 && CurrentDrive <= 26 && CurrentDrive == DriveNumberFromCwd() && Error == 7,
       "_getdrive: expected a valid current drive matching the current directory and error 7, got drive %d/cwd %d/error %d\n",
       CurrentDrive, DriveNumberFromCwd(), Error);
    if (CurrentDrive < 1 || CurrentDrive > 26)
        return;

    errno = 7;
    DriveMask = GetDrivesFn();
    Error = errno;
    KernelDriveMask = GetLogicalDrives();
    ok(DriveMask == KernelDriveMask && DriveMask != 0 && Error == 7,
       "_getdrives: expected kernel mask 0x%lx/error 7, got 0x%lx/error %d\n",
       KernelDriveMask, Error == 7 ? DriveMask : DriveMask, Error);
    ok((DriveMask & (1UL << (CurrentDrive - 1))) != 0,
       "_getdrives: current drive %d is not present in mask 0x%lx\n", CurrentDrive, DriveMask);

    CheckDiskFree(0, "_getdiskfree current");
    CheckDiskFree((unsigned)CurrentDrive, "_getdiskfree explicit current");

    if (CurrentDrive != 3 && (DriveMask & (1UL << 2)))
    {
        TargetDrive = 3;
    }
    else
    {
        for (TargetDrive = 1; TargetDrive <= 26; ++TargetDrive)
        {
            if (TargetDrive != CurrentDrive && (DriveMask & (1UL << (TargetDrive - 1))))
                break;
        }
    }
    if (TargetDrive < 1 || TargetDrive > 26 || TargetDrive == CurrentDrive ||
        (DriveMask & (1UL << (TargetDrive - 1))) == 0)
    {
        skip("no distinct existing target drive; current %d target %d mask 0x%lx\n",
             CurrentDrive, TargetDrive, DriveMask);
    }
    else
    {
        errno = 7;
        Result = ChDriveFn(TargetDrive);
        Error = errno;
        ok(Result == 0 && Error == 7,
           "_chdrive existing: expected success/error 7, got result %d/error %d\n", Result, Error);
        After = GetDriveFn();
        ok(After == TargetDrive && DriveNumberFromCwd() == TargetDrive,
           "_chdrive existing: expected current drive/cwd target %d, got drive %d/cwd %d\n",
           TargetDrive, After, DriveNumberFromCwd());

        errno = 7;
        Result = ChDriveFn(CurrentDrive);
        Error = errno;
        After = GetDriveFn();
        ok(Result == 0 && Error == 7 && After == CurrentDrive,
           "_chdrive restore: expected success/error 7/current %d, got result %d/error %d/current %d\n",
           CurrentDrive, Result, Error, After);
    }

    Missing = (int)MissingDrive(DriveMask);
    if (Missing < 1 || Missing > 26)
    {
        skip("no missing drive in mask 0x%lx\n", DriveMask);
    }
    else
    {
        memset(&Info, 0xcc, sizeof(Info));
        errno = 7;
        SetLastError(0xdead);
        Result = (int)GetDiskFreeFn((unsigned)Missing, &Info);
        Error = errno;
        ok(Result == ERROR_PATH_NOT_FOUND && Error == ENOENT && GetLastError() == ERROR_PATH_NOT_FOUND,
           "_getdiskfree missing: expected result/error/last error 3/2/3, got %d/%d/%lu\n",
           Result, Error, GetLastError());
        ok(Info.sectors_per_cluster == 0 && Info.bytes_per_sector == 0 &&
           Info.avail_clusters == 0 && Info.total_clusters == 0,
           "_getdiskfree missing: result was not zeroed\n");

        errno = 7;
        Result = ChDriveFn(Missing);
        Error = errno;
        _get_doserrno(&DosError);
        After = GetDriveFn();
        ok(Result == -1 && Error == ENOENT && DosError == ERROR_PATH_NOT_FOUND,
           "_chdrive missing: expected result/errno/doserrno -1/2/3, got %d/%d/%lu\n",
           Result, Error, DosError);
        ok(After == CurrentDrive,
           "_chdrive missing: expected current drive %d to be preserved, got %d\n", CurrentDrive, After);
    }
}
