/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A volume remains dirty while its last cache write is outstanding
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#define _In_
#define NTAPI
#define FALSE 0
#define TRUE 1
#define CC_NT_MAP_BUCKETS 1
#define FO_TEMPORARY_FILE 1
#define CC_ATOMIC_READ32(p) (*(p))
#define CC_ATOMIC_READ64(p) (*(p))
#define CONTAINING_RECORD(p,t,f) ((t *)((char *)(p)-offsetof(t,f)))
typedef int KIRQL, BOOLEAN, *PVPB;
typedef unsigned ULONG;
typedef struct entry { struct entry *Flink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { LIST_ENTRY List; int Lock; } Bucket, *PCC_NT_MAP_BUCKET;
typedef struct { PVPB Vpb; ULONG Flags; } File;
typedef struct { LIST_ENTRY Link; File *FileObject; struct {
    int DirtyPages, FlushesInProgress, IndexLock;
} Map; } Map, CC_NT_MAP, *PCC_NT_MAP;
static Bucket CcNtMapBuckets[1];
#define KeAcquireSpinLock(l,i) ((void)(i), assert(!*(l)), ++*(l))
#define KeReleaseSpinLock(l,i) ((void)(i), assert(*(l)), --*(l))
#define KeAcquireSpinLockAtDpcLevel(l) (assert(!*(l)), ++*(l))
#define KeReleaseSpinLockFromDpcLevel(l) (assert(*(l)), --*(l))
#include "driver.inc"
int main(void)
{
    int disk, other;
    File file = {&disk, 0};
    Map map = {0};
    CcNtMapBuckets[0].List.Flink = &map.Link;
    map.Link.Flink = &CcNtMapBuckets[0].List;
    map.FileObject = &file;
    assert(!CcIsThereDirtyData(&disk));
    map.Map.DirtyPages = 1;
    assert(CcIsThereDirtyData(&disk));
    map.Map.FlushesInProgress = 1;
    map.Map.DirtyPages = 0;
    assert(CcIsThereDirtyData(&disk));
    assert(!CcIsThereDirtyData(&other));
    file.Flags = FO_TEMPORARY_FILE;
    assert(!CcIsThereDirtyData(&disk));
    file.Flags = 0;
    map.Map.DirtyPages = 1;
    map.Map.FlushesInProgress = 0;
    assert(CcIsThereDirtyData(&disk));
    map.Map.DirtyPages = 0;
    assert(!CcIsThereDirtyData(&disk));
    assert(!map.Map.IndexLock && !CcNtMapBuckets[0].Lock);
    CcNtMapBuckets[0].List.Flink = &CcNtMapBuckets[0].List;
    return 0;
}
