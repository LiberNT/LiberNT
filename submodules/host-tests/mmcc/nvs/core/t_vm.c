/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/core/t_vm.c
 * PURPOSE:     Virtual memory operation host-native regression tests
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "mmharness.h"
#include "ntprotectshim.h"
#include <mm/nt/ntstack.h>

_Thread_local SIZE_T MiHostFailAllocationSize;
_Thread_local SIZE_T MiHostPauseAllocationSize;
_Thread_local volatile LONG *MiHostAllocationEntered;
_Thread_local volatile LONG *MiHostAllocationResume;

#define KB64 0x10000ULL

static void
VmWindowsProtection(void)
{
    static const ULONG Probed[] =
    {
        PAGE_READONLY, PAGE_READWRITE, PAGE_EXECUTE_READ, PAGE_EXECUTE_READWRITE, PAGE_EXECUTE_WRITECOPY
    };
    ULONG Win32, Graphics, Protection, Plain, i;

    for (Win32 = PAGE_NOACCESS; Win32 <= PAGE_EXECUTE_WRITECOPY; Win32 <<= 1)
    {
        CHECK(MiProtectionFromWin32(Win32, &Plain));
        CHECK(MiProtectionToWin32(Plain) == Win32);
        CHECK(!MiProtectionFromWin32(Win32 | PAGE_TARGETS_INVALID, &Protection));
        CHECK(MiAllocationProtectionFromWin32(Win32 | PAGE_TARGETS_INVALID, &Protection) ==
              MI_PROT_IS_EXECUTE(Plain));
        CHECK(Protection == (MI_PROT_IS_EXECUTE(Plain) ? Plain : 0));
        CHECK(!MiAllocationProtectionFromWin32(Win32 | 0x20000000, &Protection));
    }
    for (i = 0; i < sizeof(Probed) / sizeof(Probed[0]); i++)
    {
        CHECK(MiProtectionFromWin32(Probed[i], &Plain));
        CHECK(MiProtectChangeFromWin32(Probed[i] | PAGE_ENCLAVE_UNVALIDATED, &Protection) == STATUS_SUCCESS);
        CHECK(Protection == Plain);
        CHECK(MiProtectChangeFromWin32(Probed[i] | PAGE_TARGETS_NO_UPDATE, &Protection) ==
              (MI_PROT_IS_EXECUTE(Plain) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER_4));
        CHECK(MiProtectChangeFromWin32(Probed[i] | PAGE_TARGETS_NO_UPDATE | PAGE_ENCLAVE_UNVALIDATED, &Protection) ==
              (MI_PROT_IS_EXECUTE(Plain) ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER_4));
        CHECK(Protection == (MI_PROT_IS_EXECUTE(Plain) ? Plain : 0));
    }
    for (Graphics = PAGE_GRAPHICS_NOACCESS; Graphics <= PAGE_GRAPHICS_NOCACHE; Graphics <<= 1)
    {
        CHECK(MiProtectChangeFromWin32(PAGE_READWRITE | Graphics, &Protection) == STATUS_NOT_SUPPORTED);
        CHECK(MiProtectChangeFromWin32(Graphics, &Protection) == STATUS_INVALID_PAGE_PROTECTION);
    }

    CHECK(!MiAllocationProtectionFromWin32(PAGE_TARGETS_INVALID, &Protection));
    CHECK(!MiAllocationProtectionFromWin32(PAGE_EXECUTE | PAGE_READWRITE | PAGE_TARGETS_INVALID, &Protection));
    CHECK(MiAllocationProtectionFromWin32(PAGE_EXECUTE_READWRITE | PAGE_GUARD | PAGE_TARGETS_INVALID,
                                        &Protection));
    CHECK(Protection == (MI_PROT_EXECUTE_READWRITE | MI_PROT_GUARD));

    CHECK(MiProtectionFromWin32(PAGE_READWRITE | PAGE_WRITECOMBINE, &Protection));
    CHECK(Protection == (MI_PROT_READWRITE | MI_PROT_WRITECOMBINE));
    CHECK(MI_PROT_IS_ACCESSIBLE(Protection) && MI_PROT_IS_WRITECOMBINE(Protection) &&
          !MI_PROT_IS_GUARD(Protection) && !MI_PROT_IS_NOCACHE(Protection) && !MI_PROT_IS_NOACCESS(Protection));
    CHECK(MiProtectionToWin32(Protection) == (PAGE_READWRITE | PAGE_WRITECOMBINE));
    CHECK(MiProtectionFromWin32(PAGE_READONLY | PAGE_NOCACHE, &Protection));
    CHECK(MiProtectionToWin32(Protection) == (PAGE_READONLY | PAGE_NOCACHE));
    CHECK(MiProtectionFromWin32(PAGE_NOACCESS, &Protection) && MI_PROT_IS_NOACCESS(Protection) &&
          !MI_PROT_IS_WRITECOMBINE(Protection));
    CHECK(MiProtectionToWin32(Protection) == PAGE_NOACCESS);
    CHECK(!MiProtectionFromWin32(PAGE_READWRITE | PAGE_NOCACHE | PAGE_WRITECOMBINE, &Protection));
    CHECK(!MiProtectionFromWin32(PAGE_READWRITE | PAGE_GUARD | PAGE_WRITECOMBINE, &Protection));
    CHECK(!MiProtectionFromWin32(PAGE_NOACCESS | PAGE_WRITECOMBINE, &Protection));
}

void
ProcessCreate(TEST_WORLD *World, PMI_ADDRESS_SPACE Space)
{
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World->System, Space)));
    WorldAttach(World, 0, Space);
}

void
ProcessDestroy(TEST_WORLD *World, PMI_ADDRESS_SPACE Space)
{
    MiCleanAddressSpace(Space);
    CHECK(Space->VadRoot.NodeCount == 0);
    CHECK(MI_ATOMIC_READ64(&Space->CommittedPages) == 0);
    CHECK(MI_ATOMIC_READ64(&Space->ResidentPages) == 0);
    CHECK(MI_ATOMIC_READ64(&Space->PrivatePages) == 0);
    CHECK(MI_ATOMIC_READ64(&Space->PageTablePages) == 0);
    CHECK(MiPtCheck(Space) == 0);
    WorldAttach(World, 0, NULL);
    MiAddressSpaceDestroy(Space);
}

void
WorldExpectClean(TEST_WORLD *World, ULONG Frames)
{
    MiFlushStaleViews(&World->System.SystemSpace);
    MiPfnDrainCaches(&World->System.Pfn);
    CHECK(WorldCheck(World) == 0);
    CHECK(MI_ATOMIC_READ64(&World->System.CommittedPages) == 0);
    CHECK(MiPfnListCount(&World->System.Pfn, MiPageModified) == 0);
    CHECK(MiPfnAvailablePages(&World->System.Pfn) == Frames - WORLD_RESERVED_FRAMES - World->WindowPages);
    if (World->System.PageFile != NULL)
        CHECK(World->System.PageFile->SlotsInUse == 0);
}

static
NTSTATUS
Alloc(PMI_ADDRESS_SPACE Space, ULONG64 *Base, ULONG64 Size, ULONG Type, ULONG Protection)
{
    ULONG64 RegionSize = Size;

    return MiAllocateVirtualMemory(Space, Base, &RegionSize, Type, Protection);
}

static
NTSTATUS
Free(PMI_ADDRESS_SPACE Space, ULONG64 Base, ULONG64 Size, ULONG Type)
{
    return MiFreeVirtualMemory(Space, &Base, &Size, Type);
}

static
NTSTATUS
Protect(PMI_ADDRESS_SPACE Space, ULONG64 Base, ULONG64 Size, ULONG Protection, ULONG *Old)
{
    return MiProtectVirtualMemory(Space, &Base, &Size, Protection, Old);
}

static void
VmExecutableWriteTracking(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Code = 0;
    ULONG64 EcCode = 0;
    ULONG64 Sparse = 0x20000000ULL;
    ULONG64 Adjacent = Sparse + 0x40000000ULL;
    ULONG Old;

    WorldCreate(&World, 256, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 1, &Space);

    CHECK(NT_SUCCESS(Alloc(&Space, &Code, PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT,
                           MI_PROT_EXECUTE_READWRITE)));
    CHECK(NT_SUCCESS(Alloc(&Space, &EcCode, PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT,
                           MI_PROT_EXECUTE_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Code, 1)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, EcCode, 1)));
    MiVadLocate(&Space, EcCode)->EcCode = TRUE;

    CHECK(NT_SUCCESS(MiSetExecutableWriteTracking(&Space, TRUE)));
    CHECK(UserWrite64(&World, 0, Code, 2) == STATUS_EXECUTABLE_MEMORY_WRITE);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, EcCode, 2)));
    CHECK(NT_SUCCESS(MiFaultWithWriteAllowance(&Space, Code, MiFaultWrite, TRUE, TRUE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Code, 2)));
    CHECK(NT_SUCCESS(MiResetExecutableWriteTracking(&Space, Code, 1)));
    CHECK(UserWrite64(&World, 1, Code, 3) == STATUS_EXECUTABLE_MEMORY_WRITE);

    CHECK(NT_SUCCESS(Protect(&Space, Code, PAGE_SIZE, MI_PROT_READWRITE, &Old)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Code, 4)));
    CHECK(NT_SUCCESS(Protect(&Space, Code, PAGE_SIZE, MI_PROT_EXECUTE_READWRITE, &Old)));
    CHECK(UserWrite64(&World, 0, Code, 5) == STATUS_EXECUTABLE_MEMORY_WRITE);

    CHECK(NT_SUCCESS(Alloc(&Space, &Sparse, 0x40000000ULL, MI_MEM_RESERVE,
                           MI_PROT_EXECUTE_READWRITE)));
    CHECK(NT_SUCCESS(Alloc(&Space, &Adjacent, KB64, MI_MEM_RESERVE,
                           MI_PROT_EXECUTE_READWRITE)));
    CHECK(NT_SUCCESS(MiResetExecutableWriteTracking(&Space, Sparse, 0x40000000ULL + KB64)));
    CHECK(MiResetExecutableWriteTracking(&Space, Adjacent, KB64 + PAGE_SIZE) ==
          STATUS_MEMORY_NOT_ALLOCATED);

    CHECK(NT_SUCCESS(MiSetExecutableWriteTracking(&Space, FALSE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Code, 6)));
    CHECK(MiResetExecutableWriteTracking(&Space, Code, 1) == STATUS_NOT_SUPPORTED);

    CHECK(NT_SUCCESS(Free(&Space, Code, 0, MI_MEM_RELEASE)));
    CHECK(NT_SUCCESS(Free(&Space, EcCode, 0, MI_MEM_RELEASE)));
    CHECK(NT_SUCCESS(Free(&Space, Sparse, 0, MI_MEM_RELEASE)));
    CHECK(NT_SUCCESS(Free(&Space, Adjacent, 0, MI_MEM_RELEASE)));
    WorldAttach(&World, 1, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
VmDynamicCodeEcExemption(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Plain = 0;
    ULONG64 EcCode = 0;
    ULONG64 Blocked = 0;
    ULONG64 Base;
    ULONG64 Size;
    ULONG Old;

    WorldCreate(&World, 256, 1, 100000);
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 0, &Space);

    CHECK(NT_SUCCESS(Alloc(&Space, &Plain, KB64, MI_MEM_RESERVE, MI_PROT_EXECUTE_READWRITE)));
    CHECK(NT_SUCCESS(Alloc(&Space, &EcCode, KB64, MI_MEM_RESERVE, MI_PROT_EXECUTE_READWRITE)));
    MiVadLocate(&Space, EcCode)->EcCode = TRUE;

    Size = KB64;
    CHECK(MiAllocateVirtualMemoryBounded(&Space, &Blocked, &Size, MI_MEM_RESERVE, MI_PROT_EXECUTE_READWRITE, 0,
                                         0, 0, TRUE) == STATUS_DYNAMIC_CODE_BLOCKED);

    Base = Plain;
    Size = PAGE_SIZE;
    CHECK(MiAllocateVirtualMemoryBounded(&Space, &Base, &Size, MI_MEM_COMMIT, MI_PROT_EXECUTE_READWRITE, 0, 0, 0,
                                         TRUE) == STATUS_DYNAMIC_CODE_BLOCKED);
    Base = Plain;
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemoryBounded(&Space, &Base, &Size, MI_MEM_COMMIT, MI_PROT_READWRITE, 0, 0, 0,
                                                    TRUE)));
    Base = EcCode;
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemoryBounded(&Space, &Base, &Size, MI_MEM_COMMIT, MI_PROT_EXECUTE_READWRITE,
                                                    0, 0, 0, TRUE)));

    Base = Plain;
    Size = PAGE_SIZE;
    CHECK(MiProtectVirtualMemoryEx(&Space, &Base, &Size, MI_PROT_EXECUTE_READWRITE, &Old, TRUE) ==
          STATUS_DYNAMIC_CODE_BLOCKED);
    Base = EcCode;
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiProtectVirtualMemoryEx(&Space, &Base, &Size, MI_PROT_EXECUTE_READ, &Old, TRUE)));

    CHECK(NT_SUCCESS(Free(&Space, Plain, 0, MI_MEM_RELEASE)));
    CHECK(NT_SUCCESS(Free(&Space, EcCode, 0, MI_MEM_RELEASE)));
    WorldAttach(&World, 0, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static
void
VmCommitDecommitBatch(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0x40000000, Region;
    ULONG Cpu, Iteration;
    NTSTATUS Status;

    for (Iteration = 0; Iteration <= MI_SOFT_PROT_MASK; Iteration++)
    {
        ULONG Kind;

        for (Kind = MiSoftNone; Kind <= MiSoftResident; Kind++)
        {
            MI_PTE Pte = MiSoftMake((MI_SOFT_KIND)Kind, Iteration, 0);
            BOOLEAN Unbacked = Kind == MiSoftDemandZero || Kind == MiSoftDecommitted || Pte == 0;

            CHECK(MiSoftIsUnbacked(Pte) == Unbacked);
            CHECK(!MiSoftIsUnbacked(Pte | 1ULL));
            CHECK(!MiSoftIsUnbacked(Pte | (1ULL << MI_SOFT_VALUE_SHIFT)));
            CHECK(!MiSoftIsUnbacked(Pte | (1ULL << MI_SOFT_FILE_SHIFT)));
        }
    }
    WorldCreate(&World, 256, 4, 100000);
    World.Machine.StrictTlb = TRUE;
    ProcessCreate(&World, &Space);
    for (Cpu = 1; Cpu < 4; Cpu++)
        WorldAttach(&World, Cpu, &Space);
    CHECK(NT_SUCCESS(Alloc(&Space, &Base, (MI_EMPTY_TABLE_CACHE_SIZE + 2) * 2 * 1024 * 1024,
                            MI_MEM_RESERVE, MI_PROT_NOACCESS)));
    for (Iteration = 0; Iteration < (MI_EMPTY_TABLE_CACHE_SIZE + 2) * 32; Iteration++)
    {
        LONG64 Invalidations, Generation, Tables;
        MACHINE_FAULT_ROUTINE Fault = World.Machine.Fault;
        ULONG PreviousTable = 0, TableFrame;
        BOOLEAN Reuse;

        Region = Base + (ULONG64)Iteration * KB64;
        Reuse = MiPtLookup(&Space, Region, &PreviousTable) != NULL;
        CHECK(NT_SUCCESS(Alloc(&Space, &Region, KB64, MI_MEM_COMMIT, MI_PROT_READWRITE)));
        CHECK(MiPtLookup(&Space, Region, &TableFrame) != NULL);
        if (Reuse)
            CHECK(TableFrame == PreviousTable);
        CHECK(UserRead64(&World, 0, Region, &Status) == 0 && NT_SUCCESS(Status));
        for (Cpu = 0; Cpu < 4; Cpu++)
            CHECK(NT_SUCCESS(UserWrite64(&World, Cpu, Region, Iteration + Cpu + 1)));
        CHECK(Space.CommittedPages == 16 && Space.PrivatePages == 1);
        Invalidations = World.Machine.TlbInvalidations;
        Generation = Space.PageFileGeneration;
        Tables = Space.PageTablePages;
        CHECK(NT_SUCCESS(Free(&Space, Region, KB64, MI_MEM_DECOMMIT)));
        CHECK(World.Machine.TlbInvalidations == Invalidations + 1);
        CHECK(Space.PageFileGeneration == Generation);
        CHECK(Space.CommittedPages == 0 && Space.PrivatePages == 0);
        CHECK(Space.PageTablePages >= World.System.Arch->PagingLevels - 1 &&
              Space.PageTablePages <= World.System.Arch->PagingLevels - 2 + MI_EMPTY_TABLE_CACHE_SIZE);
        CHECK(MiPtLookup(&Space, Region, NULL) != NULL);
        World.Machine.Fault = NULL;
        for (Cpu = 0; Cpu < 4; Cpu++)
        {
            UserRead64(&World, Cpu, Region, &Status);
            CHECK(Status == STATUS_ACCESS_VIOLATION);
        }
        World.Machine.Fault = Fault;
        CHECK(MiPtCheck(&Space) == 0);
        if (Iteration == 20)
        {
            CHECK(MiTrimAddressSpace(&Space, 1, TRUE) == 0);
            CHECK(Space.PageTablePages == 0);
            for (Cpu = 0; Cpu < MI_EMPTY_TABLE_CACHE_SIZE; Cpu++)
                CHECK(!Space.EmptyTable[Cpu].Present);
            CHECK(MiPtLookup(&Space, Region, NULL) == NULL);
        }
    }
    CHECK(NT_SUCCESS(Alloc(&Space, &Region, PAGE_SIZE, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Region, 0xC01117)));
    CHECK(MiTrimAddressSpace(&Space, 0, TRUE) == 0);
    CHECK(Space.PageTablePages == World.System.Arch->PagingLevels - 1);
    for (Cpu = 0; Cpu < MI_EMPTY_TABLE_CACHE_SIZE; Cpu++)
        CHECK(!Space.EmptyTable[Cpu].Present);
    CHECK(UserRead64(&World, 0, Region, &Status) == 0xC01117 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
    for (Cpu = 1; Cpu < 4; Cpu++)
        WorldAttach(&World, Cpu, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static
void
VmReserveCommitMatrix(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    MI_MEMORY_INFORMATION Info;
    ULONG64 Base = 0;
    ULONG64 Size = 0x100000;
    ULONG64 Other;
    NTSTATUS Status;
    ULONG Old;

    WorldCreate(&World, 2048, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    ProcessCreate(&World, &Space);

    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    CHECK(Base != 0 && (Base & (KB64 - 1)) == 0 && Size == 0x100000);

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x3123, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.AllocationBase == Base && Info.BaseAddress == Base + 0x3000);
    CHECK(Info.RegionSize == 0x100000 - 0x3000 && Info.Type == MI_MEM_PRIVATE && Info.Protect == 0);
    CHECK(Info.AllocationProtect == MI_PROT_READWRITE);

    UserRead64(&World, 0, Base, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);
    CHECK(MI_ATOMIC_READ64(&Space.PageTablePages) == 0);

    Other = Base + 0x2000;
    CHECK(NT_SUCCESS(Alloc(&Space, &Other, 0x3000, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 3);

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == 0x2000);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x2000, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 0x3000 && Info.Protect == MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x5000, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == 0x100000 - 0x5000);

    CHECK(UserRead64(&World, 0, Base + 0x2008, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(MI_ATOMIC_READ64(&Space.ResidentPages) == 1);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x3000, 0x1122334455667788ULL)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x2FFC, 0xA1A2A3A4B1B2B3B4ULL)));
    CHECK(UserRead64(&World, 0, Base + 0x2FFC, &Status) == 0xA1A2A3A4B1B2B3B4ULL);
    UserRead64(&World, 0, Base + 0x5000, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);

    CHECK(NT_SUCCESS(Protect(&Space, Base + 0x3000, 0x1000, MI_PROT_READONLY, &Old)));
    CHECK(Old == MI_PROT_READWRITE);
    CHECK(UserWrite64(&World, 0, Base + 0x3100, 1) == STATUS_ACCESS_VIOLATION);
    UserRead64(&World, 0, Base + 0x3100, &Status);
    CHECK(NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x2000, &Info)));
    CHECK(Info.RegionSize == 0x1000 && Info.Protect == MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x3000, &Info)));
    CHECK(Info.RegionSize == 0x1000 && Info.Protect == MI_PROT_READONLY);

    CHECK(NT_SUCCESS(Protect(&Space, Base + 0x3000, 0x1000, MI_PROT_NOACCESS, &Old)));
    CHECK(Old == MI_PROT_READONLY);
    UserRead64(&World, 0, Base + 0x3100, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);
    CHECK(NT_SUCCESS(Protect(&Space, Base + 0x3000, 0x1000, MI_PROT_READWRITE, &Old)));
    CHECK(Old == MI_PROT_NOACCESS);
    CHECK((UserRead64(&World, 0, Base + 0x3000, &Status) >> 32) == 0x11223344ULL);

    CHECK(Protect(&Space, Base, 0x1000, MI_PROT_READONLY, &Old) == STATUS_NOT_COMMITTED);
    CHECK(Protect(&Space, Base + 0x3000, 0x1000, 0x7F, &Old) == STATUS_INVALID_PAGE_PROTECTION);

    CHECK(NT_SUCCESS(Free(&Space, Base + 0x3000, 0x1000, MI_MEM_DECOMMIT)));
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 2);
    UserRead64(&World, 0, Base + 0x3000, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x3000, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == 0x1000);

    Other = Base + 0x3000;
    CHECK(NT_SUCCESS(Alloc(&Space, &Other, 0x1000, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(UserRead64(&World, 0, Base + 0x3000, &Status) == 0);
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 3);

    CHECK(Free(&Space, Base + 0x1000, 0, MI_MEM_RELEASE) == STATUS_FREE_VM_NOT_AT_BASE);
    CHECK(Free(&Space, Base, 0x200000, MI_MEM_RELEASE) == STATUS_UNABLE_TO_FREE_VM);
    CHECK(Free(&Space, Base, 0x200000, MI_MEM_DECOMMIT) == STATUS_UNABLE_TO_FREE_VM);
    CHECK(Free(&Space, Base + 0x40000000ULL, 0, MI_MEM_RELEASE) == STATUS_MEMORY_NOT_ALLOCATED);
    CHECK(Free(&Space, Base, 0, 0x1234) == STATUS_INVALID_PARAMETER);

    Other = Base + 0x8000;
    CHECK(Alloc(&Space, &Other, 0x1000, MI_MEM_RESERVE, MI_PROT_READWRITE) == STATUS_CONFLICTING_ADDRESSES);
    Other = Base + 0x40000000ULL;
    CHECK(Alloc(&Space, &Other, 0x1000, MI_MEM_COMMIT, MI_PROT_READWRITE) == STATUS_CONFLICTING_ADDRESSES);
    Other = 0;
    CHECK(Alloc(&Space, &Other, 0x1000, MI_MEM_RESERVE, 0) == STATUS_INVALID_PAGE_PROTECTION);
    CHECK(Alloc(&Space, &Other, 0x1000, MI_MEM_RESERVE, MI_PROT_WRITECOPY) == STATUS_INVALID_PAGE_PROTECTION);
    CHECK(Alloc(&Space, &Other, 0, MI_MEM_RESERVE, MI_PROT_READWRITE) == STATUS_INVALID_PARAMETER);
    CHECK(Alloc(&Space, &Other, 0x1000, 0, MI_PROT_READWRITE) == STATUS_INVALID_PARAMETER);

    CHECK(NT_SUCCESS(Free(&Space, Base + 0x40000, 0x10000, MI_MEM_RELEASE)));
    CHECK(Space.VadRoot.NodeCount == 2);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x48000, &Info)));
    CHECK(Info.State == MI_MEM_FREE && Info.BaseAddress == Base + 0x48000 && Info.RegionSize == 0x8000);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x50000, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.AllocationBase == Base + 0x50000);
    CHECK(UserRead64(&World, 0, Base + 0x2FFC, &Status) == 0xB1B2B3B4ULL);
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 3);

    CHECK(NT_SUCCESS(Free(&Space, Base, 0x10000, MI_MEM_RELEASE)));
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 0);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x10000, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.AllocationBase == Base + 0x10000 && Info.RegionSize == 0x30000);
    CHECK(NT_SUCCESS(Free(&Space, Base + 0x30000, 0x10000, MI_MEM_RELEASE)));
    CHECK(NT_SUCCESS(Free(&Space, Base + 0x10000, 0, MI_MEM_RELEASE)));
    CHECK(NT_SUCCESS(Free(&Space, Base + 0x50000, 0, MI_MEM_RELEASE)));
    CHECK(Space.VadRoot.NodeCount == 0);
    CHECK(MiVadCheck(&Space.VadRoot) == 0);

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 2048);
    WorldDestroy(&World);
}

static
void
VmMemCommitAndLimits(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    MI_MEMORY_INFORMATION Info;
    ULONG64 Base = 0;
    ULONG64 Low = 0;
    ULONG64 High = 0;
    ULONG64 Fixed = USER_BASE;
    NTSTATUS Status;
    ULONG i;

    WorldCreate(&World, 2048, 1, 5000);
    ProcessCreate(&World, &Space);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, 16 << 20, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 4096);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 4096);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == (16 << 20));

    for (i = 0; i < 64; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + (ULONG64)i * 0x40000 + 8, i + 1)));
    for (i = 0; i < 64; i++)
        CHECK(UserRead64(&World, 0, Base + (ULONG64)i * 0x40000 + 8, &Status) == i + 1);
    CHECK(MI_ATOMIC_READ64(&Space.ResidentPages) == 64);

    CHECK(NT_SUCCESS(Free(&Space, Base + 0x100000, 0x200000, MI_MEM_DECOMMIT)));
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 4096 - 512);
    UserRead64(&World, 0, Base + 0x140008, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);
    CHECK(UserRead64(&World, 0, Base + 0x300008, &Status) == 13);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x100000, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == 0x200000);

    CHECK(Alloc(&Space, &Low, 2000 * 4096, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE) ==
          STATUS_COMMITMENT_LIMIT);
    Low = Base + 0x100000;
    CHECK(Alloc(&Space, &Low, 0x200000, MI_MEM_COMMIT, MI_PROT_READWRITE) == STATUS_SUCCESS);
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 4096);
    CHECK(UserRead64(&World, 0, Base + 0x140008, &Status) == 0);

    Low = 0;
    CHECK(NT_SUCCESS(Alloc(&Space, &Low, 0x10000, MI_MEM_RESERVE, MI_PROT_READONLY)));
    CHECK(NT_SUCCESS(Alloc(&Space, &High, 0x10000, MI_MEM_RESERVE | MI_MEM_TOP_DOWN, MI_PROT_READONLY)));
    CHECK(High > Low && High + 0x10000 - 1 <= Space.HighestVa);
    CHECK(NT_SUCCESS(Alloc(&Space, &Fixed, 0x1234, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_EXECUTE_READWRITE)));
    CHECK(Fixed == USER_BASE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Fixed, &Info)));
    CHECK(Info.RegionSize == 0x2000 && Info.Protect == MI_PROT_EXECUTE_READWRITE);
    CHECK(NT_SUCCESS(MachineTouch(&World.Machine, 0, Fixed, MachineExecute, TRUE)));
    CHECK(MachineTouch(&World.Machine, 0, Base, MachineExecute, TRUE) ==
          (World.System.Arch->HasExecuteNever ? STATUS_ACCESS_VIOLATION : STATUS_SUCCESS));
    CHECK(MachineTouch(&World.Machine, 0, World.System.Arch->SystemAddressStart + 0x1000, MachineRead, TRUE) ==
          STATUS_ACCESS_VIOLATION);

    {
        ULONG64 Limited = 0;
        ULONG64 LimitedSize = 0x20000;
        ULONG64 Low32 = 0;

        CHECK(NT_SUCCESS(MiAllocateVirtualMemoryEx(&Space, &Limited, &LimitedSize, MI_MEM_RESERVE | MI_MEM_TOP_DOWN,
                                                   MI_PROT_READWRITE, 0x7FFEFFFFULL)));
        CHECK(Limited + 0x20000 - 1 <= 0x7FFEFFFFULL && Limited >= 0x7FF00000ULL);
        LimitedSize = 0x10000;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemoryEx(&Space, &Low32, &LimitedSize, MI_MEM_RESERVE, MI_PROT_READWRITE,
                                                   0xFFFFFFFFULL)));
        CHECK(Low32 + 0x10000 - 1 <= 0xFFFFFFFFULL);
        Low32 = 0x100000000ULL;
        CHECK(MiAllocateVirtualMemoryEx(&Space, &Low32, &LimitedSize, MI_MEM_RESERVE, MI_PROT_READWRITE,
                                        0xFFFFFFFFULL) == STATUS_INVALID_PARAMETER);
        Low32 = 0;
        LimitedSize = 0x10000;
        CHECK(MiAllocateVirtualMemoryEx(&Space, &Low32, &LimitedSize, MI_MEM_RESERVE, MI_PROT_READWRITE,
                                        0x8000ULL) == STATUS_NO_MEMORY);
    }

    CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 2);

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 2048);
    WorldDestroy(&World);
}

static
NTSTATUS
AllocBounded(PMI_ADDRESS_SPACE Space, ULONG64 *Base, ULONG64 Size, ULONG Type, ULONG64 Lowest, ULONG64 Highest,
             ULONG64 Alignment)
{
    ULONG64 RegionSize = Size;

    return MiAllocateVirtualMemoryBounded(Space, Base, &RegionSize, Type, MI_PROT_READWRITE, Lowest, Highest,
                                          Alignment, FALSE);
}

static
void
VmAddressRequirements(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base;

    WorldCreate(&World, 256, 1, 5000);
    ProcessCreate(&World, &Space);

    Base = 0;
    CHECK(NT_SUCCESS(AllocBounded(&Space, &Base, 0x10000, MI_MEM_RESERVE, 0x40000000ULL, ~0ULL, 0)));
    CHECK(Base >= 0x40000000ULL && (Base & 0xFFFF) == 0);

    Base = 0;
    CHECK(NT_SUCCESS(AllocBounded(&Space, &Base, 0x10000, MI_MEM_RESERVE, 0x40010000ULL, 0x7FFFFFFFULL, 0x200000)));
    CHECK(Base >= 0x40010000ULL && Base + 0x10000 - 1 <= 0x7FFFFFFFULL && (Base & 0x1FFFFF) == 0);

    Base = 0;
    CHECK(NT_SUCCESS(AllocBounded(&Space, &Base, 0x10000, MI_MEM_RESERVE | MI_MEM_TOP_DOWN, 0x20000000ULL,
                                  0x3000FFFFULL, 0)));
    CHECK(Base == 0x30000000ULL);

    Base = 0;
    CHECK(NT_SUCCESS(AllocBounded(&Space, &Base, 0x10000, MI_MEM_RESERVE | MI_MEM_COMMIT, 0x20000000ULL,
                                  0x3000FFFFULL, 0)));
    CHECK(Base >= 0x20000000ULL && Base + 0x10000 - 1 <= 0x3000FFFFULL);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base, 0x1234)));
    CHECK(Free(&Space, Base, 0, MI_MEM_RELEASE) == STATUS_SUCCESS);

    Base = 0;
    CHECK(AllocBounded(&Space, &Base, 0x20000, MI_MEM_RESERVE, 0x50000000ULL, 0x5000FFFFULL, 0) == STATUS_NO_MEMORY);

    Base = USER_BASE;
    CHECK(AllocBounded(&Space, &Base, 0x10000, MI_MEM_RESERVE, 0x40000000ULL, ~0ULL, 0) ==
          STATUS_INVALID_PARAMETER);

    Base = 0;
    CHECK(AllocBounded(&Space, &Base, 0x200000, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_LARGE_PAGES, 0x40000000ULL,
                       ~0ULL, 0) == STATUS_NOT_SUPPORTED);

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
VmCheckRegion(PMI_ADDRESS_SPACE Space, ULONG64 Base, ULONG64 Size, ULONG State, ULONG AllocationProtect)
{
    MI_MEMORY_INFORMATION Info;

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(Space, Base, &Info)));
    CHECK(Info.AllocationBase == Base);
    CHECK(Info.RegionSize == Size);
    CHECK(Info.State == State);
    CHECK(Info.Type == MI_MEM_PRIVATE);
    CHECK(Info.AllocationProtect == AllocationProtect);
}

static void
VmPlaceholders(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0;
    ULONG64 Normal = 0;
    ULONG64 Size;
    NTSTATUS Status;

    WorldCreate(&World, 256, 2, 100000);
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 0, &Space);

    CHECK(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE | MI_MEM_RESERVE_PLACEHOLDER, MI_PROT_READWRITE) ==
          STATUS_INVALID_PARAMETER);
    CHECK(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_RESERVE_PLACEHOLDER, MI_PROT_NOACCESS) ==
          STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE | MI_MEM_RESERVE_PLACEHOLDER, MI_PROT_NOACCESS)));
    VmCheckRegion(&Space, Base, KB64, MI_MEM_RESERVE, MI_PROT_NOACCESS);

    CHECK(Alloc(&Space, &Base, KB64, MI_MEM_COMMIT, MI_PROT_READWRITE) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE, MI_PROT_NOACCESS) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(Alloc(&Space, &Base, PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_REPLACE_PLACEHOLDER, MI_PROT_NOACCESS) ==
          STATUS_CONFLICTING_ADDRESSES);
    CHECK(Alloc(&Space, &Base, KB64, MI_MEM_COMMIT | MI_MEM_REPLACE_PLACEHOLDER, MI_PROT_READWRITE) ==
          STATUS_INVALID_PARAMETER);
    CHECK(Free(&Space, Base, KB64, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER) == STATUS_CONFLICTING_ADDRESSES);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_REPLACE_PLACEHOLDER,
                           MI_PROT_READWRITE)));
    VmCheckRegion(&Space, Base, KB64, MI_MEM_COMMIT, MI_PROT_READWRITE);
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == (KB64 >> PAGE_SHIFT));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + PAGE_SIZE, 0xccccccccccccccccULL)));

    CHECK(NT_SUCCESS(Free(&Space, Base, KB64, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER)));
    VmCheckRegion(&Space, Base, KB64, MI_MEM_RESERVE, MI_PROT_NOACCESS);
    CHECK(MI_ATOMIC_READ64(&Space.CommittedPages) == 0);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_REPLACE_PLACEHOLDER,
                           MI_PROT_READONLY)));
    CHECK(UserRead64(&World, 0, Base + PAGE_SIZE, &Status) == 0);
    CHECK(NT_SUCCESS(Status));
    VmCheckRegion(&Space, Base, KB64, MI_MEM_COMMIT, MI_PROT_READONLY);
    CHECK(NT_SUCCESS(Free(&Space, Base, KB64, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER)));

    CHECK(NT_SUCCESS(Free(&Space, Base + KB64 / 2, KB64 / 4, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER)));
    VmCheckRegion(&Space, Base, KB64 / 2, MI_MEM_RESERVE, MI_PROT_NOACCESS);
    VmCheckRegion(&Space, Base + KB64 / 2, KB64 / 4, MI_MEM_RESERVE, MI_PROT_NOACCESS);
    VmCheckRegion(&Space, Base + 3 * KB64 / 4, KB64 / 4, MI_MEM_RESERVE, MI_PROT_NOACCESS);

    CHECK(Free(&Space, Base, KB64 / 2, MI_MEM_RELEASE | MI_MEM_COALESCE_PLACEHOLDERS) ==
          STATUS_CONFLICTING_ADDRESSES);
    CHECK(Free(&Space, Base, KB64 + PAGE_SIZE, MI_MEM_RELEASE | MI_MEM_COALESCE_PLACEHOLDERS) ==
          STATUS_CONFLICTING_ADDRESSES);
    CHECK(Free(&Space, Base, KB64 - PAGE_SIZE, MI_MEM_RELEASE | MI_MEM_COALESCE_PLACEHOLDERS) ==
          STATUS_CONFLICTING_ADDRESSES);
    CHECK(Free(&Space, Base + PAGE_SIZE, KB64 - PAGE_SIZE, MI_MEM_RELEASE | MI_MEM_COALESCE_PLACEHOLDERS) ==
          STATUS_CONFLICTING_ADDRESSES);
    CHECK(Free(&Space, Base, KB64, MI_MEM_RELEASE) == STATUS_UNABLE_TO_FREE_VM);

    Size = KB64 / 4;
    CHECK(NT_SUCCESS(Alloc(&Space, &(ULONG64){ Base + KB64 / 2 }, Size,
                           MI_MEM_RESERVE | MI_MEM_REPLACE_PLACEHOLDER, MI_PROT_READWRITE)));
    CHECK(Free(&Space, Base, KB64, MI_MEM_RELEASE | MI_MEM_COALESCE_PLACEHOLDERS) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(NT_SUCCESS(Free(&Space, Base + KB64 / 2, KB64 / 4, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER)));

    CHECK(NT_SUCCESS(Free(&Space, Base, KB64, MI_MEM_RELEASE | MI_MEM_COALESCE_PLACEHOLDERS)));
    VmCheckRegion(&Space, Base, KB64, MI_MEM_RESERVE, MI_PROT_NOACCESS);
    CHECK(Space.VadRoot.NodeCount == 1);

    CHECK(NT_SUCCESS(Free(&Space, Base, KB64 / 4, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER)));
    CHECK(NT_SUCCESS(Free(&Space, Base + KB64 / 4, 3 * KB64 / 4, MI_MEM_RELEASE)));
    CHECK(Free(&Space, Base + KB64 / 2, 0, MI_MEM_RELEASE) == STATUS_MEMORY_NOT_ALLOCATED);
    CHECK(NT_SUCCESS(Free(&Space, Base, KB64 / 4, MI_MEM_RELEASE)));

    CHECK(NT_SUCCESS(Alloc(&Space, &Normal, KB64, MI_MEM_RESERVE, MI_PROT_NOACCESS)));
    CHECK(Free(&Space, Normal, KB64, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(Alloc(&Space, &Normal, KB64, MI_MEM_RESERVE | MI_MEM_REPLACE_PLACEHOLDER, MI_PROT_READWRITE) ==
          STATUS_CONFLICTING_ADDRESSES);
    CHECK(NT_SUCCESS(Free(&Space, Normal, 0, MI_MEM_RELEASE)));

    Base = 0;
    CHECK(NT_SUCCESS(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE | MI_MEM_RESERVE_PLACEHOLDER, MI_PROT_NOACCESS)));
    CHECK(NT_SUCCESS(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_REPLACE_PLACEHOLDER,
                           MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base, 1)));

    WorldAttach(&World, 0, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static NTSTATUS
VmReset(PMI_ADDRESS_SPACE Space, ULONG64 Base, ULONG64 Page, ULONG64 Count)
{
    return MiResetVirtualMemory(Space, Base + Page * PAGE_SIZE, Base + (Page + Count) * PAGE_SIZE, FALSE);
}

static NTSTATUS
VmUndo(PMI_ADDRESS_SPACE Space, ULONG64 Base, ULONG64 Page, ULONG64 Count)
{
    return MiResetVirtualMemory(Space, Base + Page * PAGE_SIZE, Base + (Page + Count) * PAGE_SIZE, TRUE);
}

static void
VmResetPages(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0;
    ULONG64 Other = 0;
    ULONG64 Far = 0;
    ULONG64 Addresses[16];
    ULONG64 Count = 16;
    ULONG64 Page;
    NTSTATUS Status;
    ULONG Old;

    WorldCreate(&World, 512, 2, 400000);
    World.Machine.StrictTlb = TRUE;
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 1, &Space);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    for (Page = 0; Page < 16; Page++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + Page * PAGE_SIZE, 0x5a00 + Page)));
    CHECK(VmUndo(&Space, Base, 0, 16) == STATUS_PTE_CHANGED);

    CHECK(VmReset(&Space, Base, 0, 16) == STATUS_SUCCESS);
    CHECK(VmUndo(&Space, Base, 0, 16) == STATUS_SUCCESS);
    CHECK(VmUndo(&Space, Base, 0, 16) == STATUS_PTE_CHANGED);
    CHECK(Space.ResetRoot.NodeCount == 0);

    CHECK(VmReset(&Space, Base, 0, 16) == STATUS_SUCCESS);
    CHECK(UserRead64(&World, 1, Base, &Status) == 0x5a00 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(UserWrite64(&World, 1, Base + PAGE_SIZE, 1)));
    CHECK(VmUndo(&Space, Base, 0, 1) == STATUS_SUCCESS);
    CHECK(VmUndo(&Space, Base, 1, 1) == STATUS_PTE_CHANGED);
    CHECK(VmUndo(&Space, Base, 2, 14) == STATUS_SUCCESS);
    CHECK(UserRead64(&World, 0, Base + PAGE_SIZE, &Status) == 1 && NT_SUCCESS(Status));

    CHECK(VmReset(&Space, Base, 2, 2) == STATUS_SUCCESS);
    CHECK(VmUndo(&Space, Base, 0, 16) == STATUS_PTE_CHANGED);
    CHECK(VmUndo(&Space, Base, 2, 1) == STATUS_PTE_CHANGED);

    CHECK(VmReset(&Space, Base, 0, 8) == STATUS_SUCCESS);
    CHECK(NT_SUCCESS(Protect(&Space, Base, 2 * PAGE_SIZE, MI_PROT_NOACCESS, &Old)));
    CHECK(NT_SUCCESS(Protect(&Space, Base + 2 * PAGE_SIZE, PAGE_SIZE, MI_PROT_READONLY, &Old)));
    CHECK(NT_SUCCESS(Protect(&Space, Base + PAGE_SIZE, PAGE_SIZE, MI_PROT_READWRITE, &Old)));
    CHECK(UserRead64(&World, 0, Base + PAGE_SIZE, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(VmUndo(&Space, Base, 0, 8) == STATUS_SUCCESS);
    CHECK(NT_SUCCESS(Protect(&Space, Base, 3 * PAGE_SIZE, MI_PROT_READWRITE, &Old)));
    CHECK(UserRead64(&World, 0, Base, &Status) == 0x5a00 && NT_SUCCESS(Status));

    for (Page = 0; Page < 4; Page++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + Page * PAGE_SIZE, Page)));
    CHECK(VmReset(&Space, Base, 0, 4) == STATUS_SUCCESS);
    MiTrimAddressSpace(&Space, 512, FALSE);
    CHECK(UserRead64(&World, 0, Base + 2 * PAGE_SIZE, &Status) == 2 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 3 * PAGE_SIZE, 9)));
    CHECK(VmUndo(&Space, Base, 0, 3) == STATUS_SUCCESS);
    CHECK(VmUndo(&Space, Base, 3, 1) == STATUS_PTE_CHANGED);

    CHECK(VmReset(&Space, Base, 0, 4) == STATUS_SUCCESS);
    CHECK(NT_SUCCESS(Alloc(&Space, &Base, PAGE_SIZE, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(Free(&Space, Base + PAGE_SIZE, PAGE_SIZE, MI_MEM_DECOMMIT)));
    Far = Base + PAGE_SIZE;
    CHECK(NT_SUCCESS(Alloc(&Space, &Far, PAGE_SIZE, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(VmUndo(&Space, Base, 0, 1) == STATUS_SUCCESS);
    CHECK(VmUndo(&Space, Base, 1, 1) == STATUS_PTE_CHANGED);
    CHECK(VmUndo(&Space, Base, 2, 2) == STATUS_SUCCESS);

    CHECK(VmReset(&Space, Base, 8, 8) == STATUS_SUCCESS);
    CHECK(NT_SUCCESS(Free(&Space, Base + 4 * PAGE_SIZE, 2 * PAGE_SIZE, MI_MEM_RELEASE)));
    CHECK(VmReset(&Space, Base, 0, 16) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(VmUndo(&Space, Base, 4, 1) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(VmUndo(&Space, Base, 8, 8) == STATUS_SUCCESS);
    CHECK(VmReset(&Space, Base, 6, 10) == STATUS_SUCCESS);
    CHECK(Space.ResetRoot.NodeCount == 1);
    CHECK(NT_SUCCESS(Free(&Space, Base + 6 * PAGE_SIZE, 0, MI_MEM_RELEASE)));
    CHECK(Space.ResetRoot.NodeCount == 0);
    CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));

    CHECK(NT_SUCCESS(Alloc(&Space, &Other, KB64, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(VmReset(&Space, Other, 0, 16) == STATUS_SUCCESS);
    CHECK(UserRead64(&World, 0, Other, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(VmUndo(&Space, Other, 0, 1) == STATUS_PTE_CHANGED);
    CHECK(VmUndo(&Space, Other, 1, 15) == STATUS_SUCCESS);
    CHECK(NT_SUCCESS(Free(&Space, Other, 0, MI_MEM_RELEASE)));

    Far = 0;
    CHECK(NT_SUCCESS(Alloc(&Space, &Far, 0x40000000ULL, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    CHECK(VmReset(&Space, Far, 0, 16) == STATUS_SUCCESS);
    CHECK(VmUndo(&Space, Far, 0, 1) == STATUS_PTE_CHANGED);
    CHECK(Space.ResetRoot.NodeCount == 0);
    for (Page = 0; Page < 3; Page++)
    {
        ULONG64 Commit = Far + Page * 0x10000000ULL;

        CHECK(NT_SUCCESS(Alloc(&Space, &Commit, PAGE_SIZE, MI_MEM_COMMIT, MI_PROT_READWRITE)));
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Commit, Page)));
        CHECK(VmReset(&Space, Commit, 0, 1) == STATUS_SUCCESS);
    }
    CHECK(Space.ResetRoot.NodeCount == 3 && MiVadCheck(&Space.ResetRoot) == 0);
    CHECK(VmUndo(&Space, Far + 0x10000000ULL, 0, 1) == STATUS_SUCCESS);
    CHECK(Space.ResetRoot.NodeCount == 2);
    CHECK(NT_SUCCESS(Free(&Space, Far, 0, MI_MEM_RELEASE)));
    CHECK(Space.ResetRoot.NodeCount == 0);

    Other = 0;
    CHECK(NT_SUCCESS(Alloc(&Space, &Other, KB64, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_WRITE_WATCH,
                           MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Other + PAGE_SIZE, 1)));
    CHECK(VmReset(&Space, Other, 0, 16) == STATUS_SUCCESS);
    CHECK(MiGetWriteWatch(&Space, Other, KB64, TRUE, Addresses, &Count) == STATUS_SUCCESS && Count == 1);
    CHECK(Addresses[0] == Other + PAGE_SIZE);
    CHECK(VmUndo(&Space, Other, 1, 1) == STATUS_SUCCESS);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Other + 2 * PAGE_SIZE, 1)));
    CHECK(VmUndo(&Space, Other, 2, 1) == STATUS_PTE_CHANGED);
    Count = 16;
    CHECK(MiGetWriteWatch(&Space, Other, KB64, TRUE, Addresses, &Count) == STATUS_SUCCESS && Count == 1);
    CHECK(Addresses[0] == Other + 2 * PAGE_SIZE);

    CHECK(VmReset(&Space, Other, 0, 16) == STATUS_SUCCESS);
    WorldAttach(&World, 1, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static void
VmResetSectionPages(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    MI_ADDRESS_SPACE B;
    PMI_SEGMENT Segment;
    ULONG64 ViewA = 0;
    ULONG64 ViewB = 0;
    ULONG64 Again = 0;
    ULONG64 Size = 0;
    ULONG64 Page;
    NTSTATUS Status;

    WorldCreate(&World, 512, 2, 400000);
    World.Machine.StrictTlb = TRUE;
    ProcessCreate(&World, &A);
    ProcessCreate(&World, &B);
    WorldAttach(&World, 0, &A);
    WorldAttach(&World, 1, &B);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 32 * PAGE_SIZE, MI_PROT_READWRITE,
                                     NULL, NULL, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(MiMapView(&A, Segment, &ViewA, 0, &Size, MI_PROT_READWRITE, 0)));
    Size = 0;
    CHECK(NT_SUCCESS(MiMapView(&B, Segment, &ViewB, KB64, &Size, MI_PROT_READWRITE, 0)));
    for (Page = 0; Page < 32; Page++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, ViewA + Page * PAGE_SIZE, 0x5a00 + Page)));

    CHECK(VmUndo(&A, ViewA, 0, 32) == STATUS_PTE_CHANGED);
    CHECK(VmReset(&A, ViewA, 16, 3) == STATUS_SUCCESS);
    CHECK(VmUndo(&B, ViewB, 0, 3) == STATUS_SUCCESS);
    CHECK(VmUndo(&A, ViewA, 16, 3) == STATUS_PTE_CHANGED);

    CHECK(VmReset(&A, ViewA, 14, 4) == STATUS_SUCCESS);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, ViewA + 16 * PAGE_SIZE, 1)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 1, ViewB + PAGE_SIZE, 2)));
    CHECK(VmUndo(&B, ViewB, 0, 1) == STATUS_SUCCESS);
    CHECK(VmUndo(&B, ViewB, 1, 1) == STATUS_PTE_CHANGED);
    CHECK(VmUndo(&A, ViewA, 17, 1) == STATUS_PTE_CHANGED);
    CHECK(VmUndo(&B, ViewB, 2, 1) == STATUS_PTE_CHANGED);
    CHECK(VmUndo(&A, ViewA, 14, 2) == STATUS_SUCCESS);
    CHECK(UserRead64(&World, 1, ViewB, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 0, ViewA + 17 * PAGE_SIZE, &Status) == 2 && NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 0, ViewA + 14 * PAGE_SIZE, &Status) == 0x5a00 + 14 && NT_SUCCESS(Status));

    CHECK(VmReset(&A, ViewA, 20, 2) == STATUS_SUCCESS);
    CHECK(VmReset(&B, ViewB, 5, 2) == STATUS_SUCCESS);
    CHECK(VmUndo(&A, ViewA, 20, 2) == STATUS_SUCCESS);
    CHECK(VmUndo(&A, ViewA, 22, 1) == STATUS_PTE_CHANGED);
    CHECK(Segment->ResetRoot.NodeCount == 0);

    CHECK(VmReset(&B, ViewB, 0, 2) == STATUS_SUCCESS);
    CHECK(NT_SUCCESS(MiUnmapView(&B, ViewB)));
    CHECK(NT_SUCCESS(MiUnmapView(&A, ViewA)));
    Size = 0;
    CHECK(NT_SUCCESS(MiMapView(&A, Segment, &Again, 0, &Size, MI_PROT_READWRITE, 0)));
    CHECK(VmUndo(&A, Again, 16, 1) == STATUS_SUCCESS);
    CHECK(VmUndo(&A, Again, 16, 1) == STATUS_PTE_CHANGED);
    CHECK(Segment->ResetRoot.NodeCount == 1);
    CHECK(A.ResetRoot.NodeCount == 0 && B.ResetRoot.NodeCount == 0);

    MiSegmentDereference(Segment);
    WorldAttach(&World, 0, NULL);
    WorldAttach(&World, 1, NULL);
    ProcessDestroy(&World, &A);
    ProcessDestroy(&World, &B);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static ULONG64
VmGetWatch(PMI_ADDRESS_SPACE Space, ULONG64 Base, ULONG64 Size, BOOLEAN Reset, ULONG64 *Addresses, ULONG64 Capacity,
           NTSTATUS *Status)
{
    ULONG64 Count = Capacity;

    *Status = MiGetWriteWatch(Space, Base, Size, Reset, Addresses, &Count);
    return Count;
}

static void
VmWriteWatch(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0;
    ULONG64 Plain = 0;
    ULONG64 Place = 0;
    ULONG64 Addresses[16];
    NTSTATUS Status;
    ULONG Old;

    WorldCreate(&World, 256, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 1, &Space);

    CHECK(Alloc(&Space, &Base, KB64, MI_MEM_COMMIT | MI_MEM_WRITE_WATCH, MI_PROT_READWRITE) ==
          STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(Alloc(&Space, &Base, KB64, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_WRITE_WATCH,
                           MI_PROT_READWRITE)));
    CHECK(VmGetWatch(&Space, Base, KB64, FALSE, Addresses, 16, &Status) == 0 && NT_SUCCESS(Status));

    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + PAGE_SIZE, 1)));
    CHECK(UserRead64(&World, 1, Base + 2 * PAGE_SIZE, &Status) == 0);
    CHECK(VmGetWatch(&Space, Base, KB64, FALSE, Addresses, 16, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(Addresses[0] == Base + PAGE_SIZE);

    CHECK(VmGetWatch(&Space, Base, KB64, TRUE, Addresses, 16, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(VmGetWatch(&Space, Base, KB64, FALSE, Addresses, 16, &Status) == 0 && NT_SUCCESS(Status));

    CHECK(NT_SUCCESS(UserWrite64(&World, 1, Base + PAGE_SIZE, 2)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 3 * PAGE_SIZE, 3)));
    CHECK(VmGetWatch(&Space, Base, KB64, FALSE, Addresses, 16, &Status) == 2 && NT_SUCCESS(Status));
    CHECK(Addresses[0] == Base + PAGE_SIZE && Addresses[1] == Base + 3 * PAGE_SIZE);
    CHECK(UserRead64(&World, 0, Base + PAGE_SIZE, &Status) == 2 && NT_SUCCESS(Status));

    CHECK(VmGetWatch(&Space, Base, KB64, TRUE, Addresses, 1, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(VmGetWatch(&Space, Base, KB64, FALSE, Addresses, 16, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(Addresses[0] == Base + 3 * PAGE_SIZE);

    CHECK(NT_SUCCESS(MiResetWriteWatch(&Space, Base, KB64)));
    CHECK(VmGetWatch(&Space, Base, KB64, FALSE, Addresses, 16, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(VmGetWatch(&Space, Base, KB64, FALSE, Addresses, 0, &Status) == 0 && Status == STATUS_INVALID_PARAMETER);
    CHECK(VmGetWatch(&Space, Base, KB64 + PAGE_SIZE, FALSE, Addresses, 16, &Status) == 16 &&
          Status == STATUS_INVALID_PARAMETER);

    CHECK(UserRead64(&World, 0, Base + 5 * PAGE_SIZE, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 5 * PAGE_SIZE, 6)));
    CHECK(VmGetWatch(&Space, Base, KB64, TRUE, Addresses, 16, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(Addresses[0] == Base + 5 * PAGE_SIZE);

    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 6 * PAGE_SIZE, 7)));
    CHECK(VmGetWatch(&Space, Base, KB64, TRUE, Addresses, 16, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(Protect(&Space, Base + 6 * PAGE_SIZE, PAGE_SIZE, MI_PROT_READWRITE | MI_PROT_GUARD, &Old)));
    UserRead64(&World, 0, Base + 6 * PAGE_SIZE, &Status);
    CHECK(Status == STATUS_GUARD_PAGE_VIOLATION);
    CHECK(UserRead64(&World, 0, Base + 6 * PAGE_SIZE, &Status) == 7 && NT_SUCCESS(Status));
    CHECK(VmGetWatch(&Space, Base, KB64, FALSE, Addresses, 16, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 6 * PAGE_SIZE, 8)));
    CHECK(VmGetWatch(&Space, Base, KB64, TRUE, Addresses, 16, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(Addresses[0] == Base + 6 * PAGE_SIZE);

    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 8 * PAGE_SIZE, 4)));
    CHECK(NT_SUCCESS(Free(&Space, Base + 2 * PAGE_SIZE, 2 * PAGE_SIZE, MI_MEM_RELEASE)));
    CHECK(VmGetWatch(&Space, Base + 4 * PAGE_SIZE, KB64 - 4 * PAGE_SIZE, FALSE, Addresses, 16, &Status) == 1 &&
          NT_SUCCESS(Status));
    CHECK(Addresses[0] == Base + 8 * PAGE_SIZE);
    CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
    CHECK(NT_SUCCESS(Free(&Space, Base + 4 * PAGE_SIZE, 0, MI_MEM_RELEASE)));

    CHECK(NT_SUCCESS(Alloc(&Space, &Plain, KB64, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Plain, 5)));
    VmGetWatch(&Space, Plain, KB64, FALSE, Addresses, 16, &Status);
    CHECK(Status == STATUS_INVALID_PARAMETER);
    CHECK(MiResetWriteWatch(&Space, Plain, KB64) == STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(Free(&Space, Plain, 0, MI_MEM_RELEASE)));

    CHECK(NT_SUCCESS(Alloc(&Space, &Place, KB64, MI_MEM_RESERVE | MI_MEM_RESERVE_PLACEHOLDER, MI_PROT_NOACCESS)));
    CHECK(NT_SUCCESS(Alloc(&Space, &Place, KB64, MI_MEM_RESERVE | MI_MEM_REPLACE_PLACEHOLDER | MI_MEM_WRITE_WATCH,
                           MI_PROT_READONLY)));
    CHECK(NT_SUCCESS(Alloc(&Space, &Place, KB64, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(VmGetWatch(&Space, Place, KB64, TRUE, Addresses, 16, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(UserWrite64(&World, 1, Place + PAGE_SIZE, 6)));
    CHECK(VmGetWatch(&Space, Place, KB64, TRUE, Addresses, 16, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(Addresses[0] == Place + PAGE_SIZE);
    CHECK(NT_SUCCESS(Free(&Space, Place, KB64, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER)));
    VmGetWatch(&Space, Place, KB64, FALSE, Addresses, 16, &Status);
    CHECK(Status == STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(Free(&Space, Place, 0, MI_MEM_RELEASE)));

    WorldAttach(&World, 1, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
VmExecutableWriteTrackingReset(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment = NULL;
    ULONG64 View = 0;
    ULONG64 ViewSize = PAGE_SIZE;
    ULONG64 Watch = 0;
    ULONG64 Addresses[4];
    NTSTATUS Status;
    ULONG Old;

    WorldCreate(&World, 256, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 1024);
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 1, &Space);
    CHECK(NT_SUCCESS(MiSetExecutableWriteTracking(&Space, TRUE)));

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, PAGE_SIZE, MI_PROT_EXECUTE_READWRITE,
                                     NULL, NULL, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(MiMapView(&Space, Segment, &View, 0, &ViewSize, MI_PROT_EXECUTE_WRITECOPY, 0)));
    CHECK(UserWrite64(&World, 0, View, 1) == STATUS_EXECUTABLE_MEMORY_WRITE);
    CHECK(NT_SUCCESS(MiFaultWithWriteAllowance(&Space, View, MiFaultWrite, TRUE, TRUE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, View, 1)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, View + 8, 2)));
    CHECK(NT_SUCCESS(Protect(&Space, View, PAGE_SIZE, MI_PROT_EXECUTE_WRITECOPY, &Old)));
    CHECK(UserWrite64(&World, 0, View + 16, 3) == STATUS_EXECUTABLE_MEMORY_WRITE);
    CHECK(NT_SUCCESS(MiFaultWithWriteAllowance(&Space, View + 16, MiFaultWrite, TRUE, TRUE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, View + 16, 3)));
    CHECK(NT_SUCCESS(MiResetExecutableWriteTracking(&Space, View + 24, 1)));
    CHECK(UserWrite64(&World, 0, View + 24, 4) == STATUS_EXECUTABLE_MEMORY_WRITE);
    CHECK(NT_SUCCESS(MiUnmapView(&Space, View)));
    MiSegmentDereference(Segment);

    CHECK(NT_SUCCESS(Alloc(&Space, &Watch, PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_WRITE_WATCH,
                           MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(Protect(&Space, Watch, PAGE_SIZE, MI_PROT_EXECUTE_READWRITE, &Old)));
    CHECK(UserWrite64(&World, 0, Watch, 1) == STATUS_EXECUTABLE_MEMORY_WRITE);
    CHECK(NT_SUCCESS(MiFaultWithWriteAllowance(&Space, Watch, MiFaultWrite, TRUE, TRUE)));
    CHECK(VmGetWatch(&Space, Watch, PAGE_SIZE, FALSE, Addresses, 4, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Watch + 8, 2)));
    CHECK(VmGetWatch(&Space, Watch, PAGE_SIZE, TRUE, Addresses, 4, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(UserWrite64(&World, 0, Watch + 16, 3) == STATUS_EXECUTABLE_MEMORY_WRITE);
    CHECK(NT_SUCCESS(MiFaultWithWriteAllowance(&Space, Watch + 16, MiFaultWrite, TRUE, TRUE)));
    CHECK(VmGetWatch(&Space, Watch, PAGE_SIZE, FALSE, Addresses, 4, &Status) == 1 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiResetExecutableWriteTracking(&Space, Watch, 1)));
    CHECK(VmGetWatch(&Space, Watch, PAGE_SIZE, FALSE, Addresses, 4, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(UserWrite64(&World, 0, Watch + 24, 4) == STATUS_EXECUTABLE_MEMORY_WRITE);
    CHECK(NT_SUCCESS(Free(&Space, Watch, 0, MI_MEM_RELEASE)));

    WorldAttach(&World, 1, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
VmWorkingSetEx(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A, B;
    MI_WORKING_SET_EX_INFORMATION Ws;
    PMI_SEGMENT Segment;
    ULONG64 Private = 0, Reserved = 0, ViewA = 0, ViewB = 0, ViewSize;
    NTSTATUS Status;

    WorldCreate(&World, 512, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 1024);
    ProcessCreate(&World, &A);
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World.System, &B)));
    WorldAttach(&World, 1, &B);

    CHECK(NT_SUCCESS(Alloc(&A, &Private, 4 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Private, 1)));
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&A, Private + 8, &Ws)));
    CHECK(Ws.Valid && Ws.ShareCount == 1 && Ws.Protection == MI_PROT_READWRITE);
    CHECK(!Ws.Shared && !Ws.Locked && !Ws.LargePage);
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&A, Private + PAGE_SIZE, &Ws)));
    CHECK(!Ws.Valid && !Ws.Shared && Ws.ShareCount == 0 && Ws.Protection == 0);

    CHECK(NT_SUCCESS(Alloc(&A, &Reserved, PAGE_SIZE, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&A, Reserved, &Ws)));
    CHECK(!Ws.Valid && !Ws.Shared);
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&A, Private + 0x10000000ULL, &Ws)));
    CHECK(!Ws.Valid && !Ws.Shared);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 2 * PAGE_SIZE, MI_PROT_READWRITE,
                                     NULL, NULL, NULL, 0, &Segment)));
    ViewSize = 0;
    CHECK(NT_SUCCESS(MiMapView(&A, Segment, &ViewA, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    ViewSize = 0;
    CHECK(NT_SUCCESS(MiMapView(&B, Segment, &ViewB, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, ViewA, 7)));
    CHECK(UserRead64(&World, 1, ViewB, &Status) == 7 && NT_SUCCESS(Status));

    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&A, ViewA, &Ws)));
    CHECK(Ws.Valid && Ws.Shared && Ws.ShareCount == 2 && Ws.Protection == MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&B, ViewB, &Ws)));
    CHECK(Ws.Valid && Ws.Shared && Ws.ShareCount == 2);
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&A, ViewA + PAGE_SIZE, &Ws)));
    CHECK(!Ws.Valid && Ws.Shared && Ws.ShareCount == 0);

    CHECK(NT_SUCCESS(MiUnmapView(&B, ViewB)));
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&A, ViewA, &Ws)));
    CHECK(Ws.Valid && Ws.Shared && Ws.ShareCount == 1);

    CHECK(NT_SUCCESS(MiUnmapView(&A, ViewA)));
    MiSegmentDereference(Segment);
    CHECK(NT_SUCCESS(Free(&A, Private, 0, MI_MEM_RELEASE)));
    CHECK(NT_SUCCESS(Free(&A, Reserved, 0, MI_MEM_RELEASE)));
    WorldAttach(&World, 1, NULL);
    ProcessDestroy(&World, &B);
    ProcessDestroy(&World, &A);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static void
VmWorkingSetList(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A, B;
    MI_WORKING_SET_ENTRY Entries[8];
    PMI_SEGMENT Segment;
    ULONG64 Private = 0, Reserved = 0, ViewA = 0, ViewB = 0, ViewSize, Address;
    BOOLEAN More;
    ULONG Count, Index, Seen;
    NTSTATUS Status;

    WorldCreate(&World, 512, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 1024);
    ProcessCreate(&World, &A);
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World.System, &B)));
    WorldAttach(&World, 1, &B);

    Address = 0;
    CHECK(NT_SUCCESS(MiQueryWorkingSetList(&A, &Address, Entries, 8, &Count, &More)));
    CHECK(Count == 0 && !More);

    CHECK(NT_SUCCESS(Alloc(&A, &Private, 8 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(Alloc(&A, &Reserved, PAGE_SIZE, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Private, 1)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Private + 3 * PAGE_SIZE, 1)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Private + 7 * PAGE_SIZE, 1)));

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 2 * PAGE_SIZE, MI_PROT_READWRITE,
                                     NULL, NULL, NULL, 0, &Segment)));
    ViewSize = 0;
    CHECK(NT_SUCCESS(MiMapView(&A, Segment, &ViewA, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    ViewSize = 0;
    CHECK(NT_SUCCESS(MiMapView(&B, Segment, &ViewB, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, ViewA, 7)));
    CHECK(UserRead64(&World, 1, ViewB, &Status) == 7 && NT_SUCCESS(Status));

    Address = 0;
    CHECK(NT_SUCCESS(MiQueryWorkingSetList(&A, &Address, Entries, 8, &Count, &More)));
    CHECK(Count == 4 && !More);
    Seen = 0;
    for (Index = 0; Index < Count; Index++)
    {
        if (Entries[Index].VirtualAddress == Private || Entries[Index].VirtualAddress == Private + 3 * PAGE_SIZE ||
            Entries[Index].VirtualAddress == Private + 7 * PAGE_SIZE)
        {
            CHECK(!Entries[Index].Shared && Entries[Index].ShareCount == 1);
            CHECK(Entries[Index].Protection == MI_PROT_READWRITE);
            Seen++;
        }
        else
        {
            CHECK(Entries[Index].VirtualAddress == ViewA);
            CHECK(Entries[Index].Shared && Entries[Index].ShareCount == 2);
            Seen += 0x10;
        }
        CHECK(Index == 0 || Entries[Index - 1].VirtualAddress < Entries[Index].VirtualAddress);
    }
    CHECK(Seen == 0x13);

    Address = 0;
    Seen = 0;
    do
    {
        CHECK(NT_SUCCESS(MiQueryWorkingSetList(&A, &Address, Entries, 3, &Count, &More)));
        CHECK(Count <= 3);
        Seen += Count;
    } while (More);
    CHECK(Seen == 4);

    Address = 0;
    CHECK(NT_SUCCESS(MiQueryWorkingSetList(&B, &Address, Entries, 8, &Count, &More)));
    CHECK(Count == 1 && !More && Entries[0].VirtualAddress == ViewB && Entries[0].Shared);

    CHECK(NT_SUCCESS(MiUnmapView(&B, ViewB)));
    CHECK(NT_SUCCESS(MiUnmapView(&A, ViewA)));
    MiSegmentDereference(Segment);
    CHECK(NT_SUCCESS(Free(&A, Private, 0, MI_MEM_RELEASE)));
    CHECK(NT_SUCCESS(Free(&A, Reserved, 0, MI_MEM_RELEASE)));
    WorldAttach(&World, 1, NULL);
    ProcessDestroy(&World, &B);
    ProcessDestroy(&World, &A);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static _Thread_local ULONG64 VmVadNextCalls;
PMI_VAD_NODE __real_MiVadNext(PMI_VAD_NODE Node);

PMI_VAD_NODE
__wrap_MiVadNext(PMI_VAD_NODE Node)
{
    VmVadNextCalls++;
    return __real_MiVadNext(Node);
}

static int
VmCompareAddress(const void *Left, const void *Right)
{
    ULONG64 A = *(const ULONG64 *)Left, B = *(const ULONG64 *)Right;

    return (A > B) - (A < B);
}

static void
VmWorkingSetListCost(void)
{
    enum { Small = 512, Chunk = 64 };
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    MI_WORKING_SET_ENTRY Entries[Chunk];
    ULONG64 Bases[Small + 1], Big = 0, BigSize, BigPage, Address, Reads, Visits;
    ULONG Index, Count, Total = 0, Chunks = 0, Expected = 0;
    BOOLEAN More;

    WorldCreate(&World, 4096, 1, 100000);
    ProcessCreate(&World, &A);
    {
        const MI_ARCH_DESCRIPTOR *Arch = A.System->Arch;
        ULONG Top = Arch->PagingLevels - 1;
        ULONG64 Span = 1ULL << Arch->Level[Top].Shift;
        PMI_PTE Slot = MiPtSlot(Arch, MiArchMapFrame(A.RootFrame), Top, 1);

        CHECK(!MiArchPteIsValid(MiArchPteRead(Slot)));
        MachineLastPteRead = NULL;
        CHECK(MiPtNextMappedBoundary(&A, Span) == 2 * Span);
        CHECK(MachineLastPteRead == Slot);
    }
    for (Index = 0; Index < Small; Index++)
    {
        Bases[Index] = 0;
        CHECK(NT_SUCCESS(Alloc(&A, &Bases[Index], PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Bases[Index], Index + 1)));
    }
    BigSize = (sizeof(MI_PTE) == 8) ? (64ULL << 30) : (1ULL << 30);
    CHECK(NT_SUCCESS(Alloc(&A, &Big, BigSize, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    BigPage = Big + BigSize / 2;
    CHECK(NT_SUCCESS(Alloc(&A, &BigPage, PAGE_SIZE, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BigPage, 1)));
    Bases[Small] = BigPage;
    qsort(Bases, Small + 1, sizeof(Bases[0]), VmCompareAddress);

    Address = 0;
    MachinePteReads = 0;
    VmVadNextCalls = 0;
    do
    {
        CHECK(NT_SUCCESS(MiQueryWorkingSetList(&A, &Address, Entries, Chunk, &Count, &More)));
        CHECK(Count <= Chunk && (!More || Count == Chunk));
        for (Index = 0; Index < Count; Index++, Total++)
        {
            if (Total <= Small && Entries[Index].VirtualAddress == Bases[Total])
                Expected++;
            CHECK(!Entries[Index].Shared && Entries[Index].ShareCount == 1);
            CHECK(Entries[Index].Protection == MI_PROT_READWRITE);
        }
        Chunks++;
    } while (More && Chunks <= Small);
    Reads = MachinePteReads;
    Visits = VmVadNextCalls;

    CHECK(Total == Small + 1 && Expected == Small + 1);
    CHECK(Chunks == (Small + 1 + Chunk - 1) / Chunk);
    CHECK(Visits <= Small + 2 * Chunks);
    CHECK(Reads <= 24ULL * (Small + 1) + 64ULL * Chunks);
    if (Visits > Small + 2 * Chunks || Reads > 24ULL * (Small + 1) + 64ULL * Chunks)
        fprintf(stderr, "VmWorkingSetListCost: chunks=%u vad_visits=%llu pte_reads=%llu\n", Chunks,
                (unsigned long long)Visits, (unsigned long long)Reads);

    for (Index = 0; Index <= Small; Index++)
    {
        if (Bases[Index] != BigPage)
            CHECK(NT_SUCCESS(Free(&A, Bases[Index], 0, MI_MEM_RELEASE)));
    }
    CHECK(NT_SUCCESS(Free(&A, Big, 0, MI_MEM_RELEASE)));
    ProcessDestroy(&World, &A);
    WorldExpectClean(&World, 4096);
    WorldDestroy(&World);
}

static void
VmLockRanges(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space, Child;
    MI_WORKING_SET_EX_INFORMATION Ws;
    ULONG64 Base = 0, Size = 16 * PAGE_SIZE, Va, Length, Next;
    LONG64 Resident;
    NTSTATUS Status;
    ULONG i;

    WorldCreate(&World, 256, 1, 256);
    ProcessCreate(&World, &Space);
    ProcessCreate(&World, &Child);
    WorldAttach(&World, 0, &Space);

    MI_RW_ACQUIRE_EXCLUSIVE(&Space.Lock);
    for (i = 0; i < 7; i++)
        CHECK(NT_SUCCESS(MiLockRangeAdd(&Space, 0x40000000ULL + 4 * i * PAGE_SIZE,
                                      0x40000000ULL + (4 * i + 3) * PAGE_SIZE)));
    MiLockRangeRemove(&Space, 0x40001000ULL, 0x40002000ULL);
    CHECK(Space.LockRangeCount == Space.LockRangeCapacity);
    MiHostFailAllocationSize = 2 * Space.LockRangeCapacity * sizeof(MI_LOCK_RANGE);
    CHECK(MiLockRangeRemove(&Space, 0x40005000ULL, 0x40006000ULL) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(MiHostFailAllocationSize == 0);
    CHECK(Space.LockedPages == 20);
    CHECK(MiLockRangeLocked(&Space, 0x40005000ULL, &Next));
    CHECK(MiLockRangeLocked(&Space, 0x40006000ULL, &Next));
    MiLockRangeReset(&Space);
    for (i = 0; i < 20; i++)
        CHECK(NT_SUCCESS(MiLockRangeAdd(&Space, 0x40000000ULL + 2 * i * PAGE_SIZE, 0x40000000ULL + (2 * i + 1) * PAGE_SIZE)));
    CHECK(Space.LockRangeCount == 20 && Space.LockedPages == 20);
    CHECK(NT_SUCCESS(MiLockRangeAdd(&Space, 0x40000000ULL + PAGE_SIZE, 0x40000000ULL + 39 * PAGE_SIZE)));
    CHECK(Space.LockRangeCount == 1 && Space.LockedPages == 39);
    MiLockRangeRemove(&Space, 0x40000000ULL, 0x40000000ULL + 40 * PAGE_SIZE);
    CHECK(Space.LockRangeCount == 0 && Space.LockedPages == 0);
    {
        UCHAR Expected[64] = {0};
        ULONG64 Seed = 0xB47C6A21ULL;
        ULONG Round;

        for (Round = 0; Round < 512; Round++)
        {
            ULONG First = (ULONG)(Rng(&Seed) % RTL_NUMBER_OF(Expected));
            ULONG Last = First + 1 + (ULONG)(Rng(&Seed) % (RTL_NUMBER_OF(Expected) - First));
            BOOLEAN Add = (BOOLEAN)(Rng(&Seed) & 1);
            ULONG Count = 0;

            if (Add)
                CHECK(NT_SUCCESS(MiLockRangeAdd(&Space, 0x40000000ULL + (ULONG64)First * PAGE_SIZE,
                                                0x40000000ULL + (ULONG64)Last * PAGE_SIZE)));
            else
                MiLockRangeRemove(&Space, 0x40000000ULL + (ULONG64)First * PAGE_SIZE,
                                  0x40000000ULL + (ULONG64)Last * PAGE_SIZE);
            for (i = First; i < Last; i++)
                Expected[i] = Add;
            for (i = 0; i < RTL_NUMBER_OF(Expected); i++)
            {
                BOOLEAN Locked = MiLockRangeLocked(&Space, 0x40000000ULL + (ULONG64)i * PAGE_SIZE, &Next);

                CHECK(Locked == (Expected[i] != 0));
                Count += Expected[i];
            }
            CHECK(Space.LockedPages == Count);
            CHECK(MiLockRangePages(&Space, 0x40000000ULL,
                                   0x40000000ULL + RTL_NUMBER_OF(Expected) * PAGE_SIZE) == Count);
        }
        MiLockRangeRemove(&Space, 0x40000000ULL, 0x40000000ULL + RTL_NUMBER_OF(Expected) * PAGE_SIZE);
        CHECK(Space.LockRangeCount == 0 && Space.LockedPages == 0);
    }
    MI_RW_RELEASE_EXCLUSIVE(&Space.Lock);

    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    for (i = 0; i < 16; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + i * PAGE_SIZE, i)));

    MI_RW_ACQUIRE_EXCLUSIVE(&Space.Lock);
    CHECK(NT_SUCCESS(MiLockRangeAdd(&Space, Base + 2 * PAGE_SIZE, Base + 4 * PAGE_SIZE)));
    CHECK(NT_SUCCESS(MiLockRangeAdd(&Space, Base + 6 * PAGE_SIZE, Base + 8 * PAGE_SIZE)));
    CHECK(Space.LockRangeCount == 2 && Space.LockedPages == 4);
    CHECK(NT_SUCCESS(MiLockRangeAdd(&Space, Base + 4 * PAGE_SIZE, Base + 6 * PAGE_SIZE)));
    CHECK(Space.LockRangeCount == 1 && Space.LockedPages == 6);
    CHECK(NT_SUCCESS(MiLockRangeAdd(&Space, Base + 3 * PAGE_SIZE, Base + 5 * PAGE_SIZE)));
    CHECK(Space.LockRangeCount == 1 && Space.LockedPages == 6);
    CHECK(MiLockRangePages(&Space, Base, Base + 16 * PAGE_SIZE) == 6);
    CHECK(MiLockRangePages(&Space, Base + 3 * PAGE_SIZE, Base + 10 * PAGE_SIZE) == 5);
    CHECK(MiLockRangeLocked(&Space, Base + 2 * PAGE_SIZE, &Next) && Next == Base + 8 * PAGE_SIZE);
    CHECK(!MiLockRangeLocked(&Space, Base, &Next) && Next == Base + 2 * PAGE_SIZE);
    CHECK(!MiLockRangeLocked(&Space, Base + 8 * PAGE_SIZE, &Next) && Next == ~0ULL);
    MiLockRangeRemove(&Space, Base + 4 * PAGE_SIZE, Base + 5 * PAGE_SIZE);
    CHECK(Space.LockRangeCount == 2 && Space.LockedPages == 5);
    MI_RW_RELEASE_EXCLUSIVE(&Space.Lock);
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&Space, Base + 2 * PAGE_SIZE, &Ws)) && Ws.Valid && Ws.Locked);
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&Space, Base + 4 * PAGE_SIZE, &Ws)) && Ws.Valid && !Ws.Locked);

    Resident = MI_ATOMIC_READ64(&Space.ResidentPages);
    CHECK(MiTrimAddressSpace(&Space, 64, TRUE) == 11);
    CHECK(MI_ATOMIC_READ64(&Space.ResidentPages) == Resident - 11);
    for (i = 0; i < 16; i++)
        CHECK(UserRead64(&World, 0, Base + i * PAGE_SIZE, &Status) == i && NT_SUCCESS(Status));
    CHECK(MiUnlockVirtualRange(&Space, Base, Base + 4 * PAGE_SIZE) == STATUS_NOT_LOCKED);
    CHECK(MiLockRangePages(&Space, Base, Base + 4 * PAGE_SIZE) == 2);
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&Space, Base, &Ws)) && !Ws.Valid);
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&Space, Base + 2 * PAGE_SIZE, &Ws)) && Ws.Valid && Ws.Locked);
    CHECK(MiTrimRange(&Space, Base, Base + 4 * PAGE_SIZE) == 0);
    CHECK(MiTrimAddressSpace(&Space, 64, TRUE) == 9);

    Va = Base + 3 * PAGE_SIZE;
    Length = 4 * PAGE_SIZE;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Space, &Va, &Length, MI_MEM_DECOMMIT)));
    CHECK(Space.LockRangeCount == 2 && Space.LockedPages == 2);
    CHECK(MiLockRangePages(&Space, Base, Base + 16 * PAGE_SIZE) == 2);

    CHECK(NT_SUCCESS(MiCloneAddressSpace(&Space, &Child)));
    CHECK(Child.LockRangeCount == 0 && Child.LockedPages == 0 && Space.LockedPages == 2);

    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Space, &Base, &Size, MI_MEM_RELEASE)));
    CHECK(Space.LockRangeCount == 0 && Space.LockedPages == 0);
    CHECK(MiPtCheck(&Space) == 0 && World.Machine.StaleTlbUses == 0);
    ProcessDestroy(&World, &Child);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static PMI_PTE VmDirtySlot;

static void
VmDirtyDuringPteUpdate(PMI_PTE Slot)
{
    if (Slot == VmDirtySlot)
    {
        MI_PTE Pte = __atomic_load_n(Slot, __ATOMIC_SEQ_CST);

        MachineBeforePteUpdate = NULL;
        __atomic_store_n(Slot, MiArchPteSetDirty(Pte, TRUE), __ATOMIC_SEQ_CST);
    }
}

static void
VmTrimConcurrentDirty(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0;
    PMI_PTE Slot;

    WorldCreate(&World, 256, 1, 256);
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 0, &Space);
    CHECK(NT_SUCCESS(Alloc(&Space, &Base, PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base, 1)));
    Slot = MiPtLookup(&Space, Base, NULL);
    MiArchPteWrite(Slot, MiArchPteSetDirty(MiArchPteRead(Slot), FALSE));
    VmDirtySlot = Slot;
    MachineBeforePteUpdate = VmDirtyDuringPteUpdate;
    CHECK(MiTrimAddressSpace(&Space, 1, FALSE) == 0);
    CHECK(MachineBeforePteUpdate == NULL);
    CHECK(MiArchPteIsDirty(MiArchPteRead(Slot)));
    CHECK(MiTrimRange(&Space, 0x100000000ULL, 0x20000000000ULL) == 0);
    WorldAttach(&World, 0, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
VmDecommitLockSplitFailure(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    MI_MEMORY_INFORMATION Info;
    ULONG64 Base = 0, Size = 28 * PAGE_SIZE, At, Length, Next;
    ULONG i;

    WorldCreate(&World, 256, 1, 256);
    ProcessCreate(&World, &Space);
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    MI_RW_ACQUIRE_EXCLUSIVE(&Space.Lock);
    for (i = 0; i < 7; i++)
        CHECK(NT_SUCCESS(MiLockRangeAdd(&Space, Base + 4 * i * PAGE_SIZE,
                                       Base + (4 * i + 3) * PAGE_SIZE)));
    CHECK(NT_SUCCESS(MiLockRangeRemove(&Space, Base + PAGE_SIZE, Base + 2 * PAGE_SIZE)));
    CHECK(Space.LockRangeCount == Space.LockRangeCapacity);
    MI_RW_RELEASE_EXCLUSIVE(&Space.Lock);

    At = Base + 5 * PAGE_SIZE;
    Length = PAGE_SIZE;
    MiHostFailAllocationSize = 2 * Space.LockRangeCapacity * sizeof(MI_LOCK_RANGE);
    CHECK(MiFreeVirtualMemory(&Space, &At, &Length, MI_MEM_DECOMMIT) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(MiHostFailAllocationSize == 0);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, At, &Info)) && Info.State == MI_MEM_COMMIT);
    MI_RW_ACQUIRE_SHARED(&Space.Lock);
    CHECK(Space.LockedPages == 20);
    CHECK(MiLockRangeLocked(&Space, At, &Next));
    CHECK(MiLockRangeLocked(&Space, At + PAGE_SIZE, &Next));
    MI_RW_RELEASE_SHARED(&Space.Lock);
    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Space, &Base, &Size, MI_MEM_RELEASE)));
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
VmAllocationGranularity(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base, Size;

    WorldCreate(&World, 64, 1, 64);
    ProcessCreate(&World, &Space);
    CHECK(Space.Granularity == MI_ALLOCATION_GRANULARITY);
    Base = 0x40003000ULL;
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    CHECK(Base == 0x40000000ULL);
    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Space, &Base, &Size, MI_MEM_RELEASE)));

    Space.Granularity = PAGE_SIZE;
    Base = 0x40003000ULL;
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(Base == 0x40003000ULL && Size == PAGE_SIZE);
    Base = 0x40004000ULL;
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    CHECK(Base == 0x40004000ULL);
    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Space, &Base, &Size, MI_MEM_RELEASE)));
    Base = 0x40003000ULL;
    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Space, &Base, &Size, MI_MEM_RELEASE)));
    Base = 0;
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    CHECK(Base != 0 && (Base & (PAGE_SIZE - 1)) == 0);
    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Space, &Base, &Size, MI_MEM_RELEASE)));

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 64);
    WorldDestroy(&World);
}

static void
VmQueryRuns(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    MI_MEMORY_INFORMATION Info;
    ULONG64 Base = 0, Size = 0x400000, Other, Table;

    WorldCreate(&World, 256, 1, 256);
    ProcessCreate(&World, &Space);
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    Table = (Base + 0x30000 + 0x1FFFFF) & ~0x1FFFFFULL;
    Other = Base;
    CHECK(NT_SUCCESS(Alloc(&Space, &Other, 0x8000, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    Other = Base + 0x8000;
    CHECK(NT_SUCCESS(Alloc(&Space, &Other, 0x4000, MI_MEM_COMMIT, MI_PROT_READONLY)));
    Other = Base + 0xC000;
    CHECK(NT_SUCCESS(Alloc(&Space, &Other, 0x2000, MI_MEM_COMMIT, MI_PROT_READWRITE | MI_PROT_GUARD)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x1000, 1)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x6000, 2)));
    Other = Base + 0x20000;
    CHECK(NT_SUCCESS(Alloc(&Space, &Other, 0x4000, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(Free(&Space, Base + 0x21000, 0x2000, MI_MEM_DECOMMIT)));
    Other = Table - 0x2000;
    CHECK(NT_SUCCESS(Alloc(&Space, &Other, 0x4000, MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Table, 3)));

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 0x8000 && Info.Protect == MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x2000, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 0x6000 && Info.Protect == MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x8000, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 0x4000 && Info.Protect == MI_PROT_READONLY);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0xC000, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 0x2000 &&
          Info.Protect == (MI_PROT_READWRITE | MI_PROT_GUARD));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0xE000, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == 0x12000 && Info.Protect == 0);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x20000, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 0x1000);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x21000, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == 0x2000);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x23000, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 0x1000);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x24000, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.BaseAddress + Info.RegionSize == Table - 0x2000);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Table - 0x2000, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 0x4000 && Info.Protect == MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Table + 0x2000, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.BaseAddress + Info.RegionSize == Base + 0x400000);

    CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
VmRotateLifecycle(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0, Reserved = 0;
    MI_FRAME_NUMBER Mapped[2], Regular[2], Swapped[2], After[2];
    NTSTATUS Status;

    WorldCreate(&World, 256, 2, 256);
    World.Machine.StrictTlb = TRUE;
    ProcessCreate(&World, &Space);
    WorldAttach(&World, 1, &Space);
    CHECK(NT_SUCCESS(Alloc(&Space, &Reserved, 2 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_ROTATE,
                           MI_PROT_READWRITE)));
    CHECK(MiRotateQuery(&Space, Reserved, PAGE_SIZE, Mapped, Regular) == STATUS_INVALID_PAGE_PROTECTION);
    CHECK(NT_SUCCESS(Free(&Space, Reserved, 0, MI_MEM_RELEASE)));
    MiHostFailAllocationSize = 2 * sizeof(MI_FRAME_NUMBER);
    Status = Alloc(&Space, &Base, 2 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_ROTATE,
                   MI_PROT_READWRITE);
    CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(MiHostFailAllocationSize == 0);
    CHECK(Space.VadRoot.NodeCount == 0);
    CHECK(Space.CommittedPages == 0 && World.System.CommittedPages == 0);
    if (Space.VadRoot.NodeCount != 0)
        CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
    Base = 0;
    CHECK(NT_SUCCESS(Alloc(&Space, &Base, 2 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_ROTATE,
                           MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(MiRotateQuery(&Space, Base, 2 * PAGE_SIZE, Mapped, Regular)));
    CHECK(Mapped[0] == Regular[0] && Mapped[1] == Regular[1] && Regular[0] != Regular[1]);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base, 0x1234)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + PAGE_SIZE, 0x5678)));
    Swapped[0] = Regular[1];
    Swapped[1] = Regular[0];
    CHECK(NT_SUCCESS(MiRotateApply(&Space, Base, 2 * PAGE_SIZE, Swapped, 0)));
    CHECK(NT_SUCCESS(MiRotateQuery(&Space, Base, 2 * PAGE_SIZE, Mapped, After)));
    CHECK(Mapped[0] == Swapped[0] && Mapped[1] == Swapped[1]);
    CHECK(After[0] == Regular[0] && After[1] == Regular[1]);
    CHECK(UserRead64(&World, 1, Base, &Status) == 0x5678 && NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 1, Base + PAGE_SIZE, &Status) == 0x1234 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiRotateApply(&Space, Base, 2 * PAGE_SIZE, NULL, 0)));
    CHECK(UserRead64(&World, 1, Base, &Status) == 0x1234 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
    CHECK(World.Machine.StaleTlbUses == 0 && World.Machine.BreakBeforeMakeViolations == 0);
    WorldAttach(&World, 1, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

typedef struct _ROTATE_RESERVE_WORKER
{
    PMI_ADDRESS_SPACE Space;
    ULONG64 Base;
    NTSTATUS Status;
    volatile LONG Entered;
    volatile LONG Resume;
} ROTATE_RESERVE_WORKER;

static void *
VmRotateReserveWorker(void *Argument)
{
    ROTATE_RESERVE_WORKER *Worker = Argument;

    MiHostCpu = 1;
    MiHostPauseAllocationSize = 2 * sizeof(MI_FRAME_NUMBER);
    MiHostAllocationEntered = &Worker->Entered;
    MiHostAllocationResume = &Worker->Resume;
    Worker->Status = Alloc(Worker->Space, &Worker->Base, 2 * PAGE_SIZE,
                           MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_ROTATE, MI_PROT_READWRITE);
    return NULL;
}

static void
VmRotateConcurrentReservation(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ROTATE_RESERVE_WORKER Worker = {0};
    pthread_t Thread;
    ULONG64 Other = 0x40000000ULL;
    NTSTATUS Status;
    ULONG i;

    WorldCreate(&World, 256, 2, 1000);
    ProcessCreate(&World, &Space);
    Worker.Space = &Space;
    Worker.Base = Other;
    MI_ASSERT(pthread_create(&Thread, NULL, VmRotateReserveWorker, &Worker) == 0);
    for (i = 0; i < 1000000 && !__atomic_load_n(&Worker.Entered, __ATOMIC_ACQUIRE); i++)
        sched_yield();
    CHECK(__atomic_load_n(&Worker.Entered, __ATOMIC_ACQUIRE) != 0);
    Status = Alloc(&Space, &Other, 2 * PAGE_SIZE, MI_MEM_RESERVE, MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(Status));
    __atomic_store_n(&Worker.Resume, 1, __ATOMIC_RELEASE);
    MI_ASSERT(pthread_join(Thread, NULL) == 0);
    CHECK(Worker.Status == STATUS_CONFLICTING_ADDRESSES);
    if (NT_SUCCESS(Status))
        CHECK(NT_SUCCESS(Free(&Space, Other, 0, MI_MEM_RELEASE)));
    if (NT_SUCCESS(Worker.Status))
        CHECK(NT_SUCCESS(Free(&Space, Worker.Base, 0, MI_MEM_RELEASE)));
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
VmRotatePageFailure(void)
{
    ULONG Available;
    BOOLEAN SawFailure = FALSE, SawSuccess = FALSE;

    for (Available = 0; Available <= 8; Available++)
    {
        TEST_WORLD World;
        MI_ADDRESS_SPACE Space;
        ULONG64 Base = 0x40000000ULL;
        ULONG Held[64], Count = 0, Frame, i;
        NTSTATUS Status;

        WorldCreate(&World, 64, 1, 1000);
        ProcessCreate(&World, &Space);
        while ((Frame = MiPfnAllocatePage(&World.System.Pfn, MI_ALLOCATE_NO_RECLAIM | TEST_ANY_FRAME)) != MI_FRAME_INVALID)
            Held[Count++] = Frame;
        for (i = 0; i < Available; i++)
            MiPfnFreePage(&World.System.Pfn, Held[--Count]);

        Status = Alloc(&Space, &Base, 3 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_ROTATE,
                       MI_PROT_READWRITE);
        if (NT_SUCCESS(Status))
        {
            SawSuccess = TRUE;
            CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
        }
        else
        {
            SawFailure = TRUE;
            CHECK(Status == STATUS_NO_MEMORY);
            CHECK(Space.VadRoot.NodeCount == 0);
            CHECK(Space.CommittedPages == 0 && World.System.CommittedPages == 0);
        }
        for (i = 0; i < Count; i++)
            MiPfnFreePage(&World.System.Pfn, Held[i]);
        ProcessDestroy(&World, &Space);
        WorldExpectClean(&World, 64);
        WorldDestroy(&World);
    }
    CHECK(SawFailure && SawSuccess);
}

static BOOLEAN
VmCommitOwnerCharge(PVOID Context, LONG64 Pages)
{
    *(LONG64 *)Context += Pages;
    return TRUE;
}

static VOID
VmCommitOwnerReturn(PVOID Context, LONG64 Pages)
{
    *(LONG64 *)Context -= Pages;
}

static void
VmCommitTableOutOfMemory(void)
{
    ULONG Available, Mode;
    BOOLEAN SawPartial = FALSE;

    for (Mode = 0; Mode < 2; Mode++)
    for (Available = 0; Available <= 4; Available++)
    {
        TEST_WORLD World;
        MI_ADDRESS_SPACE Space;
        MI_MEMORY_INFORMATION Info;
        ULONG64 Span = (ULONG64)PAGE_SIZE * (PAGE_SIZE / sizeof(MI_PTE));
        ULONG64 Base = 0x40000000ULL, Size = 2 * Span, Start, Length;
        ULONG Held[64], Count = 0, Frame, i, Committed = 0;
        LONG64 OwnerPages = 0;
        NTSTATUS Status;

        WorldCreate(&World, 64, 1, 1000);
        ProcessCreate(&World, &Space);
        World.System.ChargeOwnerCommit = VmCommitOwnerCharge;
        World.System.ReturnOwnerCommit = VmCommitOwnerReturn;
        Space.CommitOwner = &OwnerPages;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Base, &Size, MI_MEM_RESERVE, MI_PROT_READWRITE)));
        if (Mode != 0)
        {
            Start = Base + Span - PAGE_SIZE;
            Length = PAGE_SIZE;
            CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Start, &Length, MI_MEM_COMMIT, MI_PROT_READWRITE)));
        }
        while ((Frame = MiPfnAllocatePage(&World.System.Pfn, MI_ALLOCATE_NO_RECLAIM | TEST_ANY_FRAME)) != MI_FRAME_INVALID)
            Held[Count++] = Frame;
        for (i = 0; i < Available; i++)
            MiPfnFreePage(&World.System.Pfn, Held[--Count]);

        Start = Base + Span - PAGE_SIZE;
        Length = 2 * PAGE_SIZE;
        Status = MiAllocateVirtualMemory(&Space, &Start, &Length, MI_MEM_COMMIT, MI_PROT_READWRITE);
        CHECK(Status == STATUS_NO_MEMORY || NT_SUCCESS(Status));
        if (Available == 0)
            CHECK(Status == STATUS_NO_MEMORY);
        for (i = 0; i < 2; i++)
        {
            CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + Span - PAGE_SIZE + i * PAGE_SIZE, &Info)));
            Committed += Info.State == MI_MEM_COMMIT;
        }
        CHECK(Space.CommittedPages == Committed);
        CHECK(World.System.CommittedPages == Committed);
        CHECK(OwnerPages == Committed);
        if (Mode == 0 && Status == STATUS_NO_MEMORY && Committed == 1)
            SawPartial = TRUE;
        for (i = 0; i < Count; i++)
            MiPfnFreePage(&World.System.Pfn, Held[i]);
        CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
        CHECK(OwnerPages == 0);
        ProcessDestroy(&World, &Space);
        WorldExpectClean(&World, 64);
        WorldDestroy(&World);
    }
    CHECK(SawPartial);
}

static
void
VmReleaseFlushesOnce(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    MACHINE_FAULT_ROUTINE Fault;
    ULONG64 Base = 0;
    ULONG64 Available;
    LONG64 Invalidations;
    NTSTATUS Status;
    ULONG Page;
    ULONG Cpu;

    WorldCreate(&World, 1024, 4, 100000);
    World.Machine.StrictTlb = TRUE;
    ProcessCreate(&World, &Space);
    for (Cpu = 1; Cpu < 4; Cpu++)
        WorldAttach(&World, Cpu, &Space);
    CHECK(NT_SUCCESS(Alloc(&Space, &Base, 256 * PAGE_SIZE, MI_MEM_COMMIT | MI_MEM_RESERVE, MI_PROT_READWRITE)));
    for (Page = 0; Page < 256; Page++)
        CHECK(NT_SUCCESS(UserWrite64(&World, Page % 4, Base + Page * PAGE_SIZE, Page + 1)));
    for (Page = 0; Page < 256; Page++)
        CHECK(UserRead64(&World, (Page + 1) % 4, Base + Page * PAGE_SIZE, &Status) == Page + 1 && NT_SUCCESS(Status));
    CHECK(Space.PrivatePages == 256);
    MiPfnDrainCaches(&World.System.Pfn);
    Available = MiPfnAvailablePages(&World.System.Pfn);

    Invalidations = World.Machine.TlbInvalidations;
    CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
    CHECK(World.Machine.TlbInvalidations == Invalidations + 1);
    CHECK(Space.PrivatePages == 0);
    CHECK(Space.CommittedPages == 0);
    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(MiPfnAvailablePages(&World.System.Pfn) >= Available + 256);
    CHECK(MiPfnDbCheck(&World.System.Pfn) == 0);

    Fault = World.Machine.Fault;
    World.Machine.Fault = NULL;
    for (Cpu = 0; Cpu < 4; Cpu++)
    {
        for (Page = Cpu; Page < 256; Page += 4)
        {
            UserRead64(&World, Cpu, Base + Page * PAGE_SIZE, &Status);
            CHECK(Status == STATUS_ACCESS_VIOLATION);
        }
    }
    World.Machine.Fault = Fault;
    CHECK(MiPtCheck(&Space) == 0);

    for (Cpu = 1; Cpu < 4; Cpu++)
        WorldAttach(&World, Cpu, NULL);
    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 1024);
    WorldDestroy(&World);
}

void
TestVm(void)
{
    VmReleaseFlushesOnce();
    VmCommitTableOutOfMemory();
    VmRotateConcurrentReservation();
    VmRotatePageFailure();
    VmRotateLifecycle();
    VmWindowsProtection();
    VmExecutableWriteTracking();
    VmDynamicCodeEcExemption();
    VmCommitDecommitBatch();
    VmReserveCommitMatrix();
    VmMemCommitAndLimits();
    VmAddressRequirements();
    VmPlaceholders();
    VmWriteWatch();
    VmResetPages();
    VmResetSectionPages();
    VmExecutableWriteTrackingReset();
    VmWorkingSetEx();
    VmWorkingSetList();
    VmWorkingSetListCost();
    VmLockRanges();
    VmTrimConcurrentDirty();
    VmDecommitLockSplitFailure();
    VmAllocationGranularity();
    VmQueryRuns();
}

static
void
FaultGuardAndCounters(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    MI_MEMORY_INFORMATION Info;
    ULONG64 Base = 0;
    NTSTATUS Status;
    ULONG Old;

    WorldCreate(&World, 1024, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    ProcessCreate(&World, &Space);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, 0x10000, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(Protect(&Space, Base + 0x1000, 0x1000, MI_PROT_READWRITE | MI_PROT_GUARD, &Old)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x1000, &Info)));
    CHECK(Info.Protect == (MI_PROT_READWRITE | MI_PROT_GUARD) && Info.RegionSize == 0x1000);

    CHECK(UserWrite64(&World, 0, Base + 0x1000, 5) == STATUS_GUARD_PAGE_VIOLATION);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x1000, 5)));
    CHECK(UserRead64(&World, 0, Base + 0x1000, &Status) == 5);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x1000, &Info)));
    CHECK(Info.Protect == MI_PROT_READWRITE);

    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x2000, 7)));
    CHECK(NT_SUCCESS(Protect(&Space, Base + 0x2000, 0x1000, MI_PROT_READWRITE | MI_PROT_GUARD, &Old)));
    UserRead64(&World, 0, Base + 0x2000, &Status);
    CHECK(Status == STATUS_GUARD_PAGE_VIOLATION);
    CHECK(UserRead64(&World, 0, Base + 0x2000, &Status) == 7 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + 0x2000, &Info)));
    CHECK(Info.Protect == MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(Protect(&Space, Base + 0x2000, 0x1000, MI_PROT_READWRITE, &Old)));
    CHECK(Old == MI_PROT_READWRITE);

    CHECK(MI_ATOMIC_READ64(&Space.DemandZeroFaults) == 2);
    CHECK(MI_ATOMIC_READ64(&Space.TransitionFaults) == 1);

    MI_FAULT_TRACE Trace;
    CHECK(NT_SUCCESS(MiTraceFault(&Space, Base + 0x3000, MiFaultRead, TRUE, FALSE, &Trace)));
    CHECK(Trace.Kind == MiSoftDemandZero && !Trace.CopyOnWrite);
    CHECK(Trace.Bytes == 0 && Trace.File == NULL);
    UserRead64(&World, 0, Base + 0x3000, &Status);
    CHECK(MI_ATOMIC_READ64(&Space.DemandZeroFaults) == 3);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x3000, 9)));
    CHECK(MI_ATOMIC_READ64(&Space.DirtyFaults) == 0);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x3008, 9)));
    CHECK(MI_ATOMIC_READ64(&Space.DirtyFaults) == 0);

    {
        ULONG64 Stack = 0;
        ULONG64 Top, Guard, Size;
        ULONG Grown = 0;
        ULONG64 Probe;

        CHECK(NT_SUCCESS(Alloc(&Space, &Stack, 0x100000, MI_MEM_RESERVE, MI_PROT_READWRITE)));
        Top = Stack + 0x100000;
        Guard = Top - 0x3000;
        Size = 0x2000;
        Probe = Top - 0x2000;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Probe, &Size, MI_MEM_COMMIT, MI_PROT_READWRITE)));
        Size = 0x1000;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Guard, &Size, MI_MEM_COMMIT,
                                                 MI_PROT_READWRITE | MI_PROT_GUARD)));

        for (Probe = Top - 8; Probe >= Top - 0x20000; Probe -= 0x1000)
        {
            NTSTATUS Touch = UserWrite64(&World, 0, Probe, Probe);

            if (Touch == STATUS_GUARD_PAGE_VIOLATION)
            {
                ULONG64 Next = (Probe & ~0xFFFULL) - 0x1000;

                Size = 0x1000;
                CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Next, &Size, MI_MEM_COMMIT,
                                                         MI_PROT_READWRITE | MI_PROT_GUARD)));
                Touch = UserWrite64(&World, 0, Probe, Probe);
                Grown++;
            }

            CHECK(NT_SUCCESS(Touch));
        }

        CHECK(Grown == 0x20000 / 0x1000 - 2);
        for (Probe = Top - 8; Probe >= Top - 0x20000; Probe -= 0x1000)
            CHECK(UserRead64(&World, 0, Probe, &Status) == Probe);

        CHECK(NT_SUCCESS(Free(&Space, Stack, 0, MI_MEM_RELEASE)));
    }

    {
        ULONG64 Stack = 0, Top, Guard, Size, Limit, Next, Probe;
        MI_MEMORY_INFORMATION Info;

        CHECK(NT_SUCCESS(Alloc(&Space, &Stack, KB64, MI_MEM_RESERVE, MI_PROT_READWRITE)));
        Top = Stack + KB64;
        Limit = Top - PAGE_SIZE;
        Size = PAGE_SIZE;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Limit, &Size, MI_MEM_COMMIT, MI_PROT_READWRITE)));
        Size = 3 * PAGE_SIZE;
        Guard = Limit - Size;
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &Guard, &Size, MI_MEM_COMMIT,
                                                 MI_PROT_READWRITE | MI_PROT_GUARD)));
        Next = Top;
        CHECK(MiGrowUserStack(&Space, Top, Top, Limit, Stack, 0, Size, &Next) == STATUS_GUARD_PAGE_VIOLATION);
        CHECK(!Next);
        CHECK(MiGrowUserStack(&Space, Stack - 1, Top, Limit, Stack, 0, Size, &Next) == STATUS_GUARD_PAGE_VIOLATION);
        CHECK(!Next);
        CHECK(MiGrowUserStack(&Space, Stack + 8, Top, Limit, Stack + 8, 0, Size, &Next) == STATUS_GUARD_PAGE_VIOLATION);
        CHECK(!Next);
        for (ULONG Skip = 1; Skip <= 3; ++Skip)
        {
            Probe = Limit - Skip * PAGE_SIZE + 8;
            CHECK(UserWrite64(&World, 0, Probe, Probe) == STATUS_GUARD_PAGE_VIOLATION);
            CHECK(MiGrowUserStack(&Space, Probe, Top, Limit, Stack, 0, Size, &Next) == STATUS_SUCCESS);
            CHECK(Next == Probe - 8);
            Limit = Next;
            CHECK(NT_SUCCESS(UserWrite64(&World, 0, Probe, Probe)));
            CHECK(UserRead64(&World, 0, Probe, &Status) == Probe && NT_SUCCESS(Status));
            CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Limit, &Info)));
            CHECK(Info.State == MI_MEM_COMMIT && Info.Protect == MI_PROT_READWRITE && Info.RegionSize == Top - Limit);
            CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Limit - Size, &Info)));
            CHECK(Info.Protect == (MI_PROT_READWRITE | MI_PROT_GUARD) && Info.RegionSize == Size);
        }
        Probe = Limit - PAGE_SIZE;
        CHECK(UserWrite64(&World, 0, Probe, Probe) == STATUS_GUARD_PAGE_VIOLATION);
        CHECK(MiGrowUserStack(&Space, Probe, Top, Limit, Stack, 4 * PAGE_SIZE, Size, &Next) == STATUS_SUCCESS);
        CHECK(Next == Probe);
        Limit = Next;
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Limit - 5 * PAGE_SIZE, &Info)));
        CHECK(Info.Protect == (MI_PROT_READWRITE | MI_PROT_GUARD) && Info.RegionSize == 5 * PAGE_SIZE);
        Probe = Limit - 5 * PAGE_SIZE;
        CHECK(UserWrite64(&World, 0, Probe, Probe) == STATUS_GUARD_PAGE_VIOLATION);
        CHECK(MiGrowUserStack(&Space, Probe, Top, Limit, Stack, 4 * PAGE_SIZE, Size, &Next) == STATUS_STACK_OVERFLOW);
        CHECK(Next == Stack + PAGE_SIZE);
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Stack, &Info)));
        CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == PAGE_SIZE);
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Next, &Info)));
        CHECK(Info.Protect == MI_PROT_READWRITE && Info.RegionSize == Top - Next);
        CHECK(NT_SUCCESS(Free(&Space, Stack, 0, MI_MEM_RELEASE)));
    }

    CHECK(MachineAccessMemory(&World.Machine, 0, Base, NULL, 1, MachineRead, FALSE) == STATUS_SUCCESS);
    CHECK(UserRead64(&World, 0, 0x1000, &Status) == 0xDEADDEADDEADDEADULL && Status == STATUS_ACCESS_VIOLATION);
    CHECK(MiFault(&Space, Space.HighestVa + 0x100000, MiFaultRead, TRUE) == STATUS_ACCESS_VIOLATION);

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 1024);
    WorldDestroy(&World);
}

static
void
FaultOutOfMemory(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Touched = 0;
    ULONG i;

    WorldCreate(&World, 256, 1, 100000);
    ProcessCreate(&World, &Space);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, 1024 * 4096, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));

    for (i = 0; i < 1024; i++)
    {
        Status = UserWrite64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, i);
        if (!NT_SUCCESS(Status))
            break;
        Touched++;
    }

    CHECK(Status == STATUS_NO_MEMORY);
    CHECK(Touched > 200 && Touched < 256);

    for (i = 0; i < Touched; i++)
        CHECK(UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, NULL) == i);

    CHECK(NT_SUCCESS(Free(&Space, Base, 64 * 4096, MI_MEM_DECOMMIT)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + (ULONG64)Touched * PAGE_SIZE, 1)));

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static
void
FaultTableOutOfMemory(void)
{
    ULONG Available, Mode;

    for (Mode = 0; Mode < 2; Mode++)
    for (Available = 0; Available < MiArchDescribe()->PagingLevels; Available++)
    {
        TEST_WORLD World;
        MI_ADDRESS_SPACE Space;
        PMI_SEGMENT Segment = NULL;
        ULONG64 Base = 0, Size = PAGE_SIZE;
        ULONG Held[64];
        ULONG Count = 0;
        ULONG Frame, i;

        WorldCreate(&World, 64, 1, 1000);
        ProcessCreate(&World, &Space);
        if (Mode == 0)
        {
            CHECK(NT_SUCCESS(Alloc(&Space, &Base, PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                   MI_PROT_READWRITE)));
        }
        else
        {
            CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, PAGE_SIZE,
                                             MI_PROT_READWRITE, NULL, NULL, NULL, 0, &Segment)));
            CHECK(NT_SUCCESS(MiMapView(&Space, Segment, &Base, 0, &Size, MI_PROT_READWRITE, 0)));
        }

        while ((Frame = MiPfnAllocatePage(&World.System.Pfn, MI_ALLOCATE_NO_RECLAIM | TEST_ANY_FRAME)) != MI_FRAME_INVALID)
            Held[Count++] = Frame;
        for (i = 0; i < Available; i++)
            MiPfnFreePage(&World.System.Pfn, Held[--Count]);

        CHECK(MiFault(&Space, Base, MiFaultWrite, TRUE) == STATUS_NO_MEMORY);
        CHECK(Space.ResidentPages == 0 && Space.PrivatePages == 0);
        CHECK(Space.PageTablePages == 0);
        if (Mode == 0)
            CHECK(NT_SUCCESS(Free(&Space, Base, 0, MI_MEM_RELEASE)));
        else
            CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
        CHECK(Space.PageTablePages == 0);
        CHECK(MiPtCheck(&Space) == 0);

        for (i = 0; i < Count; i++)
            MiPfnFreePage(&World.System.Pfn, Held[i]);
        ProcessDestroy(&World, &Space);
        if (Segment != NULL)
            MiSegmentDereference(Segment);
        WorldExpectClean(&World, 64);
        WorldDestroy(&World);
    }
}

void
TestFault(void)
{
    FaultGuardAndCounters();
    FaultOutOfMemory();
    FaultTableOutOfMemory();
}

static
ULONG
RangeCheck(TEST_WORLD *World, PMI_ADDRESS_SPACE Space, ULONG64 Base, ULONG Pages)
{
    ULONG Errors = 0;
    ULONG i;

    for (i = 0; i < Pages; i++)
    {
        ULONG64 Va = Base + (ULONG64)i * PAGE_SIZE;
        ULONG TableFrame;
        PMI_PTE Slot = MiPtLookup(Space, Va, &TableFrame);
        MI_PTE Pte = Slot ? MiArchPteRead(Slot) : 0;
        PMI_PFN Entry;

        if (MiArchPteIsValid(Pte))
        {
            Entry = &World->PfnArray[MiArchPteFrame(Pte)];
            if (Entry->State != MiPageActive || Entry->PteAddress != MiPtSlotAddress(Slot, TableFrame, Va))
            {
                if (getenv("MM_DEBUG"))
                    fprintf(stderr, "page %u valid frame %llu state %u pteaddr %llx slot %llx\n", i,
                            MiArchPteFrame(Pte), Entry->State, Entry->PteAddress,
                            MiPtSlotAddress(Slot, TableFrame, Va));
                Errors++;
            }
        }
        else if (MiSoftKind(Pte) == MiSoftTransition)
        {
            Entry = &World->PfnArray[MiSoftValue(Pte)];
            if (Entry->State == MiPageActive || Entry->PteAddress != MiPtSlotAddress(Slot, TableFrame, Va))
            {
                if (getenv("MM_DEBUG"))
                    fprintf(stderr, "page %u transition frame %llu state %u pteaddr %llx slot %llx orig %llx\n", i,
                            MiSoftValue(Pte), Entry->State, Entry->PteAddress,
                            MiPtSlotAddress(Slot, TableFrame, Va), (ULONG64)Entry->OriginalPte);
                Errors++;
            }
        }
    }

    return Errors;
}

static
void
PagingRoundTrip(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0;
    const ULONG Pages = 600;
    NTSTATUS Status;
    ULONG Trimmed;
    ULONG i;

    WorldCreate(&World, 512, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 2048);
    ProcessCreate(&World, &Space);
    World.Paging.ProbeLock = &Space.Lock;

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, (ULONG64)Pages * 4096, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));

    for (i = 0; i < Pages; i++)
    {
        Status = UserWrite64(&World, 0, Base + (ULONG64)i * PAGE_SIZE + 16, 0xC0DE0000ULL + i);
        if (Status == STATUS_NO_MEMORY)
        {
            CHECK(RangeCheck(&World, &Space, Base, Pages) == 0);
            Trimmed = MiTrimAddressSpace(&Space, 128, TRUE);
            CHECK(Trimmed != 0);
            CHECK(RangeCheck(&World, &Space, Base, Pages) == 0);
            CHECK(MiWriteModifiedPages(&World.System, 128) != 0);
            CHECK(RangeCheck(&World, &Space, Base, Pages) == 0);
            Status = UserWrite64(&World, 0, Base + (ULONG64)i * PAGE_SIZE + 16, 0xC0DE0000ULL + i);
        }

        CHECK(NT_SUCCESS(Status));
        if (RangeCheck(&World, &Space, Base, Pages) != 0)
        {
            CHECK(!"range check after write");
            fprintf(stderr, "first violation after writing page %u\n", i);
            break;
        }
    }

    CHECK(MI_ATOMIC_READ64(&World.Paging.PageFile.PagesWritten) != 0);

    for (i = 0; i < Pages; i++)
    {
        ULONG64 Value = UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE + 16, &Status);

        if (Status == STATUS_NO_MEMORY)
        {
            MiTrimAddressSpace(&Space, 128, TRUE);
            MiWriteModifiedPages(&World.System, 128);
            Value = UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE + 16, &Status);
        }

        if (getenv("MM_DEBUG") && !(NT_SUCCESS(Status) && Value == 0xC0DE0000ULL + i))
            fprintf(stderr, "page %u status %x value %llx\n", i, Status, Value);
        CHECK(NT_SUCCESS(Status) && Value == 0xC0DE0000ULL + i);
    }

    CHECK(MI_ATOMIC_READ64(&Space.PageFileFaults) != 0);
    CHECK(World.Paging.IoUnderLock == 0);
    CHECK(MI_ATOMIC_READ64(&World.System.Pfn.Repurposed) != 0);
    CHECK(World.Paging.PageFile.SlotsInUse != 0);
    CHECK(MI_ATOMIC_READ64(&Space.PrivatePages) == Pages);

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static
void
PagingAgingAndSoftFaults(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0;
    NTSTATUS Status;
    ULONG i;

    WorldCreate(&World, 1024, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 512);
    ProcessCreate(&World, &Space);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, 64 * 4096, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    for (i = 0; i < 64; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, i + 100)));

    CHECK(MiTrimAddressSpace(&Space, 64, FALSE) == 0);
    for (i = 0; i < 32; i++)
        UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, &Status);
    CHECK(MiTrimAddressSpace(&Space, 64, FALSE) == 32);
    CHECK(MI_ATOMIC_READ64(&Space.ResidentPages) == 32);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 32);

    for (i = 32; i < 40; i++)
        CHECK(UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, &Status) == i + 100);
    CHECK(MI_ATOMIC_READ64(&Space.TransitionFaults) == 8);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 24);

    CHECK(MiWriteModifiedPages(&World.System, 1000) == 24);
    CHECK(World.Paging.WriteCalls == 1);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageStandby) == 24);
    CHECK(World.Paging.PageFile.SlotsInUse == 24);

    for (i = 40; i < 48; i++)
        CHECK(UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, &Status) == i + 100);
    CHECK(MI_ATOMIC_READ64(&Space.TransitionFaults) == 16);
    CHECK(MiTrimAddressSpace(&Space, 1000, TRUE) == 48);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageStandby) == 24);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 40);

    World.Paging.FailWrites = 1;
    CHECK(MiWriteModifiedPages(&World.System, 1000) == 0);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 40);
    World.Paging.FailWrites = 0;
    CHECK(MiWriteModifiedPages(&World.System, 1000) == 40);
    CHECK(World.Paging.PageFile.SlotsInUse == 64);

    CHECK(NT_SUCCESS(Free(&Space, Base, 16 * 4096, MI_MEM_DECOMMIT)));
    CHECK(World.Paging.PageFile.SlotsInUse == 48);

    for (i = 16; i < 64; i++)
        CHECK(UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, &Status) == i + 100);

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 1024);
    WorldDestroy(&World);
}

static
void
PagingAgingFlushesOnce(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0;
    LONG64 Invalidations;
    NTSTATUS Status;
    ULONG i;

    WorldCreate(&World, 2048, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 1200);
    ProcessCreate(&World, &Space);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, 1100 * 4096, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    for (i = 0; i < 1100; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, i + 100)));

    Invalidations = World.Machine.TlbInvalidations;
    CHECK(MiTrimAddressSpace(&Space, 1100, FALSE) == 0);
    CHECK(World.Machine.TlbInvalidations - Invalidations == 1);

    for (i = 0; i < 1100; i += 100)
        CHECK(UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, &Status) == i + 100);
    CHECK(MiTrimAddressSpace(&Space, 1100, FALSE) == 1089);
    CHECK(MI_ATOMIC_READ64(&Space.ResidentPages) == 11);
    for (i = 0; i < 1100; i++)
        CHECK(UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, &Status) == i + 100);

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 2048);
    WorldDestroy(&World);
}

static
void
PagingInPageError(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG Held[128];
    ULONG HeldCount = 0;
    ULONG64 Base = 0;
    NTSTATUS Status;
    ULONG Frame;
    ULONG i;

    WorldCreate(&World, 128, 1, 100000);
    WorldAttachPageFile(&World, 512);
    ProcessCreate(&World, &Space);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base, 16 * 4096, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    for (i = 0; i < 16; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, i + 1)));

    CHECK(MiTrimAddressSpace(&Space, 16, TRUE) == 16);
    CHECK(MiWriteModifiedPages(&World.System, 16) == 16);

    while ((Frame = MiPfnAllocatePage(&World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
        Held[HeldCount++] = Frame;

    CHECK(MiPfnListCount(&World.System.Pfn, MiPageStandby) == 0);
    UserRead64(&World, 0, Base, &Status);
    CHECK(Status == STATUS_NO_MEMORY);

    for (i = 0; i < HeldCount; i++)
        MiPfnShareDecrement(&World.System.Pfn, Held[i], TRUE);

    World.Paging.FailReads = 1;
    UserRead64(&World, 0, Base, &Status);
    CHECK(Status == STATUS_IN_PAGE_ERROR);
    World.Paging.FailReads = 0;

    MI_FAULT_TRACE Trace;
    CHECK(NT_SUCCESS(MiTraceFault(&Space, Base, MiFaultRead, TRUE, FALSE, &Trace)));
    CHECK(Trace.Kind == MiSoftPageFile && Trace.File == World.Paging.PageFile.Context);
    CHECK(Trace.Bytes == MI_ATOMIC_READ64(&World.Paging.PageFile.PagesRead) * PAGE_SIZE);
    CHECK(Trace.Offset != 0 && Trace.Offset % PAGE_SIZE == 0);
    for (i = 0; i < 16; i++)
        CHECK(UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, &Status) == i + 1);
    CHECK(MI_ATOMIC_READ64(&World.Paging.PageFile.PagesRead) == 16);

    ProcessDestroy(&World, &Space);
    WorldExpectClean(&World, 128);
    WorldDestroy(&World);
}

static
void
PagingCleanPrivateAccounting(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Spaces[2];
    ULONG64 Bases[2] = { 0, 0 };
    ULONG Held[128];
    ULONG Count = 0;
    ULONG Frame;
    ULONG i, j;
    NTSTATUS Status;

    WorldCreate(&World, 128, 2, 100000);
    World.Machine.StrictTlb = TRUE;

    for (i = 0; i < 2; i++)
    {
        CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World.System, &Spaces[i])));
        WorldAttach(&World, i, &Spaces[i]);
        CHECK(NT_SUCCESS(Alloc(&Spaces[i], &Bases[i], 16 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT,
                               MI_PROT_READONLY)));
        for (j = 0; j < 16; j++)
            CHECK(UserRead64(&World, i, Bases[i] + (ULONG64)j * PAGE_SIZE, &Status) == 0 && NT_SUCCESS(Status));
        CHECK(MI_ATOMIC_READ64(&Spaces[i].PrivatePages) == 16);
        CHECK(MiTrimAddressSpace(&Spaces[i], 16, TRUE) == 16);
        CHECK(MI_ATOMIC_READ64(&Spaces[i].PrivatePages) == 16);
    }

    while ((Frame = MiPfnAllocatePage(&World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
        Held[Count++] = Frame;

    CHECK(MI_ATOMIC_READ64(&World.System.Pfn.Repurposed) == 32);
    for (i = 0; i < 2; i++)
        CHECK(MI_ATOMIC_READ64(&Spaces[i].PrivatePages) == 0);

    for (i = 0; i < Count; i++)
        MiPfnShareDecrement(&World.System.Pfn, Held[i], TRUE);

    for (i = 0; i < 2; i++)
    {
        CHECK(UserRead64(&World, i, Bases[i], &Status) == 0 && NT_SUCCESS(Status));
        CHECK(MI_ATOMIC_READ64(&Spaces[i].PrivatePages) == 1);
        MiCleanAddressSpace(&Spaces[i]);
        CHECK(MI_ATOMIC_READ64(&Spaces[i].PrivatePages) == 0);
        WorldAttach(&World, i, NULL);
        MiAddressSpaceDestroy(&Spaces[i]);
    }

    WorldExpectClean(&World, 128);
    WorldDestroy(&World);
}

static ULONG ExpandCalls;
static LONG64 ExpandMaximum;

static
BOOLEAN
TestExpandCommit(PMI_SYSTEM System, LONG64 Pages, LONG64 Limit, BOOLEAN Wait)
{
    __sync_fetch_and_add(&ExpandCalls, 1);
    if (Pages == 0 || !Wait || Limit + Pages > ExpandMaximum)
        return FALSE;

    if (!NT_SUCCESS(MiPageFileExtend(System->PageFile, System->PageFile->SlotCount + (ULONG64)Pages)))
        return FALSE;

    MI_ATOMIC_ADD64(&System->CommitLimit, Pages);
    return TRUE;
}

static
void
PagingCommitExpansion(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base[4] = { 0, 0, 0, 0 };
    ULONG64 Slots[64];
    ULONG64 Slot;
    ULONG Count = 0;
    ULONG i;

    WorldCreate(&World, 256, 1, 64);
    WorldAttachPageFile(&World, 16);
    World.System.ExpandCommit = TestExpandCommit;
    ExpandCalls = 0;
    ExpandMaximum = 128;

    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World.System, &Space)));
    CHECK(NT_SUCCESS(Alloc(&Space, &Base[0], 32 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(ExpandCalls == 0);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base[1], 40 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(ExpandCalls == 1);
    CHECK(MI_ATOMIC_READ64(&World.System.CommitLimit) == 104);
    CHECK(World.Paging.PageFile.SlotCount == 56);

    CHECK(NT_SUCCESS(Alloc(&Space, &Base[2], 28 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(ExpandCalls == 2);

    CHECK(!NT_SUCCESS(Alloc(&Space, &Base[3], 40 * PAGE_SIZE, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommitLimit) == 104);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 100);

    while (Count < 64 && (Slot = MiPageFileReserveSlot(&World.Paging.PageFile)) != 0)
        Slots[Count++] = Slot;
    CHECK(Count == 55);
    CHECK(World.Paging.PageFile.PeakSlotsInUse == 55);
    for (i = 0; i < Count; i++)
        MiPageFileReleaseSlot(&World.Paging.PageFile, Slots[i]);
    CHECK(World.Paging.PageFile.SlotsInUse == 0);
    CHECK(World.Paging.PageFile.PeakSlotsInUse == 55);

    MiCleanAddressSpace(&Space);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);
    MiAddressSpaceDestroy(&Space);
    WorldDestroy(&World);
}

typedef struct _PAGING_GROWTH
{
    MI_PAGEFILE PageFile;
    volatile LONG Ready;
    volatile LONG Go;
    volatile LONG Stop;
    volatile LONG Attempts;
    volatile LONG SizeReads;
    volatile LONG Seen[4];
    volatile LONG Owner[257];
} PAGING_GROWTH;

typedef struct _PAGING_GROWTH_WORKER
{
    PAGING_GROWTH *Growth;
    ULONG Index;
} PAGING_GROWTH_WORKER;

static
void *
PagingGrowthWorker(void *Argument)
{
    PAGING_GROWTH_WORKER *Worker = Argument;
    PAGING_GROWTH *Growth = Worker->Growth;

    MiHostCpu = Worker->Index;
    __atomic_add_fetch(&Growth->Ready, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&Growth->Go, __ATOMIC_ACQUIRE))
        sched_yield();
    while (!__atomic_load_n(&Growth->Stop, __ATOMIC_ACQUIRE))
    {
        ULONG64 Slot = MiPageFileReserveSlot(&Growth->PageFile);

        if (Slot != 0)
        {
            MI_ASSERT(Slot >= 65 && Slot < RTL_NUMBER_OF(Growth->Owner));
            MI_ASSERT(__atomic_exchange_n(&Growth->Owner[Slot], 1, __ATOMIC_ACQ_REL) == 0);
            __atomic_store_n(&Growth->Seen[Worker->Index], 1, __ATOMIC_RELEASE);
            __atomic_store_n(&Growth->Owner[Slot], 0, __ATOMIC_RELEASE);
            MiPageFileReleaseSlot(&Growth->PageFile, Slot);
        }
        __atomic_add_fetch(&Growth->Attempts, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}

static
void *
PagingSizeReader(void *Argument)
{
    PAGING_GROWTH *Growth = Argument;

    while (!__atomic_load_n(&Growth->Go, __ATOMIC_ACQUIRE))
        sched_yield();
    while (!__atomic_load_n(&Growth->Stop, __ATOMIC_ACQUIRE))
    {
        ULONG64 Size = MiPageFileSlotCount(&Growth->PageFile);

        MI_ASSERT(Size == 65 || Size == 130 || Size == 257);
        __atomic_add_fetch(&Growth->SizeReads, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}

static
void
PagingConcurrentSlotGrowth(void)
{
    PAGING_GROWTH Growth = {0};
    PAGING_GROWTH_WORKER Workers[4];
    MI_PAGEFILE_OPS Ops = {0};
    pthread_t Threads[4], SizeThread;
    ULONG64 Held[64];
    double Deadline = NowSeconds() + 30;
    ULONG i;

    MI_ASSERT(NT_SUCCESS(MiPageFileInitialize(&Growth.PageFile, &Ops, NULL, 65)));
    for (i = 0; i < RTL_NUMBER_OF(Held); i++)
    {
        Held[i] = MiPageFileReserveSlot(&Growth.PageFile);
        MI_ASSERT(Held[i] == i + 1);
    }
    for (i = 0; i < RTL_NUMBER_OF(Threads); i++)
    {
        Workers[i] = (PAGING_GROWTH_WORKER){ &Growth, i };
        MI_ASSERT(pthread_create(&Threads[i], NULL, PagingGrowthWorker, &Workers[i]) == 0);
    }
    while (__atomic_load_n(&Growth.Ready, __ATOMIC_ACQUIRE) != RTL_NUMBER_OF(Threads))
    {
        MI_ASSERT(NowSeconds() < Deadline);
        sched_yield();
    }
    MI_ASSERT(pthread_create(&SizeThread, NULL, PagingSizeReader, &Growth) == 0);
    __atomic_store_n(&Growth.Go, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&Growth.Attempts, __ATOMIC_RELAXED) < 1000 ||
           __atomic_load_n(&Growth.SizeReads, __ATOMIC_RELAXED) == 0)
    {
        MI_ASSERT(NowSeconds() < Deadline);
        sched_yield();
    }
    MI_ASSERT(NT_SUCCESS(MiPageFileExtend(&Growth.PageFile, 130)));
    for (i = 0; i < RTL_NUMBER_OF(Threads); i++)
    {
        while (!__atomic_load_n(&Growth.Seen[i], __ATOMIC_ACQUIRE))
        {
            MI_ASSERT(NowSeconds() < Deadline);
            sched_yield();
        }
    }
    MI_ASSERT(NT_SUCCESS(MiPageFileExtend(&Growth.PageFile, 257)));
    __atomic_store_n(&Growth.Stop, 1, __ATOMIC_RELEASE);
    for (i = 0; i < RTL_NUMBER_OF(Threads); i++)
        MI_ASSERT(pthread_join(Threads[i], NULL) == 0);
    MI_ASSERT(pthread_join(SizeThread, NULL) == 0);
    CHECK(Growth.PageFile.SlotCount == 257 && Growth.PageFile.SlotsInUse == RTL_NUMBER_OF(Held));
    for (i = 0; i < RTL_NUMBER_OF(Held); i++)
        MiPageFileReleaseSlot(&Growth.PageFile, Held[i]);
    CHECK(Growth.PageFile.SlotsInUse == 0);
    MiPageFileUninitialize(&Growth.PageFile);
}

void
TestPaging(void)
{
    PagingRoundTrip();
    PagingAgingAndSoftFaults();
    PagingAgingFlushesOnce();
    PagingInPageError();
    PagingCleanPrivateAccounting();
    PagingCommitExpansion();
    PagingConcurrentSlotGrowth();
}
