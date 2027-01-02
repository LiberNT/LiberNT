/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A volume remains dirty while its last cache write is outstanding
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "ntos/cc/api/ccmap.c"
#include <hostrt.h>

CC_NT_MAP_BUCKET CcNtMapBuckets[CC_NT_MAP_BUCKETS];

int main(void)
{
    static VPB Disk, Other;
    static FILE_OBJECT File;
    static CC_NT_MAP Map;
    ULONG Index;

    for (Index = 0; Index < CC_NT_MAP_BUCKETS; Index++)
    {
        InitializeListHead(&CcNtMapBuckets[Index].List);
        KeInitializeSpinLock(&CcNtMapBuckets[Index].Lock);
    }
    File.Vpb = &Disk;
    Map.FileObject = &File;
    InsertTailList(&CcNtMapBuckets[CC_NT_MAP_BUCKETS - 1].List, &Map.Link);

    HOST_CHECK(!CcIsThereDirtyData(&Disk));
    Map.Map.DirtyPages = 1;
    HOST_CHECK(CcIsThereDirtyData(&Disk));
    Map.Map.FlushesInProgress = 1;
    Map.Map.DirtyPages = 0;
    HOST_CHECK(CcIsThereDirtyData(&Disk));
    HOST_CHECK(!CcIsThereDirtyData(&Other));
    File.Flags = FO_TEMPORARY_FILE;
    HOST_CHECK(!CcIsThereDirtyData(&Disk));
    File.Flags = 0;
    Map.Map.DirtyPages = 1;
    Map.Map.FlushesInProgress = 0;
    HOST_CHECK(CcIsThereDirtyData(&Disk));
    Map.Map.DirtyPages = 0;
    HOST_CHECK(!CcIsThereDirtyData(&Disk));
    HOST_CHECK(HostIrql == PASSIVE_LEVEL && KeTestSpinLock(&Map.Map.IndexLock));
    for (Index = 0; Index < CC_NT_MAP_BUCKETS; Index++)
        HOST_CHECK(KeTestSpinLock(&CcNtMapBuckets[Index].Lock));
    return HOST_CHECK_DONE();
}
