/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check ownership of the mount manager reply in FindFirstVolumeW
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <string.h>
#include "dll/win32/kernel32/client/file/volume.c"
#include <hostcheck.h>

/* One buffer on the heap at a time, and the mount manager's reply in it, which lists one volume */
static const WCHAR Link[] = L"\\??\\Volume{3f2504e0-4f89-41d3-9a0c-0305e82c3301}";
static union { MOUNTMGR_MOUNT_POINTS Points; UCHAR Bytes[4096]; } Reply;
static DWORD LastError, Capacity, Queries, Closes;
static int Manager, InUse, Retry, FailQuery;
static PEB Peb;
static TEB Teb = { .ProcessEnvironmentBlock = &Peb };
VOID HostUseProcessorBlock(PVOID Block);

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    HOST_CHECK(!InUse && Size <= sizeof(Reply));
    if (Queries)
        HOST_CHECK(Size == Reply.Points.Size);
    Capacity = (DWORD)Size;
    InUse = 1;
    memset(&Reply, 0, sizeof(Reply));
    return &Reply;
}

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Buffer)
{
    HOST_CHECK(InUse && Buffer == &Reply);
    InUse = 0;
    return TRUE;
}

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition,
                          DWORD Flags, HANDLE Template)
{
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
    HOST_CHECK(Handle == &Manager && !Closes && Code == IOCTL_MOUNTMGR_QUERY_POINTS);
    HOST_CHECK(InUse && Output == &Reply && OutputSize == Capacity);
    Queries++;
    if (Retry && Queries == 1)
    {
        Reply.Points.Size = OutputSize * 2;
        LastError = ERROR_MORE_DATA;
        return FALSE;
    }
    if (FailQuery)
    {
        LastError = ERROR_ACCESS_DENIED;
        return FALSE;
    }
    Reply.Points.Size = OutputSize;
    Reply.Points.NumberOfMountPoints = 1;
    Reply.Points.MountPoints[0].SymbolicLinkNameOffset = sizeof(Reply.Points);
    Reply.Points.MountPoints[0].SymbolicLinkNameLength = sizeof(Link) - sizeof(WCHAR);
    memcpy(&Reply.Points + 1, Link, sizeof(Link));
    return TRUE;
}

static void CheckQuery(int Again, int Fail)
{
    HANDLE Result;
    WCHAR Name[64];

    InUse = 0;
    Queries = Closes = LastError = 0;
    Retry = Again;
    FailQuery = Fail;
    Result = FindFirstVolumeW(Name, 64);
    HOST_CHECK(Queries == (Again ? 2U : 1U));
    HOST_CHECK(Closes == 1);
    if (Fail)
    {
        HOST_CHECK(Result == INVALID_HANDLE_VALUE);
        HOST_CHECK(LastError == ERROR_ACCESS_DENIED);
        HOST_CHECK(!InUse);
    }
    else
    {
        HOST_CHECK(Result == &Reply);
        HOST_CHECK(InUse && Reply.Points.Size == 1);
        HOST_CHECK(wcscmp(Name, L"\\\\?\\Volume{3f2504e0-4f89-41d3-9a0c-0305e82c3301}\\") == 0);
        RtlFreeHeap(NULL, 0, Result);
    }
}

int main(void)
{
    Teb.NtTib.Self = &Teb.NtTib;
    HostUseProcessorBlock(&Teb);
    CheckQuery(0, 1);
    CheckQuery(1, 1);
    CheckQuery(0, 0);
    CheckQuery(1, 0);
    return HOST_CHECK_DONE();
}
