/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The small crash dump of one thread of the running system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include <internal/dump.h>
#define NDEBUG
#include <debug.h>

#define KI_TRIAGE_ALIGNMENT     8
#define KI_TRIAGE_STACK_SIZE    0x10000
#define KI_TRIAGE_DATA_SIZE     0x3A0

C_ASSERT(sizeof(KDDEBUGGER_DATA64) <= KI_TRIAGE_DATA_SIZE);
C_ASSERT(sizeof(DUMP_HEADER64) + sizeof(DUMP_TRIAGE64) + KI_TRIAGE_DATA_SIZE + sizeof(KPRCB) + sizeof(EPROCESS) +
         sizeof(ETHREAD) + KI_TRIAGE_STACK_SIZE + 5 * KI_TRIAGE_ALIGNMENT < DUMP_TRIAGE_VALID_OFFSET);

/* Takes the next part of the dump; every part starts aligned */
static
ULONG
KiReserveTriagePart(
    _Inout_ PULONG Next,
    _In_ ULONG Size)
{
    ULONG Offset = ALIGN_UP_BY(*Next, KI_TRIAGE_ALIGNMENT);

    ASSERT(Offset <= DUMP_TRIAGE_VALID_OFFSET);
    ASSERT(Size <= DUMP_TRIAGE_VALID_OFFSET - Offset);
    *Next = Offset + Size;
    return Offset;
}

static
VOID
KiFillTriageHeader(
    _Out_ PDUMP_HEADER64 Header,
    _In_ PCONTEXT Context,
    _In_ PKTHREAD Thread,
    _In_ ULONG BugCheckCode)
{
    RtlFillMemoryUlong(Header, sizeof(*Header), DUMP_SIGNATURE64);
    Header->ValidDump = DUMP_VALID_DUMP64;
    Header->MajorVersion = NtBuildNumber >> 28;
    Header->MinorVersion = NtBuildNumber & 0xFFFF;
    Header->DirectoryTableBase = KPROCESS_DTB0(Thread->ApcState.Process);
    Header->PfnDataBase = (ULONG64)(ULONG_PTR)MmPfnDatabase;
    Header->PsLoadedModuleList = (ULONG64)(ULONG_PTR)&PsLoadedModuleList;
    Header->PsActiveProcessHead = (ULONG64)(ULONG_PTR)&PsActiveProcessHead;
    Header->MachineImageType = IMAGE_FILE_MACHINE_NATIVE;
    Header->NumberProcessors = KeProcessorCount;
    Header->BugCheckCode = BugCheckCode;
    Header->KdDebuggerDataBlock = (ULONG64)(ULONG_PTR)&KdDebuggerDataBlock;

    C_ASSERT(sizeof(CONTEXT) <= sizeof(Header->ContextRecord));
    RtlCopyMemory(Header->ContextRecord, Context, sizeof(*Context));
    Header->Exception.ExceptionCode = STATUS_BREAKPOINT;
    Header->Exception.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
    Header->Exception.ExceptionRecord = 0;
    Header->Exception.ExceptionAddress = KeGetContextPc(Context);
    Header->Exception.NumberParameters = 0;

    Header->DumpType = DUMP_TYPE_TRIAGE;
    Header->MiniDumpFields = DUMP_TRIAGE_FIELDS;
    Header->RequiredDumpSpace.QuadPart = DUMP_TRIAGE_SIZE;
    KeQuerySystemTimePrecise(&Header->SystemTime);
    Header->SystemUpTime.QuadPart = Header->SystemTime.QuadPart - KeBootTime.QuadPart;
    Header->ProductType = SharedUserData->NtProductType;
    Header->SuiteMask = SharedUserData->SuiteMask;
    Header->Attributes.Attributes = 0;
    Header->Attributes.KernelGeneratedTriageDump = TRUE;
    Header->Attributes.LiveDumpGeneratedDump = TRUE;
    Header->BootId = SharedUserData->BootId;
}

/* The part of the stack in use, as far as it is in memory and fits */
static
ULONG
KiTriageStackSize(
    _In_ PKTHREAD Thread,
    _In_ ULONG_PTR Top)
{
    ULONG_PTR Base = (ULONG_PTR)Thread->StackBase;
    ULONG_PTR Page;

    if (Top < Thread->StackLimit || Top >= Base)
        return 0;

    Base = min(Base, Top + KI_TRIAGE_STACK_SIZE);
    for (Page = (ULONG_PTR)PAGE_ALIGN(Top); Page < Base; Page += PAGE_SIZE)
    {
        if (!MmIsAddressValid((PVOID)Page))
            return (Page > Top) ? (ULONG)(Page - Top) : 0;
    }
    return (ULONG)(Base - Top);
}

/* Writes the loaded modules and, behind them, their names; the caller holds the module list lock */
static
VOID
KiWriteTriageDrivers(
    _Inout_updates_bytes_(DUMP_TRIAGE_SIZE) PUCHAR Dump,
    _Inout_ PDUMP_TRIAGE64 Triage,
    _Inout_ PULONG Next)
{
    PKLDR_DATA_TABLE_ENTRY Entry;
    PDUMP_TRIAGE_DRIVER64 Driver;
    PDUMP_TRIAGE_STRING String;
    PLIST_ENTRY Link;
    ULONG Room, Needed, Count = 0;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    Room = DUMP_TRIAGE_VALID_OFFSET - ALIGN_UP_BY(*Next, KI_TRIAGE_ALIGNMENT);
    for (Link = PsLoadedModuleList.Flink; Link != &PsLoadedModuleList; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        Needed = sizeof(*Driver) + DUMP_TRIAGE_STRING_SIZE(Entry->BaseDllName.Length);
        if (Needed > Room)
            break;
        Room -= Needed;
        Count++;
    }

    Triage->DriverListOffset = KiReserveTriagePart(Next, Count * sizeof(*Driver));
    Triage->DriverCount = Count;
    Triage->StringPoolOffset = KiReserveTriagePart(Next, 0);

    Driver = (PDUMP_TRIAGE_DRIVER64)(Dump + Triage->DriverListOffset);
    for (Link = PsLoadedModuleList.Flink; Count != 0; Link = Link->Flink, Driver++, Count--)
    {
        ASSERT(Link != &PsLoadedModuleList);
        Entry = CONTAINING_RECORD(Link, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        Driver->NameOffset = KiReserveTriagePart(Next, DUMP_TRIAGE_STRING_SIZE(Entry->BaseDllName.Length));
        RtlCopyMemory(Driver->Entry, Entry, min(sizeof(Driver->Entry), sizeof(*Entry)));
        Driver->TimeDateStamp = Entry->TimeDateStamp;

        String = (PDUMP_TRIAGE_STRING)(Dump + Driver->NameOffset);
        String->Length = Entry->BaseDllName.Length / sizeof(WCHAR);
        RtlCopyMemory(String->Buffer, Entry->BaseDllName.Buffer, String->Length * sizeof(WCHAR));
        ASSERT(String->Buffer[String->Length] == UNICODE_NULL);
    }
    Triage->StringPoolSize = *Next - Triage->StringPoolOffset;
}

/*
 * Writes a small crash dump of a thread into a buffer of DUMP_TRIAGE_SIZE bytes
 * and returns that size. The system goes on running, so the parts are copies
 * taken one after the other. No thread means the current one.
 */
ULONG
NTAPI
KeCapturePersistentThreadState(
    _In_ PCONTEXT Context,
    _In_opt_ PKTHREAD Thread,
    _In_ ULONG BugCheckCode,
    _In_ ULONG_PTR BugCheckParameter1,
    _In_ ULONG_PTR BugCheckParameter2,
    _In_ ULONG_PTR BugCheckParameter3,
    _In_ ULONG_PTR BugCheckParameter4,
    _Out_writes_bytes_(DUMP_TRIAGE_SIZE) PVOID Buffer)
{
    PUCHAR Dump = Buffer;
    PDUMP_HEADER64 Header = Buffer;
    PDUMP_TRIAGE64 Triage = (PDUMP_TRIAGE64)(Header + 1);
    ULONG_PTR Top = KeGetContextStackRegister(Context);
    ULONG Next = sizeof(*Header) + sizeof(*Triage);
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Thread == NULL)
        Thread = KeGetCurrentThread();
    ASSERT(Thread->Header.Type == ThreadObject);

    KiFillTriageHeader(Header, Context, Thread, BugCheckCode);
    Header->BugCheckParameter1 = BugCheckParameter1;
    Header->BugCheckParameter2 = BugCheckParameter2;
    Header->BugCheckParameter3 = BugCheckParameter3;
    Header->BugCheckParameter4 = BugCheckParameter4;

    RtlZeroMemory(Triage, DUMP_TRIAGE_SIZE - sizeof(*Header));
    Triage->SizeOfDump = DUMP_TRIAGE_SIZE;
    Triage->ValidOffset = DUMP_TRIAGE_VALID_OFFSET;
    Triage->ContextOffset = FIELD_OFFSET(DUMP_HEADER64, ContextRecord);
    Triage->ExceptionOffset = FIELD_OFFSET(DUMP_HEADER64, Exception);
    /* TODO: The unloaded drivers and the memory manager's counters are left out. */

    /* TODO: The block ends before the fields of Windows 10 21H1 and later, which read as zero. */
    Triage->DebuggerDataOffset = KiReserveTriagePart(&Next, KI_TRIAGE_DATA_SIZE);
    Triage->DebuggerDataSize = sizeof(KdDebuggerDataBlock);
    RtlCopyMemory(Dump + Triage->DebuggerDataOffset, &KdDebuggerDataBlock, sizeof(KdDebuggerDataBlock));

    Triage->PrcbOffset = KiReserveTriagePart(&Next, sizeof(KPRCB));
    Triage->ProcessOffset = KiReserveTriagePart(&Next, sizeof(EPROCESS));
    Triage->ThreadOffset = KiReserveTriagePart(&Next, sizeof(ETHREAD));
    RtlCopyMemory(Dump + Triage->ProcessOffset, Thread->ApcState.Process, sizeof(EPROCESS));
    RtlCopyMemory(Dump + Triage->ThreadOffset, Thread, sizeof(ETHREAD));

    Triage->TopOfStack = Top;
    Triage->CallStackSize = KiTriageStackSize(Thread, Top);
    Triage->CallStackOffset = KiReserveTriagePart(&Next, Triage->CallStackSize);
    RtlCopyMemory(Dump + Triage->CallStackOffset, (PVOID)Top, Triage->CallStackSize);

    KeAcquireSpinLock(&PsLoadedModuleSpinLock, &OldIrql);
    RtlCopyMemory(Dump + Triage->PrcbOffset, KeGetCurrentPrcb(), sizeof(KPRCB));
    KiWriteTriageDrivers(Dump, Triage, &Next);
    KeReleaseSpinLock(&PsLoadedModuleSpinLock, OldIrql);

    Triage->DataBlocksOffset = KiReserveTriagePart(&Next, 0);
    *(PULONG)(Dump + DUMP_TRIAGE_VALID_OFFSET) = DUMP_TRIAGE_VALID;
    return DUMP_TRIAGE_SIZE;
}
