/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the paging file callback and system partition query during startup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/system/smss/smss.h"
#undef RtlGetProcessHeap
#define RtlGetProcessHeap() NULL
#include "base/system/smss/sminit.c"
#include <hostcheck.h>
#include <stdlib.h>

static unsigned Closed, Searches;
static NTSTATUS QueryStatus;
static ULONG QueryType;
static char Message[160];

ULONG __cdecl
(DbgPrintEx)(ULONG ComponentId, ULONG Level, PCSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(Message, sizeof(Message), Format, Arguments);
    va_end(Arguments);
    return 0;
}

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size) { return malloc(Size); }
LOGICAL NTAPI RtlFreeHeap(HANDLE Heap, ULONG Flags, PVOID Block) { free(Block); return TRUE; }

NTSTATUS NTAPI
NtOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    if (Access != KEY_READ)
        return STATUS_ACCESS_DENIED;
    *Key = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
NtQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Information, ULONG Length,
                PULONG ResultLength)
{
    PKEY_VALUE_PARTIAL_INFORMATION Value = Information;

    Value->Type = QueryType;
    Value->DataLength = sizeof(L"\\Device\\Volume1");
    memcpy(Value->Data, L"\\Device\\Volume1", Value->DataLength);
    return QueryStatus;
}

NTSTATUS NTAPI
NtClose(HANDLE Handle)
{
    ++Closed;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
NtQuerySystemInformation(SYSTEM_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG ResultLength)
{
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI
NtQueryAttributesFile(POBJECT_ATTRIBUTES Attributes, PFILE_BASIC_INFORMATION Information)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI
NtQueryDirectoryObject(HANDLE Directory, PVOID Buffer, ULONG Length, BOOLEAN Single, BOOLEAN Restart, PULONG Context,
                       PULONG ResultLength)
{
    ++Searches;
    return STATUS_ACCESS_DENIED;
}

static void
CheckPaging(void)
{
    static WCHAR File[] = L"?:\\pagefile.sys 16 32", Empty[] = L"";
    LIST_ENTRY List;
    PSMP_REGISTRY_VALUE Entry;

    InitializeListHead(&List);
    HOST_CHECK(SmpConfigureMemoryMgmt(L"PagingFiles", REG_SZ, Empty, sizeof(Empty), NULL, &List) == STATUS_SUCCESS);
    HOST_CHECK(SmpConfigureMemoryMgmt(L"PagingFiles", REG_SZ, NULL, 0, NULL, &List) == STATUS_SUCCESS);
    HOST_CHECK(IsListEmpty(&List));
    HOST_CHECK(SmpConfigureMemoryMgmt(L"PagingFiles", REG_SZ, File, sizeof(File), NULL, &List) == STATUS_SUCCESS);
    HOST_CHECK(!IsListEmpty(&List));
    if (IsListEmpty(&List))
        return;
    Entry = CONTAINING_RECORD(List.Flink, SMP_REGISTRY_VALUE, Entry);
    HOST_CHECK(Entry->Name.Length == sizeof(File) - sizeof(WCHAR) && !memcmp(Entry->Name.Buffer, File, sizeof(File)));
    HOST_CHECK(!Entry->Value.Buffer && !Entry->Value.Length);
    HOST_CHECK(SmpConfigureMemoryMgmt(L"PagingFiles", REG_SZ, File, sizeof(File), NULL, &List) == STATUS_OBJECT_NAME_EXISTS);
    HOST_CHECK(Entry->Entry.Flink == &List);
}

static void
CheckPartition(NTSTATUS Status, ULONG Type, unsigned Expected)
{
    QueryStatus = Status;
    QueryType = Type;
    Closed = Searches = 0;
    Message[0] = 0;
    SmpTranslateSystemPartitionInformation();
    HOST_CHECK(Closed == 1);
    HOST_CHECK(Searches == Expected);
}

int main(void)
{
    CheckPaging();
    CheckPartition(STATUS_UNSUCCESSFUL, 12345, 0);
    HOST_CHECK(strstr(Message, "c0000001") && !strstr(Message, "12345"));
    CheckPartition(STATUS_SUCCESS, 12345, 0);
    HOST_CHECK(strstr(Message, "12345") != NULL);
    CheckPartition(STATUS_SUCCESS, REG_SZ, 1);
    CheckPartition(STATUS_SUCCESS, REG_EXPAND_SZ, 1);
    return HOST_CHECK_DONE();
}
