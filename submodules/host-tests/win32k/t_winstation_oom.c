/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window-station name enumeration status after allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user32/winstation.c"
#include <hostwine.h>

static UINT HeapAllocCalls;
static UINT FailOnAlloc;
static UINT BuildNameListCalls;
static NTSTATUS LastStatus;
static DWORD LastErrorValue;

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    HeapAllocCalls++;
    if (HeapAllocCalls == FailOnAlloc)
        return NULL;
    return malloc(Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memblock)
{
    free(Memblock);
    return TRUE;
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)1;
}

NTSTATUS WINAPI NtUserBuildNameList(HWINSTA Winsta, ULONG Size, struct ntuser_name_list *Buffer, ULONG *RetSize)
{
    BuildNameListCalls++;
    if (BuildNameListCalls == 1)
    {
        *RetSize = Size * 2;
        return STATUS_BUFFER_TOO_SMALL;
    }
    return STATUS_SUCCESS;
}

DWORD WINAPI RtlNtStatusToDosError(NTSTATUS Status)
{
    LastStatus = Status;
    return (DWORD)Status;
}

VOID WINAPI SetLastError(DWORD Error)
{
    LastErrorValue = Error;
}

static BOOL CALLBACK EnumName(PWSTR Name, LPARAM Param)
{
    return TRUE;
}

int main(void)
{
    BOOL Ret;

    HeapAllocCalls = 0;
    BuildNameListCalls = 0;
    LastStatus = STATUS_SUCCESS;
    LastErrorValue = 0;
    FailOnAlloc = 1;
    Ret = enum_names(NULL, EnumName, 0);
    HOST_CHECK(Ret == FALSE);
    HOST_CHECK(HeapAllocCalls == 1);
    HOST_CHECK(BuildNameListCalls == 0);
    HOST_CHECK(LastStatus == STATUS_NO_MEMORY);
    HOST_CHECK(LastErrorValue == (DWORD)STATUS_NO_MEMORY);

    HeapAllocCalls = 0;
    BuildNameListCalls = 0;
    LastStatus = STATUS_SUCCESS;
    LastErrorValue = 0;
    FailOnAlloc = 2;
    Ret = enum_names(NULL, EnumName, 0);
    HOST_CHECK(Ret == FALSE);
    HOST_CHECK(HeapAllocCalls == 2);
    HOST_CHECK(BuildNameListCalls == 1);
    HOST_CHECK(LastStatus == STATUS_NO_MEMORY);
    HOST_CHECK(LastErrorValue == (DWORD)STATUS_NO_MEMORY);

    return HOST_CHECK_DONE();
}
