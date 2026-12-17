/*
 * PROJECT:     LiberNT Setup tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the on-disk layout written by the FAT32 formatter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IN
#define OUT
#define DPRINT(...)
#define FIELD_OFFSET offsetof
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_INSUFFICIENT_RESOURCES (-1)
#define RtlAllocateHeap(h,f,n) malloc(n)
#define RtlFreeHeap(h,f,p) free(p)
#define RtlZeroMemory(p,n) memset(p,0,n)
#define RtlFillMemory(p,n,c) memset(p,c,n)
#define RtlUpcaseUnicodeStringToOemString(o,u,a) abort()
#define RtlFreeOemString(o) ((void)0)
#define FatSetVolumeLabelEntry(b,l) ((void)0)
#define CalcVolumeSerialNumber() 1
#define FatWipeSectors(...) (-1)
#define UpdateProgress(c,n) ((c)->CurrentSectorCount += (n))
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); abort(); } } while (0)

typedef int BOOLEAN, NTSTATUS, IO_STATUS_BLOCK;
typedef uint8_t *PUCHAR;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef uint8_t *HANDLE;
#define IMAGE_BYTES (12 * 1024 * 1024)
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
typedef struct { char *Buffer; ULONG Length; } OEM_STRING, *PUNICODE_STRING;
typedef struct { ULONG TotalSectorCount, CurrentSectorCount; } FORMAT_CONTEXT, *PFORMAT_CONTEXT;
typedef struct {
    LARGE_INTEGER PartitionLength;
    int PartitionStyle;
    struct { ULONG HiddenSectors; } Mbr;
} PARTITION_INFORMATION_EX, *PPARTITION_INFORMATION_EX;
typedef struct {
    ULONG BytesPerSector, SectorsPerTrack, TracksPerCylinder, MediaType;
} DISK_GEOMETRY, *PDISK_GEOMETRY;
enum { PARTITION_STYLE_MBR, FixedMedia };

static ULONGLONG LastWrite;

static NTSTATUS
WriteImage(HANDLE Image, IO_STATUS_BLOCK *Status, void *Buffer, ULONG Length, LARGE_INTEGER *Offset)
{
    LastWrite = Offset->QuadPart;
    CHECK(LastWrite <= IMAGE_BYTES && Length <= IMAGE_BYTES - LastWrite);
    memcpy(Image + LastWrite, Buffer, Length);
    return *Status = 0;
}

#define NtWriteFile(h,e,a,c,s,b,n,o,k) WriteImage(h,s,b,n,o)

static ULONG
GetShiftCount(ULONG Bytes)
{
    ULONG Shift = 0;
    while (Bytes >>= 1)
        ++Shift;
    return Shift;
}

#include "fat32_format.inc"

static int
CheckVolume(ULONG MiB, ULONG Sector, ULONG Cluster)
{
    HANDLE Image = malloc(IMAGE_BYTES);
    DISK_GEOMETRY Geometry = {Sector, 63, 255, FixedMedia};
    PARTITION_INFORMATION_EX Part = {0};
    FORMAT_CONTEXT Context = {0};
    FAT32_BOOT_SECTOR Boot, Backup;
    FAT32_FSINFO Info;
    ULONG Data, Clusters, Copy;
    uint8_t Entries[12];

    CHECK(Image && sizeof(Boot) == 512 && sizeof(Info) == 512);
    Part.PartitionLength.QuadPart = (ULONGLONG)MiB * 1048576;
    CHECK(NT_SUCCESS(Fat32Format(Image, &Part, &Geometry, NULL, 1, Cluster, &Context)));
    memcpy(&Boot, Image, sizeof(Boot));
    CHECK(Boot.BytesPerSector == Sector && Boot.FATCount == 2 && Boot.RootCluster == 2);
    CHECK(Boot.SectorsHuge == Part.PartitionLength.QuadPart / Sector);
    CHECK(Boot.BootBackup == 6 && Boot.FSInfoSector == 1);
    memcpy(&Backup, Image + Boot.BootBackup * Sector, sizeof(Backup));
    CHECK(memcmp(&Boot, &Backup, sizeof(Boot)) == 0);
    Data = Boot.ReservedSectors + Boot.FATCount * Boot.FATSectors32;
    CHECK(Data < Boot.SectorsHuge && LastWrite == (ULONGLONG)Data * Sector);
    Clusters = (Boot.SectorsHuge - Data) / Boot.SectorsPerCluster;
    CHECK(Clusters >= 65525 && Boot.FATSectors32 * (Sector / 4) >= Clusters + 2);
    memcpy(&Info, Image + Boot.FSInfoSector * Sector, sizeof(Info));
    CHECK(Info.FreeCount == Clusters - 1);
    for (Copy = 0; Copy < Boot.FATCount; ++Copy)
    {
        ULONG Start = Boot.ReservedSectors + Copy * Boot.FATSectors32;
        memcpy(Entries, Image + Start * Sector, sizeof(Entries));
        CHECK(Entries[0] == 0xf8 && Entries[8] == 0xff && Entries[11] == 0x0f);
    }
    free(Image);
    if ((Boot.FATSectors32 * Sector) % 4096 || LastWrite % 4096)
    {
        fprintf(stderr, "%u MiB, %u B sectors: FAT %u sectors, data LBA %u\n",
                MiB, Sector, Boot.FATSectors32, Data);
        return 1;
    }
    return 0;
}

static void
CheckFat32Minimum(void)
{
    HANDLE Image = malloc(IMAGE_BYTES);
    DISK_GEOMETRY Geometry = {512, 63, 255, FixedMedia};
    PARTITION_INFORMATION_EX Part = {0};
    FORMAT_CONTEXT Context = {0};
    FAT32_BOOT_SECTOR Boot;

    CHECK(Image);
    Part.PartitionLength.QuadPart = 66591 * 512;
    CHECK(NT_SUCCESS(Fat32Format(Image, &Part, &Geometry, NULL, 1, 512, &Context)));
    memcpy(&Boot, Image, sizeof(Boot));
    CHECK(Boot.FATSectors32 == 513);
    CHECK(Boot.SectorsHuge - Boot.ReservedSectors - 2 * Boot.FATSectors32 >= 65525);
    free(Image);
}

int main(void)
{
    int Errors = CheckVolume(512, 512, 0);
    Errors += CheckVolume(513, 512, 0);
    Errors += CheckVolume(260, 512, 4096);
    Errors += CheckVolume(100, 512, 0);
    Errors += CheckVolume(1024, 4096, 0);
    Errors += CheckVolume(8192, 512, 0);
    CheckFat32Minimum();
    return Errors != 0;
}
