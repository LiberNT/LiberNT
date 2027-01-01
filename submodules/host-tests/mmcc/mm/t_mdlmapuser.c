/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     User-mode MDL mapping under a transient page shortage
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/mm/nt/ntglobal.c"
#include "ntos/mm/nt/ntmdl.c"
#include <hostrt.h>

#define USER_BASE 0x10000000ULL

static MI_PROCESS Native;
static EPROCESS Process;
static ULONG Shortage, MapCalls, BalanceCalls;

NTSTATUS MiMapFramesUser(PMI_ADDRESS_SPACE Space, const MI_FRAME_NUMBER *Frames, ULONG Count, ULONG Protection,
                         ULONG LeafFlags, BOOLEAN AnyAddress, PULONG64 Base)
{
    HOST_CHECK(Space == &Native.Space);
    HOST_CHECK(Count == 3 && Frames[0] == 7 && Frames[1] == 8 && Frames[2] == 9);
    HOST_CHECK(Protection == MI_PROT_READWRITE && LeafFlags == 0 && AnyAddress && *Base == 0);
    MapCalls++;
    if (Shortage > 0)
    {
        Shortage--;
        *Base = 0xBAD000;
        return STATUS_NO_MEMORY;
    }
    *Base = USER_BASE;
    return STATUS_SUCCESS;
}

ULONG MiSystemPtesRefillTables(PMI_SYSTEM System)
{
    HOST_CHECK(System == &MiSystem);
    return 0;
}

ULONG64 MiPfnAvailablePages(PMI_PFN_DATABASE Db)
{
    HOST_CHECK(Db == &MiSystem.Pfn);
    return 0;
}

ULONG64 MiPfnListCount(PMI_PFN_DATABASE Db, UCHAR State)
{
    HOST_CHECK(Db == &MiSystem.Pfn && State == MiPageStandby);
    return 0;
}

ULONG MiPfnAllocatePage(PMI_PFN_DATABASE Db, ULONG Flags)
{
    HOST_CHECK(Db == &MiSystem.Pfn && Flags == 0);
    return MI_FRAME_INVALID;
}

ULONG MiBalanceMemory(PMI_SYSTEM System, PMI_PROCESS_MANAGER Manager)
{
    HOST_CHECK(System == &MiSystem && Manager == &MiProcessManager);
    BalanceCalls++;
    return 1;
}

static NTSTATUS MapUser(PMDL Mdl, ULONG Failures, PVOID *Va)
{
    NTSTATUS Status = STATUS_SUCCESS;

    Shortage = Failures;
    MapCalls = BalanceCalls = 0;
    *Va = NULL;
    _SEH2_TRY
    {
        *Va = MmMapLockedPagesSpecifyCache(Mdl, UserMode, MmCached, NULL, FALSE, 0);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

int main(void)
{
    struct { MDL Mdl; PFN_NUMBER Pages[3]; } Buffer = {0};
    PMDL Mdl = &Buffer.Mdl;
    PVOID Va;

    KeGetCurrentThread()->ApcState.Process = &Process.Pcb;
    Process.Vm.Instance.VmWorkingSetList = (PVOID)&Native;
    Mdl->Size = sizeof(Buffer);
    Mdl->ByteCount = 2 * PAGE_SIZE;
    Mdl->ByteOffset = 0x10;
    Mdl->MdlFlags = MDL_PAGES_LOCKED;
    MmGetMdlPfnArray(Mdl)[0] = 7;
    MmGetMdlPfnArray(Mdl)[1] = 8;
    MmGetMdlPfnArray(Mdl)[2] = 9;

    HOST_CHECK(MapUser(Mdl, 2, &Va) == STATUS_SUCCESS);
    HOST_CHECK(Va == (PVOID)(ULONG_PTR)(USER_BASE + 0x10));
    HOST_CHECK(MapCalls == 3 && BalanceCalls == 2);

    HOST_CHECK(MapUser(Mdl, 1000, &Va) == STATUS_NO_MEMORY);
    HOST_CHECK(Va == NULL);
    HOST_CHECK(MapCalls == 65 && BalanceCalls == 64);

    PsGetCurrentThread()->MemoryMaker = 1;
    HOST_CHECK(MapUser(Mdl, 1, &Va) == STATUS_NO_MEMORY);
    HOST_CHECK(Va == NULL && MapCalls == 1 && BalanceCalls == 0);
    PsGetCurrentThread()->MemoryMaker = 0;

    HOST_CHECK(MapUser(Mdl, 0, &Va) == STATUS_SUCCESS);
    HOST_CHECK(MapCalls == 1 && BalanceCalls == 0);
    HOST_CHECK(Mdl->MdlFlags == MDL_PAGES_LOCKED && Mdl->MappedSystemVa == NULL);
    return HOST_CHECK_DONE();
}
