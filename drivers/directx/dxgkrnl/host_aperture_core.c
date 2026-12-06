/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Record of the CPU host-aperture runs a segment shows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "host_aperture_core.h"

VOID DxgkHostApertureCoreInitialize(_Out_ PDXGK_HOST_APERTURE_REGISTRY Registry)
{
    ASSERT(Registry != NULL);
    InitializeListHead(&Registry->Runs);
    Registry->RunCount = 0;
}

VOID DxgkHostApertureCoreInsert(_Inout_ PDXGK_HOST_APERTURE_REGISTRY Registry, _Inout_ PDXGK_HOST_APERTURE_RUN_RECORD Record)
{
    PLIST_ENTRY Entry;

    ASSERT(Registry != NULL && Record != NULL);
    ASSERT(Record->PageCount != 0);
    ASSERT(Record->FirstPage + Record->PageCount > Record->FirstPage);
    ASSERT(Registry->RunCount < MAXULONG);
    for (Entry = Registry->Runs.Flink; Entry != &Registry->Runs; Entry = Entry->Flink)
    {
        PDXGK_HOST_APERTURE_RUN_RECORD Other = CONTAINING_RECORD(Entry, DXGK_HOST_APERTURE_RUN_RECORD, ListEntry);

        ASSERT(Other != Record);
        ASSERT(Record->FirstPage + Record->PageCount <= Other->FirstPage ||
               Other->FirstPage + Other->PageCount <= Record->FirstPage);
        UNREFERENCED_PARAMETER(Other);
    }
    InsertTailList(&Registry->Runs, &Record->ListEntry);
    Registry->RunCount++;
}

PDXGK_HOST_APERTURE_RUN_RECORD DxgkHostApertureCoreRemove(_Inout_ PDXGK_HOST_APERTURE_REGISTRY Registry, _In_ ULONG FirstPage)
{
    PLIST_ENTRY Entry;

    ASSERT(Registry != NULL);
    for (Entry = Registry->Runs.Flink; Entry != &Registry->Runs; Entry = Entry->Flink)
    {
        PDXGK_HOST_APERTURE_RUN_RECORD Record = CONTAINING_RECORD(Entry, DXGK_HOST_APERTURE_RUN_RECORD, ListEntry);

        if (Record->FirstPage != FirstPage)
            continue;
        ASSERT(Registry->RunCount != 0);
        RemoveEntryList(&Record->ListEntry);
        InitializeListHead(&Record->ListEntry);
        Registry->RunCount--;
        return Record;
    }
    return NULL;
}

PDXGK_HOST_APERTURE_RUN_RECORD DxgkHostApertureCorePop(_Inout_ PDXGK_HOST_APERTURE_REGISTRY Registry)
{
    PDXGK_HOST_APERTURE_RUN_RECORD Record;

    ASSERT(Registry != NULL);
    if (IsListEmpty(&Registry->Runs))
    {
        ASSERT(Registry->RunCount == 0);
        return NULL;
    }
    ASSERT(Registry->RunCount != 0);
    Record = CONTAINING_RECORD(RemoveHeadList(&Registry->Runs), DXGK_HOST_APERTURE_RUN_RECORD, ListEntry);
    InitializeListHead(&Record->ListEntry);
    Registry->RunCount--;
    return Record;
}

NTSTATUS DxgkHostApertureCoreMapAll(
    _In_ PDXGK_HOST_APERTURE_REGISTRY Registry,
    _In_ ULONG ChunkPages,
    _In_ PDXGK_HOST_APERTURE_MAP_ROUTINE MapRoutine,
    _In_ PVOID Context)
{
    NTSTATUS FirstFailure = STATUS_SUCCESS;
    PLIST_ENTRY Entry;

    if (Registry == NULL || ChunkPages == 0 || MapRoutine == NULL)
        return STATUS_INVALID_PARAMETER;
    for (Entry = Registry->Runs.Flink; Entry != &Registry->Runs; Entry = Entry->Flink)
    {
        PDXGK_HOST_APERTURE_RUN_RECORD Record = CONTAINING_RECORD(Entry, DXGK_HOST_APERTURE_RUN_RECORD, ListEntry);
        ULONG Done, Chunk;

        ASSERT(Record->PageCount != 0);
        for (Done = 0; Done < Record->PageCount; Done += Chunk)
        {
            NTSTATUS Status;

            Chunk = min(Record->PageCount - Done, ChunkPages);
            Status = MapRoutine(Context, Record->hAllocation, Record->FirstPage + Done, Chunk,
                                Record->FirstSegmentPage + Done);
            if (NT_SUCCESS(FirstFailure) && !NT_SUCCESS(Status))
                FirstFailure = Status;
        }
    }
    return FirstFailure;
}
