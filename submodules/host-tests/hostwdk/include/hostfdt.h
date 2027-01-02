/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device tree in memory, which the device tree library reads from the registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <libernt/fdtlib.h>
#include <string.h>

static UCHAR HostFdtStructure[0x1000], HostFdtStrings[0x200], HostFdtBlob[0x1400];
static ULONG HostFdtStructureSize, HostFdtStringsSize, HostFdtBlobSize;
/* The status of the next ZwOpenKey; without it the key opens */
static NTSTATUS (*HostFdtOpenStatus)(VOID);

static VOID HostFdtPut(PUCHAR To, ULONG Value)
{
    To[0] = (UCHAR)(Value >> 24);
    To[1] = (UCHAR)(Value >> 16);
    To[2] = (UCHAR)(Value >> 8);
    To[3] = (UCHAR)Value;
}

static VOID HostFdtToken(ULONG Value)
{
    HostFdtPut(HostFdtStructure + HostFdtStructureSize, Value);
    HostFdtStructureSize += sizeof(ULONG);
}

static VOID HostFdtData(const VOID *Data, ULONG Length)
{
    memcpy(HostFdtStructure + HostFdtStructureSize, Data, Length);
    HostFdtStructureSize = (HostFdtStructureSize + Length + 3) & ~3u;
}

static VOID HostFdtBegin(PCSTR Name)
{
    HostFdtToken(FDT_BEGIN_NODE);
    HostFdtData(Name, (ULONG)strlen(Name) + 1);
}

static VOID HostFdtEnd(VOID)
{
    HostFdtToken(FDT_END_NODE);
}

static VOID HostFdtBytes(PCSTR Name, const VOID *Data, ULONG Length)
{
    HostFdtToken(FDT_PROPERTY);
    HostFdtToken(Length);
    HostFdtToken(HostFdtStringsSize);
    HostFdtData(Data, Length);
    memcpy(HostFdtStrings + HostFdtStringsSize, Name, strlen(Name) + 1);
    HostFdtStringsSize += (ULONG)strlen(Name) + 1;
}

static VOID HostFdtString(PCSTR Name, PCSTR Text)
{
    HostFdtBytes(Name, Text, (ULONG)strlen(Text) + 1);
}

static VOID HostFdtCells(PCSTR Name, const ULONG *Cells, ULONG Count)
{
    UCHAR Data[64 * sizeof(ULONG)];
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
        HostFdtPut(Data + Index * sizeof(ULONG), Cells[Index]);
    HostFdtBytes(Name, Data, Count * sizeof(ULONG));
}

static VOID HostFdtStart(VOID)
{
    memset(HostFdtStructure, 0, sizeof(HostFdtStructure));
    memset(HostFdtStrings, 0, sizeof(HostFdtStrings));
    memset(HostFdtBlob, 0, sizeof(HostFdtBlob));
    HostFdtStructureSize = HostFdtStringsSize = HostFdtBlobSize = 0;
}

static VOID HostFdtFinish(VOID)
{
    const ULONG Reservations = 40, Structure = Reservations + 16;

    HostFdtToken(FDT_END);
    HostFdtBlobSize = Structure + HostFdtStructureSize + HostFdtStringsSize;
    HostFdtPut(HostFdtBlob + FDT_OFFSET_MAGIC, FDT_MAGIC);
    HostFdtPut(HostFdtBlob + FDT_OFFSET_TOTAL_SIZE, HostFdtBlobSize);
    HostFdtPut(HostFdtBlob + FDT_OFFSET_STRUCTURE, Structure);
    HostFdtPut(HostFdtBlob + FDT_OFFSET_STRINGS, Structure + HostFdtStructureSize);
    HostFdtPut(HostFdtBlob + FDT_OFFSET_RESERVATIONS, Reservations);
    HostFdtPut(HostFdtBlob + FDT_OFFSET_VERSION, FDT_SUPPORTED_VERSION);
    HostFdtPut(HostFdtBlob + FDT_OFFSET_LAST_VERSION, 16);
    HostFdtPut(HostFdtBlob + FDT_OFFSET_STRINGS_SIZE, HostFdtStringsSize);
    HostFdtPut(HostFdtBlob + FDT_OFFSET_STRUCTURE_SIZE, HostFdtStructureSize);
    memcpy(HostFdtBlob + Structure, HostFdtStructure, HostFdtStructureSize);
    memcpy(HostFdtBlob + Structure + HostFdtStructureSize, HostFdtStrings, HostFdtStringsSize);
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    HOST_CHECK(Access == KEY_QUERY_VALUE && Attributes->ObjectName->Length != 0);
    *Key = (HANDLE)HostFdtBlob;
    return HostFdtOpenStatus ? HostFdtOpenStatus() : STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Information,
                               ULONG Length, PULONG Needed)
{
    PKEY_VALUE_PARTIAL_INFORMATION Info = Information;

    HOST_CHECK(Key == (HANDLE)HostFdtBlob && Class == KeyValuePartialInformation);
    HOST_CHECK(Name->Length == 10 * sizeof(WCHAR));
    *Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + HostFdtBlobSize;
    if (Length < *Needed)
        return STATUS_BUFFER_TOO_SMALL;
    Info->TitleIndex = 0;
    Info->Type = REG_BINARY;
    Info->DataLength = HostFdtBlobSize;
    memcpy(Info->Data, HostFdtBlob, HostFdtBlobSize);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key)
{
    HOST_CHECK(Key == (HANDLE)HostFdtBlob);
    return STATUS_SUCCESS;
}
