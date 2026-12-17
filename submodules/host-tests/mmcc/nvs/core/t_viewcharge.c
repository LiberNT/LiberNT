/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Commit charge of copy-on-write views
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mmharness.h"

#define CHARGE_PAGES    1200
#define CHARGE_BYTES    (CHARGE_PAGES * (ULONG64)PAGE_SIZE)

typedef struct _CHARGE_WORLD
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    ULONG64 Base;
} CHARGE_WORLD;

static CHARGE_WORLD Cw;

static void
ChargeStart(MI_SEGMENT_KIND Kind)
{
    static MI_SEGMENT_LAYOUT Layout[] =
    {
        { 0, 1, 0, PAGE_SIZE, MI_PROT_READONLY },
        { 1, 600, PAGE_SIZE, 600 * PAGE_SIZE, MI_PROT_WRITECOPY },
        { 601, 100, 601 * PAGE_SIZE, 100 * PAGE_SIZE, MI_PROT_EXECUTE_READ },
        { 701, 99, 701 * PAGE_SIZE, 50 * PAGE_SIZE, MI_PROT_READWRITE },
    };
    BOOLEAN Image = (BOOLEAN)(Kind == MiSegmentImage);

    memset(&Cw, 0, sizeof(Cw));
    WorldCreate(&Cw.World, 4096, 1, 100000);
    WorldAttachPageFile(&Cw.World, 4096);
    FileCreate(&Cw.File, CHARGE_BYTES);
    ProcessCreate(&Cw.World, &Cw.Space);
    WorldAttach(&Cw.World, 0, &Cw.Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&Cw.World.System, Kind, Image ? 800 * PAGE_SIZE : CHARGE_BYTES,
                                     MI_PROT_EXECUTE_READWRITE, &TestFileOps, &Cw.File, Image ? Layout : NULL,
                                     Image ? RTL_NUMBER_OF(Layout) : 0, &Cw.Segment)));
}

static void
ChargeFinish(void)
{
    MiSegmentDereference(Cw.Segment);
    WorldAttach(&Cw.World, 0, NULL);
    ProcessDestroy(&Cw.World, &Cw.Space);
    CHECK(MI_ATOMIC_READ64(&Cw.World.System.CommittedPages) == 0);
    CHECK(Cw.World.Paging.PageFile.SlotsInUse == 0);
    WorldExpectClean(&Cw.World, 4096);
    WorldDestroy(&Cw.World);
    FileDestroy(&Cw.File);
}

static NTSTATUS
ChargeMap(ULONG64 Offset, ULONG64 Pages, ULONG Protection, ULONG Type)
{
    ULONG64 Size = Pages * PAGE_SIZE;

    Cw.Base = 0;
    return MiMapView(&Cw.Space, Cw.Segment, &Cw.Base, Offset, &Size, Protection, Type);
}

static NTSTATUS
ChargeProtect(ULONG64 Page, ULONG64 Pages, ULONG Protection)
{
    ULONG64 Base = Cw.Base + Page * PAGE_SIZE, Size = Pages * PAGE_SIZE;
    ULONG Old;

    return MiProtectVirtualMemory(&Cw.Space, &Base, &Size, Protection, &Old);
}

static LONG64
Charged(void)
{
    PMI_VAD Vad = MiVadLocate(&Cw.Space, Cw.Base);
    LONG64 Charge = MI_ATOMIC_READ64(&Cw.Space.CommittedPages);

    CHECK(Vad != NULL && MI_ATOMIC_READ64(&Vad->CommitCharge) == Charge);
    CHECK(MI_ATOMIC_READ64(&Cw.World.System.CommittedPages) == Charge);
    return Charge;
}

static void
ChargeWrite(ULONG64 Page, ULONG64 Pages)
{
    for (; Pages != 0; Page++, Pages--)
        CHECK(NT_SUCCESS(UserWrite64(&Cw.World, 0, Cw.Base + Page * PAGE_SIZE, Page)));
}

static void
ChargeDataViews(void)
{
    static const ULONG Copies[] = { MI_PROT_WRITECOPY, MI_PROT_EXECUTE_WRITECOPY, MI_PROT_WRITECOPY | MI_PROT_GUARD };
    static const ULONG Others[] = { MI_PROT_READONLY, MI_PROT_READWRITE, MI_PROT_EXECUTE_READ };
    ULONG i;

    ChargeStart(MiSegmentDataFile);
    for (i = 0; i < RTL_NUMBER_OF(Copies); i++)
    {
        CHECK(NT_SUCCESS(ChargeMap(0, 0, Copies[i], 0)));
        CHECK(Charged() == CHARGE_PAGES);
        CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));
        CHECK(Cw.Space.CommittedPages == 0);
    }
    for (i = 0; i < RTL_NUMBER_OF(Others); i++)
    {
        CHECK(NT_SUCCESS(ChargeMap(0, 0, Others[i], 0)));
        CHECK(Charged() == 0);
        CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));
    }
    CHECK(NT_SUCCESS(ChargeMap(0x10000, 100, MI_PROT_WRITECOPY, 0)));
    CHECK(Charged() == 100);
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));
    CHECK(NT_SUCCESS(ChargeMap(0, 2 * CHARGE_PAGES, MI_PROT_WRITECOPY, MI_MEM_RESERVE)));
    CHECK(Charged() == 2 * CHARGE_PAGES);
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));
    ChargeFinish();
}

static void
ChargeProtection(void)
{
    ChargeStart(MiSegmentDataFile);
    CHECK(NT_SUCCESS(ChargeMap(0, 0, MI_PROT_WRITECOPY, 0)));
    ChargeWrite(500, 16);
    CHECK(Charged() == CHARGE_PAGES);
    CHECK(NT_SUCCESS(ChargeProtect(500, 32, MI_PROT_READONLY)));
    CHECK(Charged() == CHARGE_PAGES - 16);
    CHECK(NT_SUCCESS(ChargeProtect(500, 32, MI_PROT_NOACCESS)));
    CHECK(Charged() == CHARGE_PAGES - 16);
    CHECK(NT_SUCCESS(ChargeProtect(500, 32, MI_PROT_WRITECOPY)));
    CHECK(Charged() == CHARGE_PAGES);
    CHECK(NT_SUCCESS(ChargeProtect(0, CHARGE_PAGES, MI_PROT_READONLY)));
    CHECK(Charged() == 16);
    CHECK(NT_SUCCESS(ChargeProtect(0, CHARGE_PAGES, MI_PROT_WRITECOPY)));
    ChargeWrite(0, CHARGE_PAGES);
    CHECK(Charged() == CHARGE_PAGES && Cw.Space.PrivatePages == CHARGE_PAGES);
    CHECK(NT_SUCCESS(ChargeProtect(0, CHARGE_PAGES, MI_PROT_READONLY)));
    CHECK(Charged() == CHARGE_PAGES);
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));
    ChargeFinish();
}

static void
ChargeImage(void)
{
    ChargeStart(MiSegmentImage);
    CHECK(NT_SUCCESS(ChargeMap(0, 0, MI_PROT_EXECUTE_READ, 0)));
    CHECK(Charged() == 699);
    ChargeWrite(1, 600);
    CHECK(Charged() == 699);
    CHECK(NT_SUCCESS(ChargeProtect(601, 100, MI_PROT_EXECUTE_READWRITE)));
    CHECK(Charged() == 799);
    CHECK(NT_SUCCESS(ChargeProtect(701, 99, MI_PROT_READONLY)));
    CHECK(Charged() == 700);
    CHECK(NT_SUCCESS(ChargeProtect(701, 99, MI_PROT_READWRITE)));
    CHECK(Charged() == 799);
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));
    CHECK(NT_SUCCESS(ChargeMap(0, 0, MI_PROT_EXECUTE_READ, MI_MEM_NO_EXECUTE_IMAGE)));
    CHECK(Charged() == 0);
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));
    ChargeFinish();
}

static void
ChargeLimit(void)
{
    ULONG i;

    ChargeStart(MiSegmentDataFile);
    Cw.World.System.CommitLimit = CHARGE_PAGES - 1;
    CHECK(ChargeMap(0, 0, MI_PROT_WRITECOPY, 0) == STATUS_COMMITMENT_LIMIT);
    CHECK(Cw.Space.VadRoot.NodeCount == 0 && Cw.Space.CommittedPages == 0 && Cw.Segment->MappedViews == 0);
    CHECK(NT_SUCCESS(ChargeMap(0, 0, MI_PROT_READONLY, 0)));
    CHECK(ChargeProtect(0, CHARGE_PAGES, MI_PROT_WRITECOPY) == STATUS_COMMITMENT_LIMIT);
    CHECK(Charged() == 0);
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));

    Cw.World.System.CommitLimit = CHARGE_PAGES;
    CHECK(NT_SUCCESS(ChargeMap(0, 0, MI_PROT_WRITECOPY, 0)));
    ChargeWrite(0, CHARGE_PAGES);
    CHECK(Charged() == CHARGE_PAGES);
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));

    CHECK(NT_SUCCESS(ChargeMap(0, 0, MI_PROT_WRITECOPY, 0)));
    CHECK(NT_SUCCESS(ChargeProtect(0, CHARGE_PAGES, MI_PROT_READONLY)));
    Cw.World.System.CommitLimit = 99;
    CHECK(ChargeProtect(0, 100, MI_PROT_WRITECOPY) == STATUS_COMMITMENT_LIMIT);
    CHECK(Charged() == 0);
    for (i = 0; i < 100; i++)
        CHECK(UserWrite64(&Cw.World, 0, Cw.Base + i * PAGE_SIZE, i) == STATUS_ACCESS_VIOLATION);
    CHECK(NT_SUCCESS(ChargeProtect(0, 99, MI_PROT_WRITECOPY)));
    ChargeWrite(0, 99);
    CHECK(Charged() == 99);
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));

    Cw.World.System.CommitLimit = -1;
    CHECK(NT_SUCCESS(ChargeMap(0, 0, MI_PROT_READWRITE, 0)));
    CHECK(Charged() == 0);
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));
    Cw.World.System.CommitLimit = CHARGE_PAGES;
    ChargeFinish();
}

static void
ChargeRandom(void)
{
    static const ULONG Protections[] = { MI_PROT_READONLY, MI_PROT_WRITECOPY, MI_PROT_NOACCESS };
    static BOOLEAN Copy[CHARGE_PAGES], Private[CHARGE_PAGES];
    ULONG64 State = 0x4C4E5443;
    LONG64 Expected;
    ULONG Step, i;

    memset(Copy, 1, sizeof(Copy));
    memset(Private, 0, sizeof(Private));
    ChargeStart(MiSegmentDataFile);
    CHECK(NT_SUCCESS(ChargeMap(0, 0, MI_PROT_WRITECOPY, 0)));
    for (Step = 0; Step < 400; Step++)
    {
        ULONG Page = (ULONG)(Rng(&State) % CHARGE_PAGES);
        ULONG Pages = 1 + (ULONG)(Rng(&State) % (CHARGE_PAGES - Page));

        switch (Rng(&State) % 4)
        {
            case 0:
                for (i = Page; i < Page + Pages && i < Page + 40; i++)
                {
                    NTSTATUS Status = UserWrite64(&Cw.World, 0, Cw.Base + i * PAGE_SIZE, Step);

                    CHECK(NT_SUCCESS(Status) == (Copy[i] != 0));
                    if (NT_SUCCESS(Status))
                        Private[i] = TRUE;
                }
                break;
            case 1:
                MiTrimAddressSpace(&Cw.Space, Pages, TRUE);
                MiWriteModifiedPages(&Cw.World.System, 64);
                break;
            default:
            {
                ULONG Protection = Protections[Rng(&State) % RTL_NUMBER_OF(Protections)];

                CHECK(NT_SUCCESS(ChargeProtect(Page, Pages, Protection)));
                memset(Copy + Page, Protection == MI_PROT_WRITECOPY, Pages);
                break;
            }
        }
        for (Expected = 0, i = 0; i < CHARGE_PAGES; i++)
            Expected += (Copy[i] || Private[i]);
        CHECK(Charged() == Expected);
    }
    CHECK(NT_SUCCESS(MiUnmapView(&Cw.Space, Cw.Base)));
    ChargeFinish();
}

void
TestViewCharge(void)
{
    ChargeDataViews();
    ChargeProtection();
    ChargeImage();
    ChargeLimit();
    ChargeRandom();
}
