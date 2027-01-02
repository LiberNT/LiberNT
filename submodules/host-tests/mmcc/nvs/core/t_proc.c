/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/core/t_proc.c
 * PURPOSE:     Process address-space host-native regression tests
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "mmharness.h"
#include <mm/include/miproc.h>
#include <pthread.h>

typedef struct _SIZE_READER
{
    PMI_PROCESS Process;
    ULONG64 Size;
    ULONG64 Peak;
    volatile LONG Waits;
    volatile LONG Done;
    pthread_t Thread;
} SIZE_READER;

static _Thread_local SIZE_READER *InsertReader;

BOOLEAN __real_MiVadInsert(PMI_VAD_ROOT Tree, PMI_VAD_NODE Node);
BOOLEAN __wrap_MiVadInsert(PMI_VAD_ROOT Tree, PMI_VAD_NODE Node);

static
VOID
SizeReaderPause(PVOID Context)
{
    SIZE_READER *Reader = Context;

    MI_ATOMIC_WRITE32(&Reader->Waits, 1);
    sched_yield();
}

static
void *
SizeReaderThread(void *Argument)
{
    SIZE_READER *Reader = Argument;

    MiHostPauseHookContext = Reader;
    MiHostPauseHook = SizeReaderPause;
    MiProcessQueryVirtualSize(Reader->Process, &Reader->Size, &Reader->Peak);
    MiHostPauseHook = NULL;
    MI_ATOMIC_WRITE32(&Reader->Done, 1);
    return NULL;
}

static
void
SizeReaderStart(SIZE_READER *Reader)
{
    MI_ASSERT(pthread_create(&Reader->Thread, NULL, SizeReaderThread, Reader) == 0);
    while (!MI_ATOMIC_READ32(&Reader->Waits) && !MI_ATOMIC_READ32(&Reader->Done))
        sched_yield();
}

BOOLEAN
__wrap_MiVadInsert(PMI_VAD_ROOT Tree, PMI_VAD_NODE Node)
{
    SIZE_READER *Reader = InsertReader;

    InsertReader = NULL;
    if (Reader != NULL)
        SizeReaderStart(Reader);
    return __real_MiVadInsert(Tree, Node);
}

static
NTSTATUS
WriteWithBalance(TEST_WORLD *World, PMI_PROCESS_MANAGER Manager, ULONG Cpu, ULONG64 Va, ULONG64 Value)
{
    NTSTATUS Status = UserWrite64(World, Cpu, Va, Value);
    ULONG Attempt;

    for (Attempt = 0; Status == STATUS_NO_MEMORY && Attempt < 8; Attempt++)
    {
        MiBalanceMemory(&World->System, Manager);
        Status = UserWrite64(World, Cpu, Va, Value);
    }

    return Status;
}

static
ULONG64
ReadWithBalance(TEST_WORLD *World, PMI_PROCESS_MANAGER Manager, ULONG Cpu, ULONG64 Va, NTSTATUS *Status)
{
    ULONG64 Value = UserRead64(World, Cpu, Va, Status);
    ULONG Attempt;

    for (Attempt = 0; *Status == STATUS_NO_MEMORY && Attempt < 8; Attempt++)
    {
        MiBalanceMemory(&World->System, Manager);
        Value = UserRead64(World, Cpu, Va, Status);
    }

    return Value;
}

static
void
ProcMinimalSharedData(void)
{
    static TEST_WORLD World;
    static MI_PROCESS_MANAGER Manager;
    static MI_PROCESS Normal;
    static MI_PROCESS Minimal;
    static MI_PROCESS Clone;
    ULONG64 Value = 0x5A5A0001;
    NTSTATUS Status;

    WorldCreate(&World, 1024, 3, 1000000);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 4096, 3)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&World.System, &Manager)));
    CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Normal)));
    CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, FALSE, &Minimal)));
    CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, FALSE, &Clone)));

    WorldAttach(&World, 0, &Normal.Space);
    WorldAttach(&World, 1, &Minimal.Space);
    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Manager.UserSharedSystemVa,
                                         &Value, sizeof(Value), MachineWrite, FALSE)));
    CHECK(UserRead64(&World, 0, MI_SHARED_USER_DATA_VA, &Status) == Value && NT_SUCCESS(Status));
    CHECK(UserWrite64(&World, 0, MI_SHARED_USER_DATA_VA, 1) == STATUS_ACCESS_VIOLATION);
    CHECK(MiVadFind(&Minimal.Space.VadRoot, MI_SHARED_USER_DATA_VA >> PAGE_SHIFT) == NULL);
    UserRead64(&World, 1, MI_SHARED_USER_DATA_VA, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);

    MiCleanAddressSpace(&Clone.Space);
    CHECK(NT_SUCCESS(MiCloneAddressSpace(&Minimal.Space, &Clone.Space)));
    WorldAttach(&World, 2, &Clone.Space);
    CHECK(MiVadFind(&Clone.Space.VadRoot, MI_SHARED_USER_DATA_VA >> PAGE_SHIFT) == NULL);
    UserRead64(&World, 2, MI_SHARED_USER_DATA_VA, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);

    WorldAttach(&World, 2, NULL);
    WorldAttach(&World, 1, NULL);
    WorldAttach(&World, 0, NULL);
    MiProcessDelete(&Manager, &Clone);
    MiProcessDelete(&Manager, &Minimal);
    MiProcessDelete(&Manager, &Normal);
    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 1024);
    WorldDestroy(&World);
}

static
void
ProcLifecycle(void)
{
    static TEST_WORLD World;
    static MI_PROCESS_MANAGER Manager;
    static MI_PROCESS Process[3];
    MI_PROCESS_COUNTERS Counters;
    ULONG64 Peb, Teb1, Teb2, Other;
    ULONG64 Value = 0x5A5A0001;
    BOOLEAN Wide = MiArchDescribe()->VirtualAddressBits > 32;
    ULONG64 BottomUp = Wide ? 0x2000010000ULL : 0x20010000ULL;
    ULONG64 TopDown = Wide ? 0x7FF5FFFEFFFFULL : 0x7FF5FFFFULL;
    ULONG64 Base = 0, Size;
    NTSTATUS Status;
    ULONG Held[1024];
    ULONG HeldCount = 0;
    ULONG Frame;
    ULONG i;

    WorldCreate(&World, 1024, 3, 1000000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 4096);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 4096, 3)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&World.System, &Manager)));

    for (i = 0; i < 3; i++)
    {
        CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Process[i])));
        WorldAttach(&World, i, &Process[i].Space);
    }
    CHECK(Manager.ProcessCount == 3);

    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Manager.UserSharedSystemVa + 0x320, &Value, 8,
                                         MachineWrite, FALSE)));
    for (i = 0; i < 3; i++)
    {
        CHECK(UserRead64(&World, i, MI_SHARED_USER_DATA_VA + 0x320, &Status) == 0x5A5A0001);
        CHECK(UserWrite64(&World, i, MI_SHARED_USER_DATA_VA + 0x320, 1) == STATUS_ACCESS_VIOLATION);
    }

    Process[0].Space.BottomUpVa = Wide ? 0x100030000ULL : 0x10030000ULL;
    CHECK(NT_SUCCESS(MiProcessCreatePeb(&Process[0], 0x1000, &Peb)));
    CHECK(MiProcessCreatePeb(&Process[0], 0x1000, &Other) == STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(MiProcessCreateTeb(&Process[0], 0x2000, &Teb1)));
    CHECK(NT_SUCCESS(MiProcessCreateTeb(&Process[0], 0x2000, &Teb2)));
    CHECK(Peb == Process[0].Space.BottomUpVa && Peb < Teb1 && Teb1 < Teb2);
    CHECK(Teb2 + 0x2000 - 1 < Process[0].Space.HighestVa - 0x3FFFFFFFULL);

    Base = 0;
    Size = 0x10000;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemoryEx(&Process[1].Space, &Base, &Size, MI_MEM_RESERVE, MI_PROT_READWRITE,
                                               ~0ULL)));
    CHECK(Base == Process[1].Space.LowestVa);
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process[1].Space, &Base, &Size, MI_MEM_RELEASE)));
    Process[1].Space.BottomUpVa = BottomUp;
    Base = 0;
    Size = 0x10000;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemoryEx(&Process[1].Space, &Base, &Size, MI_MEM_RESERVE, MI_PROT_READWRITE,
                                               ~0ULL)));
    CHECK(Base == BottomUp);
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process[1].Space, &Base, &Size, MI_MEM_RELEASE)));
    Base = 0;
    Size = 0x10000;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemoryEx(&Process[1].Space, &Base, &Size, MI_MEM_RESERVE, MI_PROT_READWRITE,
                                               0xFFFFFFFFULL)));
    CHECK(Base >= Process[1].Space.LowestVa && Base + Size - 1 <= 0xFFFFFFFFULL);
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process[1].Space, &Base, &Size, MI_MEM_RELEASE)));
    Base = 0;
    Size = 0x10000;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemoryEx(&Process[1].Space, &Base, &Size, MI_MEM_RESERVE | MI_MEM_TOP_DOWN,
                                               MI_PROT_READWRITE, ~0ULL)));
    CHECK(Base > Process[1].Space.BottomUpVa && Base + Size - 1 <= Process[1].Space.HighestVa);
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process[1].Space, &Base, &Size, MI_MEM_RELEASE)));
    Process[1].Space.TopDownVa = TopDown;
    Base = 0;
    Size = 0x10000;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemoryEx(&Process[1].Space, &Base, &Size, MI_MEM_RESERVE | MI_MEM_TOP_DOWN,
                                               MI_PROT_READWRITE, ~0ULL)));
    CHECK(Base == TopDown + 1 - 0x10000);
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process[1].Space, &Base, &Size, MI_MEM_RELEASE)));
    Base = 0;
    Size = 0x10000;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemoryEx(&Process[1].Space, &Base, &Size, MI_MEM_RESERVE | MI_MEM_TOP_DOWN,
                                               MI_PROT_READWRITE, 0xFFFFFFFFULL)));
    CHECK(Base == (Wide ? 0xFFFF0000ULL : TopDown + 1 - 0x10000));
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process[1].Space, &Base, &Size, MI_MEM_RELEASE)));
    Base = 0;
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Teb1 + 0x30, Teb1)));
    CHECK(NT_SUCCESS(MiProcessDeleteTeb(&Process[0], Teb1)));
    CHECK(UserRead64(&World, 0, Teb1 + 0x30, &Status) != Teb1 && Status == STATUS_ACCESS_VIOLATION);
    CHECK(NT_SUCCESS(MiProcessCreateTeb(&Process[0], 0x2000, &Other)));
    CHECK(Other == Teb1);

    Size = 300 * 4096ULL;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process[0].Space, &Base, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    for (i = 0; i < 300; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + i * 4096ULL, i)));

    MiProcessQueryCounters(&Process[0], &Counters);
    CHECK(Counters.WorkingSetSize >= 300 * 4096ULL && Counters.PageFaultCount >= 300);
    CHECK(Counters.PagefileUsage == (300 + 1 + 2 + 2) * 4096ULL);
    CHECK(Counters.PeakWorkingSetSize == Counters.WorkingSetSize && Counters.PageTablePages != 0);

    CHECK(MiProcessSetWorkingSetLimits(&Process[0], 0, 10, FALSE) == STATUS_INVALID_PARAMETER);
    CHECK(MiProcessSetWorkingSetLimits(&Process[0], 20, 10, FALSE) == STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(MiProcessSetWorkingSetLimits(&Process[0], 20, 100, TRUE)));
    CHECK(MI_ATOMIC_READ64(&Process[0].Space.ResidentPages) <= 100);
    CHECK(NT_SUCCESS(MiProcessSetWorkingSetLimits(&Process[0], ~0ULL, ~0ULL, FALSE)));
    CHECK(MI_ATOMIC_READ64(&Process[0].Space.ResidentPages) == 0);
    MiProcessQueryCounters(&Process[0], &Counters);
    CHECK(Counters.WorkingSetSize == 0 && Counters.PeakWorkingSetSize >= 300 * 4096ULL);

    while (MiWriteModifiedPages(&World.System, 1024) != 0)
        ;
    while ((Frame = MiPfnAllocatePage(&World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
        Held[HeldCount++] = Frame;
    for (i = 0; i < HeldCount; i++)
        MiPfnShareDecrement(&World.System.Pfn, Held[i], TRUE);

    CHECK(UserRead64(&World, 1, MI_SHARED_USER_DATA_VA + 0x320, &Status) == 0x5A5A0001);
    for (i = 0; i < 300; i += 13)
        CHECK(UserRead64(&World, 0, Base + i * 4096ULL, &Status) == i);

    MI_MUTEX_ACQUIRE(&Manager.Lock);
    Manager.TrimCursor = &Process[1].SystemLink;
    MI_MUTEX_RELEASE(&Manager.Lock);
    for (i = 0; i < 3; i++)
    {
        WorldAttach(&World, i, NULL);
        MiProcessDelete(&Manager, &Process[i]);
        CHECK(Manager.ProcessCount == 2 - i);
        CHECK(Manager.TrimCursor == (i == 0 ? &Process[1].SystemLink :
                                     i == 1 ? &Process[2].SystemLink : &Manager.ProcessList));
    }

    CHECK(Manager.ProcessCount == 0);
    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 1024);
    WorldDestroy(&World);
}

static
void
ProcBalanceAndCopy(void)
{
    static TEST_WORLD World;
    static MI_PROCESS_MANAGER Manager;
    static MI_PROCESS Process[3];
    ULONG64 Base[3] = { 0, 0, 0 };
    ULONG64 Small = 0;
    ULONG64 Size;
    ULONG64 Copied;
    ULONG64 ReadOnly = 0;
    NTSTATUS Status;
    ULONG Old;
    ULONG p, i;

    WorldCreate(&World, 1024, 3, 1000000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 8192);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 4096, 3)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&World.System, &Manager)));

    for (p = 0; p < 3; p++)
    {
        CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Process[p])));
        WorldAttach(&World, p, &Process[p].Space);
    }

    Size = 30 * 4096ULL;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process[2].Space, &Small, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    for (i = 0; i < 30; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 2, Small + i * 4096ULL, 0x5000 + i)));

    for (p = 0; p < 2; p++)
    {
        Size = 700 * 4096ULL;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process[p].Space, &Base[p], &Size,
                                                 MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
        for (i = 0; i < 700; i++)
            CHECK(NT_SUCCESS(WriteWithBalance(&World, &Manager, p, Base[p] + i * 4096ULL, ((ULONG64)p << 32) | i)));
    }

    CHECK(MI_ATOMIC_READ64(&Manager.PagesTrimmed) != 0);
    CHECK(MI_ATOMIC_READ64(&Process[2].Space.ResidentPages) >= 30);

    for (p = 0; p < 2; p++)
    {
        for (i = 0; i < 700; i += 3)
            CHECK(ReadWithBalance(&World, &Manager, p, Base[p] + i * 4096ULL, &Status) == (((ULONG64)p << 32) | i));
    }

    CHECK(NT_SUCCESS(MiCopyVirtualMemory(&Process[0].Space, Base[0] + 0x1FF8, &Process[2].Space, Small + 0x2FFC,
                                         0x3010, TRUE, &Copied)));
    CHECK(Copied == 0x3010);
    CHECK(UserRead64(&World, 2, Small + 0x2FFC + 8, &Status) == 2);
    CHECK(UserRead64(&World, 2, Small + 0x2FFC + 8 + 0x3000, &Status) == 5);
    CHECK(UserRead64(&World, 2, Small + 0x7000, &Status) == 0x5007);

    Size = 0x2000;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process[2].Space, &ReadOnly, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Process[2].Space, &(ULONG64){ReadOnly + 0x1000}, &(ULONG64){0x1000},
                                            MI_PROT_READONLY, &Old)));
    CHECK(MiCopyVirtualMemory(&Process[0].Space, Base[0], &Process[2].Space, ReadOnly + 0x800, 0x1000, TRUE,
                              &Copied) == STATUS_PARTIAL_COPY);
    CHECK(Copied == 0x800);
    CHECK(MiCopyVirtualMemory(&Process[0].Space, Base[0], &Process[2].Space, ReadOnly + 0x1000, 0x10, TRUE,
                              &Copied) == STATUS_ACCESS_VIOLATION);
    CHECK(MiCopyVirtualMemory(&Process[0].Space, 0x1000, &Process[2].Space, ReadOnly, 0x10, TRUE, &Copied) ==
          STATUS_ACCESS_VIOLATION);
    CHECK(MiCopyVirtualMemory(&World.System.SystemSpace, Manager.UserSharedSystemVa, &Process[2].Space,
                              ReadOnly, 0x10, TRUE, &Copied) == STATUS_ACCESS_VIOLATION);
    CHECK(NT_SUCCESS(MiCopyVirtualMemory(&World.System.SystemSpace, Manager.UserSharedSystemVa,
                                         &Process[2].Space, ReadOnly, 0x10, FALSE, &Copied)));

    for (p = 0; p < 3; p++)
    {
        WorldAttach(&World, p, NULL);
        MiProcessDelete(&Manager, &Process[p]);
    }

    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 1024);
    WorldDestroy(&World);
}

static
void
ProcBalanceClasses(void)
{
    static TEST_WORLD World;
    static MI_PROCESS_MANAGER Manager;
    static MI_PROCESS Process[4];
    ULONG64 Base[4] = { 0, 0, 0, 0 };
    ULONG64 Size;
    ULONG64 Available;
    ULONG p, i;

    WorldCreate(&World, 1024, 4, 1000000);
    WorldAttachPageFile(&World, 4096);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 4096, 4)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&World.System, &Manager)));

    for (p = 0; p < 4; p++)
    {
        CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Process[p])));
        WorldAttach(&World, p, &Process[p].Space);
        CHECK(MiProcessTrimClass(&Process[p]) == MiTrimClassNonInteractive);
    }

    MiProcessSetCritical(&Process[0], TRUE);
    MiProcessSetForeground(&Process[1], TRUE);
    MiProcessSetForeground(&Process[2], TRUE);
    MiProcessSetForeground(&Process[2], FALSE);
    CHECK(MiProcessTrimClass(&Process[0]) == MiTrimClassCritical);
    CHECK(MiProcessTrimClass(&Process[1]) == MiTrimClassForeground);
    CHECK(MiProcessTrimClass(&Process[2]) == MiTrimClassBackground);
    CHECK(MiProcessTrimClass(&Process[3]) == MiTrimClassNonInteractive);

    for (p = 0; p < 4; p++)
    {
        Size = 100 * 4096ULL;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process[p].Space, &Base[p], &Size,
                                                 MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
        for (i = 0; i < 100; i++)
            CHECK(NT_SUCCESS(UserWrite64(&World, p, Base[p] + i * 4096ULL, ((ULONG64)p << 32) | i)));
        CHECK(MI_ATOMIC_READ64(&Process[p].Space.ResidentPages) == 100);
        CHECK(MI_ATOMIC_READ64(&Process[p].Space.ResidentPrivatePages) == 100);
    }

    Available = MiPfnAvailablePages(&World.System.Pfn);
    Manager.AvailableLow = Available + 1;
    Manager.AvailableHigh = Available + 80;
    CHECK(MiBalanceMemory(&World.System, &Manager) >= 80);
    CHECK(MI_ATOMIC_READ64(&Process[3].Space.ResidentPages) == 20);
    CHECK(MI_ATOMIC_READ64(&Process[2].Space.ResidentPages) == 100);
    CHECK(MI_ATOMIC_READ64(&Process[1].Space.ResidentPages) == 100);
    CHECK(MI_ATOMIC_READ64(&Process[0].Space.ResidentPages) == 100);

    for (p = 0; p < 2; p++)
    {
        for (i = 0; i < 100; i++)
            CHECK(UserRead64(&World, p, Base[p] + i * 4096ULL, &(NTSTATUS){0}) == (((ULONG64)p << 32) | i));
    }

    Available = MiPfnAvailablePages(&World.System.Pfn);
    Manager.AvailableLow = Available + 1;
    Manager.AvailableHigh = Available + 160;
    CHECK(MiBalanceMemory(&World.System, &Manager) >= 160);
    CHECK(MI_ATOMIC_READ64(&Process[3].Space.ResidentPages) == 0);
    CHECK(MI_ATOMIC_READ64(&Process[2].Space.ResidentPages) == 0);
    CHECK(MI_ATOMIC_READ64(&Process[1].Space.ResidentPages) == 60);
    CHECK(MI_ATOMIC_READ64(&Process[0].Space.ResidentPages) == 100);

    Available = MiPfnAvailablePages(&World.System.Pfn);
    Manager.AvailableLow = Available + 1;
    Manager.AvailableHigh = Available + 60;
    CHECK(MiBalanceMemory(&World.System, &Manager) == 60);
    CHECK(MI_ATOMIC_READ64(&Process[1].Space.ResidentPages) == 0);
    CHECK(MI_ATOMIC_READ64(&Process[0].Space.ResidentPages) == 100);

    Available = MiPfnAvailablePages(&World.System.Pfn);
    Manager.AvailableLow = Available + 1;
    Manager.AvailableHigh = Available + 75;
    CHECK(MiBalanceMemory(&World.System, &Manager) == 75);
    CHECK(MI_ATOMIC_READ64(&Process[0].Space.ResidentPages) == 25);

    for (p = 0; p < 4; p++)
    {
        CHECK(MI_ATOMIC_READ64(&Process[p].Space.ResidentPrivatePages) ==
              MI_ATOMIC_READ64(&Process[p].Space.ResidentPages));
        for (i = 0; i < 100; i += 7)
            CHECK(UserRead64(&World, p, Base[p] + i * 4096ULL, &(NTSTATUS){0}) == (((ULONG64)p << 32) | i));
        CHECK(MI_ATOMIC_READ64(&Process[p].Space.ResidentPrivatePages) ==
              MI_ATOMIC_READ64(&Process[p].Space.ResidentPages));
    }

    for (p = 0; p < 4; p++)
    {
        WorldAttach(&World, p, NULL);
        MiProcessDelete(&Manager, &Process[p]);
    }

    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 1024);
    WorldDestroy(&World);
}

static
void
ProcAdoptedSharedPage(void)
{
    static TEST_WORLD World;
    static MI_PROCESS_MANAGER Manager;
    static MI_PROCESS Process;
    NTSTATUS Status;
    ULONG Frame;

    WorldCreate(&World, 512, 1, 1000000);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 1024, 1)));
    Frame = MiPfnAllocatePage(&World.System.Pfn, MI_ALLOCATE_ZEROED);
    memcpy(MachineFrame(&World.Machine, Frame) + 0x14, &(ULONG64){0x7FFE7FFE}, sizeof(ULONG64));

    CHECK(NT_SUCCESS(MiProcessManagerInitializeEx(&World.System, &Manager, Frame, 0xFFFFF78000000000ULL)));
    CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Process)));
    WorldAttach(&World, 0, &Process.Space);
    CHECK(UserRead64(&World, 0, MI_SHARED_USER_DATA_VA + 0x14, &Status) == 0x7FFE7FFE);
    memcpy(MachineFrame(&World.Machine, Frame) + 0x14, &(ULONG64){0x1234}, sizeof(ULONG64));
    CHECK(UserRead64(&World, 0, MI_SHARED_USER_DATA_VA + 0x14, &Status) == 0x1234);
    CHECK(MiTrimAddressSpace(&Process.Space, 100, TRUE) == 1);
    CHECK(World.PfnArray[Frame].State == MiPageActive && World.PfnArray[Frame].ShareCount == 1);
    CHECK(UserRead64(&World, 0, MI_SHARED_USER_DATA_VA + 0x14, &Status) == 0x1234);

    WorldAttach(&World, 0, NULL);
    MiProcessDelete(&Manager, &Process);
    CHECK(World.PfnArray[Frame].State == MiPageActive);
    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

typedef struct _OWNER_BUDGET
{
    LONG64 Used;
    LONG64 Limit;
    ULONG Refusals;
} OWNER_BUDGET;

static
BOOLEAN
OwnerCharge(_In_ PVOID Owner, _In_ LONG64 Pages)
{
    OWNER_BUDGET *Budget = Owner;

    if (Budget->Used + Pages > Budget->Limit)
    {
        Budget->Refusals++;
        return FALSE;
    }

    Budget->Used += Pages;
    return TRUE;
}

static
VOID
OwnerReturn(_In_ PVOID Owner, _In_ LONG64 Pages)
{
    OWNER_BUDGET *Budget = Owner;

    Budget->Used -= Pages;
}

static
void
ProcCommitOwner(void)
{
    static TEST_WORLD World;
    static MI_PROCESS_MANAGER Manager;
    static MI_PROCESS Process;
    OWNER_BUDGET Budget = { 0, 64, 0 };
    ULONG64 First = 0, Second = 0, Size;
    LONG64 SystemBefore;

    WorldCreate(&World, 512, 1, 1000000);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 1024, 1)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&World.System, &Manager)));
    CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Process)));
    World.System.ChargeOwnerCommit = OwnerCharge;
    World.System.ReturnOwnerCommit = OwnerReturn;
    Process.Space.CommitOwner = &Budget;

    SystemBefore = MI_ATOMIC_READ64(&World.System.CommittedPages);
    Size = 48 * 4096ULL;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process.Space, &First, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    CHECK(Budget.Used == 48);
    Size = 32 * 4096ULL;
    CHECK(MiAllocateVirtualMemory(&Process.Space, &Second, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                  MI_PROT_READWRITE) == STATUS_COMMITMENT_LIMIT);
    CHECK(Budget.Refusals == 1 && Budget.Used == 48);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == SystemBefore + 48);
    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process.Space, &First, &Size, MI_MEM_RELEASE)));
    CHECK(Budget.Used == 0);
    Second = 0;
    Size = 32 * 4096ULL;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process.Space, &Second, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    CHECK(Budget.Used == 32);

    MiProcessDelete(&Manager, &Process);
    CHECK(Budget.Used == 0);
    World.System.ChargeOwnerCommit = NULL;
    World.System.ReturnOwnerCommit = NULL;
    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static
NTSTATUS
ProcCopyMapped(TEST_WORLD *World, PMI_ADDRESS_SPACE Space, ULONG64 Address, PVOID Buffer, ULONG Size,
               BOOLEAN UserMode, BOOLEAN WriteAccess)
{
    PMI_MDL Mdl = MiMdlAllocate(Space, Address, Size);
    NTSTATUS Status;

    if (Mdl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = MiMapPagesForCopy(Mdl, UserMode, WriteAccess);
    if (NT_SUCCESS(Status))
    {
        Status = MachineAccessMemory(&World->Machine, 0, Mdl->MappedSystemVa + Mdl->ByteOffset, Buffer, Size,
                                      WriteAccess ? MachineWrite : MachineRead, FALSE);
        MiUnlockPages(Mdl);
    }
    MiMdlFree(Mdl);
    return Status;
}

static
void
ProcCopyGuardRange(void)
{
    static TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    MI_MEMORY_INFORMATION Info;
    UCHAR Pattern[3 * PAGE_SIZE], Buffer[3 * PAGE_SIZE], Sentinel[3 * PAGE_SIZE];
    ULONG Frames[3], References[3];
    ULONG Kind, Page, Attempt, Index, Old;
    ULONG64 Base, Size, Physical;

    for (Kind = 0; Kind < 2; Kind++)
    {
        for (Page = 0; Page < 3; Page++)
        {
            ULONG Protection = Kind ? MI_PROT_NOACCESS : MI_PROT_READWRITE | MI_PROT_GUARD;
            NTSTATUS Expected = Kind ? STATUS_ACCESS_VIOLATION : STATUS_GUARD_PAGE_VIOLATION;

            WorldCreate(&World, 512, 1, 10000);
            CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 1024, 1)));
            ProcessCreate(&World, &Space);
            WorldAttach(&World, 0, &Space);
            Base = USER_BASE;
            Size = sizeof(Pattern);
            CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size,
                                                     MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
            for (Index = 0; Index < sizeof(Pattern); Index++)
                Pattern[Index] = (UCHAR)(Index * 7 + Index / PAGE_SIZE);
            CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base, Pattern, sizeof(Pattern),
                                                  MachineWrite, TRUE)));
            for (Index = 0; Index < 3; Index++)
            {
                CHECK(MiPtTranslate(&Space, Base + (ULONG64)Index * PAGE_SIZE, &Physical, NULL));
                Frames[Index] = (ULONG)(Physical >> PAGE_SHIFT);
            }
            CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Space, &(ULONG64){Base + (ULONG64)Page * PAGE_SIZE},
                                                    &(ULONG64){PAGE_SIZE}, Protection, &Old)));
            for (Index = 0; Index < 3; Index++)
                References[Index] = World.PfnArray[Frames[Index]].ReferenceCount;
            memset(Sentinel, 0xcc, sizeof(Sentinel));
            for (Attempt = 0; Attempt < 3; Attempt++)
            {
                memcpy(Buffer, Sentinel, sizeof(Buffer));
                CHECK(ProcCopyMapped(&World, &Space, Base + 17, Buffer, sizeof(Buffer) - 34, TRUE, FALSE) ==
                      Expected);
                CHECK(memcmp(Buffer, Sentinel, sizeof(Buffer)) == 0);
                CHECK(ProcCopyMapped(&World, &Space, Base + 17, Buffer, sizeof(Buffer) - 34, TRUE, TRUE) ==
                      Expected);
                CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + (ULONG64)Page * PAGE_SIZE, &Info)));
                CHECK(Info.Protect == Protection);
                for (Index = 0; Index < 3; Index++)
                    CHECK(World.PfnArray[Frames[Index]].ReferenceCount == References[Index]);
            }
            CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Space, &(ULONG64){Base + (ULONG64)Page * PAGE_SIZE},
                                                    &(ULONG64){PAGE_SIZE}, MI_PROT_READWRITE, &Old)));
            CHECK(Old == Protection);
            CHECK(NT_SUCCESS(ProcCopyMapped(&World, &Space, Base + 17, Buffer, sizeof(Buffer) - 34,
                                             TRUE, FALSE)));
            CHECK(memcmp(Buffer, Pattern + 17, sizeof(Buffer) - 34) == 0);
            CHECK(memcmp(Buffer + sizeof(Buffer) - 34, Sentinel, 34) == 0);
            WorldAttach(&World, 0, NULL);
            ProcessDestroy(&World, &Space);
            MiSystemPtesUninitialize(&World.System);
            WorldExpectClean(&World, 512);
            WorldDestroy(&World);
        }
    }
}

static
void
ProcCopyPhysical(void)
{
    static TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    MI_FRAME_NUMBER Frames[2] = { 0, 0x100001234ULL }, Unencodable[2] = { 0, 1ULL << 44 };
    ULONG64 Base = USER_BASE, Physical, Value = 0x4141414141414141ULL, Vads;
    MI_PFN Before;
    ULONG WriteAccess, Page;
    MI_PTE Original, Alias;
    PMI_MDL Mdl;

    WorldCreate(&World, 512, 1, 10000);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 1024, 1)));
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 0, &Space);
    if (MiArchDescribe()->PhysicalAddressBits <= 32)
        Frames[1] = 0xF1234;
    Vads = Space.VadRoot.NodeCount;
    CHECK(MiMapFramesUser(&Space, Unencodable, 2, MI_PROT_READWRITE, MI_LEAF_DEVICE, FALSE, &Base) ==
          STATUS_INVALID_PARAMETER);
    CHECK(Base == USER_BASE && Space.VadRoot.NodeCount == Vads && MiPtCheck(&Space) == 0);
    CHECK(!MachineProbe(&World.Machine, 0, Base, NULL, NULL));
    Before = World.PfnArray[0];
    CHECK(Before.State == MiPageUnusable);
    CHECK(NT_SUCCESS(MiMapFramesUser(&Space, Frames, 2, MI_PROT_READWRITE, MI_LEAF_DEVICE, FALSE, &Base)));
    for (WriteAccess = 0; WriteAccess < 2; WriteAccess++)
    {
        Mdl = MiMdlAllocate(&Space, Base + 17, 2 * PAGE_SIZE - 34);
        CHECK(Mdl != NULL);
        if (Mdl == NULL)
            continue;
        CHECK(NT_SUCCESS(MiMapPagesForCopy(Mdl, TRUE, (BOOLEAN)WriteAccess)));
        if (Mdl->Locked)
        {
            for (Page = 0; Page < 2; Page++)
            {
                CHECK(Mdl->Frames[Page] == Frames[Page]);
                CHECK(MiPtTranslate(&Space, Base + (ULONG64)Page * PAGE_SIZE, &Physical, &Original));
                CHECK(MiPtTranslate(&World.System.SystemSpace, Mdl->MappedSystemVa + (ULONG64)Page * PAGE_SIZE,
                                    &Physical, &Alias));
                CHECK((Physical >> PAGE_SHIFT) == Frames[Page]);
                CHECK((MiArchPteLeafFlags(Alias) & MI_LEAF_CACHE_MASK) ==
                      (MiArchPteLeafFlags(Original) & MI_LEAF_CACHE_MASK));
                CHECK(!MiArchPteIsUser(Alias));
                CHECK(MiArchPteIsWritable(Alias) == (BOOLEAN)WriteAccess);
            }
            CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Mdl->MappedSystemVa + Mdl->ByteOffset,
                                                  &Value, sizeof(Value),
                                                  WriteAccess ? MachineWrite : MachineRead, FALSE)));
            if (!WriteAccess)
                CHECK(Value == 0);
            MiUnlockPages(Mdl);
        }
        MiMdlFree(Mdl);
        CHECK(memcmp(&Before, &World.PfnArray[0], sizeof(Before)) == 0);
    }
    CHECK(NT_SUCCESS(MiUnmapFramesUser(&Space, Base, FALSE)));
    WorldAttach(&World, 0, NULL);
    ProcessDestroy(&World, &Space);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static
void
ProcCopyGuard(void)
{
    static TEST_WORLD World;
    MI_ADDRESS_SPACE Source, Clone, Target;
    MI_MEMORY_INFORMATION Info;
    ULONG64 Base = USER_BASE, TargetBase = USER_BASE, Size = PAGE_SIZE;
    ULONG64 Bytes;
    NTSTATUS Status;
    ULONG Old, Kind, Attempt;

    for (Kind = 0; Kind < 5; Kind++)
    {
        PMI_ADDRESS_SPACE ReadSpace;
        PMI_SEGMENT Segment = NULL;
        ULONG64 Buffer;

        WorldCreate(&World, 512, 3, 10000);
        World.Machine.StrictTlb = TRUE;
        CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 1024, 3)));
        ProcessCreate(&World, &Source);
        ProcessCreate(&World, &Clone);
        ProcessCreate(&World, &Target);
        WorldAttach(&World, 0, &Source);
        WorldAttach(&World, 1, &Clone);
        WorldAttach(&World, 2, &Target);
        Base = TargetBase = USER_BASE;
        Size = PAGE_SIZE;
        if (Kind < 3)
        {
            CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Source, &Base, &Size,
                                                     MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
        }
        else
        {
            CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, PAGE_SIZE,
                                             MI_PROT_READWRITE, NULL, NULL, NULL, 0, &Segment)));
            CHECK(NT_SUCCESS(MiMapView(&Source, Segment, &Base, 0, &Size, MI_PROT_READWRITE, 0)));
        }
        Size = PAGE_SIZE;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Target, &TargetBase, &Size,
                                                 MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
        CHECK(NT_SUCCESS(UserWrite64(&World, 2, TargetBase, 0xccccccccccccccccULL)));
        if (Kind != 0 && Kind != 3)
            CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base, 0x4141414141414141ULL)));
        Size = PAGE_SIZE;
        CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Source, &Base, &Size,
                                                MI_PROT_READWRITE | MI_PROT_GUARD, &Old)));
        if (Kind == 2)
            CHECK(NT_SUCCESS(MiCloneAddressSpace(&Source, &Clone)));
        ReadSpace = Kind == 2 ? &Clone : &Source;
        for (Attempt = 0; Attempt < 3; Attempt++)
        {
            Buffer = 0xccccccccccccccccULL;
            CHECK(ProcCopyMapped(&World, ReadSpace, Base, &Buffer, sizeof(Buffer), TRUE, FALSE) ==
                  STATUS_GUARD_PAGE_VIOLATION);
            CHECK(Buffer == 0xccccccccccccccccULL);
            CHECK(ProcCopyMapped(&World, ReadSpace, Base, &Buffer, sizeof(Buffer), TRUE, TRUE) ==
                  STATUS_GUARD_PAGE_VIOLATION);
            Bytes = 0xcccccccc;
            Status = MiCopyVirtualMemory(ReadSpace, Base, &Target, TargetBase, 8, TRUE, &Bytes);
            CHECK(!NT_SUCCESS(Status));
            CHECK(Bytes == 0);
            CHECK(NT_SUCCESS(MiQueryVirtualMemory(ReadSpace, Base, &Info)));
            CHECK(Info.Protect == (MI_PROT_READWRITE | MI_PROT_GUARD));
            CHECK(UserRead64(&World, 2, TargetBase, &Status) == 0xccccccccccccccccULL);
        }
        CHECK(NT_SUCCESS(MiProtectVirtualMemory(ReadSpace, &Base, &Size, MI_PROT_READWRITE, &Old)));
        CHECK(Old == (MI_PROT_READWRITE | MI_PROT_GUARD));
        CHECK(NT_SUCCESS(MiCopyVirtualMemory(ReadSpace, Base, &Target, TargetBase, 8, TRUE, &Bytes)));
        CHECK(Bytes == 8);
        Buffer = 0xccccccccccccccccULL;
        CHECK(NT_SUCCESS(ProcCopyMapped(&World, ReadSpace, Base, &Buffer, sizeof(Buffer), TRUE, FALSE)));
        CHECK(Buffer == ((Kind != 0 && Kind != 3) ? 0x4141414141414141ULL : 0));
        CHECK(UserRead64(&World, 2, TargetBase, &Status) == ((Kind != 0 && Kind != 3) ? 0x4141414141414141ULL : 0));
        CHECK(NT_SUCCESS(MiProtectVirtualMemory(ReadSpace, &Base, &Size,
                                                MI_PROT_READWRITE | MI_PROT_GUARD, &Old)));
        UserRead64(&World, Kind == 2 ? 1 : 0, Base, &Status);
        CHECK(Status == STATUS_GUARD_PAGE_VIOLATION);
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(ReadSpace, Base, &Info)));
        CHECK(Info.Protect == MI_PROT_READWRITE);
        Buffer = 0x5555555555555555ULL;
        CHECK(NT_SUCCESS(ProcCopyMapped(&World, ReadSpace, Base, &Buffer, sizeof(Buffer), TRUE, TRUE)));
        CHECK(UserRead64(&World, Kind == 2 ? 1 : 0, Base, &Status) == Buffer);
        CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Target, &TargetBase, &Size,
                                                MI_PROT_READWRITE | MI_PROT_GUARD, &Old)));
        CHECK(MiCopyVirtualMemory(ReadSpace, Base, &Target, TargetBase, 8, TRUE, &Bytes) ==
              STATUS_GUARD_PAGE_VIOLATION);
        CHECK(Bytes == 0);
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Target, TargetBase, &Info)));
        CHECK(Info.Protect == MI_PROT_READWRITE);
        WorldAttach(&World, 0, NULL);
        WorldAttach(&World, 1, NULL);
        WorldAttach(&World, 2, NULL);
        ProcessDestroy(&World, &Clone);
        ProcessDestroy(&World, &Source);
        ProcessDestroy(&World, &Target);
        if (Segment != NULL)
            MiSegmentDereference(Segment);
        MiSystemPtesUninitialize(&World.System);
        WorldExpectClean(&World, 512);
        WorldDestroy(&World);
    }
}

static
void
ProcEmptyWorkingSets(void)
{
    static TEST_WORLD World;
    MI_PROCESS_MANAGER Manager;
    MI_PROCESS Process[2];
    ULONG64 Base[2] = {0, 0};
    ULONG64 Size;
    NTSTATUS Status;
    ULONG i;

    WorldCreate(&World, 1024, 2, 1000000);
    WorldAttachPageFile(&World, 1024);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 1024, 2)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&World.System, &Manager)));
    MiEmptyWorkingSets(&Manager);
    CHECK(Manager.PagesTrimmed == 0);

    for (i = 0; i < RTL_NUMBER_OF(Process); i++)
    {
        CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Process[i])));
        WorldAttach(&World, i, &Process[i].Space);
        Size = 2 * PAGE_SIZE;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process[i].Space,
                                                &Base[i],
                                                &Size,
                                                MI_MEM_RESERVE | MI_MEM_COMMIT,
                                                MI_PROT_READWRITE)));
        CHECK(NT_SUCCESS(UserWrite64(&World, i, Base[i], 100 + i)));
        CHECK(NT_SUCCESS(UserWrite64(&World, i, Base[i] + PAGE_SIZE, 200 + i)));
    }
    MiProcessSetCritical(&Process[1], TRUE);
    MI_RW_ACQUIRE_EXCLUSIVE(&Process[0].Space.Lock);
    CHECK(NT_SUCCESS(MiLockRangeAdd(&Process[0].Space, Base[0], Base[0] + PAGE_SIZE)));
    MI_RW_RELEASE_EXCLUSIVE(&Process[0].Space.Lock);

    MiEmptyWorkingSets(&Manager);
    CHECK(Process[0].Space.ResidentPages == 1);
    CHECK(Process[1].Space.ResidentPages == 0);
    CHECK(Manager.PagesTrimmed == 3);
    CHECK(Manager.TrimCursor == &Manager.ProcessList);
    MiEmptyWorkingSets(&Manager);
    CHECK(Manager.PagesTrimmed == 3);
    MI_RW_ACQUIRE_EXCLUSIVE(&Process[0].Space.Lock);
    CHECK(NT_SUCCESS(MiLockRangeRemove(&Process[0].Space, Base[0], Base[0] + PAGE_SIZE)));
    MI_RW_RELEASE_EXCLUSIVE(&Process[0].Space.Lock);
    MiEmptyWorkingSets(&Manager);
    CHECK(Manager.PagesTrimmed == 4);
    CHECK(MiWriteModifiedPages(&World.System, 4) == 4);
    CHECK(MiPfnPurgeStandby(&World.System.Pfn) == 4);
    for (i = 0; i < RTL_NUMBER_OF(Process); i++)
    {
        CHECK(Process[i].PeakWorkingSet == 2);
        CHECK(UserRead64(&World, i, Base[i], &Status) == 100 + i);
        CHECK(NT_SUCCESS(Status));
        CHECK(UserRead64(&World, i, Base[i] + PAGE_SIZE, &Status) == 200 + i);
        CHECK(NT_SUCCESS(Status));
        WorldAttach(&World, i, NULL);
        MiProcessDelete(&Manager, &Process[i]);
    }
    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 1024);
    WorldDestroy(&World);
}

static
void
ProcFragmentationRelief(void)
{
    static TEST_WORLD World;
    static MI_PROCESS_MANAGER Manager;
    static MI_PROCESS Process;
    static MI_PROCESS Critical;
    ULONG64 CriticalBase = 0;
    ULONG Pass = 0;
    ULONG64 Base = 0, Large = 0, Size, Length, Pages, i;
    ULONG64 Available;
    NTSTATUS Status;

    WorldCreate(&World, 4096, 2, 1000000);
    WorldAttachPageFile(&World, 8192);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 4096, 2)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&World.System, &Manager)));
    CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Process)));
    WorldAttach(&World, 0, &Process.Space);

    CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Critical)));
    MiProcessSetCritical(&Critical, TRUE);
    CHECK(MiProcessTrimClass(&Critical) == MiTrimClassCritical);
    WorldAttach(&World, 1, &Critical.Space);
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Critical.Space, &CriticalBase, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 1, CriticalBase, 0xC817)));

    Available = MiPfnAvailablePages(&World.System.Pfn);
    Pages = Available - 320;
    Size = Pages * PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process.Space, &Base, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    for (i = 0; i < Pages; i += World.System.Arch->LargePageSize / PAGE_SIZE)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + i * PAGE_SIZE, 0xF7A60000ULL + i)));
    for (i = 0; i < Pages; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + i * PAGE_SIZE, 0xF7A60000ULL + i)));

    Length = World.System.Arch->LargePageSize;
    Status = MiAllocateVirtualMemory(&Process.Space, &Large, &Length,
                                     MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_LARGE_PAGES, MI_PROT_READWRITE);
    CHECK(Status == STATUS_NO_MEMORY);

    CHECK(MiRelieveFragmentation(&World.System, &Manager, &Pass));
    CHECK(Pass == 1);
    CHECK(MI_ATOMIC_READ64(&Critical.Space.ResidentPages) == 1);
    CHECK(MI_ATOMIC_READ64(&Process.Space.ResidentPages) == 0);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 0);

    Large = 0;
    Length = World.System.Arch->LargePageSize;
    Status = MiAllocateVirtualMemory(&Process.Space, &Large, &Length,
                                     MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_LARGE_PAGES, MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(Status));
    if (NT_SUCCESS(Status))
    {
        CHECK(Large % World.System.Arch->LargePageSize == 0);
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Large + PAGE_SIZE, 0x1A26E)));
        CHECK(UserRead64(&World, 0, Large + PAGE_SIZE, &Status) == 0x1A26E);
        Length = 0;
        CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process.Space, &Large, &Length, MI_MEM_RELEASE)));
    }

    CHECK(MiRelieveFragmentation(&World.System, &Manager, &Pass));
    CHECK(Pass == 2);
    CHECK(MI_ATOMIC_READ64(&Critical.Space.ResidentPages) == 0);
    CHECK(!MiRelieveFragmentation(&World.System, &Manager, &Pass));
    CHECK(UserRead64(&World, 1, CriticalBase, &Status) == 0xC817 && NT_SUCCESS(Status));
    WorldAttach(&World, 1, NULL);
    MiProcessDelete(&Manager, &Critical);

    for (i = 0; i < Pages; i += 7)
        CHECK(ReadWithBalance(&World, &Manager, 0, Base + i * PAGE_SIZE, &Status) == 0xF7A60000ULL + i);

    WorldAttach(&World, 0, NULL);
    MiProcessDelete(&Manager, &Process);
    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 4096);
    WorldDestroy(&World);
}

static
void
ProcCopyLocalUnmap(void)
{
    static TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0, Size = 4 * PAGE_SIZE, FirstVa, Value;
    LONG StaleBefore;
    PMI_MDL Mdl;
    NTSTATUS Status;
    ULONG Round;

    WorldCreate(&World, 512, 2, 10000);
    World.Machine.StrictTlb = TRUE;
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 1024, 1)));
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 0, &Space);
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base, 0x1111111111111111ULL)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 2 * PAGE_SIZE, 0x2222222222222222ULL)));
    StaleBefore = World.Machine.StaleTlbUses;

    FirstVa = 0;
    for (Round = 0; Round < 2; Round++)
    {
        ULONG64 Source = Base + (ULONG64)Round * 2 * PAGE_SIZE;

        Mdl = MiMdlAllocate(&Space, Source, sizeof(Value));
        CHECK(Mdl != NULL);
        if (Mdl == NULL)
            break;
        CHECK(NT_SUCCESS(MiMapPagesForCopy(Mdl, TRUE, FALSE)));
        if (Round == 0)
            FirstVa = Mdl->MappedSystemVa;
        else
            CHECK(Mdl->MappedSystemVa == FirstVa);
        Value = 0;
        Status = MachineAccessMemory(&World.Machine, 0, Mdl->MappedSystemVa + Mdl->ByteOffset, &Value, sizeof(Value),
                                     MachineRead, FALSE);
        CHECK(NT_SUCCESS(Status));
        CHECK(Value == (Round == 0 ? 0x1111111111111111ULL : 0x2222222222222222ULL));
        MiUnmapLockedPagesLocal(Mdl);
        CHECK(Mdl->MappedSystemVa == 0);
        CHECK(!MachineProbe(&World.Machine, 0, FirstVa, NULL, NULL));
        MiUnlockPages(Mdl);
        MiMdlFree(Mdl);
    }
    CHECK(World.Machine.StaleTlbUses == StaleBefore);

    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Space, &Base, &Size, MI_MEM_RELEASE)));
    WorldAttach(&World, 0, NULL);
    ProcessDestroy(&World, &Space);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static void
ProcCfgBitmap(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Parent, Child;
    MI_MEMORY_INFORMATION Info;
    ULONG64 Base, Va, Bytes, Size;
    ULONG First, Last, Frame, OldProtection;
    PULONG64 Mapping;
    NTSTATUS Status;

    WorldCreate(&World, 512, 2, 64);
    ProcessCreate(&World, &Parent);
    ProcessCreate(&World, &Child);
    WorldAttach(&World, 0, &Parent);
    Size = Parent.HighestVa >= 0x7FFFFFFFFFFFULL - 0x10000 ? 1ULL << 41 : 1ULL << 22;
    MI_RW_ACQUIRE_EXCLUSIVE(&Parent.Lock);
    CHECK(NT_SUCCESS(MiCfgCreateBitmapLocked(&Parent, 0, Size)));
    Base = Parent.CfgBitmap->Node.StartingVpn << PAGE_SHIFT;
    CHECK(MiCfgGetBitmapPageLocked(&Parent, Size, TRUE, &Frame) == STATUS_INVALID_PARAMETER);
    CHECK(MiCfgGetBitmapPageLocked(&Parent, PAGE_SIZE, FALSE, &Frame) == STATUS_NOT_COMMITTED);
    CHECK(NT_SUCCESS(MiCfgGetBitmapPageLocked(&Parent, PAGE_SIZE, TRUE, &First)));
    CHECK(NT_SUCCESS(MiCfgGetBitmapPageLocked(&Parent, PAGE_SIZE + 1, TRUE, &Frame)) && Frame == First);
    CHECK(NT_SUCCESS(MiCfgGetBitmapPageLocked(&Parent, 2 * PAGE_SIZE, TRUE, &Frame)));
    CHECK(NT_SUCCESS(MiCfgGetBitmapPageLocked(&Parent, Size - 1, TRUE, &Last)) && First != Last);
    CHECK(Parent.CfgBitmap->CommitCharge == 3);
    Mapping = MiPfnMapFrame(&World.System.Pfn, First);
    CHECK(*Mapping == 0);
    *Mapping = 1;
    MiPfnUnmapFrame(&World.System.Pfn, Mapping);
    MI_RW_RELEASE_EXCLUSIVE(&Parent.Lock);

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Parent, Base, &Info)));
    CHECK(Info.AllocationBase == Base && Info.Type == MI_MEM_MAPPED && Info.State == MI_MEM_RESERVE);
    CHECK(Info.AllocationProtect == MI_PROT_NOACCESS && Info.RegionSize == PAGE_SIZE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Parent, Base + PAGE_SIZE, &Info)));
    CHECK(Info.AllocationBase == Base && Info.Protect == MI_PROT_READONLY && Info.RegionSize == 2 * PAGE_SIZE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Parent, Base + 3 * PAGE_SIZE, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == Size - 4 * PAGE_SIZE);
    CHECK(UserRead64(&World, 0, Base + PAGE_SIZE, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(UserWrite64(&World, 0, Base + PAGE_SIZE, 0) == STATUS_ACCESS_VIOLATION);
    Va = Base + PAGE_SIZE;
    Bytes = PAGE_SIZE;
    CHECK(!NT_SUCCESS(MiProtectVirtualMemory(&Parent, &Va, &Bytes, MI_PROT_READWRITE, &OldProtection)));
    CHECK(!NT_SUCCESS(MiAllocateVirtualMemory(&Parent, &Va, &Bytes, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(!NT_SUCCESS(MiFreeVirtualMemory(&Parent, &Va, &Bytes, MI_MEM_DECOMMIT)));
    CHECK(!NT_SUCCESS(MiUnmapView(&Parent, Base)));
    {
        ULONG64 Address = 0x1000000, Length = PAGE_SIZE;
        ULONG64 Byte = Base + (Address >> 6);
        LONG64 Charge;

        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Parent, &Address, &Length, MI_MEM_COMMIT | MI_MEM_RESERVE,
                                                  MI_PROT_EXECUTE_READ | MI_PROT_CFG_NO_UPDATE)));
        CHECK(UserRead64(&World, 0, Byte, &Status) == 0 && NT_SUCCESS(Status));
        MI_RW_ACQUIRE_EXCLUSIVE(&Parent.Lock);
        CHECK(NT_SUCCESS(MiCfgSetTargetLocked(&Parent, Address + 16, 1)));
        MI_RW_RELEASE_EXCLUSIVE(&Parent.Lock);
        CHECK(UserRead64(&World, 0, Byte, &Status) == 4 && NT_SUCCESS(Status));
        CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Parent, &Address, &Length, MI_PROT_READWRITE, &OldProtection)));
        CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Parent, &Address, &Length, MI_PROT_EXECUTE_READ | MI_PROT_CFG_NO_UPDATE,
                                                 &OldProtection)));
        CHECK(UserRead64(&World, 0, Byte, &Status) == 4 && NT_SUCCESS(Status));
        CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Parent, &Address, &Length, MI_PROT_EXECUTE_READ, &OldProtection)));
        CHECK(UserRead64(&World, 0, Byte, &Status) == ~0ULL && NT_SUCCESS(Status));
        CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Parent, &Address, &Length, MI_MEM_DECOMMIT)));
        CHECK(UserRead64(&World, 0, Byte, &Status) == ~0ULL && NT_SUCCESS(Status));
        Length = 0;
        CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Parent, &Address, &Length, MI_MEM_RELEASE)));
        CHECK(UserRead64(&World, 0, Byte, &Status) == ~0ULL && NT_SUCCESS(Status));
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Parent, &Address, &Length, MI_MEM_COMMIT | MI_MEM_RESERVE,
                                                  MI_PROT_EXECUTE_READ | MI_PROT_CFG_NO_UPDATE)));
        CHECK(UserRead64(&World, 0, Byte, &Status) == 0 && NT_SUCCESS(Status));
        MI_RW_ACQUIRE_EXCLUSIVE(&Parent.Lock);
        Charge = Parent.CfgBitmap->CommitCharge;
        World.System.CommitLimit = MI_ATOMIC_READ64(&World.System.CommittedPages) + 1;
        CHECK(MiCfgPrepareRangeLocked(&Parent, 0x4000000, 0x40c0000) == STATUS_COMMITMENT_LIMIT);
        CHECK(Parent.CfgBitmap->CommitCharge == Charge);
        World.System.CommitLimit = 64;
        MI_RW_RELEASE_EXCLUSIVE(&Parent.Lock);
    }
    CHECK(NT_SUCCESS(MiCloneAddressSpace(&Parent, &Child)));
    WorldAttach(&World, 1, &Child);
    CHECK(UserRead64(&World, 1, Base + PAGE_SIZE, &Status) == 1 && NT_SUCCESS(Status));
    MI_RW_ACQUIRE_EXCLUSIVE(&Child.Lock);
    CHECK(NT_SUCCESS(MiCfgGetBitmapPageLocked(&Child, PAGE_SIZE, FALSE, &Frame)) && Frame != First);
    Mapping = MiPfnMapFrame(&World.System.Pfn, Frame);
    *Mapping = 0;
    MiPfnUnmapFrame(&World.System.Pfn, Mapping);
    MI_RW_RELEASE_EXCLUSIVE(&Child.Lock);
    CHECK(UserRead64(&World, 0, Base + PAGE_SIZE, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 1, Base + PAGE_SIZE, &Status) == 0 && NT_SUCCESS(Status));
    WorldAttach(&World, 1, NULL);
    WorldAttach(&World, 0, NULL);
    ProcessDestroy(&World, &Child);
    ProcessDestroy(&World, &Parent);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static
void
ProcLowVirtualSize(PMI_PROCESS Process, ULONG64 Limit)
{
    const ULONG64 Half = MI_ALLOCATION_GRANULARITY;
    ULONG64 Base = Limit - Half, Bytes = 2 * Half;
    ULONG64 Low, Total, Size, Peak;

    if (Limit + Half - 1 > Process->Space.HighestVa)
        return;

    MiProcessSetLowEnd(Process, Limit);
    MiProcessQueryLowVirtualSize(Process, &Low, &Peak);
    MiProcessQueryVirtualSize(Process, &Total, &Peak);
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process->Space, &Base, &Bytes, MI_MEM_RESERVE | MI_MEM_RESERVE_PLACEHOLDER,
                                             MI_PROT_NOACCESS)));
    MiProcessQueryVirtualSize(Process, &Size, &Peak);
    CHECK(Size == Total + 2 * Half);
    MiProcessQueryLowVirtualSize(Process, &Size, &Peak);
    CHECK(Size == Low + Half && Peak == Size);

    MiProcessSetLowEnd(Process, Limit);
    MiProcessQueryLowVirtualSize(Process, &Size, &Peak);
    CHECK(Size == Low + Half && Peak == Size);

    Bytes = Half;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process->Space, &Base, &Bytes, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER)));
    MiProcessQueryVirtualSize(Process, &Size, &Peak);
    CHECK(Size == Total + 2 * Half);
    MiProcessQueryLowVirtualSize(Process, &Size, &Peak);
    CHECK(Size == Low + Half && Peak == Size);

    Base = Limit;
    Bytes = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process->Space, &Base, &Bytes, MI_MEM_RELEASE)));
    MiProcessQueryLowVirtualSize(Process, &Size, &Peak);
    CHECK(Size == Low + Half && Peak == Size);

    Base = Limit - Half;
    Bytes = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Process->Space, &Base, &Bytes, MI_MEM_RELEASE)));
    MiProcessQueryLowVirtualSize(Process, &Size, &Peak);
    CHECK(Size == Low && Peak == Low + Half);
    MiProcessQueryVirtualSize(Process, &Size, &Peak);
    CHECK(Size == Total);
}

static
void
ProcVirtualSize(void)
{
    static TEST_WORLD World;
    static MI_PROCESS_MANAGER Manager;
    static MI_PROCESS Process;
    const ULONG64 Range = 16 * PAGE_SIZE;
    SIZE_READER Replace = { .Process = &Process }, Insert = { .Process = &Process };
    ULONG64 Start, StartPeak, Size, Peak, Bytes = Range, Base = 0, Page = 0;
    PMI_SEGMENT Segment;

    WorldCreate(&World, 1024, 1, 1000000);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 4096, 1)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&World.System, &Manager)));
    CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Process)));
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, Range, MI_PROT_READWRITE, NULL, NULL,
                                     NULL, 0, &Segment)));
    MiProcessQueryVirtualSize(&Process, &Start, &StartPeak);
    CHECK(StartPeak >= Start);

    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process.Space, &Base, &Bytes, MI_MEM_RESERVE | MI_MEM_RESERVE_PLACEHOLDER,
                                             MI_PROT_NOACCESS)));
    MiProcessQueryVirtualSize(&Process, &Size, &Peak);
    CHECK(Size == Start + Range && Peak == ((Size > StartPeak) ? Size : StartPeak));

    InsertReader = &Replace;
    CHECK(NT_SUCCESS(MiMapViewEx(&Process.Space, Segment, &Base, 0, &Bytes, MI_PROT_READWRITE,
                                 MI_MEM_REPLACE_PLACEHOLDER, ~0ULL, 0, FALSE)));
    MI_ASSERT(InsertReader == NULL);
    MI_ASSERT(pthread_join(Replace.Thread, NULL) == 0);
    CHECK(Replace.Waits == 1);
    CHECK(Replace.Size == Start + Range && Replace.Peak == Peak);

    MI_RW_ACQUIRE_EXCLUSIVE(&Process.Space.Lock);
    Process.Space.VadRoot.PageCount += StartPeak >> PAGE_SHIFT;
    SizeReaderStart(&Insert);
    Process.Space.VadRoot.PageCount -= StartPeak >> PAGE_SHIFT;
    MI_RW_RELEASE_EXCLUSIVE(&Process.Space.Lock);
    MI_ASSERT(pthread_join(Insert.Thread, NULL) == 0);
    CHECK(Insert.Waits == 1);
    CHECK(Insert.Size == Start + Range && Insert.Peak == Peak);

    Bytes = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process.Space, &Page, &Bytes, MI_MEM_RESERVE, MI_PROT_NOACCESS)));
    MiProcessQueryVirtualSize(&Process, &Size, &Peak);
    CHECK(Size > Insert.Size && Peak >= Size);
    CHECK(NT_SUCCESS(MiUnmapView(&Process.Space, Base)));
    MiProcessQueryVirtualSize(&Process, &Bytes, &Base);
    CHECK(Bytes == Size - Range && Base == Peak);

    ProcLowVirtualSize(&Process, 0x80000000ULL);
    ProcLowVirtualSize(&Process, 0x100000000ULL);

    MiProcessDelete(&Manager, &Process);
    CHECK(MiSegmentDereferenceAndClose(Segment));
    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    CHECK(WorldCheck(&World) == 0);
    WorldExpectClean(&World, 1024);
    WorldDestroy(&World);
}

void
TestProcess(void)
{
    ProcCfgBitmap();
    ProcCopyGuard();
    ProcCopyGuardRange();
    ProcCopyPhysical();
    ProcCopyLocalUnmap();
    ProcAdoptedSharedPage();
    ProcMinimalSharedData();
    ProcLifecycle();
    ProcBalanceAndCopy();
    ProcCommitOwner();
    ProcVirtualSize();
}

static
void
ProcWriteBackPolicy(void)
{
    static TEST_WORLD World;
    MI_PROCESS_MANAGER Manager;
    MI_PROCESS Process;
    PMI_SEGMENT Shared, File;
    TEST_FILE Data;
    ULONG64 Base[2] = { 0, 0 };
    ULONG64 Private = 0, Size;
    NTSTATUS Status;
    ULONG i;

    WorldCreate(&World, 2048, 1, 100000);
    WorldAttachPageFile(&World, 512);
    FileCreate(&Data, 4 * PAGE_SIZE);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 4096, 1)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&World.System, &Manager)));
    CHECK(NT_SUCCESS(MiProcessCreate(&World.System, &Manager, TRUE, &Process)));
    WorldAttach(&World, 0, &Process.Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 16 * PAGE_SIZE, MI_PROT_READWRITE,
                                     NULL, NULL, NULL, 0, &Shared)));
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 4 * PAGE_SIZE, MI_PROT_READWRITE,
                                     &TestFileOps, &Data, NULL, 0, &File)));

    Size = 8 * PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Process.Space, &Private, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    for (i = 0; i < 8; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Private + i * PAGE_SIZE, 0x1000 + i)));
    CHECK(MiTrimRange(&Process.Space, Private, Private + Size) == 8);

    Size = 0;
    CHECK(NT_SUCCESS(MiMapView(&Process.Space, Shared, &Base[0], 0, &Size, MI_PROT_READWRITE, 0)));
    Size = 0;
    CHECK(NT_SUCCESS(MiMapView(&Process.Space, File, &Base[1], 0, &Size, MI_PROT_READWRITE, 0)));
    for (i = 0; i < 16; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base[0] + i * PAGE_SIZE, 0x2000 + i)));
    for (i = 0; i < 4; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base[1] + i * PAGE_SIZE, 0x3000 + i)));
    CHECK(NT_SUCCESS(MiUnmapView(&Process.Space, Base[0])));
    CHECK(NT_SUCCESS(MiUnmapView(&Process.Space, Base[1])));
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 28);

    /* With memory to spare only file data goes to the disk */
    Manager.AvailableHigh = MiPfnAvailablePages(&World.System.Pfn);
    Manager.AvailableLow = Manager.AvailableHigh / 2;
    CHECK(MiBalanceMemory(&World.System, &Manager) == 0);
    CHECK(World.Paging.WriteCalls == 0);
    CHECK(File->PagesWritten == 4);
    for (i = 0; i < 4; i++)
        CHECK(*(ULONG64 *)(Data.Data + i * PAGE_SIZE) == 0x3000 + i);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 24);
    CHECK(WorldCheck(&World) == 0);

    /* Once memory runs low the rest follows, before anything is trimmed */
    Manager.AvailableHigh = MiPfnAvailablePages(&World.System.Pfn) + 1;
    CHECK(MiBalanceMemory(&World.System, &Manager) == 0);
    CHECK(World.Paging.WriteCalls != 0);
    CHECK(MI_ATOMIC_READ64(&World.Paging.PageFile.PagesWritten) == 24);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 0);
    CHECK(WorldCheck(&World) == 0);

    Base[0] = Size = 0;
    CHECK(NT_SUCCESS(MiMapView(&Process.Space, Shared, &Base[0], 0, &Size, MI_PROT_READWRITE, 0)));
    for (i = 0; i < 16; i++)
        CHECK(UserRead64(&World, 0, Base[0] + i * PAGE_SIZE, &Status) == 0x2000 + i && NT_SUCCESS(Status));
    for (i = 0; i < 8; i++)
        CHECK(UserRead64(&World, 0, Private + i * PAGE_SIZE, &Status) == 0x1000 + i && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiUnmapView(&Process.Space, Base[0])));

    WorldAttach(&World, 0, NULL);
    MiProcessDelete(&Manager, &Process);
    CHECK(MiSegmentDereferenceAndClose(File));
    CHECK(MiSegmentDereferenceAndClose(Shared));
    MiProcessManagerUninitialize(&World.System, &Manager);
    MiSystemPtesUninitialize(&World.System);
    CHECK(WorldCheck(&World) == 0);
    WorldExpectClean(&World, 2048);
    FileDestroy(&Data);
    WorldDestroy(&World);
}

void
TestReclaim(void)
{
    ProcBalanceClasses();
    ProcEmptyWorkingSets();
    ProcWriteBackPolicy();
    if (MiArchDescribe()->SupportsLargePages)
        ProcFragmentationRelief();
}
