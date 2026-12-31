/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     MmForceSectionClosedEx closes the section kinds its flags name
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/mm/nt/ntglobal.c"
#include "ntos/mm/nt/ntsection.c"
#include "ntos/mm/section/section.c"
#include "ntos/mm/vm/reset.c"
#include "ntos/mm/vad/vadtree.c"
#include <hostrt.h>

static SECTION_OBJECT_POINTERS Pointers;
static FILE_OBJECT File;

VOID MiArchPteWrite(PMI_PTE Slot, MI_PTE Value) { *Slot = Value; }
MI_PTE MiArchPteRead(PMI_PTE Slot) { return *Slot; }

static VOID CountExceeded(PMI_SYSTEM System)
{
    HOST_CHECK(System == &MiSystem);
}

static NTSTATUS UnusedRead(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    (void)Context;
    (void)Offset;
    (void)Length;
    (void)Buffer;
    HOST_CHECK(FALSE);
    return STATUS_UNSUCCESSFUL;
}

static PMI_CONTROL_AREA Create(BOOLEAN Image)
{
    MI_FILE_OPS Ops = {.Read = UnusedRead, .Release = MiControlRelease};
    MI_SEGMENT_LAYOUT Layout = {.PageCount = 1, .FileBytes = PAGE_SIZE, .Protection = MI_PROT_READONLY};
    PMI_CONTROL_AREA Control = MiAllocateControlArea(&File, Image);

    HOST_CHECK(NT_SUCCESS(MiSegmentCreate(&MiSystem, Image ? MiSegmentImage : MiSegmentDataFile, PAGE_SIZE,
                                          MI_PROT_READONLY, &Ops, Control, Image ? &Layout : NULL, Image ? 1 : 0,
                                          &Control->Segment)));
    if (Image)
        Pointers.ImageSectionObject = Control;
    else
        Pointers.DataSectionObject = Control;
    return Control;
}

static void Run(ULONG Flags, BOOLEAN ImageUnused, BOOLEAN DataUnused)
{
    BOOLEAN CloseImage = (Flags & MM_FORCE_CLOSED_IMAGE) != 0, CloseData = (Flags & MM_FORCE_CLOSED_DATA) != 0;
    BOOLEAN Later = (Flags & MM_FORCE_CLOSED_LATER_OK) != 0;
    PMI_CONTROL_AREA Image = Create(TRUE), Data = Create(FALSE);
    PMI_SEGMENT ImageSegment = Image->Segment, DataSegment = Data->Segment;
    BOOLEAN Closed;

    if (ImageUnused)
        MiSegmentDereference(ImageSegment);
    if (DataUnused)
        MiSegmentDereference(DataSegment);
    HOST_CHECK(MiSystem.UnusedSegmentCount == (ULONG)ImageUnused + DataUnused);

    Closed = MmForceSectionClosedEx(&Pointers, Flags);
    HOST_CHECK_MSG(Closed == ((!CloseImage || ImageUnused) && (!CloseData || DataUnused)),
                   "flags %#x, image unused %u, data unused %u: closed %u", Flags, ImageUnused, DataUnused, Closed);
    HOST_CHECK(Pointers.ImageSectionObject == (CloseImage && ImageUnused ? NULL : Image));
    HOST_CHECK(Pointers.DataSectionObject == (CloseData && DataUnused ? NULL : Data));
    if (!ImageUnused)
    {
        HOST_CHECK(ImageSegment->ReferenceCount == 1 && ImageSegment->CloseWhenUnused == (CloseImage && Later));
        MiSegmentDereference(ImageSegment);
        HOST_CHECK((Pointers.ImageSectionObject == NULL) == (CloseImage && Later));
    }
    if (!DataUnused)
    {
        HOST_CHECK(DataSegment->ReferenceCount == 1 && DataSegment->CloseWhenUnused == (CloseData && Later));
        MiSegmentDereference(DataSegment);
        HOST_CHECK((Pointers.DataSectionObject == NULL) == (CloseData && Later));
    }

    HOST_CHECK(MmForceSectionClosedEx(&Pointers, MM_FORCE_CLOSED_DATA | MM_FORCE_CLOSED_IMAGE));
    HOST_CHECK(Pointers.ImageSectionObject == NULL && Pointers.DataSectionObject == NULL);
    HOST_CHECK(MiSystem.UnusedSegmentCount == 0 && IsListEmpty(&MiSystem.SegmentList));
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    static const ULONG Kinds[] = {MM_FORCE_CLOSED_DATA, MM_FORCE_CLOSED_IMAGE, MM_FORCE_CLOSED_DATA | MM_FORCE_CLOSED_IMAGE};
    ULONG Kind, Unused;

    MiPoolReady = TRUE;
    MI_SPIN_INIT(&MiSystem.SegmentListLock);
    InitializeListHead(&MiSystem.SegmentList);
    InitializeListHead(&MiSystem.UnusedSegmentList);
    for (Kind = 0; Kind < RTL_NUMBER_OF(MiSystem.SegmentChunkHash); Kind++)
        InitializeListHead(&MiSystem.SegmentChunkHash[Kind]);
    MiSystem.UnusedSegmentLimit = 16;
    MiSystem.UnusedSegmentsExceeded = CountExceeded;
    File.SectionObjectPointer = &Pointers;
    for (Kind = 0; Kind < RTL_NUMBER_OF(MiControlLocks); Kind++)
        MI_RW_INIT(&MiControlLocks[Kind]);

    for (Kind = 0; Kind < RTL_NUMBER_OF(Kinds); Kind++)
    {
        for (Unused = 0; Unused < 4; Unused++)
        {
            Run(Kinds[Kind], (Unused & 1) != 0, (Unused & 2) != 0);
            Run(Kinds[Kind] | MM_FORCE_CLOSED_LATER_OK, (Unused & 1) != 0, (Unused & 2) != 0);
        }
    }
    return HOST_CHECK_DONE();
}
