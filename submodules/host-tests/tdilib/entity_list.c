/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that a repeated TDI entity-list fetch sizes its buffer from the previous result
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "sdk/lib/tdilib/enum.c"
#undef NDEBUG
#include <assert.h>
#include <hostcheck.h>
#include <string.h>

HANDLE WINAPI GetProcessHeap(void)
{
    return NULL;
}

void *WINAPI HeapAlloc(HANDLE heap, DWORD flags, SIZE_T size)
{
    return flags & HEAP_ZERO_MEMORY ? calloc(1, size) : malloc(size);
}

BOOL WINAPI HeapFree(HANDLE heap, DWORD flags, PVOID p)
{
    free(p);
    return TRUE;
}

static DWORD Entities;
static unsigned Ioctls;
NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE File, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, IO_STATUS_BLOCK *Iosb,
                                      ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    DWORD i;

    (void)File; (void)Event; (void)Apc; (void)Context; (void)Input; (void)InputLength;
    assert(Code == IOCTL_TCP_QUERY_INFORMATION_EX);
    HOST_CHECK(OutputLength <= MAX_TDI_ENTITIES * sizeof(TDIEntityID));
    Ioctls++;
    if (OutputLength < Entities * sizeof(TDIEntityID))
        return STATUS_BUFFER_TOO_SMALL;
    for (i = 0; i < Entities; i++)
    {
        ((TDIEntityID *)Output)[i].tei_entity = CL_TL_ENTITY;
        ((TDIEntityID *)Output)[i].tei_instance = i;
    }
    Iosb->Information = Entities * sizeof(TDIEntityID);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)Handle; (void)Alertable; (void)Timeout;
    return STATUS_SUCCESS;
}

static DWORD Fetch(void)
{
    TDIEntityID *Set = NULL;
    DWORD Count = 0;

    Ioctls = 0;
    HOST_CHECK(tdiGetEntityIDSet((HANDLE)0x10, &Set, &Count) == STATUS_SUCCESS);
    HOST_CHECK(Count == Entities);
    HOST_CHECK(!Count || Set[Count - 1].tei_instance == Count - 1);
    if (Set)
        tdiFreeThingSet(Set);
    return Ioctls;
}

int main(void)
{
    TDIEntityID *Set = NULL;
    DWORD Count = 0;

    Entities = 300;
    HOST_CHECK(Fetch() > 1);
    HOST_CHECK(Fetch() == 1);
    Entities = MAX_TDI_ENTITIES + 1;
    HOST_CHECK(tdiGetEntityIDSet((HANDLE)0x10, &Set, &Count) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(!Set && !Count);
    Entities = 310;
    HOST_CHECK(Fetch() == 1);
    Entities = 9;
    HOST_CHECK(Fetch() == 1);
    HOST_CHECK(Fetch() == 1);
    Entities = 2000;
    Fetch();
    HOST_CHECK(Fetch() == 1);
    Entities = 0;
    HOST_CHECK(Fetch() == 1);
    Entities = MAX_TDI_ENTITIES;
    Fetch();
    HOST_CHECK(Fetch() == 1);
    puts("repeated entity-list fetches take one query");
    return HOST_CHECK_DONE();
}
