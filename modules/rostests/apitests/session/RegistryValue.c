/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise session manager registry updates under allocation failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include "smss.h"
#include <debug.h>

ULONG SmBaseTag;
static ULONG FailAt, Allocations, Live;

static PVOID
Allocate(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    PVOID Block;

    if (++Allocations == FailAt)
        return NULL;

    Block = RtlAllocateHeap(Heap, Flags, Size);
    if (Block)
        ++Live;
    return Block;
}

static VOID
Release(PVOID Heap, ULONG Flags, PVOID Block)
{
    if (RtlFreeHeap(Heap, Flags, Block))
        --Live;
}

#define RtlAllocateHeap Allocate
#define RtlFreeHeap Release
#include "registry-value.h"
#undef RtlFreeHeap
#undef RtlAllocateHeap

START_TEST(RegistryValue)
{
    LIST_ENTRY List;
    PSMP_REGISTRY_VALUE Saved;
    UNICODE_STRING Old = RTL_CONSTANT_STRING(L"old");
    UNICODE_STRING New = RTL_CONSTANT_STRING(L"new");
    NTSTATUS Status;

    InitializeListHead(&List);
    for (FailAt = 1; FailAt <= 2; ++FailAt)
    {
        Allocations = 0;
        Status = SmpSaveRegistryValue(&List, L"Key", L"old", TRUE);
        ok_hex(Status, STATUS_NO_MEMORY);
        ok(IsListEmpty(&List), "Failed insertion left a list entry\n");
        ok_int(Live, 0);
    }

    FailAt = 0;
    Status = SmpSaveRegistryValue(&List, L"Key", L"old", TRUE);
    ok_hex(Status, STATUS_SUCCESS);
    if (IsListEmpty(&List))
        return;

    Saved = CONTAINING_RECORD(List.Flink, SMP_REGISTRY_VALUE, Entry);
    Allocations = 0;
    FailAt = 1;
    Status = SmpSaveRegistryValue(&List, L"KEY", L"new", TRUE);
    ok_hex(Status, STATUS_NO_MEMORY);
    ok(!IsListEmpty(&List), "Failed replacement removed the existing value\n");
    if (IsListEmpty(&List))
        return;

    ok_ptr(List.Flink, &Saved->Entry);
    ok_ptr(List.Blink, &Saved->Entry);
    ok(RtlEqualUnicodeString(&Saved->Value, &Old, FALSE), "Old value lost\n");
    ok_int(Live, 2);

    FailAt = 0;
    Status = SmpSaveRegistryValue(&List, L"key", L"new", TRUE);
    ok_hex(Status, STATUS_SUCCESS);
    ok_ptr(List.Flink, &Saved->Entry);
    ok_ptr(List.Blink, &Saved->Entry);
    ok(RtlEqualUnicodeString(&Saved->Value, &New, FALSE), "Wrong new value\n");
    ok_int(Saved->Value.Buffer[New.Length / sizeof(WCHAR)], UNICODE_NULL);
    ok_int(Live, 2);

    Status = SmpSaveRegistryValue(&List, L"KEY", L"NEW", TRUE);
    ok_hex(Status, STATUS_OBJECT_NAME_EXISTS);
    Status = SmpSaveRegistryValue(&List, L"Key", NULL, TRUE);
    ok_hex(Status, STATUS_SUCCESS);
    ok_ptr(Saved->Value.Buffer, NULL);
    ok_int(Saved->Value.Length, 0);
    ok_int(Saved->Value.MaximumLength, 0);
    ok_int(Live, 1);
    RemoveEntryList(&Saved->Entry);
    Release(RtlGetProcessHeap(), 0, Saved);
    ok_int(Live, 0);
}
