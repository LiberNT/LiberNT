/*
 * PROJECT:     LiberNT Cache Manager
 * FILE:        ntoskrnl/cc/api/ccflush.c
 * PURPOSE:     Cache flushing and dirty-data writeback interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "ccnt.h"

static
BOOLEAN
CcPurgeSegment(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Bytes)
{
    BOOLEAN Purged;

    if (MI_ATOMIC_READ32(&Segment->TruncationViews) == 0)
        return MiSegmentPurge(Segment, Offset, Bytes);

    MiVisitSegment(Segment, Offset, Bytes, TRUE);
    Purged = MiSegmentPurgeUnmodified(Segment, Offset, Bytes);
    return (BOOLEAN)(Purged && (Offset != 0 || Bytes != 0));
}

VOID
NTAPI
CcFlushCache(
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer,
    _In_opt_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _Out_opt_ PIO_STATUS_BLOCK IoStatus)
{
    PCC_NT_MAP NtMap = CcNtReferenceMap(SectionObjectPointer);
    ULONG64 Offset = (FileOffset != NULL) ? (ULONG64)FileOffset->QuadPart : 0;
    ULONG64 Bytes = (FileOffset != NULL) ? Length : (ULONG64)-1;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Flushed = 0;

    if (NtMap != NULL)
    {
        Status = CcNtFlushMap(NtMap, Offset, Bytes, ~0u, &Flushed);

        if (NT_SUCCESS(Status))
        {
            ULONG64 Size = (ULONG64)MI_ATOMIC_READ64(&NtMap->Control->Segment->SizeInBytes);

            if (Bytes != 0)
                MiVisitSegment(NtMap->Control->Segment, Offset, (Bytes == (ULONG64)-1) ? 0 : Bytes, FALSE);
            if (Bytes != (ULONG64)-1)
                Status = MiSegmentFlush(NtMap->Control->Segment, Offset, Bytes);
            else if (Offset < Size)
                Status = MiSegmentFlush(NtMap->Control->Segment, Offset, Size - Offset);
        }

        CcNtDereferenceMap(NtMap);
    }
    else
    {
        PMI_CONTROL_AREA Control = MiReferenceDataControlArea(SectionObjectPointer);

        if (Control != NULL)
        {
            ULONG64 Size = (ULONG64)MI_ATOMIC_READ64(&Control->Segment->SizeInBytes);

            if (Bytes != 0)
                MiVisitSegment(Control->Segment, Offset, (Bytes == (ULONG64)-1) ? 0 : Bytes, FALSE);
            if (Offset < Size)
                Status = MiSegmentFlush(Control->Segment, Offset, (Bytes == (ULONG64)-1) ? Size - Offset : Bytes);

            MiDereferenceControlArea(Control);
        }
    }

    if (IoStatus != NULL)
    {
        IoStatus->Status = Status;
        IoStatus->Information = (ULONG_PTR)Flushed << PAGE_SHIFT;
    }
}

BOOLEAN
NTAPI
CcPurgeCacheSection(
    _In_ PSECTION_OBJECT_POINTERS SectionObjectPointer,
    _In_opt_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ ULONG Flags)
{
    PCC_NT_MAP NtMap = CcNtReferenceMap(SectionObjectPointer);
    PMI_CONTROL_AREA Control = (NtMap == NULL) ? MiReferenceDataControlArea(SectionObjectPointer) : NULL;
    ULONG64 Offset = (FileOffset != NULL) ? (ULONG64)FileOffset->QuadPart : 0;
    ULONG64 Bytes = (FileOffset != NULL && Length != 0) ? Length : 0;
    BOOLEAN ImageClosed;
    BOOLEAN Purged = TRUE;

    if (Bytes != 0)
    {
        ULONG64 End = ROUND_UP(Offset + Bytes, (ULONG64)PAGE_SIZE);

        Offset &= ~(ULONG64)(PAGE_SIZE - 1);
        Bytes = End - Offset;
        CC_ASSERT(Bytes != 0 && (Bytes & (PAGE_SIZE - 1)) == 0);
    }

    /* Releasing the data section may close the file and free SectionObjectPointer */
    ImageClosed = (FileOffset != NULL) || MmFlushImageSection(SectionObjectPointer, MmFlushForWrite);

    if (NtMap != NULL)
    {
        ULONG64 End = (Bytes == 0) ? (ULONG64)-1 : Offset + Bytes;

        CC_ASSERT(Control == NULL);
        if (CcBcbRangeBusy(&NtMap->Map, Offset, End))
        {
            CcNtDereferenceMap(NtMap);
            return FALSE;
        }

        CcDirtyDiscard(&NtMap->Map, Offset, (Bytes == 0) ? (ULONG64)-1 : Bytes);
        CcMapDetachViews(&NtMap->Map, Offset, (Bytes == 0) ? (ULONG64)-1 : Bytes);
        Purged = CcPurgeSegment(NtMap->Control->Segment, Offset, Bytes);
        if (Purged && Offset == 0 && Bytes == 0 && (Flags & UNINITIALIZE_CACHE_MAPS))
            NtMap->PurgeOnClose = TRUE;
        CcNtDereferenceMap(NtMap);
    }
    else if (Control != NULL)
    {
        Purged = CcPurgeSegment(Control->Segment, Offset, Bytes);
        if (Purged && Offset == 0 && Bytes == 0)
            MiSegmentDereferenceAndClose(Control->Segment);
        else
            MiDereferenceControlArea(Control);
    }

    return Purged && ImageClosed;
}
