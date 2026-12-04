/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check allocation capacity and raw volume lengths against FAT geometry
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>

typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef int64_t LBO;
typedef UCHAR DIRENT[32];

typedef struct {
    struct {
        USHORT BytesPerSector, Sectors, SectorsPerFat, ReservedSectors, RootEntries;
        UCHAR SectorsPerCluster, Fats;
        ULONG LargeSectors, LargeSectorsPerFat;
    } Bpb;
    struct { ULONG FatIndexBitSize, NumberOfClusters; } AllocationSupport;
} VCB, *PVCB;
#define Int32x32To64(a,b) ((LBO)(int32_t)(a) * (int32_t)(b))
#define FatIsFat32(v) ((v)->AllocationSupport.FatIndexBitSize == 32)
#include "driver.inc"

int main(void)
{
    VCB v = {0};
    v.Bpb.BytesPerSector = 512;
    v.Bpb.ReservedSectors = 32;
    v.Bpb.Fats = 1;
    v.Bpb.SectorsPerCluster = 16;
    v.Bpb.LargeSectors = 2415919086u;
    v.Bpb.LargeSectorsPerFat = 1179088;
    assert(clusters(&v) == 150921247);
    assert(read_size(&v) == INT64_C(1236950572032));
    assert(completes_without_write(&v, 2560));

    for (uint32_t size = 1048575; size <= 1048577; ++size) {
        v.Bpb.LargeSectorsPerFat = size;
        assert(clusters(&v) == size * 128 - 2);
    }
    for (uint32_t sectors = 0x7fffffffu; sectors <= 0x80000001u; ++sectors) {
        v.Bpb.LargeSectors = sectors;
        assert(read_size(&v) == (LBO)sectors * 512);
        assert(completes_without_write(&v, 2560) == (sectors >= 0x80000000u));
    }
    v.Bpb.LargeSectors = 262144;
    v.Bpb.SectorsPerCluster = 1;
    v.Bpb.LargeSectorsPerFat = 2032;
    assert(clusters(&v) == 260080);
    assert(!completes_without_write(&v, 2560));
    v.Bpb.Sectors = 2880;
    v.Bpb.SectorsPerFat = 9;
    v.Bpb.ReservedSectors = 1;
    v.Bpb.RootEntries = 224;
    v.Bpb.Fats = 2;
    assert(clusters(&v) == 2847);
    assert(write_size(&v) == 1474560);
    return 0;
}
