/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check ownership of the mount manager reply in FindFirstVolumeW
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include "dll/win32/kernel32/client/file/mntpoint.c"
#include "dll/win32/kernel32/client/file/volume.c"
#include <hostcheck.h>

static PEB Peb;
static TEB Teb = { .NtTib.Self = &Teb.NtTib, .ProcessEnvironmentBlock = &Peb };
VOID HostUseProcessorBlock(PVOID Block);

#define VOLUME L"Volume{01234567-89ab-cdef-0123-456789abcdef}"

typedef struct _REPLY
{
    MOUNTMGR_MOUNT_POINTS Points;
    WCHAR Link[RTL_NUMBER_OF(L"\\??\\" VOLUME)];
} REPLY;

static int Manager;
static DWORD LastError, Queries, Opens, Closes;
static LONG Blocks;
static BOOL FailFirst, FailSecond, NoVolume;

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    Blocks++;
    return calloc(1, Size);
}

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Block)
{
    if (Block)
        Blocks--;
    free(Block);
    return TRUE;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
    Opens++;
    return &Manager;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HOST_CHECK(Handle == &Manager);
    Closes++;
    return TRUE;
}

BOOL WINAPI DeviceIoControl(HANDLE Handle, DWORD Code, LPVOID Input, DWORD InputSize, LPVOID Output, DWORD OutputSize,
                            LPDWORD Returned, LPOVERLAPPED Overlapped)
{
    REPLY *Reply = Output;

    HOST_CHECK(Handle == &Manager && Opens == Closes + 1 && Code == IOCTL_MOUNTMGR_QUERY_POINTS);
    Queries++;
    if (Queries == 1 ? FailFirst : FailSecond)
    {
        LastError = ERROR_ACCESS_DENIED;
        return FALSE;
    }
    Reply->Points.Size = sizeof(*Reply);
    if (OutputSize < sizeof(*Reply))
    {
        LastError = ERROR_MORE_DATA;
        return FALSE;
    }
    Reply->Points.NumberOfMountPoints = !NoVolume;
    Reply->Points.MountPoints[0].SymbolicLinkNameOffset = FIELD_OFFSET(REPLY, Link);
    Reply->Points.MountPoints[0].SymbolicLinkNameLength = sizeof(Reply->Link) - sizeof(WCHAR);
    memcpy(Reply->Link, L"\\??\\" VOLUME, sizeof(Reply->Link));
    return TRUE;
}

static void Check(PCSTR What, DWORD Size, DWORD Error)
{
    WCHAR Name[64] = { 0 };
    HANDLE Find;

    Queries = Opens = Closes = 0;
    LastError = NO_ERROR;
    Find = FindFirstVolumeW(Name, Size);
    HOST_CHECK_MSG(Opens == 1 && Closes == 1, "%s: %u opens, %u closes", What, Opens, Closes);
    if (Error)
    {
        HOST_CHECK_MSG(Find == INVALID_HANDLE_VALUE && LastError == Error, "%s: error %u", What, LastError);
    }
    else
    {
        HOST_CHECK_MSG(Find != INVALID_HANDLE_VALUE, "%s: error %u", What, LastError);
        HOST_CHECK(memcmp(Name, L"\\\\?\\" VOLUME L"\\", sizeof(L"\\\\?\\" VOLUME L"\\")) == 0);
        HOST_CHECK(FindVolumeClose(Find));
    }
    HOST_CHECK_MSG(Blocks == 0, "%s: %d heap blocks left", What, Blocks);
    Blocks = 0;
}

int main(void)
{
    HostUseProcessorBlock(&Teb);
    Check("found", 64, NO_ERROR);
    FailSecond = TRUE;
    Check("second query fails", 64, ERROR_ACCESS_DENIED);
    FailFirst = TRUE;
    Check("first query fails", 64, ERROR_ACCESS_DENIED);
    FailFirst = FailSecond = FALSE;
    Check("short buffer", 10, ERROR_FILENAME_EXCED_RANGE);
    NoVolume = TRUE;
    Check("no volume", 64, ERROR_NO_MORE_FILES);
    return HOST_CHECK_DONE();
}
