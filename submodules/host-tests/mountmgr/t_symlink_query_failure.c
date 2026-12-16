/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A failed QuerySymbolicLinkNamesFromStorage returns no link table and no link count
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/symlink.c"
#include <hostrt.h>
#include <stdlib.h>

#define MAX_VALUES 8
#define POISON ((PUNICODE_STRING)(ULONG_PTR)0x7e7e7e7e)

PWSTR DatabasePath = L"DB";

static struct { WCHAR Name[32]; UCHAR Data[4]; ULONG Length; } Values[MAX_VALUES];
static int ValueCount, QueryCalls, FailQueryCall, AllocCalls, FailAllocCall;

static VOID AddValue(PCWSTR Name, const UCHAR *Data, ULONG Length)
{
    wcsncpy(Values[ValueCount].Name, Name, RTL_NUMBER_OF(Values[ValueCount].Name) - 1);
    memcpy(Values[ValueCount].Data, Data, Length);
    Values[ValueCount].Length = Length;
    ValueCount++;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context,
                                      PVOID Environment)
{
    int i;

    ++QueryCalls;
    for (i = 0; i < ValueCount; i++)
        QueryTable[0].QueryRoutine(Values[i].Name, REG_BINARY, Values[i].Data, Values[i].Length, Context,
                                   QueryTable[0].EntryContext);
    return QueryCalls == FailQueryCall ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName, ULONG ValueType, PVOID ValueData,
                                     ULONG ValueLength)
{
    AddValue(ValueName, ValueData, ValueLength);
    return STATUS_SUCCESS;
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    if (Tag == 'AtnM' && ++AllocCalls == FailAllocCall)
        return NULL;
    return calloc(1, NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    free(P);
}

static UCHAR Id[4] = { 1, 2, 3, 4 };
static UCHAR OtherId[4] = { 9, 9, 9, 9 };
static UCHAR UniqueIdBuffer[sizeof(MOUNTDEV_UNIQUE_ID) + 4];
static DEVICE_INFORMATION Information;
static DEVICE_EXTENSION Extension;
static GUID Guid;

static NTSTATUS Query(PCWSTR Suggested, BOOLEAN NoOther, BOOLEAN HasGuid, PUNICODE_STRING *Links, PULONG Count)
{
    static WCHAR Buffer[32];
    UNICODE_STRING SuggestedName;

    *Links = POISON;
    *Count = 0x7e7e;
    if (Suggested)
    {
        wcscpy(Buffer, Suggested);
        RtlInitUnicodeString(&SuggestedName, Buffer);
    }
    return QuerySymbolicLinkNamesFromStorage(&Extension, &Information, Suggested ? &SuggestedName : NULL, NoOther,
                                             Links, Count, HasGuid, &Guid);
}

static VOID Reset(VOID)
{
    ValueCount = QueryCalls = FailQueryCall = AllocCalls = FailAllocCall = 0;
    AddValue(L"\\DosDevices\\E:", Id, 4);
    AddValue(L"\\??\\Volume{x}", Id, 4);
    AddValue(L"\\DosDevices\\F:", OtherId, 4);
}

int main(void)
{
    PUNICODE_STRING Links;
    ULONG Count;
    NTSTATUS Status;

    ((PMOUNTDEV_UNIQUE_ID)UniqueIdBuffer)->UniqueIdLength = 4;
    memcpy(((PMOUNTDEV_UNIQUE_ID)UniqueIdBuffer)->UniqueId, Id, 4);
    Information.UniqueId = (PMOUNTDEV_UNIQUE_ID)UniqueIdBuffer;

    Reset();
    Status = Query(NULL, FALSE, FALSE, &Links, &Count);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Count == 2 && Links && Links != POISON && Links[0].Length && Links[1].Length,
                   "the two links of the device are not returned");
    Reset();
    Status = Query(NULL, FALSE, TRUE, &Links, &Count);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Count == 3 && Links && Links != POISON && Links[0].Length == 0x14 + 0x4C,
                   "with a GUID, the new volume name does not come first");
    Reset();
    ValueCount = 1;
    Values[0].Data[0] = 7;
    Status = Query(NULL, FALSE, FALSE, &Links, &Count);
    HOST_CHECK_MSG(Status == STATUS_NOT_FOUND && Count == 0, "a device with no link in the database gets a link");
    Reset();
    FailAllocCall = 1;
    Status = Query(NULL, FALSE, FALSE, &Links, &Count);
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES && Count == 0 && Links == NULL,
                   "a link table that cannot be allocated returns a link");
    Reset();
    FailAllocCall = 2;
    Status = Query(NULL, FALSE, TRUE, &Links, &Count);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && Count == 0 && Links == NULL,
                   "a volume name that cannot be created returns the freed table");
    Reset();
    ValueCount = 0;
    FailQueryCall = 2;
    Status = Query(L"\\DosDevices\\Ab", TRUE, FALSE, &Links, &Count);
    HOST_CHECK_MSG(Status == STATUS_NOT_FOUND && Count == 0,
                   "a failed count after writing the suggested link returns a link");
    Reset();
    ValueCount = 0;
    Status = Query(L"\\DosDevices\\Ab", TRUE, TRUE, &Links, &Count);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Count == 2,
                   "a written suggested link and a GUID volume name do not make two links");
    if (NT_SUCCESS(Status) && Count == 2)
    {
        HOST_CHECK_MSG(Links[0].Length == 0x14 + 0x4C && Links[1].Length != 0,
                       "the GUID volume name or the written suggested link is missing");
    }
    return HOST_CHECK_DONE();
}
