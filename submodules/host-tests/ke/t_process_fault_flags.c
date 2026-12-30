/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A fault report on a process keeps the flags and counts that change at the same time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ps/psaccessors.c"
#include <hostrt.h>
#include <sys/mman.h>

#define PAGE 0x1000
#define PROCESS_BYTES (4 * PAGE)
#define FLAGS_END ((FIELD_OFFSET(EPROCESS, Flags3) + sizeof(LONG) + 15) & ~15)

static PUCHAR Pages;
static PEPROCESS Process;
static PVOID Target;
static CHAR Change;
static ULONG Writes;

/* Only the start of the process, up to these flags, is read-only: another processor changes the same word just before the store */
static BOOLEAN ChangeBeforeStore(PVOID Address)
{
    if (Address != Target || Writes != 0)
        return FALSE;
    if (mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) != 0)
        return FALSE;
    Writes++;
    *(volatile CHAR *)((PUCHAR)Target + (Target == (PVOID)&Process->Flags3)) += Change;
    return TRUE;
}

static VOID Report(PVOID Address, CHAR OtherChange, ULONG Faults)
{
    Target = Address;
    Change = OtherChange;
    Writes = 0;
    HostFaultHook = ChangeBeforeStore;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ) == 0);
    PsSetProcessFaultInformation(Process, &Faults);
    HostFaultHook = NULL;
    HOST_CHECK(Writes == 1);
}

int main(void)
{
    PUCHAR Counts;
    ULONG Faults, i;

    Pages = mmap(NULL, PROCESS_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED && sizeof(*Process) <= PROCESS_BYTES - PAGE);
    Process = (PEPROCESS)(Pages + PAGE - FLAGS_END);
    Counts = (PUCHAR)&Process->Protection + sizeof(Process->Protection);

    Report(&Process->Flags3, 0x2, PSP_FAULT_CRASHED);
    HOST_CHECK(Process->Crashed == 1);
    HOST_CHECK_MSG(Process->HighGraphicsPriority == 1, "flags %#x", Process->Flags3);

    Report(Counts, 0x1, PSP_FAULT_HANG);
    HOST_CHECK_MSG(Process->HangCount == 2, "hang count %u", Process->HangCount);

    Report(Counts, 0x1, PSP_FAULT_GHOST);
    HOST_CHECK_MSG(Process->HangCount == 3 && Process->GhostCount == 1, "counts %u and %u", Process->HangCount, Process->GhostCount);

    Report(Counts, 0x1, PSP_FAULT_PREFILTER);
    HOST_CHECK_MSG(Process->HangCount == 4 && Process->PrefilterException == 1, "count %u, prefilter %u", Process->HangCount, Process->PrefilterException);

    Faults = PSP_FAULT_HANG | PSP_FAULT_GHOST;
    for (i = 0; i < 10; i++)
        PsSetProcessFaultInformation(Process, &Faults);
    HOST_CHECK(Process->HangCount == 7 && Process->GhostCount == 7 && Process->PrefilterException == 1);
    HOST_CHECK(Process->Protection.Level == 0 && Process->Flags3 == 0x204);

    return HOST_CHECK_DONE();
}
