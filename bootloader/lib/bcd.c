/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Boot Configuration Data store access
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <bl.h>
#include "hive.h"

#define BCD_ELEMENT_DEVICE_OFFSET   0x10
#define BCD_DEVICE_SIZE_OFFSET      0x08
#define BCD_DEVICE_PARTITION_OFFSET 0x10
#define BCD_DEVICE_LOCAL_OFFSET     0x20
#define BCD_DEVICE_STYLE_OFFSET     0x24
#define BCD_DEVICE_DISK_OFFSET      0x28
#define BCD_DEVICE_SIGNATURE_OFFSET 0x28
#define BCD_DEVICE_HEADER_LENGTH    0x10
#define BCD_DEVICE_PARTITION_LENGTH 0x48
#define BCD_DISK_TYPE_OFFSET        0x10
#define BCD_DISK_FILE_OFFSET        0x28
#define BCD_FILE_LENGTH_OFFSET      0x04
#define BCD_FILE_TYPE_OFFSET        0x08
#define BCD_FILE_DEVICE_OFFSET      0x0C

#define BCD_DEVICE_DISK      0
#define BCD_DEVICE_BOOT      5
#define BCD_DEVICE_PARTITION 6
#define BCD_DISK_RAMDISK     3
#define BCD_FILE_VERSION     1
#define BCD_FILE_PATH        5
#define BCD_PARTITION_GPT    0
#define BCD_PARTITION_MBR    1

static RG_HIVE BcdHive;
static ULONG BcdObjects = RG_NONE;

static
PUCHAR
BcdValueData(
    _In_ ULONG Key,
    _In_ PCWSTR Name,
    _Out_ PULONG Type,
    _Out_ PULONG Length)
{
    RG_VALUE Value;

    if (!RgFindValue(&BcdHive, Key, Name, &Value))
        return NULL;

    *Type = Value.Type;
    *Length = Value.Length;
    return Value.Data;
}

static
PCWSTR
BcdListEntry(
    _In_ PCWSTR List,
    _In_ ULONG Length,
    _In_ ULONG Index)
{
    ULONG Chars = Length / sizeof(WCHAR);
    ULONG Start = 0;
    ULONG i;

    for (i = 0; i < Chars; i++)
    {
        if (List[i] != UNICODE_NULL)
            continue;
        if (i == Start)
            return NULL;
        if (Index-- == 0)
            return &List[Start];
        Start = i + 1;
    }

    return NULL;
}

static
PUCHAR
BcdElementData(
    _In_ ULONG Elements,
    _In_ ULONG Element,
    _Out_ PULONG Type,
    _Out_ PULONG Length)
{
    WCHAR Name[9];
    ULONG Key;

    RtlStringCbPrintfW(Name, sizeof(Name), L"%08lx", Element);
    Key = RgFindKey(&BcdHive, Elements, Name);
    if (Key == RG_NONE)
        return NULL;

    return BcdValueData(Key, L"Element", Type, Length);
}

static
PUCHAR
BcdFindElement(
    _In_ ULONG Elements,
    _In_ ULONG Element,
    _Out_ PULONG Type,
    _Out_ PULONG Length,
    _In_ ULONG Depth)
{
    ULONG Key;
    PUCHAR Data;
    PCWSTR List, Id;
    ULONG ListType, ListLength, Index;

    Data = BcdElementData(Elements, Element, Type, Length);
    if (Data || Depth == 0)
        return Data;

    List = (PCWSTR)BcdElementData(Elements,
                                  BcdLibraryObjectList_InheritedObjects,
                                  &ListType,
                                  &ListLength);
    if (!List || ListType != REG_MULTI_SZ)
        return NULL;

    for (Index = 0; (Id = BcdListEntry(List, ListLength, Index)) != NULL; Index++)
    {
        Key = RgFindKey(&BcdHive, RgFindKey(&BcdHive, BcdObjects, Id), L"Elements");
        if (Key == RG_NONE)
            continue;

        Data = BcdFindElement(Key, Element, Type, Length, Depth - 1);
        if (Data)
            return Data;
    }

    return NULL;
}

static
PVOID
BcdReadFile(
    _In_opt_ PVOID Device,
    _In_ PCWSTR Path,
    _Out_ PULONG Size)
{
    return Device ? FwReadDeviceFile(Device, Path, Size) : FwReadBootFile(Path, Size);
}

static
BOOLEAN
BcdApplyLog(
    _In_opt_ PVOID Device,
    _In_ PCWSTR Path,
    _In_ PCWSTR Suffix,
    _Inout_ PVOID* Store,
    _Inout_ PULONG Size)
{
    WCHAR LogPath[BCD_PATH_CHARS];
    PVOID Log, Grown;
    ULONG LogSize, NewSize;
    BOOLEAN Applied = FALSE;

    if (!NT_SUCCESS(RtlStringCchPrintfW(LogPath, RTL_NUMBER_OF(LogPath), L"%s%s", Path, Suffix)))
        return FALSE;

    Log = BcdReadFile(Device, LogPath, &LogSize);
    if (!Log)
        return FALSE;

    if (RgMeasureLog(*Store, *Size, Log, LogSize, &NewSize))
    {
        if (NewSize > *Size)
        {
            Grown = FwAllocatePages(NewSize);
            if (Grown)
            {
                RtlCopyMemory(Grown, *Store, *Size);
                RtlZeroMemory((PUCHAR)Grown + *Size, NewSize - *Size);
                FwFreePages(*Store, *Size);
                *Store = Grown;
                *Size = NewSize;
            }
        }

        if (NewSize <= *Size)
            Applied = RgReplayLog(*Store, *Size, Log, LogSize);
    }

    FwFreePages(Log, LogSize);
    return Applied;
}

PVOID
BcdReadStoreFile(
    _In_opt_ PVOID Device,
    _In_ PCWSTR Path,
    _Out_ PULONG Size)
{
    PVOID Store = BcdReadFile(Device, Path, Size);

    if (Store &&
        *Size >= RG_BASE_SIZE &&
        ((PRG_BASE)Store)->Sequence1 != ((PRG_BASE)Store)->Sequence2 &&
        !BcdApplyLog(Device, Path, L".LOG1", &Store, Size))
    {
        BcdApplyLog(Device, Path, L".LOG2", &Store, Size);
    }

    return Store;
}

BOOLEAN
BcdOpenStore(
    _In_reads_bytes_(Size) PVOID HiveBase,
    _In_ ULONG Size)
{
    BcdObjects = RG_NONE;

    if (!RgOpen(&BcdHive, HiveBase, Size))
        return FALSE;

    BcdObjects = RgFindKey(&BcdHive, BcdHive.Base->RootCell, L"Objects");
    return BcdObjects != RG_NONE;
}

BOOLEAN
BcdOpenObject(
    _In_ PCWSTR Id,
    _Out_ PBCD_OBJECT Object)
{
    ULONG Key, Description;
    PUCHAR Data;
    ULONG Type, Length;

    Key = RgFindKey(&BcdHive, BcdObjects, Id);
    Description = RgFindKey(&BcdHive, Key, L"Description");
    Object->Elements = RgFindKey(&BcdHive, Key, L"Elements");
    if (Description == RG_NONE || Object->Elements == RG_NONE)
        return FALSE;

    Data = BcdValueData(Description, L"Type", &Type, &Length);
    if (!Data || Type != REG_DWORD || Length < sizeof(ULONG))
        return FALSE;

    Object->Type = LeUlong(Data);
    return TRUE;
}

BOOLEAN
BcdGetString(
    _In_ PBCD_OBJECT Object,
    _In_ ULONG Element,
    _Out_writes_z_(Chars) PWSTR Buffer,
    _In_ ULONG Chars)
{
    PUCHAR Data;
    ULONG Type, Length;

    Data = BcdFindElement(Object->Elements, Element, &Type, &Length, BCD_MAX_INHERIT_DEPTH);
    if (!Data || Type != REG_SZ || Chars == 0)
        return FALSE;

    Length = min(Length / sizeof(WCHAR), Chars - 1);
    RtlCopyMemory(Buffer, Data, Length * sizeof(WCHAR));
    Buffer[Length] = UNICODE_NULL;
    return TRUE;
}

BOOLEAN
BcdGetObjectId(
    _In_ PBCD_OBJECT Object,
    _In_ ULONG Element,
    _In_ ULONG Index,
    _Out_writes_z_(BCD_ID_CHARS) PWSTR Id)
{
    PUCHAR Data;
    PCWSTR Entry;
    ULONG Type, Length;

    Data = BcdFindElement(Object->Elements, Element, &Type, &Length, BCD_MAX_INHERIT_DEPTH);
    if (!Data || (Type != REG_SZ && Type != REG_MULTI_SZ))
        return FALSE;

    if (Type == REG_SZ)
    {
        if (Index != 0)
            return FALSE;

        return NT_SUCCESS(RtlStringCchCopyNW(Id,
                                             BCD_ID_CHARS,
                                             (PCWSTR)Data,
                                             Length / sizeof(WCHAR)));
    }

    Entry = BcdListEntry((PCWSTR)Data, Length, Index);
    if (!Entry)
        return FALSE;

    return NT_SUCCESS(RtlStringCchCopyW(Id, BCD_ID_CHARS, Entry));
}

BOOLEAN
BcdGetInteger(
    _In_ PBCD_OBJECT Object,
    _In_ ULONG Element,
    _Out_ PULONGLONG Value)
{
    PUCHAR Data;
    ULONG Type, Length, i;

    Data = BcdFindElement(Object->Elements, Element, &Type, &Length, BCD_MAX_INHERIT_DEPTH);
    if (!Data || Type != REG_BINARY || Length == 0 || Length > sizeof(ULONGLONG))
        return FALSE;

    *Value = 0;
    for (i = 0; i < Length; i++)
        *Value |= (ULONGLONG)Data[i] << (8 * i);

    return TRUE;
}

BOOLEAN
BcdGetBoolean(
    _In_ PBCD_OBJECT Object,
    _In_ ULONG Element,
    _Out_ PBOOLEAN Value)
{
    PUCHAR Data;
    ULONG Type, Length;

    Data = BcdFindElement(Object->Elements, Element, &Type, &Length, BCD_MAX_INHERIT_DEPTH);
    if (!Data || Type != REG_BINARY || Length == 0)
        return FALSE;

    *Value = (Data[0] != 0);
    return TRUE;
}

static
BOOLEAN
BcdParseDevice(
    _In_reads_bytes_(Length) const UCHAR* Data,
    _In_ ULONG Length,
    _Out_ PBCD_DEVICE Device,
    _Out_ PULONG Size)
{
    const UCHAR* File;
    ULONG FileLength, ParentSize, Chars, i;

    if (Length < BCD_DEVICE_HEADER_LENGTH)
        return FALSE;

    *Size = LeUlong(Data + BCD_DEVICE_SIZE_OFFSET);
    if (*Size < BCD_DEVICE_HEADER_LENGTH || *Size > Length)
        return FALSE;

    switch (LeUlong(Data))
    {
        case BCD_DEVICE_BOOT:
            Device->Type = BcdDeviceBoot;
            return TRUE;

        case BCD_DEVICE_PARTITION:
            if (*Size < BCD_DEVICE_PARTITION_LENGTH || LeUlong(Data + BCD_DEVICE_LOCAL_OFFSET) != 0)
                return FALSE;

            switch (LeUlong(Data + BCD_DEVICE_STYLE_OFFSET))
            {
                case BCD_PARTITION_GPT:
                    Device->Type = BcdDeviceGptPartition;
                    RtlCopyMemory(Device->Partition, Data + BCD_DEVICE_PARTITION_OFFSET, sizeof(Device->Partition));
                    RtlCopyMemory(Device->Disk, Data + BCD_DEVICE_DISK_OFFSET, sizeof(Device->Disk));
                    return TRUE;

                case BCD_PARTITION_MBR:
                    Device->Type = BcdDeviceMbrPartition;
                    Device->PartitionOffset = LeUlonglong(Data + BCD_DEVICE_PARTITION_OFFSET);
                    Device->Signature = LeUlong(Data + BCD_DEVICE_SIGNATURE_OFFSET);
                    return TRUE;
            }

            return FALSE;

        case BCD_DEVICE_DISK:
            if (Device->Ramdisk ||
                *Size < BCD_DISK_FILE_OFFSET + BCD_FILE_DEVICE_OFFSET ||
                LeUlong(Data + BCD_DISK_TYPE_OFFSET) != BCD_DISK_RAMDISK)
            {
                return FALSE;
            }

            File = Data + BCD_DISK_FILE_OFFSET;
            FileLength = LeUlong(File + BCD_FILE_LENGTH_OFFSET);
            if (LeUlong(File) != BCD_FILE_VERSION ||
                LeUlong(File + BCD_FILE_TYPE_OFFSET) != BCD_FILE_PATH ||
                FileLength < BCD_FILE_DEVICE_OFFSET ||
                FileLength > *Size - BCD_DISK_FILE_OFFSET)
            {
                return FALSE;
            }

            Device->Ramdisk = TRUE;
            if (!BcdParseDevice(File + BCD_FILE_DEVICE_OFFSET,
                                FileLength - BCD_FILE_DEVICE_OFFSET,
                                Device,
                                &ParentSize))
            {
                return FALSE;
            }

            File += BCD_FILE_DEVICE_OFFSET + ParentSize;
            Chars = (FileLength - BCD_FILE_DEVICE_OFFSET - ParentSize) / sizeof(WCHAR);
            for (i = 0; i < Chars && i < RTL_NUMBER_OF(Device->RamdiskPath) - 1; i++)
            {
                Device->RamdiskPath[i] = File[i * sizeof(WCHAR)] | (File[i * sizeof(WCHAR) + 1] << 8);
                if (Device->RamdiskPath[i] == UNICODE_NULL)
                    break;
            }

            Device->RamdiskPath[i] = UNICODE_NULL;
            return TRUE;
    }

    return FALSE;
}

BOOLEAN
BcdGetDevice(
    _In_ PBCD_OBJECT Object,
    _In_ ULONG Element,
    _Out_ PBCD_DEVICE Device)
{
    PUCHAR Data;
    ULONG Type, Length, Size;

    Data = BcdFindElement(Object->Elements, Element, &Type, &Length, BCD_MAX_INHERIT_DEPTH);
    if (!Data || Type != REG_BINARY || Length < BCD_ELEMENT_DEVICE_OFFSET)
        return FALSE;

    RtlZeroMemory(Device, sizeof(*Device));
    return BcdParseDevice(Data + BCD_ELEMENT_DEVICE_OFFSET,
                          Length - BCD_ELEMENT_DEVICE_OFFSET,
                          Device,
                          &Size);
}

BOOLEAN
BcdDeleteElement(
    _In_ PBCD_OBJECT Object,
    _In_ ULONG Element)
{
    WCHAR Name[9];
    ULONG Key;

    if (!NT_SUCCESS(RtlStringCbPrintfW(Name, sizeof(Name), L"%08lx", Element)))
        return FALSE;

    Key = RgFindKey(&BcdHive, Object->Elements, Name);
    if (Key == RG_NONE || !RgDeleteKey(&BcdHive, Object->Elements, Key))
        return FALSE;

    ASSERT(RgFindKey(&BcdHive, Object->Elements, Name) == RG_NONE);
    return TRUE;
}

PVOID
BcdGetStoreImage(
    _Out_ PULONG Size)
{
    RgSeal(&BcdHive);
    *Size = RG_BASE_SIZE + BcdHive.Length;
    return BcdHive.Base;
}
