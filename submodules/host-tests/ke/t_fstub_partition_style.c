/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A disk is GPT only behind a protective MBR; a legacy MBR hides any leftover GPT
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/fstub/disklayout.c"
#include <hostrt.h>

static UCHAR Mbr[512];
static BOOLEAN PrimaryGpt, BackupGpt;

NTSTATUS NTAPI FstubReadSector(PFSTUB_DISK Disk, ULONG SectorCount, ULONGLONG Lba, PVOID Buffer)
{
    (void)Disk;
    if (SectorCount != 1 || Lba != 0)
        return STATUS_DISK_CORRUPT_ERROR;
    RtlCopyMemory(Buffer, Mbr, sizeof(Mbr));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI FstubReadHeaderEFI(PFSTUB_DISK Disk, BOOLEAN ReadBackupTable, PEFI_PARTITION_HEADER Header)
{
    (void)Disk;
    RtlZeroMemory(Header, sizeof(*Header));
    return (ReadBackupTable ? BackupGpt : PrimaryGpt) ? STATUS_SUCCESS : STATUS_DISK_CORRUPT_ERROR;
}

static void Check(PCSTR Name, BOOLEAN Signature, UCHAR Type, BOOLEAN Primary, BOOLEAN Backup, PARTITION_STYLE Expected)
{
    UCHAR Sector[512];
    FSTUB_DISK Disk = { 0 };
    PARTITION_STYLE Style = (PARTITION_STYLE)-1;
    NTSTATUS Status;

    Disk.BytesPerSector = sizeof(Sector);
    Disk.Sector = Sector;
    RtlZeroMemory(Mbr, sizeof(Mbr));
    if (Signature)
    {
        Mbr[510] = 0x55;
        Mbr[511] = 0xAA;
    }
    Mbr[0x1BE + 4] = Type;
    PrimaryGpt = Primary;
    BackupGpt = Backup;
    Status = FstubDetectPartitionStyle(&Disk, &Style);
    HOST_CHECK_MSG(NT_SUCCESS(Status) && Style == Expected, "%s: status %#x style %d, expected style %d",
                   Name, (unsigned)Status, (int)Style, (int)Expected);
}

int main(void)
{
    Check("legacy MBR", TRUE, 0x07, FALSE, FALSE, PARTITION_STYLE_MBR);
    Check("legacy MBR over a leftover backup GPT", TRUE, 0x07, FALSE, TRUE, PARTITION_STYLE_MBR);
    Check("legacy MBR over a leftover primary GPT", TRUE, 0xEF, TRUE, TRUE, PARTITION_STYLE_MBR);
    Check("protective MBR with GPT", TRUE, PARTITION_GPT, TRUE, TRUE, PARTITION_STYLE_GPT);
    Check("protective MBR with only the backup GPT", TRUE, PARTITION_GPT, FALSE, TRUE, PARTITION_STYLE_GPT);
    Check("protective MBR without GPT", TRUE, PARTITION_GPT, FALSE, FALSE, PARTITION_STYLE_RAW);
    Check("blank disk", FALSE, 0, FALSE, FALSE, PARTITION_STYLE_RAW);
    return HOST_CHECK_DONE();
}
