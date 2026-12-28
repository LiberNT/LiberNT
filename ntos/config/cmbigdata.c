/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Values too large for one cell, broken across as many as they need
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#include "cmpriv.h"

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * Lets go of whatever a value's data was held in, whichever of the three
 * shapes it was in, and leaves the value saying it holds nothing.
 */
VOID
NTAPI
CmpReleaseValueData(
    _In_ PHHIVE Hive,
    _In_ HCELL_INDEX ValueCell)
{
    PCM_KEY_VALUE Value;
    ULONG Length;

    if (ValueCell == HCELL_NIL) return;

    Value = (PCM_KEY_VALUE)HvGetCell(Hive, ValueCell);
    if (Value == NULL) return;

    if (CmpIsKeyValueSmall(&Length, Value->DataLength) || Length == 0)
    {
        Value->DataLength = CM_KEY_VALUE_SPECIAL_SIZE;
        Value->Data = HCELL_NIL;
        HvReleaseCell(Hive, ValueCell);
        return;
    }

    if (CmpIsKeyValueBig(Hive, Value->DataLength))
    {
        CmpFreeBigValueData(Hive, Value->Data);
    }
    else if (Value->Data != HCELL_NIL)
    {
        CmpFreeValueData(Hive, Value->Data, Length);
    }

    Value->DataLength = CM_KEY_VALUE_SPECIAL_SIZE;
    Value->Data = HCELL_NIL;
    HvReleaseCell(Hive, ValueCell);
}

/*
 * The one place that decides which of the three shapes a value's data takes:
 * inside the value cell, in a cell of its own, or broken into pieces.
 */
NTSTATUS
NTAPI
CmpWriteValueData(
    _In_ PHHIVE Hive,
    _In_ HSTORAGE_TYPE StorageType,
    _In_ HCELL_INDEX ValueCell,
    _In_ ULONG Type,
    _In_reads_bytes_opt_(DataSize) PVOID Data,
    _In_ ULONG DataSize,
    _In_ ULONG SmallData)
{
    PCM_KEY_VALUE Value;
    HCELL_INDEX DataCell;
    NTSTATUS Status;

    Value = (PCM_KEY_VALUE)HvGetCell(Hive, ValueCell);
    if (Value == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (DataSize <= CM_KEY_VALUE_SMALL)
    {
        Value->Type = Type;
        Value->DataLength = DataSize | CM_KEY_VALUE_SPECIAL_SIZE;
        Value->Data = SmallData;
        HvReleaseCell(Hive, ValueCell);
        return STATUS_SUCCESS;
    }

    HvReleaseCell(Hive, ValueCell);

    if (DataSize > CM_KEY_VALUE_BIG &&
        Hive->Version >= HSYS_WHISTLER_BETA1)
    {
        Status = CmpSetBigValueData(Hive,
                                    StorageType,
                                    ValueCell,
                                    Data,
                                    DataSize,
                                    &DataCell);
    }
    else
    {
        Status = CmpSetValueDataNew(Hive,
                                    Data,
                                    DataSize,
                                    StorageType,
                                    ValueCell,
                                    &DataCell);
    }

    if (!NT_SUCCESS(Status)) return Status;

    Value = (PCM_KEY_VALUE)HvGetCell(Hive, ValueCell);
    if (Value == NULL)
    {
        if (DataSize > CM_KEY_VALUE_BIG &&
            Hive->Version >= HSYS_WHISTLER_BETA1)
        {
            CmpFreeBigValueData(Hive, DataCell);
        }
        else
        {
            CmpFreeValueData(Hive, DataCell, DataSize);
        }

        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Value->Type = Type;
    Value->DataLength = DataSize;
    Value->Data = DataCell;
    HvReleaseCell(Hive, ValueCell);
    return STATUS_SUCCESS;
}

/*
 * Reads a value's data wherever it lives. A value small enough to sit inside
 * its own cell is handed back from there without a copy.
 */
BOOLEAN
NTAPI
CmpReadValueData(
    _In_ PHHIVE Hive,
    _In_ PCM_KEY_VALUE Value,
    _Out_ PULONG Length,
    _Out_ PVOID *Buffer,
    _Out_ PBOOLEAN Allocated,
    _Out_ PHCELL_INDEX CellToRelease)
{
    *Buffer = NULL;
    *Allocated = FALSE;
    *CellToRelease = HCELL_NIL;

    CmpIsKeyValueSmall(Length, Value->DataLength);

    if (*Length == 0)
    {
        *Buffer = NULL;
        return TRUE;
    }

    if (CmpIsKeyValueSmall(Length, Value->DataLength))
    {
        *Buffer = &Value->Data;
        return TRUE;
    }

    if (CmpIsKeyValueBig(Hive, Value->DataLength))
    {
        return CmpGetBigValueData(Hive, Value, *Length, Buffer, Allocated);
    }

    if (Value->Data == HCELL_NIL) return FALSE;

    *Buffer = HvGetCell(Hive, Value->Data);
    if (*Buffer == NULL) return FALSE;

    *CellToRelease = Value->Data;
    return TRUE;
}
