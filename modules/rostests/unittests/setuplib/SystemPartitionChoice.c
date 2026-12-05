/*
 * PROJECT:     LiberNT Setup Library - Unit-tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which system partition is chosen for an install on another disk
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

extern HANDLE ProcessHeap;

static const GUID EfiSystemPartitionGuid =
    { 0xC12A7328, 0xF81F, 0x11D2, { 0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B } };

typedef struct _DISK_FINDINGS
{
    PDISKENTRY Disk;
    PPARTENTRY Esp;
    PPARTENTRY Data;
    ULONG Partitions;
} DISK_FINDINGS, *PDISK_FINDINGS;

static
VOID
InspectDisk(
    _In_ PDISKENTRY Disk,
    _Out_ PDISK_FINDINGS Findings)
{
    PLIST_ENTRY Entry;
    PPARTENTRY Part;

    ZeroMemory(Findings, sizeof(*Findings));
    Findings->Disk = Disk;
    for (Entry = Disk->PrimaryPartListHead.Flink; Entry != &Disk->PrimaryPartListHead; Entry = Entry->Flink)
    {
        Part = CONTAINING_RECORD(Entry, PARTENTRY, ListEntry);
        if (!Part->IsPartitioned)
            continue;
        Findings->Partitions++;
        if (Disk->DiskStyle == PARTITION_STYLE_GPT ?
            IsEqualGUID(&Part->PartitionTypeGuid, &EfiSystemPartitionGuid) :
            (Part->PartitionType == PARTITION_SYSTEM))
        {
            Findings->Esp = Part;
        }
        else if (Part->Volume && !Findings->Data)
            Findings->Data = Part;
    }
}

static
VOID
DescribePartition(
    _In_opt_ PPARTENTRY Part,
    _Out_writes_(Count) PWSTR Text,
    _In_ SIZE_T Count)
{
    if (!Part)
        swprintf(Text, Count, L"(none)");
    else
        swprintf(Text, Count, L"disk %lu partition %lu", Part->DiskEntry->DiskNumber, Part->OnDiskPartitionNumber);
}

static
VOID
CheckChoice(
    _In_ PPARTLIST List,
    _In_ PCSTR Case,
    _In_ PDISK_FINDINGS Target,
    _In_opt_ PPARTENTRY Expected)
{
    PPARTENTRY Chosen;
    WCHAR Got[64], Want[64];

    if (!Target->Data)
    {
        skip("%s: target disk not present\n", Case);
        return;
    }
    Chosen = FindSupportedSystemPartition(List, FALSE, Target->Disk, Target->Data);
    DescribePartition(Chosen, Got, ARRAYSIZE(Got));
    DescribePartition(Expected, Want, ARRAYSIZE(Want));
    ok(Chosen == Expected, "%s: system partition %ls, expected %ls\n", Case, Got, Want);
}

START_TEST(SystemPartitionChoice)
{
    PPARTLIST List;
    PLIST_ENTRY Entry;
    PDISKENTRY Disk, SystemDisk = NULL;
    DISK_FINDINGS Findings, System, GptData, MbrEsp, MbrData;

    ProcessHeap = GetProcessHeap();
    if (!IsUefiFirmware())
    {
        skip("Not booted from UEFI\n");
        return;
    }

    List = CreatePartitionList();
    ok(List != NULL, "CreatePartitionList failed\n");
    if (!List)
        return;

    ZeroMemory(&System, sizeof(System));
    ZeroMemory(&GptData, sizeof(GptData));
    ZeroMemory(&MbrEsp, sizeof(MbrEsp));
    ZeroMemory(&MbrData, sizeof(MbrData));
    for (Entry = List->DiskListHead.Flink; Entry != &List->DiskListHead; Entry = Entry->Flink)
    {
        Disk = CONTAINING_RECORD(Entry, DISKENTRY, ListEntry);
        InspectDisk(Disk, &Findings);
        trace("disk %lu style %lu media %lu firmware %u boot medium %u partitions %lu esp %p data %p\n",
              Disk->DiskNumber, (ULONG)Disk->DiskStyle, (ULONG)Disk->MediaType, Disk->BiosFound,
              Disk->BootMedium, Findings.Partitions, Findings.Esp, Findings.Data);
        if (Disk->MediaType != FixedMedia)
            continue;
        if (!SystemDisk && !Disk->BootMedium && Disk->DiskStyle == PARTITION_STYLE_GPT && Findings.Esp)
        {
            SystemDisk = Disk;
            System = Findings;
            continue;
        }
        if (Disk->DiskStyle == PARTITION_STYLE_GPT && Findings.Partitions == 1 && Findings.Data)
            GptData = Findings;
        else if (Disk->DiskStyle == PARTITION_STYLE_MBR && Findings.Esp && Findings.Data)
            MbrEsp = Findings;
        else if (Disk->DiskStyle == PARTITION_STYLE_MBR && !Findings.Esp && Findings.Data)
            MbrData = Findings;
    }

    if (!SystemDisk || SystemDisk->DiskStyle != PARTITION_STYLE_GPT || !System.Esp)
    {
        skip("The system disk is not a GPT disk with an ESP\n");
        DestroyPartitionList(List);
        return;
    }

    CheckChoice(List, "MBR disk with its own ESP", &MbrEsp, MbrEsp.Esp);
    CheckChoice(List, "GPT disk with an existing partition and no ESP", &GptData, System.Esp);
    CheckChoice(List, "MBR disk without an ESP", &MbrData, System.Esp);

    DestroyPartitionList(List);
}
