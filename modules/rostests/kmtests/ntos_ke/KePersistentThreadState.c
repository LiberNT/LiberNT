/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the small crash dump KeCapturePersistentThreadState writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <libernt/dump.h>
#include <ndk/rtlfuncs.h>
#include <wdbgexts.h>

#define TAG_KPTS 'STPK'
#define KPTS_BUFFER_SIZE (DUMP_TRIAGE_SIZE + PAGE_SIZE)
#define KPTS_FILL 0xA5
#define KPTS_CODE 0x4B505453

#if defined(_M_AMD64)
#define KPTS_STACK(Context) ((Context)->Rsp)
#define KPTS_PC(Context) ((Context)->Rip)
#elif defined(_M_IX86)
#define KPTS_STACK(Context) ((Context)->Esp)
#define KPTS_PC(Context) ((Context)->Eip)
#else
#define KPTS_STACK(Context) ((Context)->Sp)
#define KPTS_PC(Context) ((Context)->Pc)
#endif

typedef ULONG (NTAPI *PKE_CAPTURE_PERSISTENT_THREAD_STATE)(
    PCONTEXT Context,
    PKTHREAD Thread,
    ULONG BugCheckCode,
    ULONG_PTR BugCheckParameter1,
    ULONG_PTR BugCheckParameter2,
    ULONG_PTR BugCheckParameter3,
    ULONG_PTR BugCheckParameter4,
    PVOID Buffer);

NTSYSAPI PVOID NTAPI RtlPcToFileHeader(_In_ PVOID PcValue, _Out_ PVOID *BaseOfImage);

static PKE_CAPTURE_PERSISTENT_THREAD_STATE Capture;

static
VOID
CheckHeader(
    PDUMP_HEADER64 Header,
    PCONTEXT Context,
    ULONG Code,
    ULONG64 Parameter)
{
    ok_eq_ulong(Header->Signature, DUMP_SIGNATURE64);
    ok_eq_ulong(Header->ValidDump, DUMP_VALID_DUMP64);
    ok_eq_ulong(Header->MinorVersion, (ULONG)(NtBuildNumber & 0xFFFF));
    ok(Header->DirectoryTableBase != 0, "No page table root\n");
    ok(Header->PfnDataBase > (ULONG64)(ULONG_PTR)MmSystemRangeStart, "PfnDataBase %I64x\n", Header->PfnDataBase);
    ok(Header->PsLoadedModuleList != 0, "No module list\n");
    ok(Header->PsActiveProcessHead != 0, "No process list\n");
    ok(Header->KdDebuggerDataBlock != 0, "No debugger data block\n");
    ok_eq_ulong(Header->NumberProcessors, (ULONG)KeNumberProcessors);
    ok_eq_hex(Header->BugCheckCode, Code);
    ok_eq_ulonglong(Header->BugCheckParameter1, Parameter);
    ok_eq_ulonglong(Header->BugCheckParameter2, Parameter * 2);
    ok_eq_ulonglong(Header->BugCheckParameter3, Parameter * 3);
    ok_eq_ulonglong(Header->BugCheckParameter4, Parameter * 4);
    ok(RtlEqualMemory(Header->ContextRecord, Context, sizeof(*Context)), "The context differs\n");
    ok_eq_hex(Header->Exception.ExceptionCode, STATUS_BREAKPOINT);
    ok_eq_ulong(Header->Exception.ExceptionFlags, 1UL);
    ok_eq_ulonglong(Header->Exception.ExceptionAddress, (ULONG64)KPTS_PC(Context));
    ok_eq_ulong(Header->Exception.NumberParameters, 0UL);
    ok_eq_ulong(Header->DumpType, DUMP_TYPE_TRIAGE);
    ok_eq_hex(Header->MiniDumpFields, DUMP_TRIAGE_FIELDS);
    ok_eq_ulonglong(Header->RequiredDumpSpace.QuadPart, (ULONG64)DUMP_TRIAGE_SIZE);
    ok(Header->SystemTime.QuadPart > Header->SystemUpTime.QuadPart, "Up longer than the time of day\n");
    ok_eq_ulong(Header->ProductType, (ULONG)SharedUserData->NtProductType);
    ok_eq_hex(Header->SuiteMask, SharedUserData->SuiteMask);
    ok_eq_hex(Header->Attributes.Attributes, 0x18UL);
    ok_eq_ulong(Header->BootId, SharedUserData->BootId);

    /* What has no value holds the signature */
    ok_eq_ulong(*(PULONG)Header->VersionUser, DUMP_SIGNATURE64);
    ok_eq_ulong(Header->PhysicalMemoryBlock.NumberOfRuns, DUMP_SIGNATURE64);
    ok_eq_ulong(*(PULONG)Header->Comment, DUMP_SIGNATURE64);
    ok_eq_ulong(Header->WriterStatus, DUMP_SIGNATURE64);
}

static
VOID
CheckPart(
    PCSTR Name,
    ULONG Offset,
    ULONG Size,
    PULONG End)
{
    ok(Offset >= *End, "%s at %lx overlaps what ends at %lx\n", Name, Offset, *End);
    ok(Size <= DUMP_TRIAGE_VALID_OFFSET && Offset <= DUMP_TRIAGE_VALID_OFFSET - Size,
       "%s at %lx, %lx bytes, does not fit\n", Name, Offset, Size);
    ok_eq_ulong(Offset & 7, 0UL);
    *End = Offset + Size;
}

static
VOID
CheckDebuggerData(
    PUCHAR Dump,
    PDUMP_TRIAGE64 Triage)
{
    PDUMP_HEADER64 Header = (PDUMP_HEADER64)Dump;
    KDDEBUGGER_DATA64 *Data = (KDDEBUGGER_DATA64 *)(Dump + Triage->DebuggerDataOffset);
#ifdef _WIN64
    PVOID KernelBase = NULL;
#endif

    ok_eq_ulong(Triage->DebuggerDataOffset, 0x2080UL);
    ok(Triage->DebuggerDataSize >= sizeof(*Data), "Only %lx bytes\n", Triage->DebuggerDataSize);
    ok_eq_ulong(Data->Header.OwnerTag, 'GBDK');
    ok_eq_ulong(Data->Header.Size, Triage->DebuggerDataSize);
#ifdef _WIN64
    RtlPcToFileHeader((PVOID)(ULONG_PTR)Header->PsLoadedModuleList, &KernelBase);
    ok(KernelBase != NULL, "The module list is in no module\n");
    ok_eq_ulonglong(Data->KernBase, (ULONG64)(ULONG_PTR)KernelBase);
#endif
    ok(RtlEqualMemory(&Data->PsLoadedModuleList, &Header->PsLoadedModuleList, sizeof(ULONG64)), "Another module list\n");
    ok(RtlEqualMemory(&Data->PsActiveProcessHead, &Header->PsActiveProcessHead, sizeof(ULONG64)), "Another process list\n");
    ok_eq_ulonglong(Data->MmPageSize, (ULONG64)PAGE_SIZE);
#ifdef _M_AMD64
    {
        ULONG64 Base, Entry;

        RtlCopyMemory(&Base, &Data->PteBase, sizeof(Base));
        ok(Base >= 0xFFFF800000000000ULL && !(Base & 0x7FFFFFFFFFULL), "The page table entries are at %I64x\n", Base);
        if (!skip(Base >= 0xFFFF800000000000ULL, "No page table entries\n"))
        {
            Entry = *(volatile ULONG64 *)(Base + ((((ULONG64)&Entry & 0xFFFFFFFFFFFFULL) >> PAGE_SHIFT) * sizeof(ULONG64)));
            ok_eq_ulonglong((Entry & 0xFFFFFFFFFF000ULL) >> PAGE_SHIFT,
                            (ULONG64)MmGetPhysicalAddress(&Entry).QuadPart >> PAGE_SHIFT);
        }
    }
#endif
}

static
VOID
CheckDrivers(
    PUCHAR Dump,
    PDUMP_TRIAGE64 Triage)
{
    PDUMP_TRIAGE_DRIVER64 Driver = (PDUMP_TRIAGE_DRIVER64)(Dump + Triage->DriverListOffset);
    PKLDR_DATA_TABLE_ENTRY Entry;
    PDUMP_TRIAGE_STRING String;
    ULONG I, Next = Triage->StringPoolOffset, Bad = 0;

    ok(Triage->DriverCount > 10, "Only %lu modules\n", Triage->DriverCount);
    for (I = 0; I < Triage->DriverCount; I++, Driver++)
    {
        Entry = (PKLDR_DATA_TABLE_ENTRY)Driver->Entry;
        String = (PDUMP_TRIAGE_STRING)(Dump + Driver->NameOffset);
        if (Driver->NameOffset != Next || String->Length * sizeof(WCHAR) != Entry->BaseDllName.Length ||
            String->Buffer[String->Length] != UNICODE_NULL || !Entry->DllBase || !Driver->TimeDateStamp)
        {
            Bad++;
            continue;
        }
        Next += DUMP_TRIAGE_STRING_SIZE(Entry->BaseDllName.Length);
        if (!I)
        {
            KDDEBUGGER_DATA64 *Data = (KDDEBUGGER_DATA64 *)(Dump + Triage->DebuggerDataOffset);
            PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(Entry->DllBase);

            ok_eq_wstr(String->Buffer, L"ntoskrnl.exe");
            ok_eq_ulonglong((ULONG64)(ULONG_PTR)Entry->DllBase, Data->KernBase);
            ok_eq_hex(Driver->TimeDateStamp, Headers->FileHeader.TimeDateStamp);
        }
    }
    ok_eq_ulong(Bad, 0UL);
    ok(Next - Triage->StringPoolOffset <= Triage->StringPoolSize, "The names take %lx of %lx bytes\n",
       Next - Triage->StringPoolOffset, Triage->StringPoolSize);
}

static
VOID
CheckCapture(
    PUCHAR Dump,
    PKTHREAD Thread,
    ULONG Code,
    ULONG64 Parameter)
{
    PDUMP_TRIAGE64 Triage = (PDUMP_TRIAGE64)(Dump + sizeof(DUMP_HEADER64));
    volatile ULONG64 Marker = 0x5ADDC0DEFEEDFACEULL;
    CONTEXT Context;
    ULONG Size, I, End = sizeof(DUMP_HEADER64) + sizeof(DUMP_TRIAGE64);
    ULONG_PTR Low, High;

    RtlFillMemory(Dump, KPTS_BUFFER_SIZE, KPTS_FILL);
    RtlZeroMemory(&Context, sizeof(Context));
    RtlCaptureContext(&Context);
    Size = Capture(&Context, Thread, Code, (ULONG_PTR)Parameter, (ULONG_PTR)Parameter * 2,
                   (ULONG_PTR)Parameter * 3, (ULONG_PTR)Parameter * 4, Dump);
    ok_eq_ulong(Size, (ULONG)DUMP_TRIAGE_SIZE);
    for (I = DUMP_TRIAGE_SIZE; I < KPTS_BUFFER_SIZE && Dump[I] == KPTS_FILL; I++)
        NOTHING;
    ok_eq_ulong(I, (ULONG)KPTS_BUFFER_SIZE);

    if (skip(Dump[0] != KPTS_FILL, "Nothing written\n"))
        return;

    CheckHeader((PDUMP_HEADER64)Dump, &Context, Code, Parameter);
    ok_eq_ulong(Triage->SizeOfDump, (ULONG)DUMP_TRIAGE_SIZE);
    ok_eq_ulong(Triage->ValidOffset, (ULONG)DUMP_TRIAGE_VALID_OFFSET);
    ok_eq_ulong(*(PULONG)(Dump + DUMP_TRIAGE_VALID_OFFSET), DUMP_TRIAGE_VALID);
    ok_eq_ulong(Triage->ContextOffset, (ULONG)FIELD_OFFSET(DUMP_HEADER64, ContextRecord));
    ok_eq_ulong(Triage->ExceptionOffset, (ULONG)FIELD_OFFSET(DUMP_HEADER64, Exception));

    CheckPart("The debugger data", Triage->DebuggerDataOffset, Triage->DebuggerDataSize, &End);
    CheckPart("The processor", Triage->PrcbOffset, sizeof(KPRCB), &End);
    CheckPart("The process", Triage->ProcessOffset, Triage->ThreadOffset - Triage->ProcessOffset, &End);
    CheckPart("The thread", Triage->ThreadOffset, Triage->CallStackOffset - Triage->ThreadOffset, &End);
    CheckPart("The stack", Triage->CallStackOffset, Triage->CallStackSize, &End);
    CheckPart("The module list", Triage->DriverListOffset, Triage->DriverCount * sizeof(DUMP_TRIAGE_DRIVER64), &End);
    CheckPart("The names", Triage->StringPoolOffset, Triage->StringPoolSize, &End);
    CheckPart("The data blocks", Triage->DataBlocksOffset, Triage->DataBlocksCount * 16, &End);

    CheckDebuggerData(Dump, Triage);
    ok(RtlEqualMemory(Dump + Triage->ProcessOffset, PsGetCurrentProcess(), sizeof(LIST_ENTRY)), "Another process\n");
    ok(RtlEqualMemory(Dump + Triage->ThreadOffset, KeGetCurrentThread(), FIELD_OFFSET(DISPATCHER_HEADER, WaitListHead)),
       "Another thread\n");

    IoGetStackLimits(&Low, &High);
    ok_eq_ulonglong(Triage->TopOfStack, (ULONG64)KPTS_STACK(&Context));
    ok_eq_ulong(Triage->CallStackSize, (ULONG)(High - KPTS_STACK(&Context)));
    I = (ULONG)((ULONG_PTR)&Marker - KPTS_STACK(&Context));
    if (!skip(Triage->CallStackSize >= sizeof(Marker) && I <= Triage->CallStackSize - sizeof(Marker), "No stack\n"))
        ok_eq_ulonglong(*(PULONG64)(Dump + Triage->CallStackOffset + I), Marker);

    CheckDrivers(Dump, Triage);
}

START_TEST(KePersistentThreadState)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"KeCapturePersistentThreadState");
    PUCHAR Dump;

    Capture = (PKE_CAPTURE_PERSISTENT_THREAD_STATE)MmGetSystemRoutineAddress(&Name);
    ok(Capture != NULL, "KeCapturePersistentThreadState is not exported\n");
    if (skip(Capture != NULL, "No function\n"))
        return;

    Dump = ExAllocatePoolWithTag(NonPagedPool, KPTS_BUFFER_SIZE, TAG_KPTS);
    if (skip(Dump != NULL, "No memory\n"))
        return;

    CheckCapture(Dump, KeGetCurrentThread(), KPTS_CODE, 0x1111);
    CheckCapture(Dump, NULL, 0, 0);
    ExFreePoolWithTag(Dump, TAG_KPTS);
}
