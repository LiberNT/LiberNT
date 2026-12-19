/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Image base relocations applied when a page is read
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mmharness.h"

#define FIXUP_PAGES      40
#define FIXUP_IMAGE      (FIXUP_PAGES * PAGE_SIZE)
#define FIXUP_TEXT       1
#define FIXUP_TEXT_PAGES 20
#define FIXUP_DATA       21
#define FIXUP_DATA_PAGES 8
#define FIXUP_RELOC      29
#define FIXUP_RELOC_PAGES 10
#define FIXUP_GAP        39
#define FIXUP_TEXT_RAW   0x400ULL
#define FIXUP_DATA_RAW   (FIXUP_TEXT_RAW + FIXUP_TEXT_PAGES * PAGE_SIZE)
#define FIXUP_DATA_BYTES (5 * PAGE_SIZE + 0x200)
#define FIXUP_RELOC_RAW  (FIXUP_DATA_RAW + 6 * PAGE_SIZE)
#define FIXUP_BASE_FIELD 0xF0
#define FIXUP_TYPES      ((1 << MI_FIXUP_ABSOLUTE) | (1 << MI_FIXUP_HIGHLOW) | (1 << MI_FIXUP_DIR64) | \
                          (1 << MI_FIXUP_THUMB_MOV32))
#define FIXUP_OLD_TYPES  ((1 << MI_FIXUP_HIGH) | (1 << MI_FIXUP_LOW) | (1 << MI_FIXUP_HIGHADJ))
#define FIXUP_DELTA      0x00007FF6A1230000ULL
#define FIXUP_NEW_BASE   0x00007FF7E1230000ULL

typedef struct _FIXUP_WORLD
{
    TEST_FILE File;
    ULONG Clusters;
    BOOLEAN FailClusters;
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Image;
    UCHAR Expected[FIXUP_IMAGE];
    UCHAR Used[FIXUP_IMAGE];
    UCHAR Table[FIXUP_RELOC_PAGES * PAGE_SIZE];
    ULONG Length;
} FIXUP_WORLD;

static FIXUP_WORLD Fw;

static NTSTATUS
FixupReadPages(PVOID Context, ULONG64 Offset, const ULONG *Frames, ULONG Count, PULONG Transferred)
{
    FIXUP_WORLD *Test = CONTAINING_RECORD(Context, FIXUP_WORLD, File);
    ULONG i;

    *Transferred = 0;
    if (Test->FailClusters)
        return STATUS_UNEXPECTED_IO_ERROR;
    CHECK(Offset + (ULONG64)Count * PAGE_SIZE <= Test->File.Size);
    for (i = 0; i < Count; i++)
    {
        PVOID Mapping = MiArchMapFrame(Frames[i]);

        memcpy(Mapping, Test->File.Data + Offset + i * PAGE_SIZE, PAGE_SIZE);
        MiArchUnmapFrame(Mapping);
    }
    Test->Clusters++;
    *Transferred = Count * PAGE_SIZE;
    return STATUS_SUCCESS;
}

static void
FixupFlatten(void)
{
    memset(Fw.Expected, 0, sizeof(Fw.Expected));
    memcpy(Fw.Expected, Fw.File.Data, 0x400);
    memcpy(Fw.Expected + FIXUP_TEXT * PAGE_SIZE, Fw.File.Data + FIXUP_TEXT_RAW, FIXUP_TEXT_PAGES * PAGE_SIZE);
    memcpy(Fw.Expected + FIXUP_DATA * PAGE_SIZE, Fw.File.Data + FIXUP_DATA_RAW, FIXUP_DATA_BYTES);
    memcpy(Fw.Expected + FIXUP_RELOC * PAGE_SIZE, Fw.File.Data + FIXUP_RELOC_RAW, FIXUP_RELOC_PAGES * PAGE_SIZE);
}

static void
FixupStart(BOOLEAN Cluster)
{
    static MI_SEGMENT_LAYOUT Layout[] =
    {
        { 0, 1, 0, 0x400, MI_PROT_READONLY },
        { FIXUP_TEXT, FIXUP_TEXT_PAGES, FIXUP_TEXT_RAW, FIXUP_TEXT_PAGES * PAGE_SIZE, MI_PROT_EXECUTE_READ },
        { FIXUP_DATA, FIXUP_DATA_PAGES, FIXUP_DATA_RAW, FIXUP_DATA_BYTES, MI_PROT_READWRITE },
        { FIXUP_RELOC, FIXUP_RELOC_PAGES, FIXUP_RELOC_RAW, FIXUP_RELOC_PAGES * PAGE_SIZE, MI_PROT_READONLY },
    };
    MI_FILE_OPS Ops = TestFileOps;

    memset(&Fw, 0, sizeof(Fw));
    if (Cluster)
        Ops.ReadPages = FixupReadPages;
    WorldCreate(&Fw.World, 512, 1, 100000);
    WorldAttachPageFile(&Fw.World, 128);
    FileCreate(&Fw.File, FIXUP_RELOC_RAW + FIXUP_RELOC_PAGES * PAGE_SIZE);
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&Fw.World.System, &Fw.Space)));
    WorldAttach(&Fw.World, 0, &Fw.Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&Fw.World.System, MiSegmentImage, FIXUP_IMAGE, MI_PROT_EXECUTE_READ, &Ops,
                                     &Fw.File, Layout, RTL_NUMBER_OF(Layout), &Fw.Image)));
}

static void
FixupFinish(void)
{
    MiSegmentDereference(Fw.Image);
    MiCleanAddressSpace(&Fw.Space);
    WorldAttach(&Fw.World, 0, NULL);
    MiAddressSpaceDestroy(&Fw.Space);
    CHECK(MI_ATOMIC_READ64(&Fw.World.System.CommittedPages) == 0);
    CHECK(Fw.World.Paging.PageFile.SlotsInUse == 0);
    CHECK(Fw.File.Writes == 0);
    WorldExpectClean(&Fw.World, 512);
    FileDestroy(&Fw.File);
    WorldDestroy(&Fw.World);
}

static void
FixupSeal(void)
{
    CHECK(Fw.Length <= sizeof(Fw.Table));
    memcpy(Fw.File.Data + FIXUP_RELOC_RAW, Fw.Table, Fw.Length);
    FixupFlatten();
}

static ULONG
FixupBlock(ULONG Rva, const USHORT *Entries, ULONG Count)
{
    ULONG Header[2] = { Rva, (ULONG)(sizeof(Header) + Count * sizeof(USHORT)) };
    ULONG Start = Fw.Length;

    MI_ASSERT(Fw.Length + Header[1] <= sizeof(Fw.Table));
    memcpy(Fw.Table + Fw.Length, Header, sizeof(Header));
    memcpy(Fw.Table + Fw.Length + sizeof(Header), Entries, Count * sizeof(USHORT));
    Fw.Length += Header[1];
    return Start;
}

static NTSTATUS
FixupCreate(ULONG Length, ULONG Types, PMI_IMAGE_FIXUPS *Fixups)
{
    return MiCreateImageFixups(Fw.Image, FIXUP_RELOC * PAGE_SIZE, Length, Types, Fixups);
}

static void
FixupRelocate(ULONG Types)
{
    PMI_IMAGE_FIXUPS Fixups;

    CHECK(NT_SUCCESS(FixupCreate(Fw.Length, Types, &Fixups)));
    CHECK(NT_SUCCESS(MiRelocateImageSegment(Fw.Image, Fixups, FIXUP_DELTA, FIXUP_NEW_BASE, FIXUP_BASE_FIELD,
                                            sizeof(ULONG64))));
    *(ULONG64 *)(Fw.Expected + FIXUP_BASE_FIELD) = FIXUP_NEW_BASE;
}

static void
FixupAdd(ULONG Rva, ULONG Bytes, ULONG64 Value)
{
    ULONG64 Old = 0;

    memcpy(&Old, Fw.Expected + Rva, Bytes);
    Old += Value;
    memcpy(Fw.Expected + Rva, &Old, Bytes);
}

static void
FixupEvict(void)
{
    ULONG *Held = malloc(1024 * sizeof(*Held));
    ULONG Frame, Count = 0;

    MiTrimAddressSpace(&Fw.Space, 1000, TRUE);
    MiWriteModifiedPages(&Fw.World.System, 1000);
    while ((Frame = MiPfnAllocatePage(&Fw.World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
    {
        MI_ASSERT(Count < 1024);
        Held[Count++] = Frame;
    }
    CHECK(MiPfnListCount(&Fw.World.System.Pfn, MiPageStandby) == 0);
    while (Count != 0)
        MiPfnShareDecrement(&Fw.World.System.Pfn, Held[--Count], TRUE);
    free(Held);
}

static void
FixupMap(ULONG64 *Base)
{
    ULONG64 Size = 0;

    *Base = 0;
    CHECK(NT_SUCCESS(MiMapView(&Fw.Space, Fw.Image, Base, 0, &Size, MI_PROT_READONLY, 0)));
}

static void
FixupComparePage(ULONG64 Base, ULONG Page)
{
    UCHAR Buffer[PAGE_SIZE];

    CHECK(NT_SUCCESS(UserRead(&Fw.World, 0, Base + Page * PAGE_SIZE, Buffer, sizeof(Buffer))));
    CHECK(memcmp(Buffer, Fw.Expected + Page * PAGE_SIZE, PAGE_SIZE) == 0);
}

static void
FixupCompareAll(ULONG64 Base)
{
    ULONG Page;

    for (Page = 0; Page < FIXUP_GAP; Page++)
        FixupComparePage(Base, Page);
}

static void
FixupNothingReadAhead(BOOLEAN Cluster)
{
    USHORT Entries[64];
    ULONG64 Base;
    LONG64 Read;
    ULONG Page, i;

    FixupStart(Cluster);
    for (Page = FIXUP_TEXT; Page < FIXUP_TEXT + FIXUP_TEXT_PAGES; Page++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Entries); i++)
            Entries[i] = (USHORT)((MI_FIXUP_DIR64 << 12) | (i * 64));
        FixupBlock(Page * PAGE_SIZE, Entries, RTL_NUMBER_OF(Entries));
    }
    FixupSeal();
    for (Page = FIXUP_TEXT; Page < FIXUP_TEXT + FIXUP_TEXT_PAGES; Page++)
        for (i = 0; i < RTL_NUMBER_OF(Entries); i++)
            FixupAdd(Page * PAGE_SIZE + i * 64, 8, FIXUP_DELTA);
    FixupRelocate(FIXUP_TYPES);
    Read = MI_ATOMIC_READ64(&Fw.Image->PagesRead);
    CHECK(Read == (LONG64)((Fw.Length + PAGE_SIZE - 1) >> PAGE_SHIFT));
    CHECK(Fw.Image->CommitCharge == 0);
    CHECK(MI_ATOMIC_READ64(&Fw.World.System.CommittedPages) == 0);
    CHECK(!MiSegmentIsResident(Fw.Image, FIXUP_TEXT * PAGE_SIZE, PAGE_SIZE));
    FixupMap(&Base);
    FixupComparePage(Base, FIXUP_TEXT + 3);
    CHECK(MI_ATOMIC_READ64(&Fw.Image->PagesRead) - Read <= MI_MAX_FILE_IO_PAGES);
    CHECK(Cluster ? Fw.Clusters != 0 : MI_ATOMIC_READ64(&Fw.Image->PagesRead) - Read == 1);
    FixupCompareAll(Base);
    CHECK(Fw.Image->CommitCharge == 0);
    Read = MI_ATOMIC_READ64(&Fw.Image->PagesRead);
    FixupEvict();
    FixupCompareAll(Base);
    CHECK(MI_ATOMIC_READ64(&Fw.Image->PagesRead) > Read);
    CHECK(Fw.World.Paging.PageFile.SlotsInUse == 0);
    CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
    FixupFinish();
}

static void
FixupSharedCopy(void)
{
    USHORT Entry = (USHORT)((MI_FIXUP_DIR64 << 12) | 0x40);
    MI_ADDRESS_SPACE Other;
    ULONG64 Base, Second, Size = 0;
    NTSTATUS Status;

    FixupStart(TRUE);
    FixupBlock(FIXUP_DATA * PAGE_SIZE, &Entry, 1);
    FixupSeal();
    FixupAdd(FIXUP_DATA * PAGE_SIZE + 0x40, 8, FIXUP_DELTA);
    FixupRelocate(FIXUP_TYPES);
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&Fw.World.System, &Other)));
    FixupMap(&Base);
    Second = 0;
    CHECK(NT_SUCCESS(MiMapView(&Other, Fw.Image, &Second, 0, &Size, MI_PROT_READONLY, 0)));
    CHECK(NT_SUCCESS(UserWrite64(&Fw.World, 0, Base + FIXUP_DATA * PAGE_SIZE + 0x40, 0x1234)));
    FixupEvict();
    CHECK(UserRead64(&Fw.World, 0, Base + FIXUP_DATA * PAGE_SIZE + 0x40, &Status) == 0x1234);
    CHECK(NT_SUCCESS(Status));
    WorldAttach(&Fw.World, 0, &Other);
    FixupComparePage(Second, FIXUP_DATA);
    MiCleanAddressSpace(&Other);
    WorldAttach(&Fw.World, 0, &Fw.Space);
    MiAddressSpaceDestroy(&Other);
    CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
    FixupFinish();
}

static void
FixupDetached(BOOLEAN Cluster)
{
    USHORT Entries[] = { (MI_FIXUP_DIR64 << 12) | 0x40, (MI_FIXUP_DIR64 << 12) | 0xFFC };
    LONG64 Read;
    ULONG64 Base;
    ULONG Round;

    FixupStart(Cluster);
    FixupBlock((FIXUP_TEXT + 2) * PAGE_SIZE, Entries, RTL_NUMBER_OF(Entries));
    FixupBlock((FIXUP_DATA + 1) * PAGE_SIZE, Entries, RTL_NUMBER_OF(Entries));
    FixupSeal();
    FixupAdd((FIXUP_TEXT + 2) * PAGE_SIZE + 0x40, 8, FIXUP_DELTA);
    FixupAdd((FIXUP_TEXT + 2) * PAGE_SIZE + 0xFFC, 8, FIXUP_DELTA);
    FixupAdd((FIXUP_DATA + 1) * PAGE_SIZE + 0x40, 8, FIXUP_DELTA);
    FixupAdd((FIXUP_DATA + 1) * PAGE_SIZE + 0xFFC, 8, FIXUP_DELTA);
    FixupRelocate(FIXUP_TYPES);

    CHECK(Fw.Image->CommitCharge == 0);
    CHECK(NT_SUCCESS(MiDetachImageFromFile(Fw.Image)));
    CHECK(Fw.Image->CommitCharge == FIXUP_PAGES);
    CHECK(MI_ATOMIC_READ64(&Fw.World.System.CommittedPages) == FIXUP_PAGES);
    CHECK(NT_SUCCESS(MiDetachImageFromFile(Fw.Image)));
    CHECK(Fw.Image->CommitCharge == FIXUP_PAGES);

    memset(Fw.File.Data, 0xC3, (size_t)Fw.File.Size);
    Fw.File.FailReads = TRUE;
    Fw.FailClusters = TRUE;
    Read = MI_ATOMIC_READ64(&Fw.Image->PagesRead);
    FixupMap(&Base);
    CHECK(MiDetachImageFromFile(Fw.Image) == STATUS_CONFLICTING_ADDRESSES);
    for (Round = 0; Round < 3; Round++)
    {
        FixupCompareAll(Base);
        FixupEvict();
    }
    CHECK(Fw.World.Paging.PageFile.SlotsInUse != 0);
    CHECK(MI_ATOMIC_READ64(&Fw.Image->PagesRead) == Read);
    CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
    FixupFinish();
}

static void
FixupDetachFails(void)
{
    LONG64 Taken;

    FixupStart(TRUE);
    Fw.FailClusters = TRUE;
    Fw.File.FailReads = TRUE;
    CHECK(MiDetachImageFromFile(Fw.Image) == STATUS_IN_PAGE_ERROR);
    Fw.File.FailReads = FALSE;
    Fw.FailClusters = FALSE;
    FixupFinish();

    FixupStart(TRUE);
    Taken = MI_ATOMIC_READ64(&Fw.World.System.CommitLimit) - FIXUP_PAGES + 1;
    CHECK(MiChargeSystemCommit(&Fw.World.System, Taken, TRUE));
    CHECK(MiDetachImageFromFile(Fw.Image) == STATUS_COMMITMENT_LIMIT);
    CHECK(Fw.Image->CommitCharge == 0);
    CHECK(Fw.Image->PagesRead == 0);
    MI_ATOMIC_ADD64(&Fw.World.System.CommittedPages, -Taken);
    FixupFinish();
}

#define BLOCK(Page, Size) (USHORT)((Page) << PAGE_SHIFT), (USHORT)((Page) >> 4), (USHORT)(Size), 0
#define ENTRY(Type, Offset) (USHORT)(((Type) << 12) | (Offset))
#define D64(Offset) ENTRY(MI_FIXUP_DIR64, Offset)

static void
FixupInvalidTables(void)
{
    static const struct
    {
        NTSTATUS Status;
        ULONG Length;
        USHORT Table[14];
    } Cases[] =
    {
        { STATUS_SUCCESS, 10, { BLOCK(1, 10), D64(0x10) } },
        { STATUS_SUCCESS, 8, { BLOCK(1, 8) } },
        { STATUS_SUCCESS, 8, { BLOCK(1, 12) } },
        { STATUS_SUCCESS, 20, { BLOCK(1, 12), D64(0x10), 0 } },
        { STATUS_SUCCESS, 18, { BLOCK(1, 10), D64(0x10), 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF } },
        { STATUS_SUCCESS, 24, { BLOCK(1, 14), D64(0x10), 0, 0, BLOCK(2, 10), D64(0x10) } },
        { STATUS_SUCCESS, 12, { BLOCK(1, 12), D64(0x10), D64(0x14) } },
        { STATUS_SUCCESS, 12, { BLOCK(1, 12), D64(0x100), D64(0x10) } },
        { STATUS_SUCCESS, 12, { BLOCK(0, 12), 0, 0 } },
        { STATUS_SUCCESS, 12, { BLOCK(FIXUP_GAP - 1, 12), D64(0xFF8), 0 } },
        { STATUS_NOT_SUPPORTED, 12, { BLOCK(0, 12), D64(0x800), 0 } },
        { STATUS_NOT_SUPPORTED, 12, { BLOCK(1, 12), ENTRY(MI_FIXUP_HIGH, 0), 0 } },
        { STATUS_NOT_SUPPORTED, 12, { BLOCK(1, 12), ENTRY(MI_FIXUP_LOW, 0), 0 } },
        { STATUS_NOT_SUPPORTED, 12, { BLOCK(1, 12), ENTRY(MI_FIXUP_HIGHADJ, 0), 0 } },
        { STATUS_NOT_SUPPORTED, 12, { BLOCK(1, 12), ENTRY(5, 0), 0 } },
        { STATUS_NOT_SUPPORTED, 12, { BLOCK(1, 12), D64(0x10), ENTRY(6, 0) } },
        { STATUS_NOT_SUPPORTED, 24, { BLOCK(1, 12), ENTRY(6, 0), 0, BLOCK(1, 12), 0, 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 24, { BLOCK(3, 12), D64(0x10), 0, BLOCK(1, 12), D64(0x10), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 24, { BLOCK(1, 12), D64(0x10), 0, BLOCK(1, 12), D64(0x20), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 12, { 0x2800, 0, 12, 0, D64(0x10), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 18, { BLOCK(1, 8), BLOCK(2, 10), D64(0x10) } },
        { STATUS_INVALID_IMAGE_FORMAT, 12, { BLOCK(1, 0), D64(0x10), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 12, { BLOCK(1, 11), D64(0x10), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 12, { BLOCK(1, 16), D64(0x10), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 4, { BLOCK(1, 12), D64(0x10), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 14, { BLOCK(1, 12), D64(0x10), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 24, { BLOCK(1, 12), D64(0x10), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 12, { BLOCK(FIXUP_PAGES, 12), 0, 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 12, { BLOCK(FIXUP_GAP, 12), D64(0x10), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 12, { BLOCK(FIXUP_GAP - 1, 12), D64(0xFFC), 0 } },
        { STATUS_INVALID_IMAGE_FORMAT, 12, { BLOCK(1, 12), D64(0xFFA), D64(0xFFD) } },
        { STATUS_INVALID_IMAGE_FORMAT, 12, { BLOCK(1, 12), D64(0xFFD), D64(0xFFD) } },
        { STATUS_SUCCESS, 12, { BLOCK(1, 12), D64(0xFF8), D64(0xFFD) } },
        { STATUS_INVALID_IMAGE_FORMAT, 24, { BLOCK(1, 12), D64(0xFFD), 0, BLOCK(2, 12), D64(0), 0 } },
    };
    PMI_IMAGE_FIXUPS Fixups;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        NTSTATUS Status;

        FixupStart(TRUE);
        memcpy(Fw.Table, Cases[i].Table, sizeof(Cases[i].Table));
        Fw.Length = 64;
        FixupSeal();
        Status = FixupCreate(Cases[i].Length, FIXUP_TYPES, &Fixups);
        CHECK(Status == Cases[i].Status);
        if (Status != Cases[i].Status)
            fprintf(stderr, "table %u: 0x%x\n", i, (unsigned)Status);
        CHECK(NT_SUCCESS(Status) == (Fixups != NULL));
        if (Fixups != NULL)
            MiDeleteImageFixups(Fixups);
        CHECK(Fw.Image->Fixups == NULL && Fw.Image->CommitCharge == 0);
        FixupFinish();
    }

    FixupStart(TRUE);
    CHECK(MiCreateImageFixups(Fw.Image, FIXUP_GAP * PAGE_SIZE, 10, FIXUP_TYPES, &Fixups) == STATUS_INVALID_IMAGE_FORMAT);
    CHECK(MiCreateImageFixups(Fw.Image, FIXUP_IMAGE, 1, FIXUP_TYPES, &Fixups) == STATUS_INVALID_IMAGE_FORMAT);
    CHECK(MiCreateImageFixups(Fw.Image, FIXUP_IMAGE + 1, 0, FIXUP_TYPES, &Fixups) == STATUS_SUCCESS);
    MiDeleteImageFixups(Fixups);
    FixupFinish();
}

static void
FixupAllocationFailures(void)
{
    USHORT Entries[3] = { MI_FIXUP_DIR64 << 12, (USHORT)((MI_FIXUP_DIR64 << 12) | 0xFFC), 0 };
    SIZE_T Sizes[4];
    PMI_IMAGE_FIXUPS Fixups;
    ULONG i;

    FixupStart(FALSE);
    FixupBlock(FIXUP_TEXT * PAGE_SIZE, Entries, RTL_NUMBER_OF(Entries));
    FixupSeal();
    Sizes[0] = sizeof(MI_IMAGE_FIXUPS);
    Sizes[1] = Fw.Length;
    Sizes[2] = FIXUP_PAGES * sizeof(ULONG);
    Sizes[3] = FIXUP_PAGES;
    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        MiHostFailAllocationSize = Sizes[i];
        CHECK(FixupCreate(Fw.Length, FIXUP_TYPES, &Fixups) == STATUS_INSUFFICIENT_RESOURCES);
        CHECK(Fixups == NULL && MiHostFailAllocationSize == 0);
    }
    Fw.File.FailReads = TRUE;
    FixupEvict();
    CHECK(FixupCreate(Fw.Length, FIXUP_TYPES, &Fixups) == STATUS_IN_PAGE_ERROR);
    Fw.File.FailReads = FALSE;
    CHECK(NT_SUCCESS(FixupCreate(Fw.Length, FIXUP_TYPES, &Fixups)));
    MiDeleteImageFixups(Fixups);
    FixupFinish();
}

static void
FixupBeforeCrossing(void)
{
    static const USHORT Entries[2][2] = { { D64(0xFF8), D64(0xFFD) }, { D64(0xFFD), D64(0xFF8) } };
    UCHAR Crossing[8];
    ULONG64 Base, Value;
    ULONG Order;

    for (Order = 0; Order < 2; Order++)
    {
        FixupStart((BOOLEAN)Order);
        FixupBlock(2 * PAGE_SIZE, Entries[Order], 2);
        FixupSeal();
        memcpy(&Value, Fw.Expected + 0x2FFD, sizeof(Value));
        Value += FIXUP_DELTA;
        memcpy(Crossing, &Value, sizeof(Value));
        FixupAdd(0x2FF8, 8, FIXUP_DELTA);
        memcpy(Fw.Expected + 0x2FFD, Crossing, sizeof(Crossing));
        FixupRelocate(FIXUP_TYPES);
        FixupMap(&Base);
        FixupCompareAll(Base);
        FixupEvict();
        FixupCompareAll(Base);
        CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
        FixupFinish();
    }
}

static void
FixupReadFailures(void)
{
    USHORT Entries[2] = { (USHORT)((MI_FIXUP_DIR64 << 12) | 0x10), (USHORT)((MI_FIXUP_DIR64 << 12) | 0xFFD) };
    ULONG64 Base;
    NTSTATUS Status;
    ULONG Page;

    FixupStart(TRUE);
    for (Page = FIXUP_TEXT; Page < FIXUP_TEXT + FIXUP_TEXT_PAGES; Page++)
        FixupBlock(Page * PAGE_SIZE, Entries, RTL_NUMBER_OF(Entries));
    FixupSeal();
    for (Page = FIXUP_TEXT; Page < FIXUP_TEXT + FIXUP_TEXT_PAGES; Page++)
    {
        FixupAdd(Page * PAGE_SIZE + 0x10, 8, FIXUP_DELTA);
        FixupAdd(Page * PAGE_SIZE + 0xFFD, 8, FIXUP_DELTA);
    }
    FixupRelocate(FIXUP_TYPES);
    FixupMap(&Base);
    Fw.File.FailReads = TRUE;
    UserRead64(&Fw.World, 0, Base + (FIXUP_TEXT + 4) * PAGE_SIZE, &Status);
    CHECK(Status == STATUS_IN_PAGE_ERROR);
    CHECK(!MiSegmentIsResident(Fw.Image, (FIXUP_TEXT + 4) * PAGE_SIZE, PAGE_SIZE));
    Fw.File.FailReads = FALSE;
    Fw.FailClusters = TRUE;
    FixupComparePage(Base, FIXUP_TEXT + 4);
    CHECK(Fw.Clusters == 0);
    Fw.FailClusters = FALSE;
    FixupCompareAll(Base);
    CHECK(Fw.Clusters != 0);
    CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
    FixupFinish();
}

static void
FixupPrivateHeader(void)
{
    USHORT Entries[2] = { (USHORT)((MI_FIXUP_HIGHLOW << 12) | 0x200), (USHORT)((MI_FIXUP_DIR64 << 12) | 0xFFC) };
    PUCHAR Pages[FIXUP_PAGES] = { NULL };
    ULONG64 Base;
    ULONG Out;

    for (Out = 0; Out < 2; Out++)
    {
        FixupStart(TRUE);
        FixupBlock(PAGE_SIZE, Entries, RTL_NUMBER_OF(Entries));
        FixupSeal();
        Pages[1] = malloc(PAGE_SIZE);
        memset(Pages[1], 0xF7, PAGE_SIZE);
        memcpy(Fw.Expected + PAGE_SIZE, Pages[1], PAGE_SIZE);
        CHECK(NT_SUCCESS(MiReplaceImagePages(Fw.Image, Pages, FIXUP_PAGES)));
        free(Pages[1]);
        if (Out)
        {
            FixupEvict();
            CHECK(Fw.World.Paging.PageFile.SlotsInUse == 1);
        }
        FixupAdd(0x1200, 4, FIXUP_DELTA);
        FixupAdd(0x1FFC, 8, FIXUP_DELTA);
        FixupRelocate(FIXUP_TYPES);
        CHECK(Fw.Image->CommitCharge == 1);
        FixupMap(&Base);
        FixupComparePage(Base, 1);
        FixupComparePage(Base, 2);
        FixupEvict();
        CHECK(Fw.World.Paging.PageFile.SlotsInUse == 1);
        FixupCompareAll(Base);
        CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
        FixupFinish();
    }
}

static void
FixupZeroPages(void)
{
    static const USHORT Last[] = { D64(0xFFD), D64(0x300) };
    static const USHORT Zero[] = { D64(0x10), D64(0xFFD) };
    UCHAR Saved[PAGE_SIZE];
    ULONG64 Base;
    ULONG Resident;

    for (Resident = 0; Resident < 2; Resident++)
    {
        FixupStart(TRUE);
        FixupBlock((FIXUP_DATA + 5) * PAGE_SIZE, Last, RTL_NUMBER_OF(Last));
        FixupBlock((FIXUP_RELOC - 1) * PAGE_SIZE, Zero, RTL_NUMBER_OF(Zero));
        FixupSeal();
        if (Resident)
            CHECK(NT_SUCCESS(MiSegmentMakeResident(Fw.Image, 0, FIXUP_GAP * PAGE_SIZE)));
        FixupAdd((FIXUP_DATA + 5) * PAGE_SIZE + 0x300, 8, FIXUP_DELTA);
        memcpy(Saved, Fw.Expected + (FIXUP_DATA + 6) * PAGE_SIZE, PAGE_SIZE);
        FixupAdd((FIXUP_DATA + 5) * PAGE_SIZE + 0xFFD, 8, FIXUP_DELTA);
        memcpy(Fw.Expected + (FIXUP_DATA + 6) * PAGE_SIZE, Saved, PAGE_SIZE);
        memcpy(Saved, Fw.Expected + (FIXUP_RELOC - 1) * PAGE_SIZE, PAGE_SIZE);
        FixupAdd((FIXUP_RELOC - 1) * PAGE_SIZE + 0xFFD, 8, FIXUP_DELTA);
        memcpy(Fw.Expected + (FIXUP_RELOC - 1) * PAGE_SIZE, Saved, PAGE_SIZE);
        FixupRelocate(FIXUP_TYPES);
        FixupMap(&Base);
        FixupCompareAll(Base);
        FixupEvict();
        FixupCompareAll(Base);
        CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
        FixupFinish();
    }
}

static void
FixupRefusals(void)
{
    PMI_IMAGE_FIXUPS Fixups, Again;
    ULONG64 Base;

    FixupStart(TRUE);
    FixupSeal();
    CHECK(NT_SUCCESS(FixupCreate(0, FIXUP_TYPES, &Fixups)));
    CHECK(NT_SUCCESS(FixupCreate(0, FIXUP_TYPES, &Again)));
    CHECK(MiRelocateImageSegment(Fw.Image, Fixups, 0, 0, FIXUP_IMAGE - 4, 8) == STATUS_INVALID_PARAMETER);
    FixupMap(&Base);
    CHECK(MiRelocateImageSegment(Fw.Image, Fixups, 0, 0, FIXUP_BASE_FIELD, 8) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
    CHECK(NT_SUCCESS(MiRelocateImageSegment(Fw.Image, Fixups, FIXUP_DELTA, FIXUP_NEW_BASE, PAGE_SIZE - 3, 8)));
    CHECK(MiRelocateImageSegment(Fw.Image, Again, 0, 0, FIXUP_BASE_FIELD, 8) == STATUS_CONFLICTING_ADDRESSES);
    MiDeleteImageFixups(Again);
    memcpy(Fw.Expected + PAGE_SIZE - 3, &(ULONG64){ FIXUP_NEW_BASE }, sizeof(ULONG64));
    FixupMap(&Base);
    FixupCompareAll(Base);
    CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
    FixupFinish();
}

static ULONG64
FixupMov32(ULONG Value, ULONG Register)
{
    ULONG Low = Value & 0xFFFF, High = Value >> 16;
    USHORT Half[4];
    ULONG64 Pair;

    Half[0] = (USHORT)(0xF240 | (((Low >> 11) & 1) << 10) | (Low >> 12));
    Half[1] = (USHORT)((((Low >> 8) & 7) << 12) | (Register << 8) | (Low & 0xFF));
    Half[2] = (USHORT)(0xF2C0 | (((High >> 11) & 1) << 10) | (High >> 12));
    Half[3] = (USHORT)((((High >> 8) & 7) << 12) | (Register << 8) | (High & 0xFF));
    memcpy(&Pair, Half, sizeof(Pair));
    return Pair;
}

static PUCHAR
FixupFileByte(ULONG Rva)
{
    ULONG Page = Rva >> PAGE_SHIFT;

    if (Page >= FIXUP_TEXT && Page < FIXUP_DATA)
        return Fw.File.Data + FIXUP_TEXT_RAW + (Rva - FIXUP_TEXT * PAGE_SIZE);
    if (Page >= FIXUP_DATA && Rva < FIXUP_DATA * PAGE_SIZE + FIXUP_DATA_BYTES)
        return Fw.File.Data + FIXUP_DATA_RAW + (Rva - FIXUP_DATA * PAGE_SIZE);
    return NULL;
}

static BOOLEAN
FixupClaim(ULONG Rva, ULONG Bytes)
{
    ULONG i;

    for (i = 0; i < Bytes; i++)
        if (Fw.Used[Rva + i])
            return FALSE;
    memset(Fw.Used + Rva, 1, Bytes);
    return TRUE;
}

static void
FixupRandomImage(ULONG64 Seed)
{
    static const UCHAR Types[] = { MI_FIXUP_HIGH, MI_FIXUP_LOW, MI_FIXUP_HIGHLOW, MI_FIXUP_HIGHADJ,
                                   MI_FIXUP_THUMB_MOV32, MI_FIXUP_DIR64, MI_FIXUP_DIR64 };
    static const UCHAR Widths[] = { 2, 2, 4, 2, 8, 8, 8 };
    struct { ULONG Rva; ULONG Value; SHORT Adjust; UCHAR Type; UCHAR Bytes; } Fix[FIXUP_PAGES * 80];
    ULONG Count = 0, Page, i;
    ULONG64 State = Seed * 0x9E3779B97F4A7C15ULL + 1, Base;

    FixupStart((BOOLEAN)(Seed & 1));
    for (Page = FIXUP_TEXT; Page < FIXUP_DATA + 5; Page++)
    {
        ULONG BlockRva = Page * PAGE_SIZE;
        USHORT Entries[2 * 80];
        ULONG Number = 0, Wanted = (ULONG)(Rng(&State) % 80);

        if (Wanted < 4)
            continue;
        while (Wanted-- != 0)
        {
            ULONG Pick = (ULONG)(Rng(&State) % RTL_NUMBER_OF(Types));
            ULONG Offset = (ULONG)(Rng(&State) & 0xFFF);
            ULONG Rva;

            if ((Rng(&State) & 15) == 0)
                Offset = PAGE_SIZE - (ULONG)(Rng(&State) % 7) - 1;
            Rva = BlockRva + Offset;
            if (Types[Pick] == MI_FIXUP_THUMB_MOV32 &&
                (FixupFileByte(Rva) == NULL || FixupFileByte(Rva + 7) == NULL))
                continue;
            if (!FixupClaim(Rva, Widths[Pick]))
                continue;
            Fix[Count].Rva = Rva;
            Fix[Count].Type = Types[Pick];
            Fix[Count].Bytes = Widths[Pick];
            Fix[Count].Value = (ULONG)Rng(&State);
            Fix[Count].Adjust = (SHORT)Rng(&State);
            Entries[Number++] = (USHORT)((Types[Pick] << 12) | Offset);
            if (Types[Pick] == MI_FIXUP_HIGHADJ)
                Entries[Number++] = (USHORT)Fix[Count].Adjust;
            if (Types[Pick] == MI_FIXUP_THUMB_MOV32)
            {
                ULONG64 Pair = FixupMov32(Fix[Count].Value, Fix[Count].Value % 13);

                for (i = 0; i < 8; i++)
                    *FixupFileByte(Rva + i) = (UCHAR)(Pair >> (8 * i));
            }
            Count++;
        }
        FixupBlock(BlockRva, Entries, Number);
    }
    CHECK(Count > 300);
    FixupSeal();
    for (i = 0; i < Count; i++)
    {
        ULONG Old = 0;

        switch (Fix[i].Type)
        {
            case MI_FIXUP_HIGH:
                FixupAdd(Fix[i].Rva, 2, FIXUP_DELTA >> 16);
                break;
            case MI_FIXUP_HIGHADJ:
                memcpy(&Old, Fw.Expected + Fix[i].Rva, 2);
                Old = ((Old << 16) + (ULONG)(LONG)Fix[i].Adjust + (ULONG)FIXUP_DELTA + 0x8000) >> 16;
                memcpy(Fw.Expected + Fix[i].Rva, &Old, 2);
                break;
            case MI_FIXUP_THUMB_MOV32:
            {
                ULONG64 Pair = FixupMov32(Fix[i].Value + (ULONG)FIXUP_DELTA, Fix[i].Value % 13);

                memcpy(Fw.Expected + Fix[i].Rva, &Pair, sizeof(Pair));
                break;
            }
            default:
                FixupAdd(Fix[i].Rva, Fix[i].Bytes, FIXUP_DELTA);
                break;
        }
    }
    for (i = (ULONG)(Rng(&State) % 6); i != 0; i--)
        CHECK(NT_SUCCESS(MiSegmentMakeResident(Fw.Image, Rng(&State) % (FIXUP_RELOC * PAGE_SIZE),
                                               Rng(&State) % (4 * PAGE_SIZE) + 1)));
    FixupRelocate(FIXUP_TYPES | FIXUP_OLD_TYPES);
    CHECK(Fw.Image->CommitCharge == 0);
    FixupMap(&Base);
    for (i = 0; i < 60; i++)
    {
        FixupComparePage(Base, (ULONG)(Rng(&State) % FIXUP_GAP));
        if ((Rng(&State) & 7) == 0)
            FixupEvict();
    }
    FixupCompareAll(Base);
    CHECK(NT_SUCCESS(MiUnmapView(&Fw.Space, Base)));
    FixupFinish();
}

void
TestFixup(void)
{
    ULONG64 Seed;

    FixupNothingReadAhead(FALSE);
    FixupNothingReadAhead(TRUE);
    FixupSharedCopy();
    FixupInvalidTables();
    FixupAllocationFailures();
    FixupBeforeCrossing();
    FixupReadFailures();
    FixupPrivateHeader();
    FixupZeroPages();
    FixupRefusals();
    for (Seed = 1; Seed <= 60; Seed++)
        FixupRandomImage(Seed);
    FixupDetached(FALSE);
    FixupDetached(TRUE);
    FixupDetachFails();
}
