/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pass the full byte range to Cc after large unaligned writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/filesizes.c"
#include <hostrt.h>

static FileContextBlock File;
static StreamContextBlock Stream;
static SECTION_OBJECT_POINTERS Sections;
static PERESOURCE Paging;
static ULONG Calls;
static PLARGE_INTEGER ExpectedOffset;
static ULONG ExpectedLength;
static BOOLEAN PurgeResult;

BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags)
{
    HOST_CHECK(Pointers == &Sections && Offset == ExpectedOffset && Length == ExpectedLength && Flags == 0);
    HOST_CHECK(KeAreApcsDisabled() && KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(Paging));
    Calls++;
    return PurgeResult;
}

static VOID Purge(PLARGE_INTEGER Offset, ULONG Length, BOOLEAN Result)
{
    FILE_OBJECT Object = { .SectionObjectPointer = &Sections };
    ULONG Before = Calls;

    ExpectedOffset = Offset;
    ExpectedLength = Length;
    PurgeResult = Result;
    HOST_CHECK(NtfsPurgeStreamCache(&File, &Object, Offset, Length) == Result);
    HOST_CHECK(Calls == Before + 1);
    HOST_CHECK(!ExIsResourceAcquiredExclusiveLite(Paging) && !KeAreApcsDisabled());
}

int main(void)
{
    LARGE_INTEGER Offset = { .QuadPart = PAGE_SIZE - 1 };
    FILE_OBJECT Uncached = { 0 };
    ULONG Shared;

    ExInitializeResourceLite(&File.PagingIoResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    HOST_CHECK(NtfsPurgeStreamCache(&File, &Uncached, &Offset, 1) && Calls == 0);
    for (Shared = 0; Shared < 2; Shared++)
    {
        File.StreamCB = Shared ? &Stream : NULL;
        Paging = Shared ? &Stream.PagingIoResource : &File.PagingIoResource;
        Purge(&Offset, MAXULONG, TRUE);
        Purge(&Offset, 2, TRUE);
        Purge(NULL, 0, TRUE);
        Purge(&Offset, 2, FALSE);
    }
    return HOST_CHECK_DONE();
}
