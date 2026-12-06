/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS FS utility tool
 * FILE:            base/applications/cmdutils/volume.c
 * PURPOSE:         FSutil volumes management
 * PROGRAMMERS:     Pierre Schweitzer <pierre@reactos.org>
 */

#include "fsutil.h"

/* Add handlers here for subcommands */
static HandlerProc DismountMain;
static HandlerProc DiskFreeMain;
static HandlerProc ListMain;
static HandlerItem HandlersList[] =
{
    /* Proc, name, help */
    { DismountMain, _T("dismount"), _T("Dismounts a volume") },
    { DiskFreeMain, _T("diskfree"), _T("Prints free space on a volume") },
    { ListMain, _T("list"), _T("Lists volumes") },
};

static int
LockOrUnlockVolume(HANDLE Volume, BOOLEAN Lock)
{
    DWORD Operation;
    ULONG BytesRead;

    Operation = (Lock ? FSCTL_LOCK_VOLUME : FSCTL_UNLOCK_VOLUME);
    if (DeviceIoControl(Volume, Operation, NULL, 0, NULL, 0,
                        &BytesRead, NULL) == FALSE)
    {
        PrintErrorMessage(GetLastError());
        return 1;
    }

    return 0;
}

static int
DismountMain(int argc, const TCHAR *argv[])
{
    HANDLE Volume;
    ULONG BytesRead;

    /* We need a volume (letter or GUID) */
    if (argc < 2)
    {
        _ftprintf(stderr, _T("Usage: fsutil volume dismount <volume>\n"));
        _ftprintf(stderr, _T("\tFor example: fsutil volume dismount d:\n"));
        return 1;
    }

    /* Get a handle for the volume */
    Volume = OpenVolume(argv[1], FALSE, FALSE);
    if (Volume == INVALID_HANDLE_VALUE)
    {
        return 1;
    }

    /* Attempt to lock the volume */
    if (LockOrUnlockVolume(Volume, TRUE))
    {
        CloseHandle(Volume);
        return 1;
    }

    /* Issue the dismount command */
    if (DeviceIoControl(Volume, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL,
                        0, &BytesRead, NULL) == FALSE)
    {
        PrintErrorMessage(GetLastError());
        LockOrUnlockVolume(Volume, FALSE);
        CloseHandle(Volume);
        return 1;
    }

    /* Unlock and quit */
    LockOrUnlockVolume(Volume, FALSE);
    CloseHandle(Volume);

    _ftprintf(stdout, _T("The %s volume has been dismounted\n"), argv[1]);

    return 0;
}

static int
DiskFreeMain(int argc, const TCHAR *argv[])
{
    ULARGE_INTEGER FreeAvail, TotalNumber, TotalNumberFree;

    /* We need a path */
    if (argc < 2)
    {
        _ftprintf(stderr, _T("Usage: fsutil volume diskfree <volume path>\n"));
        _ftprintf(stderr, _T("\tFor example: fsutil volume diskfree c:\n"));
        return 1;
    }

    if (!GetDiskFreeSpaceEx(argv[1], &FreeAvail, &TotalNumber, &TotalNumberFree))
    {
        PrintErrorMessage(GetLastError());
        return 1;
    }

    _ftprintf(stdout, _T("Total free bytes\t\t: %I64i\n"), TotalNumberFree.QuadPart);
    _ftprintf(stdout, _T("Total bytes\t\t\t: %I64i\n"), TotalNumber.QuadPart);
    _ftprintf(stdout, _T("Total free available bytes\t: %I64i\n"), FreeAvail.QuadPart);

    return 0;
}

static void
PrintUsage(const TCHAR * Command)
{
    PrintDefaultUsage(_T(" VOLUME "), Command, (HandlerItem *)&HandlersList,
                      (sizeof(HandlersList) / sizeof(HandlersList[0])));
}

static int
ListMain(int argc, const TCHAR *argv[])
{
    TCHAR VolumeName[MAX_PATH];
    TCHAR MountPoints[2048];
    DWORD MountPointsLen;
    DWORD Error;
    HANDLE FindHandle;
    PTCHAR MountPoint;
    PTCHAR MountPointsBuffer;
    int Ret;

    FindHandle = FindFirstVolume(VolumeName, MAX_PATH);
    if (FindHandle == INVALID_HANDLE_VALUE)
    {
        return PrintErrorMessage(GetLastError());
    }

    _ftprintf(stdout, _T("Possible volumes and current mount points are:\n\n"));

    Ret = 0;
    for (;;)
    {
        _ftprintf(stdout, _T("%s\n"), VolumeName);

        MountPointsBuffer = MountPoints;
        if (!GetVolumePathNamesForVolumeName(VolumeName, MountPointsBuffer,
                                             ARRAYSIZE(MountPoints), &MountPointsLen))
        {
            Error = GetLastError();
            if (Error != ERROR_MORE_DATA)
            {
                Ret = PrintErrorMessage(Error);
                break;
            }

            if ((SIZE_T)MountPointsLen > ((SIZE_T)-1) / sizeof(*MountPointsBuffer))
            {
                Ret = PrintErrorMessage(ERROR_NOT_ENOUGH_MEMORY);
                break;
            }

            MountPointsBuffer = HeapAlloc(GetProcessHeap(), 0,
                                          (SIZE_T)MountPointsLen * sizeof(*MountPointsBuffer));
            if (MountPointsBuffer == NULL)
            {
                Ret = PrintErrorMessage(ERROR_NOT_ENOUGH_MEMORY);
                break;
            }

            if (!GetVolumePathNamesForVolumeName(VolumeName, MountPointsBuffer,
                                                 MountPointsLen, &MountPointsLen))
            {
                Error = GetLastError();
                HeapFree(GetProcessHeap(), 0, MountPointsBuffer);
                Ret = PrintErrorMessage(Error);
                break;
            }
        }

        for (MountPoint = MountPointsBuffer; *MountPoint != _T('\0');
             MountPoint += lstrlen(MountPoint) + 1)
        {
            _ftprintf(stdout, _T("%s\n"), MountPoint);
        }
        _ftprintf(stdout, _T("\n"));

        if (MountPointsBuffer != MountPoints)
        {
            HeapFree(GetProcessHeap(), 0, MountPointsBuffer);
        }

        if (!FindNextVolume(FindHandle, VolumeName, MAX_PATH))
        {
            Error = GetLastError();
            if (Error != ERROR_NO_MORE_FILES)
            {
                Ret = PrintErrorMessage(Error);
            }
            break;
        }
    }

    FindVolumeClose(FindHandle);
    return Ret;
}

int
VolumeMain(int argc, const TCHAR *argv[])
{
    return FindHandler(argc, argv, (HandlerItem *)&HandlersList,
                       (sizeof(HandlersList) / sizeof(HandlersList[0])),
                       PrintUsage);
}
