/*
 * PROJECT:     LiberNT NVS host tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test SEC_IMAGE_NO_EXECUTE image views: read-only pages, trim and refault, failure rollback
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "mmharness.h"

static MI_SEGMENT_LAYOUT NoExecLayout[] =
{
    { 0, 1, 0, PAGE_SIZE, MI_PROT_READONLY },
    { 1, 1, PAGE_SIZE, PAGE_SIZE, MI_PROT_EXECUTE_READ },
    { 2, 1, 0, 0, MI_PROT_READWRITE }
};

static
void
NoExecSpaceCreate(TEST_WORLD *World, ULONG Cpu, PMI_ADDRESS_SPACE Space)
{
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World->System, Space)));
    WorldAttach(World, Cpu, Space);
}

static
void
NoExecSpaceDestroy(TEST_WORLD *World, ULONG Cpu, PMI_ADDRESS_SPACE Space)
{
    MiCleanAddressSpace(Space);
    CHECK(MI_ATOMIC_READ64(&Space->CommittedPages) == 0);
    CHECK(MI_ATOMIC_READ64(&Space->ResidentPages) == 0);
    CHECK(MI_ATOMIC_READ64(&Space->PageTablePages) == 0);
    WorldAttach(World, Cpu, NULL);
    MiAddressSpaceDestroy(Space);
}

static
NTSTATUS
NoExecMap(PMI_ADDRESS_SPACE Space, PMI_SEGMENT Image, ULONG64 *Base, BOOLEAN NoExecute)
{
    ULONG64 ViewSize = 0;

    return MiMapView(Space, Image, Base, 0, &ViewSize, MI_PROT_READONLY, NoExecute ? MI_MEM_NO_EXECUTE_IMAGE : 0);
}

static
void
NoExecCheckView(TEST_WORLD *World, PMI_ADDRESS_SPACE Space, ULONG64 Base, PCSTR Phase)
{
    MI_MEMORY_INFORMATION Info;
    ULONG Page;

    for (Page = 0; Page < RTL_NUMBER_OF(NoExecLayout); Page++)
    {
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(Space, Base + (ULONG64)Page * PAGE_SIZE, &Info)));
        CHECK(Info.Type == MI_MEM_IMAGE);
        CHECK(Info.State == MI_MEM_COMMIT);
        CHECK(Info.Protect == MI_PROT_READONLY);
        CHECK(Info.AllocationProtect == MI_PROT_READONLY);
        CHECK(Info.AllocationBase == Base);
        CHECK(Info.NoExecuteImage);
        if (Info.Protect != MI_PROT_READONLY)
            printf("noexec %s: page %lu protect 0x%lx\n", Phase, (unsigned long)Page, (unsigned long)Info.Protect);
    }
    CHECK(MachineTouch(&World->Machine, 1, Base + PAGE_SIZE, MachineExecute, TRUE) == STATUS_ACCESS_VIOLATION);
    CHECK(UserWrite64(World, 1, Base + 2 * PAGE_SIZE + 32, 1) == STATUS_ACCESS_VIOLATION);
    CHECK(UserWrite64(World, 1, Base + PAGE_SIZE + 32, 1) == STATUS_ACCESS_VIOLATION);
}

static
void
NoExecViews(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE A, B;
    PMI_SEGMENT Image;
    MI_MEMORY_INFORMATION Info;
    ULONG64 BaseA = 0, BaseB = 0, BaseC = 0;
    NTSTATUS Status;

    WorldCreate(&World, 1024, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 256);
    FileCreate(&File, 2 * PAGE_SIZE);
    NoExecSpaceCreate(&World, 0, &A);
    NoExecSpaceCreate(&World, 1, &B);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentImage, 3 * PAGE_SIZE, MI_PROT_EXECUTE_READ, &TestFileOps,
                                     &File, NoExecLayout, RTL_NUMBER_OF(NoExecLayout), &Image)));
    CHECK(NT_SUCCESS(NoExecMap(&A, Image, &BaseA, FALSE)));
    CHECK(NT_SUCCESS(NoExecMap(&B, Image, &BaseB, TRUE)));
    CHECK(Image->MappedViews == 2);

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA + PAGE_SIZE, &Info)));
    CHECK(Info.Protect == MI_PROT_EXECUTE_READ && Info.AllocationProtect == MI_PROT_EXECUTE_WRITECOPY);
    CHECK(!Info.NoExecuteImage);
    CHECK(NT_SUCCESS(MachineTouch(&World.Machine, 0, BaseA + PAGE_SIZE, MachineExecute, TRUE)));
    CHECK(NT_SUCCESS(NoExecMap(&B, Image, &BaseC, FALSE)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&B, BaseC + PAGE_SIZE, &Info)));
    CHECK(Info.Protect == MI_PROT_EXECUTE_READ);
    if (Info.Protect != MI_PROT_EXECUTE_READ)
        printf("noexec: untouched code page of a second view protect 0x%lx\n", (unsigned long)Info.Protect);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&B, BaseC + 2 * PAGE_SIZE, &Info)));
    CHECK(Info.Protect == MI_PROT_WRITECOPY);
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseC)));

    NoExecCheckView(&World, &B, BaseB, "fresh");
    CHECK(UserRead64(&World, 1, BaseB + PAGE_SIZE + 32, &Status) == *(ULONG64 *)(File.Data + PAGE_SIZE + 32));
    CHECK(NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 1, BaseB + 32, &Status) == *(ULONG64 *)(File.Data + 32));
    CHECK(NT_SUCCESS(Status));

    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 2 * PAGE_SIZE + 32, 0x5555)));
    CHECK(UserRead64(&World, 1, BaseB + 2 * PAGE_SIZE + 32, &Status) == 0);
    CHECK(NT_SUCCESS(Status));

    CHECK(MiTrimAddressSpace(&B, 1000, TRUE) != 0);
    CHECK(MiTrimAddressSpace(&A, 1000, TRUE) != 0);
    CHECK(MiWriteModifiedPages(&World.System, 1000) != 0);
    CHECK(File.Writes == 0);
    NoExecCheckView(&World, &B, BaseB, "after trim");
    CHECK(UserRead64(&World, 1, BaseB + PAGE_SIZE + 32, &Status) == *(ULONG64 *)(File.Data + PAGE_SIZE + 32));
    CHECK(NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 0, BaseA + 2 * PAGE_SIZE + 32, &Status) == 0x5555);
    CHECK(NT_SUCCESS(MachineTouch(&World.Machine, 0, BaseA + PAGE_SIZE, MachineExecute, TRUE)));

    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    CHECK(Image->MappedViews == 1);
    BaseB = 0;
    CHECK(NT_SUCCESS(NoExecMap(&B, Image, &BaseB, FALSE)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&B, BaseB + PAGE_SIZE, &Info)));
    CHECK(Info.Protect == MI_PROT_EXECUTE_READ && !Info.NoExecuteImage);
    CHECK(NT_SUCCESS(MachineTouch(&World.Machine, 1, BaseB + PAGE_SIZE, MachineExecute, TRUE)));

    CHECK(NT_SUCCESS(MiUnmapView(&A, BaseA)));
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    MiSegmentDereference(Image);
    NoExecSpaceDestroy(&World, 0, &A);
    NoExecSpaceDestroy(&World, 1, &B);
    WorldExpectClean(&World, 1024);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static
void
NoExecMapFailure(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE A;
    PMI_SEGMENT Image;
    MI_MEMORY_INFORMATION Info;
    ULONG64 Base = USER_BASE + 0x40000000ULL;
    ULONG Frame, Held[1024], HeldCount = 0, Index;
    NTSTATUS Status;

    WorldCreate(&World, 1024, 1, 100000);
    FileCreate(&File, 2 * PAGE_SIZE);
    NoExecSpaceCreate(&World, 0, &A);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentImage, 3 * PAGE_SIZE, MI_PROT_EXECUTE_READ, &TestFileOps,
                                     &File, NoExecLayout, RTL_NUMBER_OF(NoExecLayout), &Image)));
    while (HeldCount < RTL_NUMBER_OF(Held) &&
           (Frame = MiPfnAllocatePage(&World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
    {
        Held[HeldCount++] = Frame;
    }

    Status = NoExecMap(&A, Image, &Base, TRUE);
    CHECK(Status == STATUS_NO_MEMORY);
    CHECK(Image->MappedViews == 0);
    CHECK(Image->TruncationViews == 0);
    CHECK(MiQueryVirtualMemory(&A, USER_BASE + 0x40000000ULL, &Info) != STATUS_SUCCESS || Info.State == MI_MEM_FREE);
    CHECK(MI_ATOMIC_READ64(&A.PageTablePages) == 0);

    for (Index = 0; Index < HeldCount; Index++)
        MiPfnShareDecrement(&World.System.Pfn, Held[Index], TRUE);

    Base = USER_BASE + 0x40000000ULL;
    CHECK(NT_SUCCESS(NoExecMap(&A, Image, &Base, TRUE)));
    CHECK(Base == USER_BASE + 0x40000000ULL);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + PAGE_SIZE, &Info)) && Info.Protect == MI_PROT_READONLY);
    CHECK(MachineTouch(&World.Machine, 0, Base + PAGE_SIZE, MachineExecute, TRUE) == STATUS_ACCESS_VIOLATION);
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));

    MiSegmentDereference(Image);
    NoExecSpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 1024);
    FileDestroy(&File);
    WorldDestroy(&World);
}

void
TestNoExecImage(void)
{
    NoExecViews();
    NoExecMapFailure();
}
