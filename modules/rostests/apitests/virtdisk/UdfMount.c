/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     UDF volumes built by the test, mounted as virtual DVDs and compared with Windows 11 udfs.sys
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include "isotest.h"
#include "../../../../drivers/filesystems/udfs/udffmt.h"

#ifndef FSCTL_IS_VOLUME_MOUNTED
#define FSCTL_IS_VOLUME_MOUNTED CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 10, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif

typedef struct _PIN
{
    PCSTR Name;
    ULONG Value;
    PCWSTR Text;
} PIN;

#include "UdfMountData.h"

#define UDF_SECTORS 1400
#define UDF_PARTITION_START 257
#define UDF_MAIN_VDS 32
#define UDF_RESERVE_VDS 48
#define UDF_INTEGRITY 64

#define DATA_SHORT 0
#define DATA_FRAGMENTED 1
#define DATA_EMBEDDED 2
#define DATA_SPARSE 3
#define DATA_LONG 4

#define HOSTILE_NONE 0
#define HOSTILE_FSD_CHECKSUM 1
#define HOSTILE_EXTENT_RANGE 2
#define HOSTILE_DIRECTORY_LOOP 3
#define HOSTILE_FID_LENGTH 4
#define HOSTILE_AED_LOOP 5
#define HOSTILE_NO_ANCHOR 6

typedef struct _UDF_BUILD
{
    UCHAR *Image;
    ULONG Sectors;
    ULONG PartitionLength;
    ULONG NextBlock;
    USHORT Version;
    USHORT Revision;
    BOOL Extended;
    BOOL Metadata;
    ULONG MetaStart;
    ULONG MetaLength;
    ULONG NextMeta;
    ULONG Hostile;
    ULONGLONG UniqueId;
    ULONG Files;
    ULONG Directories;
} UDF_BUILD, *PUDF_BUILD;

typedef struct _UDF_ENTRY
{
    PCWSTR Name;
    ULONG Mode;
    ULONG Length;
    UCHAR Seed;
    UCHAR Characteristics;
    ULONG Permissions;
    const struct _UDF_ENTRY *Children;
    ULONG ChildCount;
} UDF_ENTRY, *PUDF_ENTRY;

static WCHAR TempDir[MAX_PATH];
static BOOL Unmeasured;

static const PIN *FindPin(PCSTR Name)
{
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Pins); Index++)
    {
        if (!strcmp(Pins[Index].Name, Name))
            return &Pins[Index];
    }
    return NULL;
}

static void Pin(PCSTR Name, ULONG Value)
{
    const PIN *Expect = FindPin(Name);

    trace("pin %s: %lu\n", Name, Value);
    FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
    if (Unmeasured)
        return;
    ok(Expect != NULL && !Expect->Text, "%s: no Windows 11 result\n", Name);
    if (Expect && !Expect->Text)
        ok(Value == Expect->Value, "%s: %lu, Windows 11 %lu\n", Name, Value, Expect->Value);
}

static void PinText(PCSTR Name, PCWSTR Text)
{
    const PIN *Expect = FindPin(Name);
    WCHAR Escaped[2048];
    ULONG In, Out = 0;

    for (In = 0; Text[In] && Out + 7 < RTL_NUMBER_OF(Escaped); In++)
    {
        if (Text[In] >= 0x20 && Text[In] < 0x7F && Text[In] != L'\\')
            Escaped[Out++] = Text[In];
        else
            Out += wsprintfW(Escaped + Out, L"\\u%04x", Text[In]);
    }
    Escaped[Out] = 0;
    trace("pinstr %s: %ls\n", Name, Escaped);
    FlushFileBuffers(GetStdHandle(STD_OUTPUT_HANDLE));
    if (Unmeasured)
        return;
    ok(Expect != NULL && Expect->Text, "%s: no Windows 11 result\n", Name);
    if (Expect && Expect->Text)
        ok(!wcscmp(Escaped, Expect->Text), "%s: %ls, Windows 11 %ls\n", Name, Escaped, Expect->Text);
}

static UCHAR PatternByte(UCHAR Seed, ULONG Offset)
{
    return (UCHAR)((Offset * 31 + (Offset >> 11) * 7 + Seed) & 0xFF);
}

static ULONG Fnv(const UCHAR *Data, ULONG Length, ULONG Hash)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        Hash = (Hash ^ Data[Index]) * 16777619;
    return Hash;
}

static USHORT UdfCrc(const UCHAR *Data, ULONG Length)
{
    USHORT Crc = 0;
    ULONG Index, Bit;

    for (Index = 0; Index < Length; Index++)
    {
        Crc ^= (USHORT)(Data[Index] << 8);
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc & 0x8000) ? (USHORT)((Crc << 1) ^ 0x1021) : (USHORT)(Crc << 1);
    }
    return Crc;
}

static void UdfFinishTag(PUDF_BUILD Build, PVOID Descriptor, USHORT Identifier, ULONG Location, ULONG Length)
{
    PUDF_TAG Tag = Descriptor;
    UCHAR *Bytes = Descriptor;
    ULONG Index;
    UCHAR Sum = 0;

    Tag->Identifier = Identifier;
    Tag->Version = Build->Version;
    Tag->SerialNumber = 1;
    Tag->Location = Location;
    Tag->CrcLength = (USHORT)(Length - sizeof(UDF_TAG));
    Tag->Crc = UdfCrc(Bytes + sizeof(UDF_TAG), Length - sizeof(UDF_TAG));
    Tag->Checksum = 0;
    for (Index = 0; Index < sizeof(UDF_TAG); Index++)
    {
        if (Index != 4)
            Sum += Bytes[Index];
    }
    Tag->Checksum = Sum;
}

static UCHAR *Sector(PUDF_BUILD Build, ULONG Number)
{
    ok(Number < Build->Sectors, "sector %lu out of the image\n", Number);
    return Build->Image + (SIZE_T)min(Number, Build->Sectors - 1) * UDF_SECTOR_SIZE;
}

static ULONG AllocateBlocks(PUDF_BUILD Build, ULONG Count)
{
    ULONG Block = Build->NextBlock;

    Build->NextBlock += Count;
    ok(Build->NextBlock <= Build->PartitionLength, "the partition is full\n");
    return Block;
}

static ULONG AllocateIcb(PUDF_BUILD Build)
{
    if (Build->Metadata)
        return Build->NextMeta++;
    return AllocateBlocks(Build, 1);
}

static UCHAR *IcbBlock(PUDF_BUILD Build, ULONG Block)
{
    if (Build->Metadata)
        return Sector(Build, UDF_PARTITION_START + Build->MetaStart + Block);
    return Sector(Build, UDF_PARTITION_START + Block);
}

static ULONG Cs0(UCHAR *Out, PCWSTR Text)
{
    ULONG Index, Length = (ULONG)wcslen(Text);
    BOOL Wide = FALSE;

    for (Index = 0; Index < Length; Index++)
    {
        if (Text[Index] > 0xFF)
            Wide = TRUE;
    }
    Out[0] = Wide ? UDF_CS0_COMPRESSION_16 : UDF_CS0_COMPRESSION_8;
    for (Index = 0; Index < Length; Index++)
    {
        if (Wide)
        {
            Out[1 + Index * 2] = (UCHAR)(Text[Index] >> 8);
            Out[2 + Index * 2] = (UCHAR)Text[Index];
        }
        else
        {
            Out[1 + Index] = (UCHAR)Text[Index];
        }
    }
    return 1 + Length * (Wide ? 2 : 1);
}

static void DString(UCHAR *Field, ULONG FieldLength, PCWSTR Text)
{
    ULONG Used;

    memset(Field, 0, FieldLength);
    if (!Text[0])
        return;
    Used = Cs0(Field, Text);
    ok(Used < FieldLength, "dstring too long\n");
    Field[FieldLength - 1] = (UCHAR)Used;
}

static void OstaCharspec(PUDF_CHARSPEC Charspec)
{
    memset(Charspec, 0, sizeof(*Charspec));
    memcpy(Charspec->Info, "OSTA Compressed Unicode", 23);
}

static void RegId(PUDF_REGID RegId, PCSTR Identifier, USHORT Revision)
{
    memset(RegId, 0, sizeof(*RegId));
    memcpy(RegId->Identifier, Identifier, strlen(Identifier));
    if (Revision)
    {
        RegId->Suffix[0] = (UCHAR)Revision;
        RegId->Suffix[1] = (UCHAR)(Revision >> 8);
    }
}

static void Timestamp(PUDF_TIMESTAMP Time, SHORT Year, UCHAR Month, UCHAR Day, UCHAR Hour, UCHAR Minute, UCHAR Second,
                      SHORT Zone)
{
    Time->TypeAndZone = (USHORT)((UDF_TIMESTAMP_TYPE_LOCAL << 12) | (Zone & 0x0FFF));
    Time->Year = Year;
    Time->Month = Month;
    Time->Day = Day;
    Time->Hour = Hour;
    Time->Minute = Minute;
    Time->Second = Second;
    Time->Centiseconds = 25;
    Time->HundredsOfMicroseconds = 0;
    Time->Microseconds = 0;
}

static void FillData(PUDF_BUILD Build, ULONG Block, ULONG Count, UCHAR Seed, ULONG Offset, ULONG Length)
{
    UCHAR *Data = Sector(Build, UDF_PARTITION_START + Block);
    ULONG Index;

    for (Index = 0; Index < Length && Index < Count * UDF_SECTOR_SIZE; Index++)
        Data[Index] = PatternByte(Seed, Offset + Index);
}

static void PutAd(PUDF_BUILD Build, UCHAR *Ads, ULONG *AdLength, ULONG Length, ULONG Type, ULONG Block, USHORT Partition)
{
    if (Build->Metadata)
    {
        PUDF_LONG_AD Long = (PUDF_LONG_AD)(Ads + *AdLength);

        memset(Long, 0, sizeof(*Long));
        Long->Length = Length | (Type << UDF_EXTENT_TYPE_SHIFT);
        Long->Location.Block = Block;
        Long->Location.Partition = Partition;
        *AdLength += sizeof(UDF_LONG_AD);
    }
    else
    {
        PUDF_SHORT_AD Short = (PUDF_SHORT_AD)(Ads + *AdLength);

        Short->Length = Length | (Type << UDF_EXTENT_TYPE_SHIFT);
        Short->Position = Block;
        *AdLength += sizeof(UDF_SHORT_AD);
    }
}

static void WriteFileEntry(PUDF_BUILD Build, ULONG IcbBlockNumber, UCHAR FileType, ULONGLONG InformationLength,
                           ULONGLONG Recorded, const UCHAR *Ads, ULONG AdLength, USHORT AdType, ULONG Permissions,
                           ULONGLONG UniqueId, ULONG Index)
{
    UCHAR *Block = IcbBlock(Build, IcbBlockNumber);
    PUDF_ICB_TAG Icb;
    UCHAR *Data;
    ULONG Fixed;

    memset(Block, 0, UDF_SECTOR_SIZE);
    if (Build->Extended)
    {
        PUDF_EXTENDED_FILE_ENTRY Entry = (PUDF_EXTENDED_FILE_ENTRY)Block;

        Icb = &Entry->IcbTag;
        Entry->Uid = 0xFFFFFFFF;
        Entry->Gid = 0xFFFFFFFF;
        Entry->Permissions = Permissions;
        Entry->LinkCount = 1;
        Entry->InformationLength = InformationLength;
        Entry->ObjectSize = InformationLength;
        Entry->LogicalBlocksRecorded = Recorded;
        Timestamp(&Entry->AccessTime, 2024, 3, 4, 5, 6, (UCHAR)(7 + Index % 50), 0);
        Timestamp(&Entry->ModificationTime, 2023, 11, 12, 13, 14, (UCHAR)(15 + Index % 40), 60);
        Timestamp(&Entry->CreationTime, 2022, 6, 7, 8, 9, (UCHAR)(10 + Index % 45), -300);
        Timestamp(&Entry->AttributeTime, 2021, 1, 2, 3, 4, (UCHAR)(5 + Index % 50), 120);
        Entry->Checkpoint = 1;
        RegId(&Entry->ImplementationIdentifier, "*LiberNT UDF test", 0);
        Entry->UniqueId = UniqueId;
        Entry->AllocationDescriptorsLength = AdLength;
        Data = Entry->Data;
        Fixed = FIELD_OFFSET(UDF_EXTENDED_FILE_ENTRY, Data);
    }
    else
    {
        PUDF_FILE_ENTRY Entry = (PUDF_FILE_ENTRY)Block;

        Icb = &Entry->IcbTag;
        Entry->Uid = 0xFFFFFFFF;
        Entry->Gid = 0xFFFFFFFF;
        Entry->Permissions = Permissions;
        Entry->LinkCount = 1;
        Entry->InformationLength = InformationLength;
        Entry->LogicalBlocksRecorded = Recorded;
        Timestamp(&Entry->AccessTime, 2024, 3, 4, 5, 6, (UCHAR)(7 + Index % 50), 0);
        Timestamp(&Entry->ModificationTime, 2023, 11, 12, 13, 14, (UCHAR)(15 + Index % 40), 60);
        Timestamp(&Entry->AttributeTime, 2021, 1, 2, 3, 4, (UCHAR)(5 + Index % 50), 120);
        Entry->Checkpoint = 1;
        RegId(&Entry->ImplementationIdentifier, "*LiberNT UDF test", 0);
        Entry->UniqueId = UniqueId;
        Entry->AllocationDescriptorsLength = AdLength;
        Data = Entry->Data;
        Fixed = FIELD_OFFSET(UDF_FILE_ENTRY, Data);
    }
    Icb->StrategyType = UDF_ICB_STRATEGY_4;
    Icb->MaximumEntries = 1;
    Icb->FileType = FileType;
    Icb->Flags = AdType;
    ok(Fixed + AdLength <= UDF_SECTOR_SIZE, "allocation descriptors overflow the ICB\n");
    memcpy(Data, Ads, AdLength);
    UdfFinishTag(Build, Block, Build->Extended ? UDF_TAG_EFE : UDF_TAG_FE, IcbBlockNumber, Fixed + AdLength);
}

static ULONG BuildFile(PUDF_BUILD Build, const UDF_ENTRY *Entry, ULONG Index)
{
    UCHAR Ads[512];
    ULONG AdLength = 0, Blocks = (Entry->Length + UDF_SECTOR_SIZE - 1) / UDF_SECTOR_SIZE;
    ULONG Icb = AllocateIcb(Build), First, Part, Recorded = 0;
    USHORT AdType = Build->Metadata ? UDF_ICB_FLAG_AD_LONG : UDF_ICB_FLAG_AD_SHORT;
    ULONG Offset = 0, Piece, Count;

    Build->Files++;
    switch (Entry->Mode)
    {
        case DATA_EMBEDDED:
        {
            ULONG Index2;

            for (Index2 = 0; Index2 < Entry->Length; Index2++)
                Ads[Index2] = PatternByte(Entry->Seed, Index2);
            AdLength = Entry->Length;
            AdType = UDF_ICB_FLAG_AD_EMBEDDED;
            break;
        }
        case DATA_FRAGMENTED:
            for (Part = 0; Part < 3 && Offset < Entry->Length; Part++)
            {
                Count = (Part < 2) ? max(1, Blocks / 3) : Blocks - (Offset / UDF_SECTOR_SIZE);
                Piece = min(Entry->Length - Offset, Count * UDF_SECTOR_SIZE);
                First = AllocateBlocks(Build, Count);
                AllocateBlocks(Build, 2);
                FillData(Build, First, Count, Entry->Seed, Offset, Piece);
                PutAd(Build, Ads, &AdLength, Piece, UDF_EXTENT_RECORDED, First, 0);
                Recorded += Count;
                Offset += Piece;
            }
            break;
        case DATA_SPARSE:
            Count = 2;
            First = AllocateBlocks(Build, Count);
            FillData(Build, First, Count, Entry->Seed, 0, Count * UDF_SECTOR_SIZE);
            PutAd(Build, Ads, &AdLength, Count * UDF_SECTOR_SIZE, UDF_EXTENT_RECORDED, First, 0);
            PutAd(Build, Ads, &AdLength, 3 * UDF_SECTOR_SIZE, UDF_EXTENT_UNALLOCATED, 0, 0);
            Offset = 5 * UDF_SECTOR_SIZE;
            Piece = Entry->Length - Offset;
            Count = (Piece + UDF_SECTOR_SIZE - 1) / UDF_SECTOR_SIZE;
            First = AllocateBlocks(Build, Count);
            FillData(Build, First, Count, Entry->Seed, Offset, Piece);
            PutAd(Build, Ads, &AdLength, Piece, UDF_EXTENT_RECORDED, First, 0);
            Recorded = 2 + Count;
            break;
        default:
            if (Blocks)
            {
                First = AllocateBlocks(Build, Blocks);
                FillData(Build, First, Blocks, Entry->Seed, 0, Entry->Length);
                if (Build->Hostile == HOSTILE_EXTENT_RANGE && Index == 1)
                    First = Build->PartitionLength + 100;
                PutAd(Build, Ads, &AdLength, Entry->Length, UDF_EXTENT_RECORDED, First, 0);
                Recorded = Blocks;
            }
            break;
    }
    WriteFileEntry(Build, Icb, UDF_ICB_FILE_TYPE_FILE, Entry->Length, Recorded, Ads, AdLength, AdType,
                   Entry->Permissions ? Entry->Permissions : 0x1CE7, Build->UniqueId++, Index);
    return Icb;
}

static ULONG PutFid(PUDF_BUILD Build, UCHAR *Out, ULONG Location, UCHAR Characteristics, PCWSTR Name, ULONG Icb,
                    ULONGLONG UniqueId)
{
    PUDF_FILE_IDENTIFIER_DESCRIPTOR Fid = (PUDF_FILE_IDENTIFIER_DESCRIPTOR)Out;
    ULONG NameLength = 0, Length;

    memset(Fid, 0, 40 + 600);
    Fid->FileVersionNumber = 1;
    Fid->FileCharacteristics = Characteristics;
    if (Name)
        NameLength = Cs0(Fid->Data, Name);
    if (Build->Hostile == HOSTILE_FID_LENGTH && Name && !wcscmp(Name, L"readme.txt"))
        Fid->FileIdentifierLength = 255;
    else
        Fid->FileIdentifierLength = (UCHAR)NameLength;
    Fid->Icb.Length = UDF_SECTOR_SIZE;
    Fid->Icb.Location.Block = Icb;
    Fid->Icb.Location.Partition = Build->Metadata ? 1 : 0;
    Fid->Icb.ImplementationUse[2] = (UCHAR)UniqueId;
    Fid->Icb.ImplementationUse[3] = (UCHAR)(UniqueId >> 8);
    Fid->Icb.ImplementationUse[4] = (UCHAR)(UniqueId >> 16);
    Fid->Icb.ImplementationUse[5] = (UCHAR)(UniqueId >> 24);
    Length = (FIELD_OFFSET(UDF_FILE_IDENTIFIER_DESCRIPTOR, Data) + NameLength + 3) & ~3;
    UdfFinishTag(Build, Fid, UDF_TAG_FID, Location, Length);
    return Length;
}

static ULONG BuildDirectory(PUDF_BUILD Build, const UDF_ENTRY *Entries, ULONG Count, ULONG ParentIcb, BOOL Root)
{
    UCHAR *Fids = calloc(1, 64 * 1024);
    ULONG *Icbs = calloc(Count + 1, sizeof(ULONG));
    ULONGLONG *Ids = calloc(Count + 1, sizeof(ULONGLONG));
    ULONG Icb, Index, Used = 0, First, AdLength = 0;
    UCHAR Ads[64];
    ULONGLONG UniqueId;

    Build->Directories++;
    Icb = AllocateIcb(Build);
    UniqueId = Root ? 0 : Build->UniqueId++;
    if (Root)
        ParentIcb = Icb;
    for (Index = 0; Index < Count; Index++)
    {
        Ids[Index] = Build->UniqueId;
        if (Entries[Index].Children || (Entries[Index].Characteristics & UDF_FID_DIRECTORY))
            Icbs[Index] = BuildDirectory(Build, Entries[Index].Children, Entries[Index].ChildCount, Icb, FALSE);
        else
            Icbs[Index] = BuildFile(Build, &Entries[Index], Index);
    }

    if (Build->Metadata)
    {
        First = Build->NextMeta;
        Build->NextMeta += 8;
    }
    else
    {
        First = AllocateBlocks(Build, 8);
    }
    Used += PutFid(Build, Fids + Used, First, UDF_FID_DIRECTORY | UDF_FID_PARENT, NULL, ParentIcb, 0);
    for (Index = 0; Index < Count; Index++)
    {
        UCHAR Characteristics = Entries[Index].Characteristics;
        ULONG Target = Icbs[Index];

        if (Entries[Index].Children)
            Characteristics |= UDF_FID_DIRECTORY;
        if (Build->Hostile == HOSTILE_DIRECTORY_LOOP && !Root && Index == 0)
        {
            Characteristics |= UDF_FID_DIRECTORY;
            Target = ParentIcb;
        }
        Used += PutFid(Build, Fids + Used, First + Used / UDF_SECTOR_SIZE, Characteristics, Entries[Index].Name, Target,
                       Ids[Index]);
    }
    ok(Used <= 8 * UDF_SECTOR_SIZE, "directory too large\n");
    for (Index = 0; Index * UDF_SECTOR_SIZE < Used; Index++)
        memcpy(IcbBlock(Build, First + Index), Fids + Index * UDF_SECTOR_SIZE, min(UDF_SECTOR_SIZE, Used - Index * UDF_SECTOR_SIZE));
    PutAd(Build, Ads, &AdLength, Used, UDF_EXTENT_RECORDED, First, Build->Metadata ? 1 : 0);
    if (Build->Hostile == HOSTILE_AED_LOOP && Root)
    {
        PUDF_ALLOCATION_EXTENT_DESCRIPTOR Aed;
        ULONG AedBlock = Build->Metadata ? Build->NextMeta++ : AllocateBlocks(Build, 1);
        UCHAR *AedData = IcbBlock(Build, AedBlock);

        memset(AedData, 0, UDF_SECTOR_SIZE);
        Aed = (PUDF_ALLOCATION_EXTENT_DESCRIPTOR)AedData;
        AdLength = 0;
        PutAd(Build, AedData + sizeof(*Aed), &AdLength, UDF_SECTOR_SIZE, UDF_EXTENT_NEXT, AedBlock, Build->Metadata ? 1 : 0);
        Aed->AllocationDescriptorsLength = AdLength;
        UdfFinishTag(Build, Aed, UDF_TAG_AED, AedBlock, sizeof(*Aed) + AdLength);
        AdLength = 0;
        PutAd(Build, Ads, &AdLength, UDF_SECTOR_SIZE, UDF_EXTENT_NEXT, AedBlock, Build->Metadata ? 1 : 0);
    }
    WriteFileEntry(Build, Icb, UDF_ICB_FILE_TYPE_DIRECTORY, Used, (Used + UDF_SECTOR_SIZE - 1) / UDF_SECTOR_SIZE, Ads,
                   AdLength, Build->Metadata ? UDF_ICB_FLAG_AD_LONG : UDF_ICB_FLAG_AD_SHORT, 0x14A5, UniqueId,
                   Count);
    free(Fids);
    free(Icbs);
    free(Ids);
    return Icb;
}

static void WriteVds(PUDF_BUILD Build, ULONG Start, PCWSTR Label)
{
    PUDF_PRIMARY_VOLUME_DESCRIPTOR Pvd = (PUDF_PRIMARY_VOLUME_DESCRIPTOR)Sector(Build, Start);
    PUDF_IMPLEMENTATION_USE_VOLUME_DESCRIPTOR Iuvd = (PUDF_IMPLEMENTATION_USE_VOLUME_DESCRIPTOR)Sector(Build, Start + 1);
    PUDF_PARTITION_DESCRIPTOR Pd = (PUDF_PARTITION_DESCRIPTOR)Sector(Build, Start + 2);
    PUDF_LOGICAL_VOLUME_DESCRIPTOR Lvd = (PUDF_LOGICAL_VOLUME_DESCRIPTOR)Sector(Build, Start + 3);
    PUDF_UNALLOCATED_SPACE_DESCRIPTOR Usd = (PUDF_UNALLOCATED_SPACE_DESCRIPTOR)Sector(Build, Start + 4);
    PUDF_TERMINATING_DESCRIPTOR Td = (PUDF_TERMINATING_DESCRIPTOR)Sector(Build, Start + 5);
    PUDF_PARTITION_MAP_TYPE1_ENTRY Map1;
    PUDF_PARTITION_MAP_METADATA Map2;
    ULONG MapLength;

    Pvd->SequenceNumber = 1;
    DString(Pvd->VolumeIdentifier, sizeof(Pvd->VolumeIdentifier), Label);
    Pvd->VolumeSequenceNumber = 1;
    Pvd->MaximumVolumeSequenceNumber = 1;
    Pvd->InterchangeLevel = 2;
    Pvd->MaximumInterchangeLevel = 2;
    Pvd->CharacterSetList = 1;
    Pvd->MaximumCharacterSetList = 1;
    DString(Pvd->VolumeSetIdentifier, sizeof(Pvd->VolumeSetIdentifier), L"5F3C2A1BLiberNT UDF set");
    OstaCharspec(&Pvd->DescriptorCharacterSet);
    OstaCharspec(&Pvd->ExplanatoryCharacterSet);
    RegId(&Pvd->ApplicationIdentifier, "*LiberNT UDF test", 0);
    Timestamp(&Pvd->RecordingTime, 2024, 1, 2, 3, 4, 5, 0);
    RegId(&Pvd->ImplementationIdentifier, "*LiberNT UDF test", 0);
    UdfFinishTag(Build, Pvd, UDF_TAG_PVD, Start, sizeof(*Pvd));

    Iuvd->SequenceNumber = 2;
    RegId(&Iuvd->ImplementationIdentifier, "*UDF LV Info", Build->Revision);
    OstaCharspec(&Iuvd->LogicalVolumeCharacterSet);
    DString(Iuvd->LogicalVolumeIdentifier, sizeof(Iuvd->LogicalVolumeIdentifier), Label);
    RegId(&Iuvd->InformationImplementationIdentifier, "*LiberNT UDF test", 0);
    UdfFinishTag(Build, Iuvd, UDF_TAG_IUVD, Start + 1, sizeof(*Iuvd));

    Pd->SequenceNumber = 3;
    Pd->Flags = 1;
    Pd->Number = 0;
    RegId(&Pd->Contents, Build->Version == 2 ? "+NSR02" : "+NSR03", 0);
    Pd->AccessType = 1;
    Pd->StartingLocation = UDF_PARTITION_START;
    Pd->Length = Build->PartitionLength;
    RegId(&Pd->ImplementationIdentifier, "*LiberNT UDF test", 0);
    UdfFinishTag(Build, Pd, UDF_TAG_PD, Start + 2, sizeof(*Pd));

    Lvd->SequenceNumber = 4;
    OstaCharspec(&Lvd->DescriptorCharacterSet);
    DString(Lvd->LogicalVolumeIdentifier, sizeof(Lvd->LogicalVolumeIdentifier), Label);
    Lvd->LogicalBlockSize = UDF_SECTOR_SIZE;
    RegId(&Lvd->DomainIdentifier, "*OSTA UDF Compliant", Build->Revision);
    Lvd->FileSetDescriptorLocation.Length = UDF_SECTOR_SIZE;
    Lvd->FileSetDescriptorLocation.Location.Block = 0;
    Lvd->FileSetDescriptorLocation.Location.Partition = Build->Metadata ? 1 : 0;
    RegId(&Lvd->ImplementationIdentifier, "*LiberNT UDF test", 0);
    Lvd->IntegritySequence.Length = 2 * UDF_SECTOR_SIZE;
    Lvd->IntegritySequence.Location = UDF_INTEGRITY;
    Map1 = (PUDF_PARTITION_MAP_TYPE1_ENTRY)Lvd->PartitionMaps;
    Map1->Type = UDF_PARTITION_MAP_TYPE1;
    Map1->Length = sizeof(*Map1);
    Map1->VolumeSequenceNumber = 1;
    Map1->PartitionNumber = 0;
    MapLength = sizeof(*Map1);
    Lvd->NumberOfPartitionMaps = 1;
    if (Build->Metadata)
    {
        Map2 = (PUDF_PARTITION_MAP_METADATA)(Lvd->PartitionMaps + MapLength);
        memset(Map2, 0, sizeof(*Map2));
        Map2->Type = UDF_PARTITION_MAP_TYPE2;
        Map2->Length = sizeof(*Map2);
        RegId(&Map2->PartitionTypeIdentifier, "*UDF Metadata Partition", Build->Revision);
        Map2->VolumeSequenceNumber = 1;
        Map2->PartitionNumber = 0;
        Map2->MetadataFileLocation = 1;
        Map2->MetadataMirrorFileLocation = 2;
        Map2->MetadataBitmapFileLocation = 0xFFFFFFFF;
        Map2->AllocationUnitSize = 32;
        Map2->AlignmentUnitSize = 1;
        MapLength += sizeof(*Map2);
        Lvd->NumberOfPartitionMaps = 2;
    }
    Lvd->MapTableLength = MapLength;
    UdfFinishTag(Build, Lvd, UDF_TAG_LVD, Start + 3, FIELD_OFFSET(UDF_LOGICAL_VOLUME_DESCRIPTOR, PartitionMaps) + MapLength);

    Usd->SequenceNumber = 5;
    Usd->NumberOfAllocationDescriptors = 0;
    UdfFinishTag(Build, Usd, UDF_TAG_USD, Start + 4, FIELD_OFFSET(UDF_UNALLOCATED_SPACE_DESCRIPTOR, AllocationDescriptors));

    UdfFinishTag(Build, Td, UDF_TAG_TD, Start + 5, sizeof(*Td));
}

static void WriteIsoBridge(PUDF_BUILD Build, ULONG RootSector)
{
    UCHAR *Pvd = Sector(Build, 16), *Term = Sector(Build, 17), *Root = Sector(Build, RootSector);
    UCHAR *Record;
    ULONG Index;

    Pvd[0] = 1;
    memcpy(Pvd + 1, "CD001", 5);
    Pvd[6] = 1;
    memset(Pvd + 8, ' ', 32);
    memset(Pvd + 40, ' ', 32);
    memcpy(Pvd + 40, "LNTBRIDGE", 9);
    for (Index = 0; Index < 4; Index++)
    {
        Pvd[80 + Index] = (UCHAR)(Build->Sectors >> (8 * Index));
        Pvd[87 - Index] = (UCHAR)(Build->Sectors >> (8 * Index));
    }
    Pvd[120] = 1; Pvd[123] = 1;
    Pvd[124] = 1; Pvd[127] = 1;
    Pvd[128] = 0x00; Pvd[129] = 0x08; Pvd[130] = 0x08; Pvd[131] = 0x00;
    Record = Pvd + 156;
    Record[0] = 34;
    for (Index = 0; Index < 4; Index++)
    {
        Record[2 + Index] = (UCHAR)(RootSector >> (8 * Index));
        Record[9 - Index] = (UCHAR)(RootSector >> (8 * Index));
    }
    Record[10] = 0x00; Record[11] = 0x08; Record[16] = 0x08; Record[17] = 0x00;
    Record[25] = 2;
    Record[28] = 1; Record[31] = 1;
    Record[32] = 1;
    memset(Pvd + 190, ' ', 623);
    memset(Pvd + 813, '0', 16);
    memset(Pvd + 830, '0', 16);
    memset(Pvd + 847, '0', 16);
    memset(Pvd + 864, '0', 16);
    Pvd[881] = 1;
    Term[0] = 255;
    memcpy(Term + 1, "CD001", 5);
    Term[6] = 1;
    for (Index = 0; Index < 2; Index++)
    {
        Record = Root + Index * 34;
        memcpy(Record, Pvd + 156, 34);
        Record[33] = (UCHAR)Index;
    }
}

static const UDF_ENTRY SubEntries[] =
{
    { L"inner.txt", DATA_SHORT, 1000, 11, 0, 0, NULL, 0 },
    { L"Deeper", DATA_SHORT, 0, 0, UDF_FID_DIRECTORY, 0, NULL, 0 },
};

static const UDF_ENTRY NameEntries[] =
{
    { L"lower case long.txt", DATA_SHORT, 5, 20, 0, 0, NULL, 0 },
    { L"a.b.c.txt", DATA_SHORT, 5, 21, 0, 0, NULL, 0 },
    { L"plus+comma,.txt", DATA_SHORT, 5, 22, 0, 0, NULL, 0 },
    { L"brackets[1].txt", DATA_SHORT, 5, 23, 0, 0, NULL, 0 },
    { L".leading", DATA_SHORT, 5, 24, 0, 0, NULL, 0 },
    { L"NoExtensionLongName", DATA_SHORT, 5, 25, 0, 0, NULL, 0 },
    { L"UPPER.TXT", DATA_SHORT, 5, 26, 0, 0, NULL, 0 },
    { L"x y.z", DATA_SHORT, 5, 27, 0, 0, NULL, 0 },
    { L"semi;colon=eq.dat", DATA_SHORT, 5, 28, 0, 0, NULL, 0 },
    { L"tilde~1.txt", DATA_SHORT, 5, 29, 0, 0, NULL, 0 },
    { L"trailing space .txt", DATA_SHORT, 5, 30, 0, 0, NULL, 0 },
    { L"exactly8.txt", DATA_SHORT, 5, 31, 0, 0, NULL, 0 },
    { L"ninechars.txt", DATA_SHORT, 5, 32, 0, 0, NULL, 0 },
    { L"ext.toolong", DATA_SHORT, 5, 33, 0, 0, NULL, 0 },
    { L"\x00e9t\x00e9.txt", DATA_SHORT, 5, 34, 0, 0, NULL, 0 },
    { L"\x540d\x524d.txt", DATA_SHORT, 5, 35, 0, 0, NULL, 0 },
    { L"lowercase", DATA_SHORT, 5, 36, 0, 0, NULL, 0 },
};

static const UDF_ENTRY RootEntries[] =
{
    { L"readme.txt", DATA_SHORT, 37, 1, 0, 0, NULL, 0 },
    { L"Big File.bin", DATA_SHORT, 300 * 1024 + 123, 2, 0, 0, NULL, 0 },
    { L"frag.bin", DATA_FRAGMENTED, 9 * 2048 + 77, 3, 0, 0, NULL, 0 },
    { L"sparse.bin", DATA_SPARSE, 8 * 2048 + 5, 4, 0, 0, NULL, 0 },
    { L"embedded.txt", DATA_EMBEDDED, 300, 5, 0, 0, NULL, 0 },
    { L"\x00dcn\x00efc\x00f6" L"d\x00e9\x540d\x524d.txt", DATA_SHORT, 64, 6, 0, 0, NULL, 0 },
    { L"hidden.txt", DATA_SHORT, 10, 7, UDF_FID_HIDDEN, 0, NULL, 0 },
    { L"deleted.txt", DATA_SHORT, 10, 8, UDF_FID_DELETED, 0, NULL, 0 },
    { L"readonly.txt", DATA_SHORT, 10, 9, 0, 0x14A5, NULL, 0 },
    { L"empty.txt", DATA_SHORT, 0, 10, 0, 0, NULL, 0 },
    { L"A long file name that goes well past the eight dot three limit and keeps going for a while.document", DATA_SHORT, 20, 12, 0, 0, NULL, 0 },
    { L"Sub", DATA_SHORT, 0, 0, UDF_FID_DIRECTORY, 0, SubEntries, RTL_NUMBER_OF(SubEntries) },
    { L"Names", DATA_SHORT, 0, 0, UDF_FID_DIRECTORY, 0, NameEntries, RTL_NUMBER_OF(NameEntries) },
};

static UCHAR *BuildUdf(USHORT Revision, BOOL Bridge, ULONG Hostile, ULONG *Size)
{
    UDF_BUILD Build;
    PUDF_ANCHOR Anchor;
    PUDF_FILE_SET_DESCRIPTOR Fsd;
    PUDF_TERMINATING_DESCRIPTOR Td;
    PUDF_LOGICAL_VOLUME_INTEGRITY_DESCRIPTOR Lvid;
    PUDF_LVID_IMPLEMENTATION_USE Use;
    PUDF_VOLUME_STRUCTURE_DESCRIPTOR Vsd;
    ULONG Vrs, Root, FsdBlock, Index;
    UCHAR *FsdData;

    memset(&Build, 0, sizeof(Build));
    Build.Sectors = UDF_SECTORS;
    Build.Image = calloc(Build.Sectors, UDF_SECTOR_SIZE);
    Build.PartitionLength = Build.Sectors - UDF_PARTITION_START - 41;
    Build.Revision = Revision;
    Build.Version = Revision >= 0x0200 ? 3 : 2;
    Build.Extended = Revision >= 0x0250;
    Build.Metadata = Revision >= 0x0250;
    Build.Hostile = Hostile;
    Build.UniqueId = 16;

    if (Build.Metadata)
    {
        Build.MetaStart = 8;
        Build.MetaLength = 128;
        Build.NextBlock = Build.MetaStart + 2 * Build.MetaLength;
        Build.NextMeta = 0;
    }
    else
    {
        Build.NextBlock = 0;
    }

    Vrs = Bridge ? 18 : 16;
    if (Bridge)
        WriteIsoBridge(&Build, 22);
    Vsd = (PUDF_VOLUME_STRUCTURE_DESCRIPTOR)Sector(&Build, Vrs);
    memcpy(Vsd->Identifier, "BEA01", 5);
    Vsd->Version = 1;
    Vsd = (PUDF_VOLUME_STRUCTURE_DESCRIPTOR)Sector(&Build, Vrs + 1);
    memcpy(Vsd->Identifier, Build.Version == 2 ? "NSR02" : "NSR03", 5);
    Vsd->Version = 1;
    Vsd = (PUDF_VOLUME_STRUCTURE_DESCRIPTOR)Sector(&Build, Vrs + 2);
    memcpy(Vsd->Identifier, "TEA01", 5);
    Vsd->Version = 1;

    FsdBlock = AllocateIcb(&Build);
    AllocateIcb(&Build);
    Root = BuildDirectory(&Build, RootEntries, RTL_NUMBER_OF(RootEntries), 0, TRUE);

    FsdData = IcbBlock(&Build, FsdBlock);
    Fsd = (PUDF_FILE_SET_DESCRIPTOR)FsdData;
    Timestamp(&Fsd->RecordingTime, 2024, 1, 2, 3, 4, 5, 0);
    Fsd->InterchangeLevel = 3;
    Fsd->MaximumInterchangeLevel = 3;
    Fsd->CharacterSetList = 1;
    Fsd->MaximumCharacterSetList = 1;
    OstaCharspec(&Fsd->LogicalVolumeIdentifierCharacterSet);
    DString(Fsd->LogicalVolumeIdentifier, sizeof(Fsd->LogicalVolumeIdentifier), L"LNT UDF");
    OstaCharspec(&Fsd->FileSetCharacterSet);
    DString(Fsd->FileSetIdentifier, sizeof(Fsd->FileSetIdentifier), L"LNT UDF FS");
    Fsd->RootDirectory.Length = UDF_SECTOR_SIZE;
    Fsd->RootDirectory.Location.Block = Root;
    Fsd->RootDirectory.Location.Partition = Build.Metadata ? 1 : 0;
    RegId(&Fsd->DomainIdentifier, "*OSTA UDF Compliant", Revision);
    UdfFinishTag(&Build, Fsd, UDF_TAG_FSD, FsdBlock, sizeof(*Fsd));
    if (Hostile == HOSTILE_FSD_CHECKSUM)
        Fsd->Tag.Checksum ^= 0x5A;
    Td = (PUDF_TERMINATING_DESCRIPTOR)IcbBlock(&Build, FsdBlock + 1);
    UdfFinishTag(&Build, Td, UDF_TAG_TD, FsdBlock + 1, sizeof(*Td));

    if (Build.Metadata)
    {
        UCHAR Ads[16];
        ULONG AdLength = 0;
        BOOL Saved = Build.Metadata;

        memcpy(Sector(&Build, UDF_PARTITION_START + Build.MetaStart + Build.MetaLength),
               Sector(&Build, UDF_PARTITION_START + Build.MetaStart), Build.MetaLength * UDF_SECTOR_SIZE);
        Build.Metadata = FALSE;
        PutAd(&Build, Ads, &AdLength, Build.MetaLength * UDF_SECTOR_SIZE, UDF_EXTENT_RECORDED, Build.MetaStart, 0);
        WriteFileEntry(&Build, 1, UDF_ICB_FILE_TYPE_METADATA, (ULONGLONG)Build.MetaLength * UDF_SECTOR_SIZE,
                       Build.MetaLength, Ads, AdLength, UDF_ICB_FLAG_AD_SHORT, 0, 0, 0);
        AdLength = 0;
        PutAd(&Build, Ads, &AdLength, Build.MetaLength * UDF_SECTOR_SIZE, UDF_EXTENT_RECORDED,
              Build.MetaStart + Build.MetaLength, 0);
        WriteFileEntry(&Build, 2, UDF_ICB_FILE_TYPE_METADATA_MIRROR, (ULONGLONG)Build.MetaLength * UDF_SECTOR_SIZE,
                       Build.MetaLength, Ads, AdLength, UDF_ICB_FLAG_AD_SHORT, 0, 0, 0);
        Build.Metadata = Saved;
    }

    WriteVds(&Build, UDF_MAIN_VDS, L"LNTUDF");
    WriteVds(&Build, UDF_RESERVE_VDS, L"LNTUDF");

    Lvid = (PUDF_LOGICAL_VOLUME_INTEGRITY_DESCRIPTOR)Sector(&Build, UDF_INTEGRITY);
    Timestamp(&Lvid->RecordingTime, 2024, 1, 2, 3, 4, 5, 0);
    Lvid->IntegrityType = 1;
    Lvid->UniqueId = Build.UniqueId;
    Lvid->NumberOfPartitions = Build.Metadata ? 2 : 1;
    Lvid->ImplementationUseLength = sizeof(UDF_LVID_IMPLEMENTATION_USE);
    for (Index = 0; Index < Lvid->NumberOfPartitions; Index++)
    {
        Lvid->Tables[Index] = 0;
        Lvid->Tables[Lvid->NumberOfPartitions + Index] = Build.PartitionLength;
    }
    Use = (PUDF_LVID_IMPLEMENTATION_USE)&Lvid->Tables[2 * Lvid->NumberOfPartitions];
    RegId(&Use->ImplementationIdentifier, "*LiberNT UDF test", 0);
    Use->NumberOfFiles = Build.Files;
    Use->NumberOfDirectories = Build.Directories;
    Use->MinimumReadRevision = Revision;
    Use->MinimumWriteRevision = Revision;
    Use->MaximumWriteRevision = Revision;
    UdfFinishTag(&Build, Lvid, UDF_TAG_LVID, UDF_INTEGRITY,
                 FIELD_OFFSET(UDF_LOGICAL_VOLUME_INTEGRITY_DESCRIPTOR, Tables) +
                 2 * Lvid->NumberOfPartitions * sizeof(ULONG) + sizeof(UDF_LVID_IMPLEMENTATION_USE));
    Td = (PUDF_TERMINATING_DESCRIPTOR)Sector(&Build, UDF_INTEGRITY + 1);
    UdfFinishTag(&Build, Td, UDF_TAG_TD, UDF_INTEGRITY + 1, sizeof(*Td));

    if (Hostile != HOSTILE_NO_ANCHOR)
    {
        Anchor = (PUDF_ANCHOR)Sector(&Build, UDF_ANCHOR_SECTOR);
        Anchor->MainSequence.Length = 16 * UDF_SECTOR_SIZE;
        Anchor->MainSequence.Location = UDF_MAIN_VDS;
        Anchor->ReserveSequence.Length = 16 * UDF_SECTOR_SIZE;
        Anchor->ReserveSequence.Location = UDF_RESERVE_VDS;
        UdfFinishTag(&Build, Anchor, UDF_TAG_AVDP, UDF_ANCHOR_SECTOR, sizeof(*Anchor));
        memcpy(Sector(&Build, Build.Sectors - 1), Anchor, sizeof(*Anchor));
        Anchor = (PUDF_ANCHOR)Sector(&Build, Build.Sectors - 1);
        UdfFinishTag(&Build, Anchor, UDF_TAG_AVDP, Build.Sectors - 1, sizeof(*Anchor));
    }

    *Size = Build.Sectors * UDF_SECTOR_SIZE;
    return Build.Image;
}

static BOOL MountImage(PCWSTR Path, HANDLE *Handle, WCHAR *Letter)
{
    WCHAR Device[MAX_PATH];
    STORAGE_DEVICE_NUMBER Number;
    ULONG Size = sizeof(Device);
    ULONG Try;

    *Letter = 0;
    *Handle = NULL;
    if (OpenIso(Path, VIRTUAL_DISK_ACCESS_READ, Handle) != ERROR_SUCCESS)
    {
        *Handle = NULL;
        return FALSE;
    }
    if (pAttachVirtualDisk(*Handle, NULL, ATTACH_VIRTUAL_DISK_FLAG_READ_ONLY, 0, NULL, NULL) != ERROR_SUCCESS ||
        pGetVirtualDiskPhysicalPath(*Handle, &Size, Device) != ERROR_SUCCESS || !GetDeviceNumber(Device, &Number))
    {
        CloseHandle(*Handle);
        *Handle = NULL;
        return FALSE;
    }
    for (Try = 0; Try < 50 && !*Letter; Try++)
    {
        *Letter = FindDriveLetter(Number.DeviceNumber);
        if (!*Letter)
            Sleep(100);
    }
    return TRUE;
}

static void FileTimeText(PWSTR Text, const FILETIME *Time)
{
    wsprintfW(Text, L"%08lx%08lx", Time->dwHighDateTime, Time->dwLowDateTime);
}

static void PinFile(PCSTR Prefix, PCWSTR Path, const UDF_ENTRY *Entry)
{
    BY_HANDLE_FILE_INFORMATION Info;
    UCHAR *Buffer;
    char Name[160];
    HANDLE File;
    DWORD Read;
    ULONG Hash = 2166136261u, Expect = 2166136261u, Offset;
    BOOL Ret;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    sprintf(Name, "%s-open", Prefix);
    Pin(Name, File == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    if (File == INVALID_HANDLE_VALUE)
        return;
    Buffer = malloc(Entry->Length + 4096);
    Ret = ReadFile(File, Buffer, Entry->Length + 4096, &Read, NULL);
    sprintf(Name, "%s-read", Prefix);
    Pin(Name, Ret ? 0 : GetLastError());
    sprintf(Name, "%s-read-length", Prefix);
    Pin(Name, Ret ? Read : 0xFFFFFFFF);
    if (Ret)
        Hash = Fnv(Buffer, Read, Hash);
    for (Offset = 0; Offset < Entry->Length; Offset++)
    {
        UCHAR Byte = (Entry->Mode == DATA_SPARSE && Offset >= 2 * 2048 && Offset < 5 * 2048) ? 0 : PatternByte(Entry->Seed, Offset);
        Expect = Fnv(&Byte, 1, Expect);
    }
    sprintf(Name, "%s-content", Prefix);
    Pin(Name, Ret && Read == Entry->Length && Hash == Expect);
    if (Entry->Length > 4096)
    {
        LARGE_INTEGER Position;
        UCHAR Tail[16];

        Position.QuadPart = Entry->Length - 10;
        SetFilePointerEx(File, Position, NULL, FILE_BEGIN);
        Ret = ReadFile(File, Tail, sizeof(Tail), &Read, NULL);
        sprintf(Name, "%s-tail", Prefix);
        Pin(Name, Ret && Read == 10 && Tail[0] == PatternByte(Entry->Seed, Entry->Length - 10));
    }
    free(Buffer);
    Ret = GetFileInformationByHandle(File, &Info);
    sprintf(Name, "%s-info", Prefix);
    Pin(Name, Ret);
    if (Ret)
    {
        sprintf(Name, "%s-links", Prefix);
        Pin(Name, Info.nNumberOfLinks);
        sprintf(Name, "%s-index-high", Prefix);
        Pin(Name, Info.nFileIndexHigh);
        sprintf(Name, "%s-index-low", Prefix);
        Pin(Name, Info.nFileIndexLow);
    }
    CloseHandle(File);
}

static void PinListing(PCSTR Prefix, PCWSTR Directory)
{
    WCHAR Pattern[MAX_PATH], Names[4096], Text[64];
    WIN32_FIND_DATAW Data;
    char Name[200], Key[64];
    HANDLE Find;
    ULONG Count = 0, Index, Out;

    wsprintfW(Pattern, L"%ls*", Directory);
    Names[0] = 0;
    Find = FindFirstFileW(Pattern, &Data);
    sprintf(Name, "%s-find", Prefix);
    Pin(Name, Find == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (Count++)
            lstrcatW(Names, L"|");
        if (lstrlenW(Names) + lstrlenW(Data.cFileName) < 4000)
            lstrcatW(Names, Data.cFileName);
        for (Index = 0, Out = 0; Data.cFileName[Index] && Out < 40; Index++)
        {
            if (Data.cFileName[Index] < 0x80 && isalnum(Data.cFileName[Index]))
                Key[Out++] = (char)tolower(Data.cFileName[Index]);
            else if (Out && Key[Out - 1] != '_')
                Key[Out++] = '_';
        }
        Key[Out] = 0;
        if (!Out)
            strcpy(Key, Data.cFileName[0] == L'.' && Data.cFileName[1] == L'.' ? "dotdot" : "dot");
        sprintf(Name, "%s-%s-attributes", Prefix, Key);
        Pin(Name, Data.dwFileAttributes);
        sprintf(Name, "%s-%s-size", Prefix, Key);
        Pin(Name, Data.nFileSizeLow);
        sprintf(Name, "%s-%s-short", Prefix, Key);
        PinText(Name, Data.cAlternateFileName);
        FileTimeText(Text, &Data.ftCreationTime);
        sprintf(Name, "%s-%s-created", Prefix, Key);
        PinText(Name, Text);
        FileTimeText(Text, &Data.ftLastWriteTime);
        sprintf(Name, "%s-%s-written", Prefix, Key);
        PinText(Name, Text);
        FileTimeText(Text, &Data.ftLastAccessTime);
        sprintf(Name, "%s-%s-accessed", Prefix, Key);
        PinText(Name, Text);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    sprintf(Name, "%s-names", Prefix);
    PinText(Name, Names);
    sprintf(Name, "%s-count", Prefix);
    Pin(Name, Count);
}

static void PinVolume(PCSTR Prefix, WCHAR Letter)
{
    WCHAR Root[] = L"A:\\", Label[MAX_PATH], FileSystem[MAX_PATH], Volume[] = L"\\\\.\\A:";
    DWORD Serial, MaxComponent, Flags, SectorsPerCluster, BytesPerSector, Free, Total, Returned;
    char Name[160];
    HANDLE Handle;
    BOOL Ret;

    Root[0] = Letter;
    Volume[4] = Letter;
    Ret = GetVolumeInformationW(Root, Label, MAX_PATH, &Serial, &MaxComponent, &Flags, FileSystem, MAX_PATH);
    sprintf(Name, "%s-volume", Prefix);
    Pin(Name, Ret ? 0 : GetLastError());
    if (Ret)
    {
        sprintf(Name, "%s-label", Prefix);
        PinText(Name, Label);
        sprintf(Name, "%s-serial", Prefix);
        Pin(Name, Serial);
        sprintf(Name, "%s-max-component", Prefix);
        Pin(Name, MaxComponent);
        sprintf(Name, "%s-flags", Prefix);
        Pin(Name, Flags);
        sprintf(Name, "%s-file-system", Prefix);
        PinText(Name, FileSystem);
    }
    Ret = GetDiskFreeSpaceW(Root, &SectorsPerCluster, &BytesPerSector, &Free, &Total);
    sprintf(Name, "%s-space", Prefix);
    Pin(Name, Ret ? 0 : GetLastError());
    if (Ret)
    {
        sprintf(Name, "%s-sectors-per-cluster", Prefix);
        Pin(Name, SectorsPerCluster);
        sprintf(Name, "%s-bytes-per-sector", Prefix);
        Pin(Name, BytesPerSector);
        sprintf(Name, "%s-free-clusters", Prefix);
        Pin(Name, Free);
        sprintf(Name, "%s-total-clusters", Prefix);
        Pin(Name, Total);
    }
    Handle = CreateFileW(Volume, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    sprintf(Name, "%s-volume-open", Prefix);
    Pin(Name, Handle == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    if (Handle != INVALID_HANDLE_VALUE)
    {
        Ret = DeviceIoControl(Handle, FSCTL_IS_VOLUME_MOUNTED, NULL, 0, NULL, 0, &Returned, NULL);
        sprintf(Name, "%s-is-mounted", Prefix);
        Pin(Name, Ret ? 0 : GetLastError());
        Ret = DeviceIoControl(Handle, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &Returned, NULL);
        sprintf(Name, "%s-lock", Prefix);
        Pin(Name, Ret ? 0 : GetLastError());
        Ret = DeviceIoControl(Handle, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &Returned, NULL);
        sprintf(Name, "%s-unlock", Prefix);
        Pin(Name, Ret ? 0 : GetLastError());
        CloseHandle(Handle);
    }
}

static void PinWrites(PCSTR Prefix, PCWSTR Root)
{
    WCHAR Path[MAX_PATH];
    char Name[160];
    HANDLE File;

    wsprintfW(Path, L"%lsreadme.txt", Root);
    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    sprintf(Name, "%s-write-open", Prefix);
    Pin(Name, File == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    wsprintfW(Path, L"%lsnew.txt", Root);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    sprintf(Name, "%s-create", Prefix);
    Pin(Name, File == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    wsprintfW(Path, L"%lsreadme.txt", Root);
    sprintf(Name, "%s-delete", Prefix);
    Pin(Name, DeleteFileW(Path) ? 0 : GetLastError());
    wsprintfW(Path, L"%lsNewDir", Root);
    sprintf(Name, "%s-mkdir", Prefix);
    Pin(Name, CreateDirectoryW(Path, NULL) ? 0 : GetLastError());
    wsprintfW(Path, L"%lsREADME.TXT", Root);
    sprintf(Name, "%s-case-insensitive", Prefix);
    Pin(Name, GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES);
    wsprintfW(Path, L"%lsdeleted.txt", Root);
    sprintf(Name, "%s-deleted-visible", Prefix);
    Pin(Name, GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES ? 0 : GetLastError());
    wsprintfW(Path, L"%lsmissing.txt", Root);
    sprintf(Name, "%s-missing", Prefix);
    Pin(Name, GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES ? 0 : GetLastError());
    wsprintfW(Path, L"%lsSub\\Deeper\\..\\inner.txt", Root);
    sprintf(Name, "%s-dotdot-path", Prefix);
    Pin(Name, GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES ? 0 : GetLastError());
}

static void TestVariant(PCSTR Prefix, USHORT Revision, BOOL Bridge, ULONG Hostile)
{
    WCHAR Path[MAX_PATH], Root[MAX_PATH], File[MAX_PATH], Letter;
    char Name[160];
    UCHAR *Image;
    HANDLE Handle;
    ULONG Size, Index;

    trace("section %s\n", Prefix);
    Image = BuildUdf(Revision, Bridge, Hostile, &Size);
    wsprintfW(Path, L"%lslnt%S.iso", TempDir, Prefix);
    ok(WriteImage(Path, Image, Size), "cannot write %ls\n", Path);
    free(Image);
    sprintf(Name, "%s-mount", Prefix);
    if (!MountImage(Path, &Handle, &Letter))
    {
        Pin(Name, 0);
        DeleteFileW(Path);
        return;
    }
    Pin(Name, Letter != 0);
    if (Letter)
    {
        wsprintfW(Root, L"%lc:\\", Letter);
        PinVolume(Prefix, Letter);
        sprintf(Name, "%s-root", Prefix);
        PinListing(Name, Root);
        if (GetFileAttributesW(Root) == INVALID_FILE_ATTRIBUTES)
        {
            pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
            CloseHandle(Handle);
            DeleteFileW(Path);
            return;
        }
        wsprintfW(File, L"%lsNames\\", Root);
        sprintf(Name, "%s-names", Prefix);
        PinListing(Name, File);
        wsprintfW(File, L"%lsSub\\", Root);
        sprintf(Name, "%s-sub", Prefix);
        PinListing(Name, File);
        for (Index = 0; Index < RTL_NUMBER_OF(RootEntries); Index++)
        {
            if (RootEntries[Index].Children || (RootEntries[Index].Characteristics & (UDF_FID_DELETED | UDF_FID_DIRECTORY)))
                continue;
            wsprintfW(File, L"%ls%ls", Root, RootEntries[Index].Name);
            sprintf(Name, "%s-file%lu", Prefix, Index);
            PinFile(Name, File, &RootEntries[Index]);
        }
        wsprintfW(File, L"%lsSub\\inner.txt", Root);
        sprintf(Name, "%s-inner", Prefix);
        PinFile(Name, File, &SubEntries[0]);
        PinWrites(Prefix, Root);
    }
    pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    CloseHandle(Handle);
    DeleteFileW(Path);
}

START_TEST(UdfMount)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    winetest_mute_threshold = 1000000;
    if (!LoadVirtDisk())
    {
        ok(FALSE, "virtdisk.dll lacks an export\n");
        return;
    }
    GetTempPathW(MAX_PATH, TempDir);
    GetLongPathNameW(TempDir, TempDir, MAX_PATH);

    TestVariant("udf102", 0x0102, TRUE, HOSTILE_NONE);
    TestVariant("udf201", 0x0201, FALSE, HOSTILE_NONE);
    TestVariant("udf250", 0x0250, FALSE, HOSTILE_NONE);
    TestVariant("fsdsum", 0x0201, FALSE, HOSTILE_FSD_CHECKSUM);
    TestVariant("range", 0x0201, FALSE, HOSTILE_EXTENT_RANGE);
    TestVariant("fidlen", 0x0201, FALSE, HOSTILE_FID_LENGTH);
    TestVariant("noanchor", 0x0201, FALSE, HOSTILE_NO_ANCHOR);
    TestVariant("dirloop", 0x0201, FALSE, HOSTILE_DIRECTORY_LOOP);
    if (!GetEnvironmentVariableW(L"LNT_UDF_UNMEASURED", NULL, 0))
    {
        skip("Windows 11 udfs.sys hangs on the allocation extent loop image; set LNT_UDF_UNMEASURED to run it\n");
    }
    else
    {
        WCHAR Path[MAX_PATH], Root[4] = L"A:\\", Letter;
        HANDLE Handle;
        UCHAR *Image;
        ULONG Size;

        Unmeasured = TRUE;
        Image = BuildUdf(0x0201, FALSE, HOSTILE_AED_LOOP, &Size);
        wsprintfW(Path, L"%lslntaedloop.iso", TempDir);
        ok(WriteImage(Path, Image, Size), "cannot write %ls\n", Path);
        free(Image);
        ok(MountImage(Path, &Handle, &Letter), "the allocation extent loop image does not attach\n");
        if (Letter)
        {
            Root[0] = Letter;
            ok(GetFileAttributesW(Root) == INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_SUCCESS,
               "the looping root directory was accepted\n");
        }
        if (Handle)
        {
            pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
            CloseHandle(Handle);
        }
        DeleteFileW(Path);
        /* TODO: that an allocation extent loop is cut short needs a non-timing check */
        Unmeasured = FALSE;
    }
    trace("section end\n");
}

static void CheckFileSystem(PCSTR What, PCWSTR Path, const UCHAR *Image, ULONG Size, PCWSTR Expected)
{
    WCHAR Root[] = L"A:\\", FileSystem[32] = L"", Letter;
    HANDLE Handle;

    if (!WriteImage(Path, Image, Size))
    {
        ok(FALSE, "%s: cannot write %ls, error %lu\n", What, Path, GetLastError());
        DeleteFileW(Path);
        return;
    }
    if (!MountImage(Path, &Handle, &Letter))
    {
        ok(FALSE, "%s: the image does not attach\n", What);
        DeleteFileW(Path);
        return;
    }
    ok(Letter != 0, "%s: no drive letter\n", What);
    if (Letter)
    {
        Root[0] = Letter;
        ok(GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, RTL_NUMBER_OF(FileSystem)),
           "%s: no volume information, error %lu\n", What, GetLastError());
        ok(!wcscmp(FileSystem, Expected), "%s: mounted as '%ls', expected '%ls'\n", What, FileSystem, Expected);
    }
    pDetachVirtualDisk(Handle, DETACH_VIRTUAL_DISK_FLAG_NONE, 0);
    CloseHandle(Handle);
    ok(DeleteFileW(Path), "cannot delete %ls, error %lu\n", Path, GetLastError());
}

START_TEST(UdfBridge)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    UCHAR *Bridge, *Iso;
    ULONG Size;

    if (!LoadVirtDisk())
    {
        ok(FALSE, "virtdisk.dll lacks an export\n");
        return;
    }
    Size = GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    if (!Size || Size + sizeof("lntbridge4294967295\\bridge.iso") > RTL_NUMBER_OF(Directory))
    {
        ok(FALSE, "the temporary directory is missing or too long, length %lu\n", Size);
        return;
    }
    wsprintfW(Directory + Size, L"lntbridge%lu", GetCurrentProcessId());
    if (!CreateDirectoryW(Directory, NULL))
    {
        ok(FALSE, "cannot create %ls, error %lu\n", Directory, GetLastError());
        return;
    }
    wsprintfW(Path, L"%ls\\bridge.iso", Directory);

    Bridge = BuildUdf(0x0102, TRUE, HOSTILE_NONE, &Size);
    Iso = malloc(Size);
    ok(Iso != NULL, "no memory for the ISO 9660 image\n");
    if (Iso)
    {
        /* The same disc without its UDF volume recognition sequence has only the ISO 9660 structures */
        memcpy(Iso, Bridge, Size);
        memset(Iso + 18 * UDF_SECTOR_SIZE, 0, 3 * UDF_SECTOR_SIZE);

        /* The ISO 9660 disc loads the CD file system after the UDF one, which puts it later in the queue */
        CheckFileSystem("bridge disc", Path, Bridge, Size, L"UDF");
        CheckFileSystem("ISO 9660 disc", Path, Iso, Size, L"CDFS");
        CheckFileSystem("bridge disc after the ISO 9660 disc", Path, Bridge, Size, L"UDF");
        free(Iso);
    }
    free(Bridge);
    ok(RemoveDirectoryW(Directory), "cannot remove %ls, error %lu\n", Directory, GetLastError());
}
