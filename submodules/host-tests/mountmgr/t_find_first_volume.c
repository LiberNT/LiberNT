/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check ownership of the mount manager reply in FindFirstVolumeW
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <string.h>
#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

typedef uint32_t DWORD;
typedef uint16_t *LPWSTR;
typedef void *HANDLE;
#define WINAPI
#define IN
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define ERROR_ACCESS_DENIED 5
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_MORE_DATA 234

/* Only the size field is exchanged with the simulated mount manager. */
typedef struct { DWORD Size; } MOUNTMGR_MOUNT_POINTS;
typedef struct { DWORD Unused; } MOUNTMGR_MOUNT_POINT;
static MOUNTMGR_MOUNT_POINTS Reply;
static DWORD LastError, Capacity, Queries, Closes;
static int Manager, InUse, Retry, FailQuery;

static void *Allocate(DWORD Size)
{
    HOST_CHECK(!InUse);
    if (Queries)
        HOST_CHECK(Size == Reply.Size);
    Capacity = Size;
    InUse = 1;
    return &Reply;
}

static void Release(void *Buffer)
{
    HOST_CHECK(InUse && Buffer == &Reply);
    InUse = 0;
}

static int Query(HANDLE Handle, MOUNTMGR_MOUNT_POINTS *Output, DWORD Size)
{
    HOST_CHECK(Handle == &Manager && !Closes);
    HOST_CHECK(InUse && Output == &Reply && Size == Capacity);
    ++Queries;
    if (Retry && Queries == 1)
    {
        Output->Size = Size * 2;
        LastError = ERROR_MORE_DATA;
        return 0;
    }
    if (FailQuery)
    {
        LastError = ERROR_ACCESS_DENIED;
        return 0;
    }
    return 1;
}

#define CreateFileW(...) (&Manager)
#define CloseHandle(h) do { HOST_CHECK((h) == &Manager); ++Closes; } while (0)
#define DeviceIoControl(h, code, in, insize, out, size, bytes, ov) \
    ((void)(bytes), Query(h, out, size))
#define RtlAllocateHeap(heap, flags, size) Allocate(size)
#define RtlFreeHeap(heap, flags, ptr) Release(ptr)
#define GetLastError() LastError
#define SetLastError(error) (LastError = (error))
#define FindNextVolumeW(handle, name, length) ((void)(name), (void)(length), 1)
#include "find_first_volume.inc"

static void CheckQuery(int Again, int Fail)
{
    HANDLE Result;
    uint16_t Name[64];

    InUse = 0;
    Queries = Closes = LastError = 0;
    Retry = Again;
    FailQuery = Fail;
    Result = FindFirstVolumeW(Name, 64);
    HOST_CHECK(Queries == (Again ? 2u : 1u));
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
        HOST_CHECK(InUse && Reply.Size == 0);
        Release(Result);
    }
}

int main(void)
{
    CheckQuery(0, 1);
    CheckQuery(1, 1);
    CheckQuery(0, 0);
    CheckQuery(1, 0);
    return HOST_CHECK_DONE();
}
