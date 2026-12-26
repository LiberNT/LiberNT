/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names the place of a fault that ends a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

static PCSTR
KiFaultAccessName(_In_ const EXCEPTION_RECORD *ExceptionRecord)
{
    if (ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION && ExceptionRecord->ExceptionCode != STATUS_IN_PAGE_ERROR)
        return NULL;
    if (ExceptionRecord->NumberParameters < 2)
        return NULL;

    switch (ExceptionRecord->ExceptionInformation[0])
    {
        case 0: return "reading";
        case 1: return "writing";
        case 8: return "executing";
        default: return "using";
    }
}

/* Prints the file and the offset of the faulting code in the current process, and the address it used */
VOID
KiReportProcessFault(_In_ const EXCEPTION_RECORD *ExceptionRecord)
{
    PVOID Address = ExceptionRecord->ExceptionAddress;
    PCSTR Access = KiFaultAccessName(ExceptionRecord);
    MEMORY_BASIC_INFORMATION Memory;
    UNICODE_STRING Name;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() < DISPATCH_LEVEL);
    ASSERT(ExceptionRecord->NumberParameters <= EXCEPTION_MAXIMUM_PARAMETERS);

    if (Access != NULL)
        DPRINT1("Fault %s %p\n", Access, (PVOID)ExceptionRecord->ExceptionInformation[1]);

    Status = ZwQueryVirtualMemory(NtCurrentProcess(), Address, MemoryBasicInformation, &Memory, sizeof(Memory), NULL);
    if (!NT_SUCCESS(Status) || Memory.State == MEM_FREE)
    {
        DPRINT1("Fault at %p, where nothing is mapped\n", Address);
        return;
    }
    ASSERT((ULONG_PTR)Address >= (ULONG_PTR)Memory.AllocationBase);

    Status = MmGetFileNameForAddress(Address, &Name);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Fault at %p, in memory without a file\n", Address);
        return;
    }

    DPRINT1("Fault at %wZ + 0x%Ix\n", &Name, (ULONG_PTR)Address - (ULONG_PTR)Memory.AllocationBase);
    ExFreePool(Name.Buffer);
}
