/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Helpers to create a writable FAT32 ramdisk image in memory
 * COPYRIGHT:   Copyright 2025 Ahmed Arif <arif.ing@outlook.com>
 */

#include <bl.h>
#include <ramdisk.h>

#ifndef ARRAYSIZE
#define ARRAYSIZE(x) (sizeof(x) / sizeof((x)[0]))
#endif
#define DEFAULT_BYTES_PER_SECTOR    512U
#define DEFAULT_RESERVED_SECTORS    32U
#define DEFAULT_NUM_FATS            2U
#define DEFAULT_MEDIA_DESCRIPTOR    0xF8U
#define DEFAULT_SECTORS_PER_TRACK   63U
#define DEFAULT_NUMBER_OF_HEADS     255U
#define DEFAULT_ROOT_DIR_CLUSTER    2U
#define DEFAULT_INFO_SECTOR         1U
#define DEFAULT_BACKUP_BOOT_SECTOR  6U

#define FAT32_MIN_CLUSTERS          65525U
#define FAT32_MAX_CLUSTERS          0x0FFFFFF5U

typedef struct _FAT32_FSINFO_RECORD
{
    ULONG LeadSignature;
    UCHAR Reserved1[480];
    ULONG StructSignature;
    ULONG FreeCount;
    ULONG NextFree;
    UCHAR Reserved2[12];
    ULONG TrailSignature;
} FAT32_FSINFO_RECORD, *PFAT32_FSINFO_RECORD;

static
BOOLEAN
ComputeFatLayout(IN ULONG TotalSectors,
                 IN ULONG ReservedSectors,
                 IN ULONG BytesPerSector,
                 IN ULONG NumberOfFats,
                 IN ULONG SectorsPerCluster,
                 OUT ULONG *FatSizeSectors,
                 OUT ULONG *DataSectors,
                 OUT ULONG *ClusterCount)
{
    ULONGLONG FatSize = 0;
    ULONGLONG PreviousFatSize = 0;
    ULONG Iteration;

    for (Iteration = 0; Iteration < 128; ++Iteration)
    {
        ULONGLONG CalcDataSectors;
        ULONGLONG TotalClusters;
        ULONGLONG RequiredEntries;
        ULONGLONG FatBytes;
        ULONGLONG NewFatSize;

        if (TotalSectors < ReservedSectors)
            return FALSE;

        CalcDataSectors = (ULONGLONG)TotalSectors - ReservedSectors - NumberOfFats * FatSize;
        if ((LONGLONG)CalcDataSectors <= 0)
            return FALSE;

        TotalClusters = CalcDataSectors / SectorsPerCluster;
        if (TotalClusters > FAT32_MAX_CLUSTERS)
            return FALSE;

        RequiredEntries = TotalClusters + 2ULL;
        FatBytes = RequiredEntries * sizeof(ULONG);
        NewFatSize = (FatBytes + BytesPerSector - 1) / BytesPerSector;
        if (NewFatSize == FatSize || (NewFatSize == PreviousFatSize && NewFatSize < FatSize))
        {
            *FatSizeSectors = (ULONG)FatSize;
            *DataSectors = (ULONG)CalcDataSectors;
            *ClusterCount = (ULONG)TotalClusters;
            return TRUE;
        }

        if (NewFatSize == 0 || NewFatSize > 0xFFFFFFFFULL)
            return FALSE;

        PreviousFatSize = FatSize;
        FatSize = NewFatSize;
    }

    return FALSE;
}

static
BOOLEAN
FormatFat32Volume(IN PUCHAR VolumeBase,
                  IN ULONGLONG VolumeSize,
                  IN ULONG HiddenSectors,
                  OUT PRAMDISK_FAT32_LAYOUT Layout)
{
    static const UCHAR ClusterCandidates[] = { 128, 64, 32, 16, 8, 4, 2, 1 };
    static const FAT32_BOOT_SECTOR Template =
    {
        .Jump = { 0xEB, 0x58, 0x90 },
        .Formatter = { 'M', 'S', 'W', 'I', 'N', '4', '.', '1' },
        .Parameters =
        {
            .SectorBytes = DEFAULT_BYTES_PER_SECTOR,
            .SectorsBeforeFat = DEFAULT_RESERVED_SECTORS,
            .FatCount = DEFAULT_NUM_FATS,
            .Media = DEFAULT_MEDIA_DESCRIPTOR,
            .TrackSectors = DEFAULT_SECTORS_PER_TRACK,
            .Heads = DEFAULT_NUMBER_OF_HEADS,
            .RootCluster = DEFAULT_ROOT_DIR_CLUSTER,
            .InfoSector = DEFAULT_INFO_SECTOR,
            .BackupSector = DEFAULT_BACKUP_BOOT_SECTOR,
        },
        .BiosDrive = 0x80,
        .HasLabel = 0x29,
        .Serial = 0x20250101,
        .Label = { 'L', 'I', 'B', 'E', 'R', 'N', 'T', ' ', ' ', ' ', ' ' },
        .TypeName = { 'F', 'A', 'T', '3', '2', ' ', ' ', ' ' },
        .Mark = FAT_SECTOR_MARK,
    };
    PFAT32_BOOT_SECTOR BootSector;
    PFAT32_PARAMETERS Parameters;
    PFAT32_FSINFO_RECORD FsInfo;
    ULONG BytesPerSector = DEFAULT_BYTES_PER_SECTOR;
    ULONG ReservedSectors = DEFAULT_RESERVED_SECTORS;
    ULONG NumberOfFats = DEFAULT_NUM_FATS;
    ULONG TotalSectors;
    ULONG FatSize = 0;
    ULONG DataSectors = 0;
    ULONG ClusterCount = 0;
    ULONG SectorsPerCluster = 0;
    ULONG FirstDataSector;
    ULONG CandidateIndex;
    SIZE_T ByteSize;
    PUCHAR Buffer;
    PULONG FatTable;

    if (!VolumeBase)
        return FALSE;

    if (VolumeSize == 0 || VolumeSize > MAXULONG)
        return FALSE;

    if ((VolumeSize % BytesPerSector) != 0)
        return FALSE;

    TotalSectors = (ULONG)(VolumeSize / BytesPerSector);
    if (TotalSectors <= (ReservedSectors + NumberOfFats))
        return FALSE;

    for (CandidateIndex = 0; CandidateIndex < ARRAYSIZE(ClusterCandidates); ++CandidateIndex)
    {
        ULONG Candidate = ClusterCandidates[CandidateIndex];

        if (!ComputeFatLayout(TotalSectors,
                              ReservedSectors,
                              BytesPerSector,
                              NumberOfFats,
                              Candidate,
                              &FatSize,
                              &DataSectors,
                              &ClusterCount))
        {
            continue;
        }

        if (ClusterCount >= FAT32_MIN_CLUSTERS && ClusterCount < FAT32_MAX_CLUSTERS)
        {
            SectorsPerCluster = Candidate;
            break;
        }
    }

    if (SectorsPerCluster == 0)
        return FALSE;

    ByteSize = (SIZE_T)VolumeSize;
    /* Zero the entire volume to prevent information leaks from prior boot
     * memory contents and to ensure all FAT/directory regions start clean. */
    RtlZeroMemory(VolumeBase, ByteSize);

    BootSector = (PFAT32_BOOT_SECTOR)VolumeBase;
    *BootSector = Template;
    Parameters = &BootSector->Parameters;
    Parameters->ClusterSectors = (UCHAR)SectorsPerCluster;
    Parameters->SectorsBeforeVolume = HiddenSectors;
    Parameters->Sectors = TotalSectors;
    Parameters->FatSectors = FatSize;

    FsInfo = (PFAT32_FSINFO_RECORD)(VolumeBase + BytesPerSector * Parameters->InfoSector);
    FsInfo->LeadSignature = 0x41615252;
    RtlZeroMemory(FsInfo->Reserved1, sizeof(FsInfo->Reserved1));
    FsInfo->StructSignature = 0x61417272;
    FsInfo->FreeCount = 0xFFFFFFFF;
    FsInfo->NextFree = 0xFFFFFFFF;
    RtlZeroMemory(FsInfo->Reserved2, sizeof(FsInfo->Reserved2));
    FsInfo->TrailSignature = 0xAA550000;

    /* Create backup copies of the boot sector and FSINFO if they fit in the reserved region. */
    if (Parameters->BackupSector < ReservedSectors)
    {
        PUCHAR BackupBoot = VolumeBase + BytesPerSector * Parameters->BackupSector;
        RtlCopyMemory(BackupBoot, BootSector, BytesPerSector);

        if (Parameters->BackupSector + 1U < ReservedSectors)
        {
            PUCHAR BackupFsInfo = VolumeBase + BytesPerSector * (Parameters->BackupSector + 1U);
            RtlCopyMemory(BackupFsInfo, FsInfo, BytesPerSector);
        }
    }

    /* Initialize both FATs. */
    Buffer = VolumeBase + (ReservedSectors * BytesPerSector);
    ULONG FatIndex;
    for (FatIndex = 0; FatIndex < NumberOfFats; ++FatIndex)
    {
        FatTable = (PULONG)(Buffer + ((ULONGLONG)FatIndex * FatSize * BytesPerSector));
        RtlZeroMemory(FatTable, (ULONGLONG)FatSize * BytesPerSector);
        FatTable[0] = 0x0FFFFFF8 | DEFAULT_MEDIA_DESCRIPTOR;
        FatTable[1] = 0xFFFFFFFF;
        FatTable[2] = 0x0FFFFFFF; /* Root directory cluster */
    }

    FirstDataSector = ReservedSectors + (NumberOfFats * FatSize);

    if (Layout)
    {
        Layout->BytesPerSector = BytesPerSector;
        Layout->SectorsPerCluster = SectorsPerCluster;
        Layout->ReservedSectors = ReservedSectors;
        Layout->NumberOfFats = NumberOfFats;
        Layout->FatSizeSectors = FatSize;
        Layout->FirstDataSector = FirstDataSector;
        Layout->RootDirFirstCluster = DEFAULT_ROOT_DIR_CLUSTER;
        Layout->TotalSectors = TotalSectors;
        Layout->HiddenSectors = HiddenSectors;
        Layout->VolumeSizeBytes = VolumeSize;
    }

    return TRUE;
}

BOOLEAN
RamDiskFormatFat32(IN PVOID BaseAddress,
                   IN ULONGLONG DiskSize,
                   OUT PRAMDISK_FAT32_LAYOUT Layout)
{
    /* From sector 1 to the last sector that a cylinder, head and sector address can name */
    static const MBR_PARTITION Whole =
    {
        .Active = 0x80,
        .First = { 0x00, 0x02, 0x00 },
        .Type = PARTITION_FAT32_XINT13,
        .Last = { 0xFE, 0xFF, 0xFF },
        .StartSector = 1,
    };
    const ULONG BytesPerSector = DEFAULT_BYTES_PER_SECTOR;
    ULONGLONG MinimumSize;
    PUCHAR VolumeBase;
    ULONGLONG VolumeSize;
    RAMDISK_FAT32_LAYOUT LocalLayout;
    PRAMDISK_FAT32_LAYOUT LayoutOut;
    PMBR_SECTOR Mbr;

    if (!BaseAddress)
        return FALSE;

    MinimumSize = (ULONGLONG)BytesPerSector * 2ULL;
    if (DiskSize < MinimumSize || (DiskSize % BytesPerSector) != 0)
        return FALSE;

    VolumeBase = (PUCHAR)BaseAddress + BytesPerSector;
    VolumeSize = DiskSize - BytesPerSector;
    LayoutOut = Layout ? Layout : &LocalLayout;

    if (!FormatFat32Volume(VolumeBase, VolumeSize, 1, LayoutOut))
        return FALSE;

    if (LayoutOut->TotalSectors == 0)
        return FALSE;

    Mbr = (PMBR_SECTOR)BaseAddress;
    RtlZeroMemory(Mbr, BytesPerSector);
    Mbr->DiskSignature = RamDiskDeriveDiskSignature(BaseAddress, DiskSize);
    Mbr->Partitions[0] = Whole;
    Mbr->Partitions[0].Sectors = LayoutOut->TotalSectors;
    Mbr->Mark = FAT_SECTOR_MARK;

    return TRUE;
}
