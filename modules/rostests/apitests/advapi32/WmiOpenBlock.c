/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for opening and reading WMI data blocks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <wmium.h>

/* MSSmBios_RawSMBiosTables, which every PC offers */
static const GUID FirmwareTables = {0x8f680850, 0xa584, 0x11d1, {0xbf, 0x38, 0x00, 0xa0, 0xc9, 0x06, 0x29, 0x10}};
static const GUID NoSuchBlock = {0x5a1f6d3c, 0x2b7e, 0x4c19, {0x9e, 0x04, 0x71, 0xd2, 0x3b, 0x8c, 0x55, 0xe6}};

static void TestSingleInstance(WMIHANDLE Handle, PCWSTR Name, const BYTE *Expected, ULONG ExpectedSize)
{
    PWNODE_SINGLE_INSTANCE Data;
    ULONG Result, Size = 0;

    Result = WmiQuerySingleInstanceW(Handle, Name, &Size, NULL);
    ok(Result == ERROR_INSUFFICIENT_BUFFER, "size of one: %lu\n", Result);
    ok(Size > ExpectedSize, "size of one %lu\n", Size);
    Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, max(Size, sizeof(*Data)));
    if (Data)
    {
        Result = WmiQuerySingleInstanceW(Handle, Name, &Size, Data);
        ok(Result == ERROR_SUCCESS, "query of one: %lu\n", Result);
        ok(Data->WnodeHeader.Flags & WNODE_FLAG_SINGLE_INSTANCE, "flags of one 0x%lx\n", Data->WnodeHeader.Flags);
        ok(Data->SizeDataBlock == ExpectedSize, "%lu bytes, not %lu\n", Data->SizeDataBlock, ExpectedSize);
        ok(Result == ERROR_SUCCESS && Data->SizeDataBlock == ExpectedSize &&
           !memcmp((PBYTE)Data + Data->DataBlockOffset, Expected, ExpectedSize), "other data\n");
        HeapFree(GetProcessHeap(), 0, Data);
    }

    Size = 0;
    Result = WmiQuerySingleInstanceW(Handle, L"NoSuchInstance", &Size, NULL);
    ok(Result == ERROR_WMI_INSTANCE_NOT_FOUND, "unknown instance: %lu\n", Result);
}

static void TestInstance(WMIHANDLE Handle, PWNODE_ALL_DATA Data, ULONG Size)
{
    WCHAR Name[32] = L"";
    ULONG Offset, DataOffset, DataSize;
    USHORT Length;

    ok(!(Data->WnodeHeader.Flags & WNODE_FLAG_FIXED_INSTANCE_SIZE), "flags 0x%lx\n", Data->WnodeHeader.Flags);
    ok(Data->OffsetInstanceNameOffsets != 0 && Data->OffsetInstanceNameOffsets < Size, "no names\n");
    if (Data->OffsetInstanceNameOffsets == 0 || Data->OffsetInstanceNameOffsets >= Size)
        return;

    DataOffset = Data->OffsetInstanceDataAndLength[0].OffsetInstanceData;
    DataSize = Data->OffsetInstanceDataAndLength[0].LengthInstanceData;
    ok(DataSize != 0 && DataOffset + DataSize <= Size, "data at %lu, %lu bytes\n", DataOffset, DataSize);
    Offset = *(PULONG)((PBYTE)Data + Data->OffsetInstanceNameOffsets);
    Length = *(PUSHORT)((PBYTE)Data + Offset);
    ok(Length < sizeof(Name), "name of %u bytes\n", Length);
    memcpy(Name, (PBYTE)Data + Offset + sizeof(USHORT), min(Length, sizeof(Name) - sizeof(WCHAR)));
    ok(!wcscmp(Name, L"SMBiosData"), "name %ls\n", Name);
    if (DataOffset + DataSize <= Size)
        TestSingleInstance(Handle, Name, (PBYTE)Data + DataOffset, DataSize);
}

START_TEST(WmiOpenBlock)
{
    WMIHANDLE Handle = NULL;
    PWNODE_ALL_DATA Data;
    ULONG Result, Size = 0;

    Result = WmiOpenBlock((GUID *)&FirmwareTables, WMIGUID_QUERY, &Handle);
    ok(Result == ERROR_SUCCESS, "open: %lu\n", Result);
    ok(Handle != NULL, "no handle\n");
    if (Result == ERROR_SUCCESS)
    {
        Result = WmiQueryAllDataW(Handle, &Size, NULL);
        ok(Result == ERROR_INSUFFICIENT_BUFFER, "size: %lu\n", Result);
        ok(Size > sizeof(WNODE_ALL_DATA), "size %lu\n", Size);
        Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, max(Size, sizeof(*Data)));
        if (Data)
        {
            Result = WmiQueryAllDataW(Handle, &Size, Data);
            ok(Result == ERROR_SUCCESS, "query: %lu\n", Result);
            ok(IsEqualGUID(&Data->WnodeHeader.Guid, &FirmwareTables), "another block\n");
            ok(Data->InstanceCount == 1, "%lu instances\n", Data->InstanceCount);
            if (Result == ERROR_SUCCESS)
                TestInstance(Handle, Data, Size);
            HeapFree(GetProcessHeap(), 0, Data);
        }
        ok(WmiCloseBlock(Handle) == ERROR_SUCCESS, "close\n");
    }

    Result = WmiOpenBlock((GUID *)&NoSuchBlock, WMIGUID_QUERY, &Handle);
    ok(Result == ERROR_WMI_GUID_NOT_FOUND, "unknown block: %lu\n", Result);
    if (Result == ERROR_SUCCESS)
        WmiCloseBlock(Handle);

    /* Whoever waits for the events of a block may come before its driver */
    Result = WmiOpenBlock((GUID *)&NoSuchBlock, WMIGUID_NOTIFICATION, &Handle);
    ok(Result == ERROR_SUCCESS, "events of an unknown block: %lu\n", Result);
    if (Result == ERROR_SUCCESS)
        WmiCloseBlock(Handle);
}
