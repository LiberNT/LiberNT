/*
 * PROJECT:     Configuration Manager Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Values too large for one cell, broken across as many as they need
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "cmlib.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE FUNCTIONS **********************************************************/

static
ULONG
CmpBigDataSegmentCount(
    _In_ ULONG DataSize)
{
    return (DataSize + CM_KEY_VALUE_BIG - 1) / CM_KEY_VALUE_BIG;
}

static
PCELL_DATA
CmpGetBigDataCell(
    _In_ PHHIVE Hive,
    _In_ HCELL_INDEX Cell,
    _In_ ULONG Size)
{
    PCELL_DATA Data;

    if (Cell == HCELL_NIL || (Cell & 7) != 0 || !HvIsCellAllocated(Hive, Cell)) return NULL;

    Data = (PCELL_DATA)HvGetCell(Hive, Cell);
    if (Data == NULL) return NULL;

    if (HvGetCellSize(Hive, Data) < (LONG)Size)
    {
        HvReleaseCell(Hive, Cell);
        return NULL;
    }

    return Data;
}

static
PHCELL_INDEX
CmpMapBigData(
    _In_ PHHIVE Hive,
    _In_ HCELL_INDEX BigCell,
    _In_ ULONG DataSize,
    _Out_ PCM_BIG_DATA *BigData)
{
    PCELL_DATA List = NULL;
    PCM_BIG_DATA Big;
    ULONG Size;
    ULONG i;

    Big = (PCM_BIG_DATA)CmpGetBigDataCell(Hive, BigCell, sizeof(CM_BIG_DATA));
    if (Big == NULL) return NULL;

    if (Big->Signature == CM_BIG_DATA_SIGNATURE &&
        Big->Count != 0 &&
        Big->Count >= CmpBigDataSegmentCount(DataSize))
    {
        List = CmpGetBigDataCell(Hive, Big->List, Big->Count * (ULONG)sizeof(HCELL_INDEX));
    }

    if (List == NULL)
    {
        HvReleaseCell(Hive, BigCell);
        return NULL;
    }

    for (i = 0; i < Big->Count; i++)
    {
        Size = min(DataSize, CM_KEY_VALUE_BIG);
        if (CmpGetBigDataCell(Hive, List->u.KeyList[i], Size) == NULL)
        {
            HvReleaseCell(Hive, Big->List);
            HvReleaseCell(Hive, BigCell);
            return NULL;
        }

        HvReleaseCell(Hive, List->u.KeyList[i]);
        DataSize -= Size;
    }

    *BigData = Big;
    return &List->u.KeyList[0];
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * A value of more than one cell's worth is kept as a list of pieces. This
 * walks the list and puts the pieces back together in one buffer, which is
 * the only form the caller can be given.
 */
BOOLEAN
NTAPI
CmpGetBigValueData(
    _In_ PHHIVE Hive,
    _In_ PCM_KEY_VALUE Value,
    _In_ ULONG Length,
    _Out_ PVOID *Buffer,
    _Out_ PBOOLEAN Allocated)
{
    PHCELL_INDEX Segments;
    PCM_BIG_DATA Big;
    PCELL_DATA Piece;
    ULONG Offset;
    ULONG Size;
    ULONG i;
    PUCHAR Room;

    *Buffer = NULL;
    *Allocated = FALSE;

    Segments = CmpMapBigData(Hive, Value->Data, Length, &Big);
    if (Segments == NULL) return FALSE;

    Room = Hive->Allocate(Length, TRUE, TAG_CM);
    if (Room != NULL)
    {
        for (i = 0, Offset = 0; Offset < Length; i++, Offset += Size)
        {
            Piece = (PCELL_DATA)HvGetCell(Hive, Segments[i]);
            Size = min(Length - Offset, CM_KEY_VALUE_BIG);
            RtlCopyMemory(Room + Offset, Piece, Size);
            HvReleaseCell(Hive, Segments[i]);
        }
    }

    HvReleaseCell(Hive, Big->List);
    HvReleaseCell(Hive, Value->Data);

    if (Room == NULL) return FALSE;

    *Buffer = Room;
    *Allocated = TRUE;
    return TRUE;
}

VOID
NTAPI
CmpFreeBigValueData(
    _In_ PHHIVE Hive,
    _In_ HCELL_INDEX BigCell)
{
    PHCELL_INDEX Segments;
    PCM_BIG_DATA Big;
    HCELL_INDEX List;
    ULONG i;

    Segments = CmpMapBigData(Hive, BigCell, 0, &Big);
    if (Segments == NULL) return;

    List = Big->List;
    for (i = 0; i < Big->Count; i++) HvFreeCell(Hive, Segments[i]);

    HvReleaseCell(Hive, List);
    HvReleaseCell(Hive, BigCell);

    HvFreeCell(Hive, List);
    HvFreeCell(Hive, BigCell);
}

BOOLEAN
NTAPI
CmpMarkBigValueDataDirty(
    _In_ PHHIVE Hive,
    _In_ HCELL_INDEX BigCell)
{
    PHCELL_INDEX Segments;
    PCM_BIG_DATA Big;
    BOOLEAN Result;
    ULONG i;

    if (BigCell == HCELL_NIL) return TRUE;

    Segments = CmpMapBigData(Hive, BigCell, 0, &Big);
    if (Segments == NULL) return FALSE;

    Result = HvMarkCellDirty(Hive, BigCell, FALSE) &&
             HvMarkCellDirty(Hive, Big->List, FALSE);
    for (i = 0; Result && i < Big->Count; i++)
    {
        Result = HvMarkCellDirty(Hive, Segments[i], FALSE);
    }

    HvReleaseCell(Hive, Big->List);
    HvReleaseCell(Hive, BigCell);
    return Result;
}

/*
 * Writes a value too large for one cell: one cell holds the count, one holds
 * the list of pieces, and each piece holds as much as a cell can take.
 */
NTSTATUS
NTAPI
CmpSetBigValueData(
    _In_ PHHIVE Hive,
    _In_ HSTORAGE_TYPE StorageType,
    _In_ HCELL_INDEX ValueCell,
    _In_ PVOID Data,
    _In_ ULONG DataSize,
    _Out_ PHCELL_INDEX BigCell)
{
    PHCELL_INDEX Segments;
    PCM_BIG_DATA Big;
    PCELL_DATA Piece;
    HCELL_INDEX ListCell;
    HCELL_INDEX Cell;
    ULONG Remaining;
    ULONG Offset;
    ULONG Count;
    ULONG Size;
    ULONG i;

    *BigCell = HCELL_NIL;

    Count = CmpBigDataSegmentCount(DataSize);
    if (Count == 0 || Count > MAXUSHORT) return STATUS_INVALID_PARAMETER;

    Cell = HvAllocateCell(Hive,
                          sizeof(CM_BIG_DATA),
                          StorageType,
                          ValueCell);
    if (Cell == HCELL_NIL) return STATUS_INSUFFICIENT_RESOURCES;

    ListCell = HvAllocateCell(Hive,
                              Count * (ULONG)sizeof(HCELL_INDEX),
                              StorageType,
                              Cell);
    if (ListCell == HCELL_NIL)
    {
        HvFreeCell(Hive, Cell);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Big = (PCM_BIG_DATA)HvGetCell(Hive, Cell);
    if (Big == NULL)
    {
        HvFreeCell(Hive, ListCell);
        HvFreeCell(Hive, Cell);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Big->Signature = CM_BIG_DATA_SIGNATURE;
    Big->Count = (USHORT)Count;
    Big->List = ListCell;

    Segments = (PHCELL_INDEX)HvGetCell(Hive, ListCell);
    if (Segments == NULL)
    {
        HvReleaseCell(Hive, Cell);
        HvFreeCell(Hive, ListCell);
        HvFreeCell(Hive, Cell);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    for (i = 0; i < Count; i++) Segments[i] = HCELL_NIL;

    Remaining = DataSize;
    Offset = 0;

    for (i = 0; i < Count; i++)
    {
        Size = (Remaining > CM_KEY_VALUE_BIG) ? CM_KEY_VALUE_BIG : Remaining;

        Segments[i] = HvAllocateCell(Hive, CM_KEY_VALUE_BIG, StorageType, ListCell);
        if (Segments[i] == HCELL_NIL) break;

        Piece = (PCELL_DATA)HvGetCell(Hive, Segments[i]);
        if (Piece == NULL)
        {
            HvFreeCell(Hive, Segments[i]);
            Segments[i] = HCELL_NIL;
            break;
        }

        RtlCopyMemory(Piece, (PUCHAR)Data + Offset, Size);
        HvReleaseCell(Hive, Segments[i]);

        Offset += Size;
        Remaining -= Size;
    }

    if (Remaining != 0)
    {
        for (i = 0; i < Count; i++)
        {
            if (Segments[i] == HCELL_NIL) continue;
            HvFreeCell(Hive, Segments[i]);
        }

        HvReleaseCell(Hive, ListCell);
        HvReleaseCell(Hive, Cell);
        HvFreeCell(Hive, ListCell);
        HvFreeCell(Hive, Cell);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    HvReleaseCell(Hive, ListCell);
    HvReleaseCell(Hive, Cell);

    HvMarkCellDirty(Hive, Cell, FALSE);
    HvMarkCellDirty(Hive, ListCell, FALSE);

    *BigCell = Cell;
    return STATUS_SUCCESS;
}
