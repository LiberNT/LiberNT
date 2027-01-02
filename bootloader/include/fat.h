/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     FAT32 and master boot record on-disk structures
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

/* Attributes of a directory entry. The first four together mark a part of a long name. */
#define FAT_ENTRY_READ_ONLY 0x01
#define FAT_ENTRY_HIDDEN    0x02
#define FAT_ENTRY_SYSTEM    0x04
#define FAT_ENTRY_LABEL     0x08
#define FAT_ENTRY_DIRECTORY 0x10
#define FAT_ENTRY_ARCHIVE   0x20
#define FAT_ENTRY_LONG_NAME 0x0F

#define FAT_NAME_LENGTH     11

/* The UTF-16 characters that one part of a long name holds, and the mark of the last part, which comes first */
#define FAT_LONG_PART_CHARS 13
#define FAT_LONG_PART_LAST  0x40

#define FAT_SECTOR_MARK     0xAA55

#pragma pack(push, 1)

/* The BIOS parameter block of FAT32. The fields that only FAT12 and FAT16 use are zero. */
typedef struct _FAT32_PARAMETERS
{
    USHORT SectorBytes;
    UCHAR ClusterSectors;
    USHORT SectorsBeforeFat;
    UCHAR FatCount;
    USHORT Fat16RootEntries;
    USHORT Fat16Sectors;
    UCHAR Media;
    USHORT Fat16FatSectors;
    USHORT TrackSectors;
    USHORT Heads;
    ULONG SectorsBeforeVolume;
    ULONG Sectors;
    ULONG FatSectors;
    USHORT MirrorFlags;
    USHORT Version;
    ULONG RootCluster;
    USHORT InfoSector;
    USHORT BackupSector;
    UCHAR Unused[12];
} FAT32_PARAMETERS, *PFAT32_PARAMETERS;

typedef struct _FAT32_BOOT_SECTOR
{
    UCHAR Jump[3];
    CHAR Formatter[8];
    FAT32_PARAMETERS Parameters;
    UCHAR BiosDrive;
    UCHAR Unused;
    UCHAR HasLabel;
    ULONG Serial;
    CHAR Label[FAT_NAME_LENGTH];
    CHAR TypeName[8];
    UCHAR Code[420];
    USHORT Mark;
} FAT32_BOOT_SECTOR, *PFAT32_BOOT_SECTOR;

typedef struct _FAT_STAMP
{
    USHORT Time;
    USHORT Date;
} FAT_STAMP, *PFAT_STAMP;

typedef struct _FAT_ENTRY
{
    CHAR Name[FAT_NAME_LENGTH];
    UCHAR Attributes;
    UCHAR LowerCase;
    UCHAR CreatedHundredths;
    FAT_STAMP Created;
    USHORT AccessedDate;
    USHORT ClusterHighPart;
    FAT_STAMP Written;
    USHORT ClusterLowPart;
    ULONG Bytes;
} FAT_ENTRY, *PFAT_ENTRY;

typedef struct _FAT_LONG_NAME_PART
{
    UCHAR Order;
    WCHAR First[5];
    UCHAR Attributes;
    UCHAR Zero;
    UCHAR ShortNameSum;
    WCHAR Second[6];
    USHORT NoCluster;
    WCHAR Third[2];
} FAT_LONG_NAME_PART, *PFAT_LONG_NAME_PART;

/* Head, then sector in the low six bits with the high part of the cylinder above it, then the rest of the cylinder */
typedef UCHAR MBR_CHS[3];

typedef struct _MBR_PARTITION
{
    UCHAR Active;
    MBR_CHS First;
    UCHAR Type;
    MBR_CHS Last;
    ULONG StartSector;
    ULONG Sectors;
} MBR_PARTITION, *PMBR_PARTITION;

typedef struct _MBR_SECTOR
{
    UCHAR Code[440];
    ULONG DiskSignature;
    USHORT Unused;
    MBR_PARTITION Partitions[4];
    USHORT Mark;
} MBR_SECTOR, *PMBR_SECTOR;

#pragma pack(pop)

C_ASSERT(FIELD_OFFSET(FAT32_BOOT_SECTOR, BiosDrive) == 64);
C_ASSERT(sizeof(FAT32_BOOT_SECTOR) == 512);
C_ASSERT(sizeof(FAT_ENTRY) == 32);
C_ASSERT(sizeof(FAT_LONG_NAME_PART) == sizeof(FAT_ENTRY));
C_ASSERT(FIELD_OFFSET(MBR_SECTOR, Partitions) == 446);
C_ASSERT(sizeof(MBR_SECTOR) == 512);
