/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Check PLV3 transitions and access faults on NVS mappings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mm.h>
#include <mm/include/miproc.h>
#include <mm/nt/image.h>
#include <mm/nt/ntstack.h>
#include <mm/pool/include/poolenv.h>
#include <mm/pool/include/poolheap.h>
#include <mm/arch/loongarch64/bootva.h>
#include <ndk/ldrtypes.h>
#include <ndk/mmtypes.h>
#include <ndk/pstypes.h>
#include <ndk/rtlfuncs.h>
#include <peexport.h>
#include "exports.h"
#include "lookup.h"
#include "service.h"
#include "bootdisk.h"
#include "heapreport.h"

C_ASSERT(FIELD_OFFSET(TEB, NtTib) == 0);
C_ASSERT(FIELD_OFFSET(NT_TIB, StackBase) == 8);
C_ASSERT(FIELD_OFFSET(NT_TIB, StackLimit) == 0x10);
C_ASSERT(FIELD_OFFSET(NT_TIB, Self) == 0x30);
C_ASSERT(FIELD_OFFSET(TEB, ClientId) == 0x40);
C_ASSERT(FIELD_OFFSET(TEB, ProcessEnvironmentBlock) == 0x60);
C_ASSERT(FIELD_OFFSET(TEB, RealClientId) == 0x7d8);
C_ASSERT(FIELD_OFFSET(TEB, DeallocationStack) == 0x1478);
C_ASSERT(FIELD_OFFSET(PEB, ImageBaseAddress) == 0x10);
C_ASSERT(FIELD_OFFSET(PEB, ProcessParameters) == 0x20);
C_ASSERT(FIELD_OFFSET(PEB, ProcessHeap) == 0x30);
C_ASSERT(FIELD_OFFSET(PEB, FastPebLock) == 0x38);
C_ASSERT(FIELD_OFFSET(PEB, AnsiCodePageData) == 0xa0);
C_ASSERT(FIELD_OFFSET(PEB, OemCodePageData) == 0xa8);
C_ASSERT(FIELD_OFFSET(PEB, UnicodeCaseTableData) == 0xb0);
C_ASSERT(FIELD_OFFSET(PEB, NumberOfProcessors) == 0xb8);
C_ASSERT(FIELD_OFFSET(PEB, HeapSegmentReserve) == 0xc8);
C_ASSERT(FIELD_OFFSET(PEB, HeapSegmentCommit) == 0xd0);
C_ASSERT(FIELD_OFFSET(PEB, HeapDeCommitTotalFreeThreshold) == 0xd8);
C_ASSERT(FIELD_OFFSET(PEB, HeapDeCommitFreeBlockThreshold) == 0xe0);
C_ASSERT(FIELD_OFFSET(PEB, NumberOfHeaps) == 0xe8);
C_ASSERT(FIELD_OFFSET(PEB, MaximumNumberOfHeaps) == 0xec);
C_ASSERT(FIELD_OFFSET(PEB, ProcessHeaps) == 0xf0);
C_ASSERT(FIELD_OFFSET(PEB, OSMajorVersion) == 0x118);
C_ASSERT(FIELD_OFFSET(PEB, OSMinorVersion) == 0x11c);
C_ASSERT(FIELD_OFFSET(PEB, OSBuildNumber) == 0x120);
C_ASSERT(FIELD_OFFSET(PEB, ImageSubsystem) == 0x128);
C_ASSERT(sizeof(RTL_USER_PROCESS_PARAMETERS) == 0x448);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, DebugFlags) == 0xc);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, ImagePathName) == 0x60);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, CommandLine) == 0x70);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, Environment) == 0x80);
C_ASSERT(FIELD_OFFSET(RTL_USER_PROCESS_PARAMETERS, EnvironmentSize) == 0x3f0);

C_ASSERT(FIELD_OFFSET(KI_PROBE_RESULT, Mode) == 0);
C_ASSERT(FIELD_OFFSET(KI_PROBE_RESULT, Status) == 8);
C_ASSERT(FIELD_OFFSET(KI_PROBE_RESULT, Pc) == 16);
C_ASSERT(FIELD_OFFSET(KI_PROBE_RESULT, Address) == 24);
C_ASSERT(FIELD_OFFSET(KI_PROBE_RESULT, Value) == 32);
C_ASSERT(FIELD_OFFSET(KI_PROBE_RESULT, FirstServicePc) == 40);
C_ASSERT(FIELD_OFFSET(KI_PROBE_RESULT, UserSp) == 48);

extern const UCHAR KiUserProbeStart[], KiUserProbeSyscall[], KiUserProbeEnd[];
NTSTATUS NTAPI RtlpImageNtHeaderEx(ULONG Flags, PVOID Base, ULONG64 Size, PIMAGE_NT_HEADERS *OutHeaders);
VOID KiRunUserProbe(ULONG64 Pc, ULONG64 Sp, KI_PROBE_RESULT *Result, ULONG Dispatch, PTEB Teb);
BOOLEAN KiTestSessionMappings(VOID);
BOOLEAN KiTestBootDisk(PLOADER_PARAMETER_BLOCK Block);
BOOLEAN KiDeliverBootException(ULONG Reason, ULONG64 Address, KI_PROBE_RESULT *Result, PCONTEXT Frame);

static NTSTATUS
KiGrowProbeStack(KI_PROBE_RESULT *Result, ULONG64 Address)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    const ULONG64 Guard = (ULONG64)MM_USER_STACK_GUARD_PAGES * PAGE_SIZE;
    PTEB Teb = (PTEB)Result->Teb;
    ULONG64 NewLimit, Physical;
    MI_PTE Pte;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Result->FaultStatus == STATUS_GUARD_PAGE_VIOLATION);
    C_ASSERT(FIELD_OFFSET(TEB, NtTib.StackLimit) + sizeof(PVOID) <= PAGE_SIZE);
    if (!Teb || Address >= Result->StackLimit || Result->StackLimit - Address > Guard)
        return STATUS_GUARD_PAGE_VIOLATION;
    ASSERT(Result->StackBottom < Result->StackLimit);
    ASSERT(Result->StackLimit < Result->StackBase);
    ASSERT(!(Result->Teb & (PAGE_SIZE - 1)));
    if (!MiPtTranslate(Space, Result->Teb, &Physical, &Pte) || !MiArchPteIsUser(Pte) ||
        !MiArchPteIsHardwareWritable(Pte) || !MiArchPteIsAccessed(Pte))
    {
        return STATUS_ACCESS_VIOLATION;
    }
    Status = MiGrowUserStack(Space,
                             Address,
                             Result->StackBase,
                             Result->StackLimit,
                             Result->StackBottom,
                             0,
                             Guard,
                             &NewLimit);
    if (NewLimit)
    {
        ASSERT(NewLimit < Result->StackLimit);
        ASSERT(NewLimit > Result->StackBottom);
        ASSERT(!(NewLimit & (PAGE_SIZE - 1)));
        Result->StackLimit = NewLimit;
        Teb->NtTib.StackLimit = (PVOID)NewLimit;
        ++Result->GuardFaults;
    }
    return Status;
}

BOOLEAN
KiDispatchBootFault(ULONG Reason, ULONG64 Address, KI_PROBE_RESULT *Result, PCONTEXT Frame)
{
    ASSERT(Result != NULL);
    ASSERT(Frame != NULL);
    ASSERT(Frame->ContextFlags == CONTEXT_FULL);
    if (Frame->Tp != Result->Teb)
        return FALSE;
    if (!Reason)
        return KiDispatchBootClock();
    if (Reason == 12)
        return FALSE;
    Result->FaultStatus = MiLaResolveUserFault(Reason, Address);
    if (Result->FaultStatus == STATUS_GUARD_PAGE_VIOLATION && Reason != 3)
    {
        Result->FaultStatus = KiGrowProbeStack(Result, Address);
        if (NT_SUCCESS(Result->FaultStatus))
            Result->FaultStatus = MiLaResolveUserFault(Reason, Address);
    }
    if (!NT_SUCCESS(Result->FaultStatus))
    {
        return Result->FaultStatus == STATUS_ACCESS_VIOLATION &&
               KiDeliverBootException(Reason, Address, Result, Frame);
    }

    if (Reason == 3)
    {
        KiRecordProbeFetch(Result, Address);
    }
    else if (Reason == 1)
    {
        if (!Result->Load)
            Result->Load = Address;
    }
    else if (!Result->Store)
    {
        Result->Store = Address;
    }
    return TRUE;
}

static BOOLEAN
KiCheckUserTraps(ULONG64 Code, ULONG64 Data, ULONG64 Supervisor, PULONG64 Backing)
{
    KI_PROBE_RESULT Trap[5];
    ULONG64 Reason[5], Address[5], ExpectedPc[5], Pc[5], Sp[5];
    ULONG Index;
    const ULONG Expected[] = {11, 4, 6, 7, 2};
    ULONG64 Syscall = Code + ((ULONG_PTR)KiUserProbeSyscall - (ULONG_PTR)KiUserProbeStart);
    ULONG64 Store = Code + sizeof(ULONG);
    ULONG64 Unmapped = Supervisor - PAGE_SIZE;

    Pc[0] = Pc[1] = Pc[3] = Pc[4] = Code;
    Pc[2] = Data;
    ExpectedPc[0] = Syscall;
    ExpectedPc[1] = ExpectedPc[3] = ExpectedPc[4] = Store;
    ExpectedPc[2] = Data;
    Sp[0] = Sp[2] = Data + PAGE_SIZE;
    Sp[1] = Code + PAGE_SIZE;
    Sp[3] = Supervisor + PAGE_SIZE;
    Sp[4] = Unmapped + PAGE_SIZE;
    Address[1] = Sp[1] - sizeof(ULONG64);
    Address[2] = Data;
    Address[3] = Sp[3] - sizeof(ULONG64);
    Address[4] = Sp[4] - sizeof(ULONG64);
    ASSERT(*Backing == 0);
    for (Index = 0; Index < RTL_NUMBER_OF(Expected); ++Index)
    {
        KI_PROBE_RESULT *Result = &Trap[Index];

        KiRunUserProbe(Pc[Index],
                       Sp[Index],
                       Result,
                       FALSE,
                       NULL);
        Reason[Index] = (Result->Status >> 16) & 63;
        if ((Result->Mode & 7) != 3 || Result->UserSp != Sp[Index] ||
            Reason[Index] != Expected[Index] || Result->Pc != ExpectedPc[Index] ||
            (Index && Result->Address != Address[Index]) || (!Index && Result->Value != 42) || *Backing != 42)
        {
            DbgPrint("LA64 ERROR PLV3 test %lu mode %I64x status %I64x pc %I64x badv %I64x value %I64x\r\n",
                     Index,
                     Result->Mode,
                     Result->Status,
                     Result->Pc,
                     Result->Address,
                     Result->Value);
            return FALSE;
        }
    }

    DbgPrint("LA64 PLV3 syscall=0x%016I64X readonly=0x%016I64X NX=0x%016I64X privileged=0x%016I64X unmapped=0x%016I64X\r\n",
             Reason[0],
             Reason[1],
             Reason[2],
             Reason[3],
             Reason[4]);
    return TRUE;
}

typedef struct _KI_PROBE_VIEW
{
    ULONG64 Base;
    KI_BOOT_FILE *File;
    ULONG ImageSize;
    PULONG64 Targets;
    ULONG ImportOffset;
    ULONG ImportRva;
    ULONG ImportCount;
} KI_PROBE_VIEW;

static BOOLEAN
KiPrepareProbeBuffer(ULONG64 Base, ULONG64 Size)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    ULONG64 Offset, Physical;
    MI_PTE Pte;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Base >= Space->LowestVa);
    ASSERT(!(Base & (PAGE_SIZE - 1)));
    ASSERT(Size > 0);
    for (Offset = 0; Offset < Size; Offset += PAGE_SIZE)
    {
        if (!NT_SUCCESS(MiFault(Space, Base + Offset, MiFaultWrite, TRUE)) ||
            !MiPtTranslate(Space, Base + Offset, &Physical, &Pte) || !MiArchPteIsUser(Pte) ||
            !MiArchPteIsHardwareWritable(Pte) || MiArchPteIsExecutable(Pte, TRUE))
        {
            return FALSE;
        }
    }
    return TRUE;
}

static BOOLEAN
KiUnmapProbeView(KI_PROBE_VIEW *View, BOOLEAN Thread)
{
    PMI_PROCESS Process = MiLaBootProcess();
    PMI_ADDRESS_SPACE Space = &Process->Space;
    ULONG64 Base = View->Base, Size = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Base)
        return TRUE;
    if (View->ImageSize)
        Status = MiUnmapView(Space, Base);
    else if (Thread)
        Status = MiProcessDeleteTeb(Process, Base);
    else
        Status = MiFreeVirtualMemory(Space, &Base, &Size, MI_MEM_RELEASE);

    if (!NT_SUCCESS(Status) || MiVadLocate(Space, View->Base))
        return FALSE;
    if (Process->Peb == View->Base)
        Process->Peb = 0;
    View->Base = 0;
    return TRUE;
}

static ULONG64
KiReadPhysicalWord(ULONG64 Physical)
{
    PVOID Mapping;
    ULONG64 Value;

    ASSERT(!(Physical & (sizeof(ULONG64) - 1)));
    Mapping = MiArchMapFrame(Physical >> PAGE_SHIFT);
    ASSERT(Mapping != NULL);
    Value = *(volatile ULONG64 *)((PUCHAR)Mapping + (Physical & (PAGE_SIZE - 1)));
    MiArchUnmapFrame(Mapping);
    return Value;
}

static BOOLEAN
KiCheckGlobalPage(PMI_SYSTEM System)
{
    PMI_ADDRESS_SPACE Space = &System->SystemSpace;
    const ULONG64 Span = System->Arch->LargePageSize;
    ULONG64 Base = 0, Size = Span, First, Physical, Address;
    LONG64 Initial = Space->LargePages;
    BOOLEAN Passed = FALSE;
    ULONG Old;
    MI_PTE Pte;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Space->IsSystem);
    ASSERT(!Space->IsSession);
    ASSERT(System->Arch->SupportsLargePages);
    Status = MiAllocateVirtualMemory(Space,
                                     &Base,
                                     &Size,
                                     MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_LARGE_PAGES,
                                     MI_PROT_READWRITE);
    if (!NT_SUCCESS(Status))
        return FALSE;
    if (Base < Space->LowestVa || Size != Span || Base % Span ||
        !MiPtTranslate(Space, Base, &First, &Pte) || First % Span ||
        !MiArchPteIsBlock(Pte, System->Arch->LargePageLevel) || MiArchPteIsUser(Pte) ||
        !MiArchPteIsHardwareWritable(Pte) || MiArchPteIsExecutable(Pte, FALSE))
    {
        goto Exit;
    }
    MiArchTlbInvalidate(Base, Span >> PAGE_SHIFT, FALSE);
    *(volatile ULONG64 *)Base = Base;
    *(volatile ULONG64 *)(Base + Span / 2) = Base + Span / 2;
    KeMemoryBarrier();
    if (KiReadPhysicalWord(First) != Base || KiReadPhysicalWord(First + Span / 2) != Base + Span / 2)
        goto Exit;

    Address = Base;
    Status = MiProtectVirtualMemory(Space,
                                    &Address,
                                    &Size,
                                    MI_PROT_READONLY,
                                    &Old);
    if (!NT_SUCCESS(Status) || Old != MI_PROT_READWRITE || Address != Base || Size != Span ||
        !MiPtTranslate(Space, Base, &Physical, &Pte) || Physical != First || MiArchPteIsHardwareWritable(Pte) ||
        *(volatile ULONG64 *)Base != Base || *(volatile ULONG64 *)(Base + Span / 2) != Base + Span / 2)
    {
        goto Exit;
    }
    Passed = TRUE;
Exit:
    Address = Base;
    Size = 0;
    Status = MiFreeVirtualMemory(Space,
                                 &Address,
                                 &Size,
                                 MI_MEM_RELEASE);
    if (!NT_SUCCESS(Status) || !Passed || Space->LargePages != Initial || MiVadLocate(Space, Base) ||
        MiPtTranslate(Space, Base, &Physical, NULL) || MiPtTranslate(Space, Base + Span / 2, &Physical, NULL))
    {
        return FALSE;
    }
    DbgPrint("LA64 global page kernelva=0x%016I64X backing=0x%016I64X\r\n", Base, First);
    return TRUE;
}

static BOOLEAN
KiCheckLargePage(ULONG64 Code)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    const MI_ARCH_DESCRIPTOR *Arch = Space->System->Arch;
    const ULONG64 Half = Arch->LargePageSize / 2;
    const ULONG64 Offsets[] = {8, Half - 8, Half + 8, 2 * Half - 8};
    const ULONG64 Trap = Code + ((ULONG_PTR)KiUserProbeSyscall - (ULONG_PTR)KiUserProbeStart);
    ULONG64 Base = 0, Size = Arch->LargePageSize, Physical, Current, Address;
    LONG64 Initial = Space->LargePages;
    KI_PROBE_RESULT Result = {0};
    BOOLEAN Passed = FALSE;
    ULONG Old, Index;
    MI_PTE Pte;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Space->IsSystem);
    ASSERT(Initial == 0);
    if (!Arch->SupportsLargePages)
        return TRUE;
    Status = MiAllocateVirtualMemory(Space,
                                     &Base,
                                     &Size,
                                     MI_MEM_RESERVE | MI_MEM_COMMIT | MI_MEM_LARGE_PAGES,
                                     MI_PROT_READWRITE);
    if (!NT_SUCCESS(Status))
        return FALSE;
    if (Size != Arch->LargePageSize || Base % Size || Space->LargePages - Initial != (LONG64)(Size >> PAGE_SHIFT) ||
        !MiPtTranslate(Space, Base, &Physical, &Pte) || Physical % Size ||
        !MiArchPteIsBlock(Pte, Arch->LargePageLevel) || !MiArchPteIsHardwareWritable(Pte) ||
        !MiArchPteIsUser(Pte) || MiArchPteIsExecutable(Pte, TRUE))
    {
        goto Exit;
    }

    MiArchTlbInvalidate(Base, Size >> PAGE_SHIFT, FALSE);
    for (Index = 0; Index < RTL_NUMBER_OF(Offsets); ++Index)
    {
        Address = Base + Offsets[Index];
        if (!MiPtTranslate(Space, Address, &Current, &Pte) || Current != Physical + Offsets[Index])
            goto Exit;
        if (KiReadPhysicalWord(Current))
            goto Exit;
        KiRunUserProbe(Code,
                       Address + sizeof(ULONG64),
                       &Result,
                       FALSE,
                       NULL);
        if ((Result.Mode & 7) != 3 || ((Result.Status >> 16) & 63) != 11 ||
            Result.Pc != Trap || Result.Value != 42 || Result.UserSp != Address + sizeof(ULONG64))
        {
            goto Exit;
        }
        if (KiReadPhysicalWord(Current) != 42)
            goto Exit;
    }

    Status = MiProtectVirtualMemory(Space,
                                    &Base,
                                    &Size,
                                    MI_PROT_READONLY,
                                    &Old);
    if (!NT_SUCCESS(Status) || Old != MI_PROT_READWRITE || Size != Arch->LargePageSize ||
        !MiPtTranslate(Space, Base, &Current, &Pte) || Current != Physical || MiArchPteIsHardwareWritable(Pte))
    {
        goto Exit;
    }
    for (Index = 1; Index <= 2; ++Index)
    {
        Address = Base + Index * Half;
        KiRunUserProbe(Code,
                       Address,
                       &Result,
                       FALSE,
                       NULL);
        if ((Result.Mode & 7) != 3 || ((Result.Status >> 16) & 63) != 4 ||
            Result.Pc != Code + sizeof(ULONG) || Result.Address != Address - sizeof(ULONG64))
        {
            goto Exit;
        }
    }
    Passed = TRUE;
Exit:
    Address = Base;
    Size = 0;
    Status = MiFreeVirtualMemory(Space,
                                 &Address,
                                 &Size,
                                 MI_MEM_RELEASE);
    if (!NT_SUCCESS(Status) || !Passed || Space->LargePages != Initial || MiVadLocate(Space, Base) ||
        MiPtTranslate(Space, Base, &Current, NULL) || MiPtTranslate(Space, Base + Half, &Current, NULL))
    {
        return FALSE;
    }
    DbgPrint("LA64 large page block=0x%016I64X physical=0x%016I64X half=0x%016I64X stores=0x%016I64X protected=0x%016I64X\r\n",
             Base,
             Physical,
             Half,
             (ULONG64)RTL_NUMBER_OF(Offsets),
             (Result.Status >> 16) & 63);
    return KiCheckGlobalPage(Space->System);
}

static BOOLEAN
KiRunFaultProbes(KI_PROBE_VIEW *View)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    SIZE_T Size = (ULONG_PTR)KiUserProbeEnd - (ULONG_PTR)KiUserProbeStart;
    ULONG64 Base = 0, Bytes = 2 * PAGE_SIZE, Top, Physical;
    ULONG Old;
    BOOLEAN Passed;
    PULONG64 Supervisor;

    if (!Size || Size > PAGE_SIZE ||
        !NT_SUCCESS(MiAllocateVirtualMemory(Space, &Base, &Bytes, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)))
    {
        return FALSE;
    }

    View->Base = Base;
    if (!KiPrepareProbeBuffer(Base, Bytes))
        return FALSE;
    MiArchTlbInvalidate(Base, Bytes >> PAGE_SHIFT, FALSE);
    RtlCopyMemory((PVOID)Base, KiUserProbeStart, Size);
    MiArchSyncInstructionCache((PVOID)Base, Size);
    Bytes = PAGE_SIZE;
    if (!NT_SUCCESS(MiProtectVirtualMemory(Space, &Base, &Bytes, MI_PROT_EXECUTE_READ, &Old)) ||
        Old != MI_PROT_READWRITE || !NT_SUCCESS(MiCreateKernelStack(Space->System, 1, 1, &Top)))
    {
        return FALSE;
    }

    Supervisor = (PULONG64)(Top - sizeof(*Supervisor));
    *Supervisor = 0;
    Passed = !MiPtTranslate(Space, Top - 2 * PAGE_SIZE, &Physical, NULL) &&
             KiCheckUserTraps(Base, Base + PAGE_SIZE, Top - PAGE_SIZE, (PULONG64)(Base + 2 * PAGE_SIZE) - 1) &&
             *((PULONG64)(Base + PAGE_SIZE) - 1) == 0 && *Supervisor == 0 && KiCheckLargePage(Base);
    MiDeleteKernelStack(Space->System, Top, 1);
    return Passed;
}

static NTSTATUS
KiReadBootImage(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    KI_PROBE_VIEW *View = Context;
    NTSTATUS Status;

    ASSERT(Buffer != NULL);
    ASSERT(View->File != NULL);
    Status = KiReadBootPage(View->File, Offset, Length, Buffer);
    if (!NT_SUCCESS(Status))
        return Status;
    return KiApplyProbeImports(View->ImportOffset, View->ImportCount, View->Targets, Offset, Length, Buffer);
}

static NTSTATUS
KiRebaseProbeImage(PMI_SEGMENT Segment, KI_BOOT_FILE *File, PIMAGE_NT_HEADERS Headers, ULONG64 Base)
{
    PIMAGE_DATA_DIRECTORY Reloc = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    ULONG64 Offset = (PUCHAR)&Headers->OptionalHeader.ImageBase - (PUCHAR)File->Header;
    PMI_IMAGE_FIXUPS Fixups;
    NTSTATUS Status;

    ASSERT(Segment->Kind == MiSegmentImage);
    ASSERT(!Segment->MappedViews);
    ASSERT(!Segment->Fixups);
    if (!Reloc->Size || !Reloc->VirtualAddress || Headers->FileHeader.Characteristics & IMAGE_FILE_RELOCS_STRIPPED)
        return STATUS_INVALID_IMAGE_FORMAT;
    Status = MiCreateImageFixups(Segment,
                                 Reloc->VirtualAddress,
                                 Reloc->Size,
                                 MiImageFixupTypes(Headers->FileHeader.Machine),
                                 &Fixups);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Fixups != NULL);
    Status = MiRelocateImageSegment(Segment,
                                    Fixups,
                                    Base - Headers->OptionalHeader.ImageBase,
                                    Base,
                                    Offset,
                                    sizeof(Headers->OptionalHeader.ImageBase));
    if (!NT_SUCCESS(Status))
        MiDeleteImageFixups(Fixups);
    else
        ASSERT(Segment->Fixups == Fixups);
    return Status;
}

static PIMAGE_NT_HEADERS
KiMapProbeImage(KI_PROBE_VIEW *View, BOOLEAN Dll)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PIMAGE_NT_HEADERS Headers = NULL;
    PIMAGE_OPTIONAL_HEADER Optional;
    PIMAGE_SECTION_HEADER Section;
    MI_SEGMENT_LAYOUT Layout[1 + PAGE_SIZE / sizeof(IMAGE_SECTION_HEADER)];
    KI_BOOT_FILE *File = View->File;
    PVOID Header = File->Header;
    MI_FILE_OPS Ops = {.Read = KiReadBootImage};
    PMI_SEGMENT Segment;
    MI_VAD_NODE Range;
    ULONG Index, Count;
    ULONG64 Base, Requested, Bytes, Pages = 1;
    BOOLEAN ValidEntry = FALSE;
    NTSTATUS Status;

    ASSERT(!View->Base);
    ASSERT(Header != NULL);
    if (File->Length < PAGE_SIZE ||
        !NT_SUCCESS(RtlpImageNtHeaderEx(0, Header, PAGE_SIZE, &Headers)) ||
        (ULONG_PTR)Headers - (ULONG_PTR)Header > PAGE_SIZE - sizeof(*Headers))
    {
        return NULL;
    }
    Optional = &Headers->OptionalHeader;
    Section = IMAGE_FIRST_SECTION(Headers);
    Count = Headers->FileHeader.NumberOfSections;
    Requested = Optional->ImageBase + (Dll ? Space->Granularity : 0);
    Base = Requested;
    Bytes = Optional->SizeOfImage;
    if (Bytes < PAGE_SIZE || (Bytes & (PAGE_SIZE - 1)) || Base < Optional->ImageBase ||
        Headers->FileHeader.Machine != IMAGE_FILE_MACHINE_LOONGARCH64 ||
        !MiIsImageMachine64Bit(Headers->FileHeader.Machine) || MiIsImageMachine32Bit(Headers->FileHeader.Machine) ||
        !!(Headers->FileHeader.Characteristics & IMAGE_FILE_DLL) != Dll ||
        Headers->FileHeader.SizeOfOptionalHeader != sizeof(*Optional) ||
        Optional->Magic != IMAGE_NT_OPTIONAL_HDR_MAGIC || Optional->SectionAlignment != PAGE_SIZE ||
        Optional->Subsystem != IMAGE_SUBSYSTEM_NATIVE ||
        Optional->SizeOfHeaders > PAGE_SIZE || Optional->NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_IAT ||
        !Count || Count >= RTL_NUMBER_OF(Layout) ||
        (PUCHAR)(Section + Count) > (PUCHAR)Header + Optional->SizeOfHeaders ||
        (Base & (MI_ALLOCATION_GRANULARITY - 1)) || (Optional->AddressOfEntryPoint & 3) ||
        !MiLaPlanBootRange(&Space->VadRoot, &Range, Base, Bytes))
    {
        return NULL;
    }

    Layout[0] = (MI_SEGMENT_LAYOUT){0, 1, 0, Optional->SizeOfHeaders, MI_PROT_READONLY};
    for (Index = 1; Index <= Count; ++Index, ++Section)
    {
        ULONG Rva = Section->VirtualAddress;
        ULONG Size = Section->Misc.VirtualSize;
        ULONG Raw = Section->PointerToRawData, Length = Section->SizeOfRawData;
        BOOLEAN Executable = !!(Section->Characteristics & IMAGE_SCN_MEM_EXECUTE);
        BOOLEAN Writable = !!(Section->Characteristics & IMAGE_SCN_MEM_WRITE);

        if (!Size || Rva != Pages * PAGE_SIZE || Rva >= Bytes || Size > Bytes - Rva ||
            !(Section->Characteristics & IMAGE_SCN_MEM_READ) ||
            (Writable && Executable))
        {
            return NULL;
        }

        if (Executable && Optional->AddressOfEntryPoint - Rva < Size)
            ValidEntry = TRUE;
        Layout[Index].FirstPage = Pages;
        Layout[Index].PageCount = ((ULONG64)Size + PAGE_SIZE - 1) >> PAGE_SHIFT;
        if (Length && (Raw < Optional->SizeOfHeaders || (Raw & ((1U << MI_SECTOR_SHIFT) - 1)) ||
                       !KiBootDiskRange(File->Length, Raw, Length)))
        {
            return NULL;
        }
        Layout[Index].FileOffset = Length ? Raw : 0;
        Layout[Index].FileBytes = min(Size, Length);
        Layout[Index].Protection = MiImageSectionProtection(Section->Characteristics);
        Pages += Layout[Index].PageCount;
    }

    View->ImageSize = (ULONG)Bytes;
    if ((!ValidEntry && (!Dll || Optional->AddressOfEntryPoint)) || Pages * PAGE_SIZE != Bytes ||
        !NT_SUCCESS(MiSegmentCreate(Space->System,
                                    MiSegmentImage,
                                    Bytes,
                                    MI_PROT_EXECUTE_READ,
                                    &Ops,
                                    View,
                                    Layout,
                                    Count + 1,
                                    &Segment)))
    {
        return NULL;
    }

    Status = STATUS_SUCCESS;
    if (Base != Optional->ImageBase)
        Status = KiRebaseProbeImage(Segment, File, Headers, Base);
    if (NT_SUCCESS(Status))
        Status = MiMapView(Space, Segment, &Base, 0, &Bytes, MI_PROT_READONLY, 0);
    MiSegmentDereference(Segment);
    if (!NT_SUCCESS(Status))
        return NULL;
    View->Base = Base;
    if (Base != Requested || Bytes != View->ImageSize)
        return NULL;
    return Headers;
}

static BOOLEAN
KiMapProbeExports(PIMAGE_NT_HEADERS Headers, KI_PROBE_VIEW *Library)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    ULONG Start = Directory->VirtualAddress, Size = Directory->Size;
    ULONG64 Address = Library->Base + Start;
    MI_MEMORY_INFORMATION Info;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Library->Base);
    if (Start < PAGE_SIZE || !PeImageRange(Library->ImageSize, Start, Size) ||
        !NT_SUCCESS(MiQueryVirtualMemory(Space, Address, &Info)) ||
        Info.Type != MI_MEM_IMAGE || Info.AllocationBase != Library->Base || Info.Protect != MI_PROT_READONLY ||
        Size > Info.RegionSize || Address - Info.BaseAddress > Info.RegionSize - Size)
    {
        return FALSE;
    }
    for (Address &= ~(ULONG64)(PAGE_SIZE - 1); Address < Library->Base + Start + Size; Address += PAGE_SIZE)
    {
        if (!NT_SUCCESS(MiFault(Space, Address, MiFaultRead, TRUE)))
            return FALSE;
    }
    return KiProbeExportWindow((PUCHAR)Library->Base, Library->ImageSize, Start, Size);
}

static ULONG64
KiProbeExport(PIMAGE_NT_HEADERS Headers, KI_PROBE_VIEW *Library, PCSTR Name)
{
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    MI_MEMORY_INFORMATION Info;
    ULONG Rva;
    ULONG64 Target;

    Rva = PeExportRva((PUCHAR)Library->Base,
                      Directory->VirtualAddress + Directory->Size,
                      (PIMAGE_EXPORT_DIRECTORY)(Library->Base + Directory->VirtualAddress),
                      Directory->Size,
                      Name,
                      0);
    Target = Library->Base + Rva;
    if (!Rva || (Rva & 3) || Rva - Directory->VirtualAddress < Directory->Size ||
        !NT_SUCCESS(MiQueryVirtualMemory(&MiLaBootProcess()->Space, Target, &Info)) ||
        Info.Type != MI_MEM_IMAGE || Info.AllocationBase != Library->Base || Info.Protect != MI_PROT_EXECUTE_READ)
    {
        return 0;
    }
    return Target;
}

static BOOLEAN
KiResolveFileImports(KI_PROBE_VIEW *Image, PIMAGE_NT_HEADERS Headers, KI_PROBE_VIEW *Library,
                     PIMAGE_NT_HEADERS Exports, PIMAGE_SECTION_HEADER Section, PUCHAR Data, ULONG Bytes)
{
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_DATA_DIRECTORY Iat = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    ULONG Start = Section->VirtualAddress;
    ULONG Index, Lookup, Count = Iat->Size / sizeof(ULONG64);
    PIMAGE_IMPORT_DESCRIPTOR Descriptor;
    const IMAGE_IMPORT_DESCRIPTOR End = {0};
    const ULONG64 *Names, *Thunks;
    PCSTR Name;

    if (Directory->Size != 2 * sizeof(*Descriptor) || (Directory->VirtualAddress & 3) ||
        !PeImageRange(Bytes, Directory->VirtualAddress - Start, Directory->Size) ||
        !PeImageRange(Bytes, Iat->VirtualAddress - Start, Iat->Size))
    {
        return FALSE;
    }
    Descriptor = (PVOID)(Data + (Directory->VirtualAddress - Start));
    if (memcmp(Descriptor + 1, &End, sizeof(End)) || Descriptor->FirstThunk != Iat->VirtualAddress ||
        Descriptor->TimeDateStamp || !Descriptor->OriginalFirstThunk)
    {
        return FALSE;
    }
    Name = PeImageString(Data, Bytes, Descriptor->Name - Start);
    Lookup = Descriptor->OriginalFirstThunk - Start;
    if (!Name || _stricmp(Name, "ntdll.dll") || (Lookup & 7) || !PeImageRange(Bytes, Lookup, Iat->Size))
        return FALSE;

    Names = (const ULONG64 *)(Data + Lookup);
    Thunks = (const ULONG64 *)(Data + (Iat->VirtualAddress - Start));
    if (Names[Count - 1] || Thunks[Count - 1])
        return FALSE;
    Image->Targets = MiKmAllocate(Iat->Size);
    if (!Image->Targets)
        return FALSE;
    for (Index = 0; Index < Count - 1; ++Index)
    {
        ULONG64 Rva = Names[Index];
        if (Rva < Start || Rva != Thunks[Index] || Rva - Start >= Bytes || (Rva & 1))
            return FALSE;
        Name = PeImageString(Data, Bytes, Rva - Start + FIELD_OFFSET(IMAGE_IMPORT_BY_NAME, Name));
        if (!Name || !*Name)
            return FALSE;
        Image->Targets[Index] = KiProbeExport(Exports, Library, Name);
        if (!Image->Targets[Index])
            return FALSE;
    }
    Image->Targets[Count - 1] = 0;
    Image->ImportOffset = Section->PointerToRawData + (Iat->VirtualAddress - Start);
    Image->ImportRva = Iat->VirtualAddress;
    Image->ImportCount = Count - 1;
    return TRUE;
}

static BOOLEAN
KiBindProbeImports(PIMAGE_NT_HEADERS Headers, KI_PROBE_VIEW *Image, KI_PROBE_VIEW *Library, PIMAGE_NT_HEADERS Exports)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PIMAGE_DATA_DIRECTORY Iat = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT];
    PIMAGE_SECTION_HEADER Section = IMAGE_FIRST_SECTION(Headers);
    ULONG64 Va = Image->Base + Iat->VirtualAddress;
    MI_MEMORY_INFORMATION Info;
    ULONG Index;

    ASSERT(Image->File != NULL);
    ASSERT(!Image->Targets);
    ASSERT(!Image->File->PageReads);
    if (Iat->VirtualAddress < PAGE_SIZE || !PeImageRange(Image->ImageSize, Iat->VirtualAddress, Iat->Size) ||
        Iat->Size < 2 * sizeof(ULONG64) || (Va & 7) || (Iat->Size & 7) ||
        !NT_SUCCESS(MiQueryVirtualMemory(Space, Va, &Info)) || Info.Type != MI_MEM_IMAGE ||
        Info.Protect != MI_PROT_READONLY || Info.AllocationBase != Image->Base ||
        Iat->Size > Info.RegionSize || Va - Info.BaseAddress > Info.RegionSize - Iat->Size)
    {
        return FALSE;
    }
    for (Index = 0; Index < Headers->FileHeader.NumberOfSections; ++Index, ++Section)
    {
        ULONG Bytes = min(Section->Misc.VirtualSize, Section->SizeOfRawData);
        PUCHAR Data;
        BOOLEAN Success;

        if (!PeImageRange(Bytes, Iat->VirtualAddress - Section->VirtualAddress, Iat->Size))
            continue;
        Data = MiKmAllocate(Bytes);
        if (!Data)
            return FALSE;
        Success = NT_SUCCESS(KiReadBootData(Image->File, Section->PointerToRawData, Bytes, Data)) &&
                  KiResolveFileImports(Image, Headers, Library, Exports, Section, Data, Bytes);
        MiKmFree(Data);
        return Success;
    }
    return FALSE;
}

static BOOLEAN
KiPrepareProbeParameters(KI_PROBE_VIEW *View, PPEB Peb)
{
    static const WCHAR Image[] = L"\\SystemRoot\\System32\\native.exe";
    static const WCHAR Command[] = L"\\SystemRoot\\System32\\native.exe /test";
    static const WCHAR Directory[] = L"\\SystemRoot\\System32\\";
    static const WCHAR Library[] = L"\\SystemRoot\\System32";
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    static const WCHAR Environment[] = L"LIBERNT_TEST=LA64\0";
    PRTL_USER_PROCESS_PARAMETERS Params;
    ULONG64 Bytes = PAGE_SIZE;
    NTSTATUS Status;
    PWSTR Path, Line, Current, Search;

    C_ASSERT(sizeof(*Params) + sizeof(Image) + sizeof(Command) + MAX_PATH * sizeof(WCHAR) + sizeof(Library) +
             sizeof(Environment) <= PAGE_SIZE);
    C_ASSERT(sizeof(Directory) <= MAX_PATH * sizeof(WCHAR));
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(View != NULL);
    ASSERT(!View->Base);
    ASSERT(Peb != NULL);
    ASSERT(!Peb->ProcessParameters);
    Status = MiAllocateVirtualMemory(Space,
                                     &View->Base,
                                     &Bytes,
                                     MI_MEM_RESERVE | MI_MEM_COMMIT,
                                     MI_PROT_READWRITE);
    if (!NT_SUCCESS(Status) || Bytes != PAGE_SIZE || !KiPrepareProbeBuffer(View->Base, Bytes))
        return FALSE;

    MiArchTlbInvalidateAll(FALSE);
    Params = (PRTL_USER_PROCESS_PARAMETERS)View->Base;
    ASSERT(!Params->Length);
    ASSERT(!Params->Flags);
    Path = (PWSTR)(Params + 1);
    Line = Path + RTL_NUMBER_OF(Image);
    Current = Line + RTL_NUMBER_OF(Command);
    Search = Current + MAX_PATH;
    RtlCopyMemory(Path, Image, sizeof(Image));
    RtlCopyMemory(Line, Command, sizeof(Command));
    RtlCopyMemory(Current, Directory, sizeof(Directory));
    RtlCopyMemory(Search, Library, sizeof(Library));
    RtlInitUnicodeString(&Params->ImagePathName, Path);
    RtlInitUnicodeString(&Params->CommandLine, Line);
    RtlInitUnicodeString(&Params->CurrentDirectory.DosPath, Current);
    Params->CurrentDirectory.DosPath.MaximumLength = MAX_PATH * sizeof(WCHAR);
    RtlInitUnicodeString(&Params->DllPath, Search);
    Params->MaximumLength = PAGE_SIZE;
    Params->Length = sizeof(*Params) + sizeof(Image) + sizeof(Command) + MAX_PATH * sizeof(WCHAR) + sizeof(Library);
    Params->Environment = Search + RTL_NUMBER_OF(Library);
    Params->EnvironmentSize = sizeof(Environment);
    RtlCopyMemory(Params->Environment, Environment, sizeof(Environment));
    Params->Flags = RTL_USER_PROCESS_PARAMETERS_NORMALIZED;
    ASSERT(Params->ImagePathName.MaximumLength == sizeof(Image));
    ASSERT(Params->CommandLine.MaximumLength == sizeof(Command));
    ASSERT(Params->CurrentDirectory.DosPath.Length == sizeof(Directory) - sizeof(WCHAR));
    ASSERT(!Params->CurrentDirectory.Handle);
    ASSERT(Params->DllPath.MaximumLength == sizeof(Library));
    ASSERT(Params->Length <= Params->MaximumLength);
    ASSERT((PUCHAR)Params->Environment + sizeof(Environment) <= (PUCHAR)Params + Params->MaximumLength);
    if (RtlDeNormalizeProcessParams(Params) != Params || Params->Flags ||
        (ULONG_PTR)Params->ImagePathName.Buffer != sizeof(*Params) ||
        (ULONG_PTR)Params->CommandLine.Buffer != sizeof(*Params) + sizeof(Image) ||
        (ULONG_PTR)Params->CurrentDirectory.DosPath.Buffer != sizeof(*Params) + sizeof(Image) + sizeof(Command) ||
        (ULONG_PTR)Params->DllPath.Buffer != sizeof(*Params) + sizeof(Image) + sizeof(Command) + MAX_PATH * sizeof(WCHAR))
    {
        return FALSE;
    }

    Peb->ProcessParameters = Params;
    return TRUE;
}

static BOOLEAN
KiCheckCapturedContext(PCONTEXT Context, PTEB Teb, ULONG64 Entry, ULONG64 Limit)
{
    ULONG Index;

    ASSERT(!((ULONG_PTR)Context & 15));
    ASSERT((ULONG_PTR)Context >= (ULONG_PTR)Teb->NtTib.StackLimit);
    ASSERT((ULONG_PTR)(Context + 1) <= (ULONG_PTR)Teb->NtTib.StackBase);
    DbgPrint("LA64 user context=0x%016I64X pc=0x%016I64X savedsp=0x%016I64X fcc=0x%016I64X fcsr=0x%016I64X f31=0x%016I64X\r\n",
             (ULONG64)Context->ContextFlags,
             Context->Pc,
             Context->Sp,
             Context->Fcc,
             (ULONG64)Context->Fcsr,
             Context->F[31]);
    if (Context->ContextFlags != CONTEXT_FULL || Context->R0 || Context->Ra != Context->Pc ||
        Context->Pc <= Entry || Context->Pc >= Limit || (Context->Pc & 3) ||
        Context->Sp != (ULONG_PTR)Context || Context->Tp != (ULONG_PTR)Teb ||
        Context->A0 != Context->Sp || Context->A1 != Context->Pc || Context->A7 != 0x77 ||
        Context->S0 != 0x66 || Context->S8 != 0x55 ||
        Context->Fcc != 0x0100010001000100ULL || Context->Fcsr != 0x100)
    {
        return FALSE;
    }

    for (Index = 0; Index < 32; ++Index)
    {
        if (Context->F[Index] != 0x100 + Index)
            return FALSE;
    }
    return TRUE;
}

typedef struct _KI_PROBE_NLS
{
    PLOADER_PARAMETER_BLOCK Loader;
    PUCHAR Source;
    ULONG64 Base;
    ULONG64 Bytes;
} KI_PROBE_NLS;

static NTSTATUS
KiReadProbeNls(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    KI_PROBE_NLS *Nls = Context;

    ASSERT(Nls != NULL);
    ASSERT(Nls->Source != NULL);
    ASSERT(Buffer != NULL);
    if (Offset > Nls->Bytes || Length > Nls->Bytes - Offset)
        return STATUS_END_OF_FILE;
    RtlCopyMemory(Buffer, Nls->Source + Offset, Length);
    return STATUS_SUCCESS;
}

static BOOLEAN
KiMapProbeNls(KI_PROBE_NLS *Nls, PPEB Peb)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PLIST_ENTRY Head = &Nls->Loader->MemoryDescriptorListHead, Link;
    PNLS_DATA_BLOCK Data = Nls->Loader->NlsData;
    MI_FILE_OPS Ops = {.Read = KiReadProbeNls};
    PMI_SEGMENT Segment;
    NTSTATUS Status;
    ULONG64 Base = 0, Bytes, Offset, Physical, Oem, Case;
    MI_PTE Pte;
    ULONG Crc;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Nls->Base == 0);
    ASSERT(Data != NULL);
    ASSERT(Peb->AnsiCodePageData == NULL);
    ASSERT(Peb->OemCodePageData == NULL);
    ASSERT(Peb->UnicodeCaseTableData == NULL);
    Nls->Source = Data->AnsiCodePageData;
    Oem = (ULONG_PTR)Data->OemCodePageData - (ULONG_PTR)Nls->Source;
    Case = (ULONG_PTR)Data->UnicodeCodePageData - (ULONG_PTR)Nls->Source;
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Region = CONTAINING_RECORD(Link, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);

        if (Region->MemoryType != LoaderNlsData ||
            (MI_LA_KERNEL_BASE | (Region->BasePage << PAGE_SHIFT)) != (ULONG_PTR)Nls->Source)
            continue;
        if (Region->PageCount > (MAXULONG >> PAGE_SHIFT))
            return FALSE;
        Nls->Bytes = Region->PageCount << PAGE_SHIFT;
        break;
    }
    Bytes = Nls->Bytes;
    if (Oem >= Case || Case >= Bytes || ((Oem | Case) & (PAGE_SIZE - 1)))
        return FALSE;
    Status = MiSegmentCreate(Space->System,
                             MiSegmentDataFile,
                             Bytes,
                             MI_PROT_READONLY,
                             &Ops,
                             Nls,
                             NULL,
                             0,
                             &Segment);
    if (!NT_SUCCESS(Status))
        return FALSE;
    MiSegmentCloseWhenUnused(Segment);
    Status = MiMapView(Space, Segment, &Base, 0, &Bytes, MI_PROT_READONLY, 0);
    MiSegmentDereference(Segment);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Nls->Base = Base;
    if (Bytes != Nls->Bytes || MiFault(Space, Base, MiFaultWrite, TRUE) != STATUS_ACCESS_VIOLATION ||
        MiFault(Space, Base, MiFaultExecute, TRUE) != STATUS_ACCESS_VIOLATION)
    {
        return FALSE;
    }

    for (Offset = 0; Offset < Bytes; Offset += PAGE_SIZE)
    {
        if (!NT_SUCCESS(MiFault(Space, Base + Offset, MiFaultRead, TRUE)) ||
            !MiPtTranslate(Space, Base + Offset, &Physical, &Pte) || !MiArchPteIsUser(Pte) ||
            MiArchPteIsWritable(Pte) || MiArchPteIsExecutable(Pte, TRUE))
        {
            return FALSE;
        }
    }
    MiArchTlbInvalidateAll(FALSE);
    Peb->AnsiCodePageData = (PVOID)Base;
    Peb->OemCodePageData = (PVOID)(Base + Oem);
    Peb->UnicodeCaseTableData = (PVOID)(Base + Case);
    Crc = RtlComputeCrc32(0, (PVOID)Base, (ULONG)Bytes);
    DbgPrint("LA64 user NLS ansi=0x%016I64X oem=0x%016I64X unicode=0x%016I64X size=0x%016I64X checksum=0x%016I64X\r\n",
             Base,
             Base + Oem,
             Base + Case,
             Bytes,
             (ULONG64)Crc);
    return TRUE;
}

static BOOLEAN
KiCheckProbePages(KI_PROBE_VIEW *View, PULONG64 Resident, PULONG64 Private)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PIMAGE_NT_HEADERS Headers;
    PIMAGE_SECTION_HEADER Sections;
    ULONG Section = 0;
    ULONG64 Offset, Physical;
    MI_PTE Pte;

    ASSERT(View->Base != 0);
    ASSERT(View->ImageSize != 0);
    if (!NT_SUCCESS(RtlpImageNtHeaderEx(0, View->File->Header, PAGE_SIZE, &Headers)))
        return FALSE;
    Sections = IMAGE_FIRST_SECTION(Headers);
    for (Offset = 0; Offset < View->ImageSize; Offset += PAGE_SIZE)
    {
        ULONG Flags;
        BOOLEAN Executable, Writable;

        while (Section < Headers->FileHeader.NumberOfSections && Sections[Section].VirtualAddress <= Offset)
            ++Section;
        Flags = Section ? Sections[Section - 1].Characteristics : IMAGE_SCN_MEM_READ;
        if (!MiPtTranslate(Space, View->Base + Offset, &Physical, &Pte))
        {
            if (View->ImportCount && !(Flags & IMAGE_SCN_MEM_DISCARDABLE))
                return FALSE;
            continue;
        }
        if (Flags & IMAGE_SCN_MEM_DISCARDABLE)
            return FALSE;
        Executable = !!(Flags & IMAGE_SCN_MEM_EXECUTE);
        Writable = !!(Flags & IMAGE_SCN_MEM_WRITE);
        if (!MiArchPteIsUser(Pte) || !MiArchPteIsAccessed(Pte) ||
            MiArchPteIsExecutable(Pte, TRUE) != Executable || MiArchPteIsHardwareWritable(Pte) != Writable ||
            MiArchPteIsCopyOnWrite(Pte) || (Writable && Executable))
        {
            return FALSE;
        }
        ++*Resident;
        if (Writable)
            ++*Private;
    }
    return TRUE;
}

static BOOLEAN
KiReleaseHeapRegion(ULONG64 Heap, ULONG64 Reserve, PULONG64 Commit, PULONG64 Pages)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    MI_MEMORY_INFORMATION Committed, Uncommitted;
    ULONG64 Offset, Physical, Resident = 0, Base = Heap, Size = 0;
    MI_PTE Pte;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Commit != NULL);
    ASSERT(Pages != NULL);
    if (!Heap || Heap % Space->Granularity || !Reserve || (Reserve & (PAGE_SIZE - 1)) ||
        Heap < Space->LowestVa || Heap > Space->HighestVa || Reserve - 1 > Space->HighestVa - Heap ||
        !NT_SUCCESS(MiQueryVirtualMemory(Space, Heap, &Committed)) ||
        Committed.AllocationBase != Heap || Committed.BaseAddress != Heap ||
        Committed.Type != MI_MEM_PRIVATE || Committed.State != MI_MEM_COMMIT ||
        Committed.Protect != MI_PROT_READWRITE || !Committed.RegionSize || Committed.RegionSize >= Reserve ||
        !NT_SUCCESS(MiQueryVirtualMemory(Space, Heap + Committed.RegionSize, &Uncommitted)) ||
        Uncommitted.AllocationBase != Heap || Uncommitted.State != MI_MEM_RESERVE ||
        Uncommitted.RegionSize != Reserve - Committed.RegionSize)
    {
        return FALSE;
    }
    for (Offset = 0; Offset < Committed.RegionSize; Offset += PAGE_SIZE)
    {
        if (!MiPtTranslate(Space, Heap + Offset, &Physical, &Pte))
            continue;
        if (!MiArchPteIsUser(Pte) || !MiArchPteIsHardwareWritable(Pte) || MiArchPteIsExecutable(Pte, TRUE))
            return FALSE;
        ++Resident;
    }
    if (!Resident || !NT_SUCCESS(MiFreeVirtualMemory(Space, &Base, &Size, MI_MEM_RELEASE)) ||
        MiVadLocate(Space, Heap) || MiPtTranslate(Space, Heap, &Physical, NULL))
    {
        return FALSE;
    }
    for (Offset = 0; Offset < Committed.RegionSize; Offset += PAGE_SIZE)
    {
        if (MiPtTranslate(Space, Heap + Offset, &Physical, NULL))
            return FALSE;
    }
    *Commit = Committed.RegionSize;
    *Pages = Resident;
    return TRUE;
}

static BOOLEAN
KiCheckProbeHeap(PPEB Peb, const KI_HEAP_REPORT *Report, ULONG64 Reserve, ULONG64 Released)
{
    ULONG64 FrontCommit, FrontPages, Commit, Pages;
    KI_HEAP_REPORT Heap = *Report;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Peb != NULL);
    if (Heap.Heap != (ULONG_PTR)Peb->ProcessHeap || Peb->NumberOfHeaps != 1 ||
        Peb->ProcessHeaps != (PVOID *)(Peb + 1) || Peb->ProcessHeaps[0] != (PVOID)Heap.Heap ||
        Peb->ProcessHeaps[1] || !Heap.Bytes || Heap.Bytes > Heap.Commit || Heap.Commit - Heap.Bytes >= PAGE_SIZE ||
        !KiReleaseHeapRegion(Heap.Heap, Reserve, &Commit, &Pages) ||
        !KiReleaseHeapRegion(Heap.FrontEnd, Heap.Reserve, &FrontCommit, &FrontPages) ||
        FrontCommit != Heap.Commit || FrontPages != FrontCommit / PAGE_SIZE)
    {
        return FALSE;
    }
    DbgPrint("LA64 LFH frontEnd=0x%016I64X frontReserve=0x%016I64X frontCommit=0x%016I64X frontBytes=0x%016I64X frontPages=0x%016I64X\r\n",
             Heap.FrontEnd,
             Heap.Reserve,
             FrontCommit,
             Heap.Bytes,
             FrontPages);
    DbgPrint("LA64 process heap=0x%016I64X reserveBytes=0x%016I64X commitBytes=0x%016I64X heapPages=0x%016I64X freedPages=0x%016I64X\r\n",
             Heap.Heap,
             Reserve,
             Commit,
             Pages,
             Released);
    return TRUE;
}

static BOOLEAN
KiCheckRelocatedLibrary(KI_PROBE_VIEW *Library, PIMAGE_NT_HEADERS Headers, KI_PROBE_VIEW *Image)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PIMAGE_SECTION_HEADER Sections = IMAGE_FIRST_SECTION(Headers);
    ULONG Offset, Section = 0, Crc = 0;
    ULONG IatSize = (Image->ImportCount + 1) * sizeof(ULONG64);

    ASSERT(Library->Base != Headers->OptionalHeader.ImageBase);
    ASSERT(Image->ImportCount);
    for (Offset = 0; Offset < Library->ImageSize; Offset += PAGE_SIZE)
    {
        ULONG64 Address = Library->Base + Offset;

        while (Section < Headers->FileHeader.NumberOfSections && Sections[Section].VirtualAddress <= Offset)
            ++Section;
        if (Section && (Sections[Section - 1].Characteristics & (IMAGE_SCN_MEM_WRITE | IMAGE_SCN_MEM_DISCARDABLE)))
            continue;
        if (!NT_SUCCESS(MiFault(Space, Address, MiFaultRead, TRUE)))
            return FALSE;
        Crc = RtlComputeCrc32(Crc, (PVOID)Address, PAGE_SIZE);
    }
    DbgPrint("LA64 binding dllCrc=0x%016I64X iatCrc=0x%016I64X\r\n",
             (ULONG64)Crc,
             (ULONG64)RtlComputeCrc32(0, (PVOID)(Image->Base + Image->ImportRva), IatSize));
    return TRUE;
}

static BOOLEAN
KiRunNativeProbe(KI_PROBE_NLS *Nls,
                 KI_PROBE_VIEW *Image,
                 KI_PROBE_VIEW *Library,
                 KI_PROBE_VIEW *UserStack,
                 KI_PROBE_VIEW *Process,
                 KI_PROBE_VIEW *Parameters,
                 KI_PROBE_VIEW *Thread)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PIMAGE_NT_HEADERS Headers, Exports;
    KI_PROBE_RESULT Result = {0};
    ULONG64 Entry, Top, Physical, Commit, Reserve, Base, Limit;
    ULONG64 NativePages = 0, LibraryPages = 0, Private = 0, NativePrivate;
    ULONG64 Guard = (ULONG64)MM_USER_STACK_GUARD_PAGES * PAGE_SIZE, GuardBase;
    MI_VAD_NODE Range;
    PULONG64 Values;
    LONG64 InitialDemand = Space->DemandZeroFaults;
    LONG64 InitialImages, InitialCopies = Space->CopyOnWriteFaults;
    PPEB Peb;
    PTEB Teb;
    PRTL_USER_PROCESS_PARAMETERS Params;
    PSYSTEM_BASIC_INFORMATION Basic;

    Exports = KiMapProbeImage(Library, TRUE);
    if (!Exports)
        return FALSE;
    Headers = KiMapProbeImage(Image, FALSE);
    if (!Headers)
        return FALSE;

    Entry = Image->Base + Headers->OptionalHeader.AddressOfEntryPoint;
    Commit = Headers->OptionalHeader.SizeOfStackCommit;
    Reserve = Headers->OptionalHeader.SizeOfStackReserve;
    if (!MiLaPlanBootStack(&Space->VadRoot, &Range, Reserve, Commit, Space->Granularity))
        return FALSE;
    Base = Range.StartingVpn << PAGE_SHIFT;
    Top = (Range.EndingVpn + 1) << PAGE_SHIFT;
    Limit = Top - Commit;
    if (!NT_SUCCESS(MiAllocateVirtualMemory(Space, &Base, &Reserve, MI_MEM_RESERVE, MI_PROT_READWRITE)))
        return FALSE;

    UserStack->Base = Base;
    if (Base + Reserve != Top || Reserve - Commit < Guard)
        return FALSE;
    GuardBase = Limit - Guard;
    if (!NT_SUCCESS(MiAllocateVirtualMemory(Space,
                                            &GuardBase,
                                            &Guard,
                                            MI_MEM_COMMIT,
                                            MI_PROT_READWRITE | MI_PROT_GUARD)) ||
        GuardBase + Guard != Limit ||
        !NT_SUCCESS(MiAllocateVirtualMemory(Space, &Limit, &Commit, MI_MEM_COMMIT, MI_PROT_READWRITE)) ||
        Limit + Commit != Top ||
        !NT_SUCCESS(MiProcessCreatePeb(MiLaBootProcess(), sizeof(PEB), &Process->Base)) ||
        !KiPrepareProbeBuffer(Process->Base, sizeof(PEB)) ||
        !NT_SUCCESS(MiProcessCreateTeb(MiLaBootProcess(), sizeof(TEB), &Thread->Base)) ||
        !KiPrepareProbeBuffer(Thread->Base, sizeof(TEB)))
    {
        return FALSE;
    }

    ASSERT(MiLaBootProcess()->Peb == Process->Base);
    ASSERT(Space->ResidentPages == Space->ResidentPrivatePages + 1);
    ASSERT(Space->PrototypeFaults == 1);
    if (MiVadCheck(&Space->VadRoot) || MiPtCheck(Space) ||
        MiPtTranslate(Space, Top - 1, &Physical, NULL) || MiPtTranslate(Space, Entry, &Physical, NULL) ||
        MiPtTranslate(Space, Image->Base + Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT].VirtualAddress, &Physical, NULL) ||
        (Commit < Reserve && MiPtTranslate(Space, Limit - PAGE_SIZE, &Physical, NULL)))
    {
        return FALSE;
    }
    Basic = (PSYSTEM_BASIC_INFORMATION)Top - 1;
    Values = (PULONG64)((KI_HEAP_REPORT *)Basic - 1) - 17;
    C_ASSERT(sizeof(SYSTEM_BASIC_INFORMATION) + sizeof(KI_HEAP_REPORT) + 17 * sizeof(ULONG64) == 240);
    C_ASSERT(sizeof(CONTEXT) + 240 <= PAGE_SIZE);
    if (Commit < PAGE_SIZE)
        return FALSE;
    MiArchTlbInvalidateAll(FALSE);
    Peb = (PPEB)Process->Base;
    Teb = (PTEB)Thread->Base;
    ASSERT(Peb->ImageBaseAddress == NULL);
    ASSERT(Teb->NtTib.Self == NULL);
    ASSERT(Teb->ProcessEnvironmentBlock == NULL);
    Peb->ImageBaseAddress = (PVOID)Image->Base;
    Peb->NumberOfProcessors = MiLaBootSharedData->ActiveProcessorCount;
    Peb->OSMajorVersion = MiLaBootSharedData->NtMajorVersion;
    Peb->OSMinorVersion = MiLaBootSharedData->NtMinorVersion;
    Peb->OSBuildNumber = (USHORT)MiLaBootSharedData->NtBuildNumber;
    Peb->ImageSubsystem = Headers->OptionalHeader.Subsystem;
    /* Use the same defaults and in-page heap list as MmCreatePeb. */
    C_ASSERT(sizeof(PEB) + 2 * sizeof(PVOID) <= PAGE_SIZE);
    Peb->HeapSegmentReserve = 1024 * 1024;
    Peb->HeapSegmentCommit = 2 * PAGE_SIZE;
    Peb->HeapDeCommitTotalFreeThreshold = 64 * 1024;
    Peb->HeapDeCommitFreeBlockThreshold = PAGE_SIZE;
    Peb->MaximumNumberOfHeaps = (PAGE_SIZE - sizeof(PEB)) / sizeof(PVOID);
    Peb->ProcessHeaps = (PVOID *)(Peb + 1);
    if (!KiPrepareProbeParameters(Parameters, Peb) || !KiMapProbeNls(Nls, Peb))
        return FALSE;
    InitialImages = Space->PrototypeFaults;
    if (!KiMapProbeExports(Exports, Library))
        return FALSE;
    Result.Dispatcher = KiProbeExport(Exports, Library, "KiUserExceptionDispatcher");
    if (!Result.Dispatcher || !KiBindProbeImports(Headers, Image, Library, Exports))
        return FALSE;
    Params = (PRTL_USER_PROCESS_PARAMETERS)Parameters->Base;
    Teb->NtTib.Self = &Teb->NtTib;
    Teb->NtTib.StackBase = (PVOID)Top;
    Teb->NtTib.StackLimit = (PVOID)Limit;
    Teb->DeallocationStack = (PVOID)UserStack->Base;
    Teb->ProcessEnvironmentBlock = Peb;
    /* These two unique user allocations identify the probe objects until teardown. */
    Teb->ClientId.UniqueProcess = (HANDLE)Process->Base;
    Teb->ClientId.UniqueThread = (HANDLE)Thread->Base;
    Teb->RealClientId = Teb->ClientId;
    KeMemoryBarrier();
    Result.LibraryBase = Library->Base;
    Result.LibrarySize = Library->ImageSize;
    Result.StackBottom = UserStack->Base;
    Result.StackBase = Top;
    Result.StackLimit = Limit;
    Result.Teb = Thread->Base;
    KiArmBootClock();
    KiRunUserProbe(Entry,
                   Top,
                   &Result,
                   TRUE,
                   Teb);
    if (!KiReleaseBootFiles(&Result.Files) || !KiCheckBootClock())
        return FALSE;
    if (Result.Store != (ULONG64)Values || !MiPtTranslate(Space, (ULONG_PTR)Values, &Physical, NULL))
    {
        DbgPrint("LA64 ERROR native stack store=0x%016I64X pc=0x%016I64X status=0x%016I64X\r\n",
                 Result.Store,
                 Result.Pc,
                 Result.Status);
        return FALSE;
    }
    if (!KiCheckProbeHeap(Peb,
                          (KI_HEAP_REPORT *)&Values[17],
                          Headers->OptionalHeader.SizeOfHeapReserve,
                          Result.ReleasedPages))
    {
        DbgPrint("LA64 ERROR heap status=0x%016I64X pc=0x%016I64X value=0x%016I64X heap=0x%016I64X observed=0x%016I64X\r\n",
                 Result.Status,
                 Result.Pc,
                 Result.Value,
                 (ULONG_PTR)Peb->ProcessHeap,
                 Values[17]);
        return FALSE;
    }
    if (Result.Terminated && Result.ExitStatus != STATUS_SUCCESS)
    {
        DbgPrint("LA64 ERROR native exit status=0x%016I64X caller=0x%016I64X\r\n",
                 (ULONG64)(ULONG)Result.ExitStatus,
                 Result.ExitCaller);
        return FALSE;
    }
    if (!Result.Keys.Opened || Result.Keys.Opened != Result.Keys.Closed)
        return FALSE;
    if (MiVadLocate(Space, Values[18]))
    {
        DbgPrint("LA64 ERROR LFH still mapped after heap teardown at 0x%016I64X\r\n", Values[18]);
        return FALSE;
    }
    DbgPrint("LA64 file opens=0x%016I64X closes=0x%016I64X info=0x%016I64X reads=0x%016I64X readBytes=0x%016I64X readCrc=0x%016I64X\r\n",
             (ULONG64)Result.Files.Opened,
             (ULONG64)Result.Files.Closed,
             (ULONG64)Result.Files.Queries,
             (ULONG64)Result.Files.Reads,
             Result.Files.Bytes,
             (ULONG64)Result.Files.Crc);
    DbgPrint("LA64 file attributes queries=0x%016I64X found=0x%016I64X first=0x%016I64X created=0x%016I64X accessed=0x%016I64X written=0x%016I64X changed=0x%016I64X\r\n",
             (ULONG64)Result.Files.AttributeQueries,
             (ULONG64)Result.Files.AttributesFound,
             (ULONG64)Result.Files.FirstAttributes,
             (ULONG64)Result.Files.FirstTimes[0],
             (ULONG64)Result.Files.FirstTimes[1],
             (ULONG64)Result.Files.FirstTimes[2],
             (ULONG64)Result.Files.FirstTimes[3]);
    DbgPrint("LA64 SYSTEM opened=0x%016I64X queries=0x%016I64X enumerated=0x%016I64X closed=0x%016I64X\r\n",
             (ULONG64)Result.Keys.Opened,
             (ULONG64)Result.Keys.Queries,
             (ULONG64)Result.Keys.Enumerations,
             (ULONG64)Result.Keys.Closed);
    if (!KiCheckProbePages(Image, &NativePages, &Private) ||
        memcmp((PVOID)(Image->Base + Image->ImportRva), Image->Targets, (Image->ImportCount + 1) * sizeof(ULONG64)))
        return FALSE;
    NativePrivate = Private;
    if (!KiCheckProbePages(Library, &LibraryPages, &Private) ||
        NativePages + LibraryPages != (ULONG64)(Space->PrototypeFaults - InitialImages) ||
        !NativePrivate || Private <= NativePrivate || Private != (ULONG64)(Space->CopyOnWriteFaults - InitialCopies) ||
        Space->ResidentPages != 1 + (LONG64)(Nls->Bytes >> PAGE_SHIFT) +
                                Space->ResidentPrivatePages - (LONG64)Private + (LONG64)(NativePages + LibraryPages))
    {
        return FALSE;
    }
    DbgPrint("LA64 page faults fetch=0x%016I64X library=0x%016I64X load=0x%016I64X store=0x%016I64X denied=0x%016I64X\r\n",
             Result.Fetch[0],
             Result.Fetch[1],
             Result.Load,
             Result.Store,
             (ULONG64)(ULONG)Result.Exceptions[1].Status);
    DbgPrint("LA64 virtual memory images=0x%016I64X private=0x%016I64X demand=0x%016I64X views=0x%016I64X execopies=0x%016I64X dllcopies=0x%016I64X exePages=0x%016I64X dllPages=0x%016I64X\r\n",
             Space->PrototypeFaults - InitialImages,
             Space->ResidentPrivatePages,
             Space->DemandZeroFaults - InitialDemand,
             (ULONG64)Space->VadRoot.NodeCount,
             NativePrivate,
             Private - NativePrivate,
             NativePages,
             LibraryPages);
    if ((Result.Mode & 7) != 7 || ((Result.Status >> 16) & 63) != 11 ||
        !Result.Terminated || Result.ExitStatus != STATUS_SUCCESS || Result.Value != (ULONG_PTR)NtCurrentProcess() ||
        Result.ExitCaller < Entry || Result.ExitCaller >= Image->Base + Image->ImageSize ||
        Result.Dispatches != 2 || Result.Exceptions[0].Reason != 1 || Result.Exceptions[0].Address != 0x1000 ||
        Result.Exceptions[0].Status != STATUS_ACCESS_VIOLATION || Result.Exceptions[1].Reason != 4 ||
        Result.Exceptions[1].Status != STATUS_ACCESS_VIOLATION || Result.Fetch[0] != Entry ||
        Result.Fetch[1] != Result.FirstServicePc ||
        Result.Load - Image->Base - Image->ImportRva >= Image->ImportCount * sizeof(ULONG64) ||
        Result.Exceptions[1].Address != MI_SHARED_USER_DATA_VA + FIELD_OFFSET(KUSER_SHARED_DATA, QpcFrequency) ||
        Result.Pc - Library->Base >= Library->ImageSize ||
        Result.FirstServicePc - Library->Base >= Library->ImageSize ||
        Result.UserSp < Result.StackLimit || Result.UserSp >= (ULONG_PTR)((PCONTEXT)Values - 1) ||
        (Result.UserSp & 15))
    {
        DbgPrint("LA64 ERROR native trap status %I64x pc %I64x value %I64x badv %I64x service %I64x\r\n",
                 Result.Status,
                 Result.Pc,
                 Result.Value,
                 Result.Address,
                 Result.FirstServicePc);
        return FALSE;
    }

    DbgPrint("LA64 native entry=0x%016I64X processor=0x%016I64X invalid=0x%016I64X\r\n",
             Entry,
             (ULONG64)(ULONG)Values[0],
             Values[0] >> 32);
    DbgPrint("LA64 native exitPc=0x%016I64X exitCaller=0x%016I64X exitStatus=0x%016I64X envBytes=0x%016I64X\r\n",
             Result.Pc,
             Result.ExitCaller,
             (ULONG64)(ULONG)Result.ExitStatus,
             (ULONG64)Params->EnvironmentSize);
    DbgPrint("LA64 shared build=0x%016I64X processors=0x%016I64X frequency=0x%016I64X time=0x%016I64X readonly=0x%016I64X\r\n",
             (ULONG64)(ULONG)Values[1],
             Values[1] >> 32,
             Values[2],
             Values[3],
             Result.Exceptions[1].Reason);
    DbgPrint("LA64 ntdll base=0x%016I64X syscall=0x%016I64X\r\n", Library->Base, Result.FirstServicePc);
    DbgPrint("LA64 user stack bottom=0x%016I64X committed=0x%016I64X top=0x%016I64X sp=0x%016I64X grown=0x%016I64X guards=0x%016I64X\r\n",
             UserStack->Base,
             Limit,
             Top,
             Result.UserSp,
             Result.StackLimit,
             Result.GuardFaults);
    DbgPrint("LA64 user TEB=0x%016I64X PEB=0x%016I64X image=0x%016I64X major=0x%016I64X minor=0x%016I64X build=0x%016I64X\r\n",
             Values[4],
             Values[5],
             Values[6],
             (ULONG64)(ULONG)Values[8],
             Values[8] >> 32,
             (ULONG64)(USHORT)Values[9]);
    DbgPrint("LA64 user parameters=0x%016I64X flags=0x%016I64X pathbytes=0x%016I64X commandbytes=0x%016I64X checked=0x%016I64X\r\n",
             Parameters->Base,
             (ULONG64)Params->Flags,
             (ULONG64)Params->ImagePathName.Length,
             (ULONG64)Params->CommandLine.Length,
             Values[9] >> 32);
    DbgPrint("LA64 user unwind control=0x%016I64X caller=0x%016I64X resumes=0x%016I64X resumePc=0x%016I64X\r\n",
             Values[10],
             Values[11],
             Result.Continuations,
             Result.ResumePc);
    DbgPrint("LA64 user SEH dispatcher=0x%016I64X readPc=0x%016I64X readCatch=0x%016I64X writePc=0x%016I64X writeCatch=0x%016I64X\r\n",
             Result.Dispatcher,
             Result.Exceptions[0].Pc,
             Result.Exceptions[0].Landing,
             Result.Exceptions[1].Pc,
             Result.Exceptions[1].Landing);
    DbgPrint("LA64 user clocks before=0x%016I64X system=0x%016I64X after=0x%016I64X hertz=0x%016I64X\r\n",
             Values[12],
             Values[13],
             Values[14],
             Values[15]);
    if (Basic->TimerResolution != KeQueryTimeIncrement() || Basic->NumberOfPhysicalPages != MmNumberOfPhysicalPages ||
        Basic->LowestPhysicalPageNumber != MmLowestPhysicalPage || Basic->HighestPhysicalPageNumber != MmHighestPhysicalPage ||
        Basic->MinimumUserModeAddress != Space->LowestVa || Basic->MaximumUserModeAddress != Space->HighestVa ||
        Basic->AllocationGranularity != Space->Granularity || Basic->PageSize != PAGE_SIZE)
    {
        return FALSE;
    }
    DbgPrint("LA64 user VM vmrelease=0x%016I64X increment=0x%016I64X physicalPages=0x%016I64X lowest=0x%016I64X highest=0x%016I64X\r\n",
             Values[16],
             (ULONG64)Basic->TimerResolution,
             (ULONG64)Basic->NumberOfPhysicalPages,
             (ULONG64)Basic->LowestPhysicalPageNumber,
             (ULONG64)Basic->HighestPhysicalPageNumber);
    if (Values[16] < Space->LowestVa || Values[16] > Space->HighestVa - (2 * PAGE_SIZE - 1) ||
        Values[16] % Space->Granularity || MiVadFindOverlap(&Space->VadRoot, Values[16] >> PAGE_SHIFT, (Values[16] >> PAGE_SHIFT) + 1) ||
        MiPtTranslate(Space, Values[16], &Physical, NULL) || MiPtTranslate(Space, Values[16] + PAGE_SIZE, &Physical, NULL))
    {
        return FALSE;
    }
    if (!KiCheckCapturedContext((PCONTEXT)Values - 1, Teb, Entry, Image->Base + Image->ImageSize) ||
        !KiCheckRelocatedLibrary(Library, Exports, Image))
        return FALSE;
    return (ULONG)Values[0] == KeGetCurrentProcessorNumber() &&
           Peb->ProcessParameters == Params && Params->Flags == RTL_USER_PROCESS_PARAMETERS_NORMALIZED &&
           Params->ImagePathName.Buffer == (PWSTR)(Params + 1) &&
           Params->CommandLine.Buffer == (PWSTR)((PUCHAR)(Params + 1) + Params->ImagePathName.MaximumLength) &&
           Values[9] >> 32 == 1 &&
           Values[10] > Entry && Values[10] < Image->Base + Image->ImageSize &&
           Values[11] > Entry && Values[11] < Values[10] &&
           Result.Continuations == 3 && Result.ResumePc > Values[11] && Result.ResumePc < Values[10] &&
           Values[12] != 0 && Values[14] >= Values[12] && Values[13] == Values[3] && Values[15] == Values[2] &&
           (NTSTATUS)(Values[0] >> 32) == STATUS_INVALID_SYSTEM_SERVICE &&
           (ULONG)Values[1] == MiLaBootSharedData->NtBuildNumber &&
           Values[1] >> 32 == MiLaBootSharedData->ActiveProcessorCount &&
           Values[2] == MiLaBootSharedData->QpcFrequency &&
           (ULONG)Values[3] == MiLaBootSharedData->SystemTime.LowPart &&
           (LONG)(Values[3] >> 32) == MiLaBootSharedData->SystemTime.High1Time &&
           Values[4] == Thread->Base && Values[5] == Process->Base && Values[6] == Image->Base &&
           Values[17] == (ULONG_PTR)Peb->ProcessHeap && Result.GuardFaults == 2 && Result.StackLimit == Limit - 3ULL * PAGE_SIZE &&
           (ULONG_PTR)Teb->NtTib.StackLimit == Result.StackLimit &&
           Values[7] == Top && (ULONG)Values[8] == MiLaBootSharedData->NtMajorVersion &&
           Values[8] >> 32 == MiLaBootSharedData->NtMinorVersion &&
           (USHORT)Values[9] == MiLaBootSharedData->NtBuildNumber;
}

BOOLEAN
KiRunDiskProbe(PLOADER_PARAMETER_BLOCK Block, KI_BOOT_FILE *Native, KI_BOOT_FILE *Ntdll)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PMI_PFN_DATABASE Db = &Space->System->Pfn;
    KI_PROBE_VIEW Image = {.File = Native}, Library = {.File = Ntdll}, UserStack = {0};
    KI_PROBE_VIEW Process = {0}, Thread = {0}, Parameters = {0};
    KI_PROBE_NLS Nls = {.Loader = Block};
    LONG64 InitialTables = Space->PageTablePages, Tables;
    ULONG64 Available, Physical, SharedPhysical, Config;
    MI_PTE Pte, SharedPte;
    BOOLEAN Passed;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Space->IsSystem);
    ASSERT(Space->RootFrame != 0);
    ASSERT((ULONG_PTR)MM_SYSTEM_RANGE_START == Space->System->Arch->SystemAddressStart);
    ASSERT((ULONG_PTR)MM_HIGHEST_USER_ADDRESS == Space->HighestVa);
    ASSERT((ULONG_PTR)MM_LOWEST_USER_ADDRESS == Space->LowestVa);
    ASSERT(MM_USER_PROBE_ADDRESS == Space->HighestVa + 1);
    ASSERT(MM_USER_PROBE_ADDRESS < (ULONG_PTR)MM_SYSTEM_RANGE_START);
    ASSERT(InitialTables == 3);
    ASSERT(Space->VadRoot.NodeCount == 1);
    ASSERT(!!Native == !!Ntdll);
    __asm__ volatile ("csrrd %0, 0x21" : "=r"(Config));
    if ((Config & 15) < 5 || MiPtCheck(Space) ||
        !MiPtTranslate(Space, MI_SHARED_USER_DATA_VA, &SharedPhysical, &SharedPte) ||
        !MiArchPteIsUser(SharedPte) || MiArchPteIsWritable(SharedPte) || MiArchPteIsExecutable(SharedPte, TRUE))
    {
        return FALSE;
    }

    Available = MiPfnAvailablePages(Db);
    if (Native)
        Passed = KiRunNativeProbe(&Nls,
                                  &Image,
                                  &Library,
                                  &UserStack,
                                  &Process,
                                  &Parameters,
                                  &Thread);
    else
        Passed = KiRunFaultProbes(&Image);
    Tables = Space->PageTablePages - InitialTables;
    if (Tables < 0 || MiPtCheck(Space) || MiVadCheck(&Space->VadRoot) ||
        Space->ResidentPages < 1 || MiPfnAvailablePages(Db) + (ULONG64)Tables + Space->ResidentPages - 1 != Available)
    {
        Passed = FALSE;
    }
    if (!KiUnmapProbeView(&Thread, TRUE))
        Passed = FALSE;
    if (Nls.Base && !NT_SUCCESS(MiUnmapView(Space, Nls.Base)))
        Passed = FALSE;
    if (!KiUnmapProbeView(&Parameters, FALSE))
        Passed = FALSE;
    if (!KiUnmapProbeView(&Process, FALSE))
        Passed = FALSE;
    if (!KiUnmapProbeView(&UserStack, FALSE))
        Passed = FALSE;
    if (!KiUnmapProbeView(&Image, FALSE))
        Passed = FALSE;
    if (Image.Targets)
        MiKmFree(Image.Targets);
    if (!KiUnmapProbeView(&Library, FALSE))
        Passed = FALSE;
    MiPtFlushEmpty(Space);
    if (MiVadCheck(&Space->VadRoot) || Space->VadRoot.NodeCount != 1 || MiLaBootProcess()->Peb ||
        Space->ResidentPages != 1 || Space->ResidentPrivatePages || Space->CommittedPages ||
        !MiVadFind(&Space->VadRoot, MI_SHARED_USER_DATA_VA >> PAGE_SHIFT) ||
        MiPtCheck(Space) || Space->PageTablePages != InitialTables || MiPfnAvailablePages(Db) != Available ||
        !MiPtTranslate(Space, MI_SHARED_USER_DATA_VA, &Physical, &Pte) || Physical != SharedPhysical || Pte != SharedPte)
    {
        return FALSE;
    }

    if (Native)
        DbgPrint("LA64 user teardown available=0x%016I64X\r\n", Available);
    return Passed;
}

typedef struct _KI_SESSION_FUNCTIONS
{
    ULONG64 Count;
    ULONG64 StartupEnd;
    ULONG64 Handlers;
    ULONG64 Thunk;
} KI_SESSION_FUNCTIONS;

static BOOLEAN
KiCheckSessionFunctions(KI_PROBE_VIEW *View, ULONG64 Entry, KI_SESSION_FUNCTIONS *Result)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PIMAGE_NT_HEADERS Headers;
    RTL_LA_TABLE Table;
    RTL_LA_RECORD Record;
    MI_MEMORY_INFORMATION Info;
    ULONG64 End = View->Base;
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(View->Base != 0);
    ASSERT(Entry >= View->Base);
    ASSERT(Entry - View->Base < View->ImageSize);
    ASSERT(Result != NULL);
    if (!NT_SUCCESS(RtlpImageNtHeaderEx(0, (PVOID)View->Base, View->ImageSize, &Headers)) ||
        Headers->OptionalHeader.SizeOfImage != View->ImageSize ||
        !RtlpLaOpenImage(View->Base, Headers, &Table))
    {
        return FALSE;
    }

    for (Index = 0; Index < Table.Count; ++Index)
    {
        PRUNTIME_FUNCTION Function = &Table.Functions[Index];
        ULONG64 Start = Table.Base + Function->BeginAddress;

        if (Start < End || (Start > End && RtlpLaFindFunction(&Table, End, &Record)) ||
            RtlpLaFindFunction(&Table, Start, &Record) != Function)
        {
            return FALSE;
        }
        End = Start + (ULONG64)Record.Length * 4;
        if (RtlpLaFindFunction(&Table, End - 4, &Record) != Function ||
            !NT_SUCCESS(MiQueryVirtualMemory(Space, Start, &Info)) ||
            Info.AllocationBase != Table.Base || Info.Protect != MI_PROT_EXECUTE_READ ||
            Info.BaseAddress + Info.RegionSize < End)
        {
            return FALSE;
        }
        if (Entry == Start)
            Result->StartupEnd = End;
        if (Record.Handler)
        {
            ULONG64 Thunk = Table.Base + *Record.Handler;

            if ((Result->Handlers && Result->Thunk != Thunk) ||
                !NT_SUCCESS(MiQueryVirtualMemory(Space, Thunk, &Info)) ||
                Info.AllocationBase != Table.Base || Info.Protect != MI_PROT_EXECUTE_READ)
            {
                return FALSE;
            }
            Result->Thunk = Thunk;
            ++Result->Handlers;
        }
    }
    Result->Count = Table.Count;
    return Result->StartupEnd && Result->Handlers && !RtlpLaFindFunction(&Table, End, &Record);
}

static BOOLEAN
KiCheckSessionImage(KI_PROBE_VIEW *View, PIMAGE_NT_HEADERS Headers)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PIMAGE_SECTION_HEADER Section = IMAGE_FIRST_SECTION(Headers);
    ULONG64 Address, Physical, Private, Offset;
    ULONG64 Entry = View->Base + Headers->OptionalHeader.AddressOfEntryPoint;
    LONG64 InitialCopies = Space->CopyOnWriteFaults;
    ULONG Index, Crc, Copies = 0;
    KI_SESSION_FUNCTIONS Functions = {0};
    MI_PTE Pte;

    ASSERT(View->Base == Headers->OptionalHeader.ImageBase);
    ASSERT(View->File != NULL);
    ASSERT(View->ImageSize == Headers->OptionalHeader.SizeOfImage);
    if (MiPtTranslate(Space, Entry, &Physical, NULL) ||
        !NT_SUCCESS(MiFault(Space, View->Base, MiFaultRead, TRUE)) ||
        !MiPtTranslate(Space, View->Base, &Physical, &Pte) || !MiArchPteIsUser(Pte) ||
        MiArchPteIsExecutable(Pte, TRUE) || MiArchPteIsWritable(Pte))
    {
        return FALSE;
    }

    for (Index = 0; Index < Headers->FileHeader.NumberOfSections; ++Index, ++Section)
    {
        BOOLEAN Executable = !!(Section->Characteristics & IMAGE_SCN_MEM_EXECUTE);
        BOOLEAN Writable = !!(Section->Characteristics & IMAGE_SCN_MEM_WRITE);

        for (Offset = 0; Offset < Section->Misc.VirtualSize; Offset += PAGE_SIZE)
        {
            Address = View->Base + Section->VirtualAddress + Offset;
            if (!NT_SUCCESS(MiFault(Space, Address, Executable ? MiFaultExecute : MiFaultRead, TRUE)) ||
                !MiPtTranslate(Space, Address, &Physical, &Pte) || !MiArchPteIsUser(Pte) ||
                MiArchPteIsExecutable(Pte, TRUE) != Executable || MiArchPteIsHardwareWritable(Pte) ||
                MiArchPteIsCopyOnWrite(Pte) != Writable)
            {
                return FALSE;
            }
            if (!Writable)
                continue;

            if (!NT_SUCCESS(MiFault(Space, Address, MiFaultWrite, TRUE)) ||
                !MiPtTranslate(Space, Address, &Private, &Pte) || Physical == Private ||
                !MiArchPteIsUser(Pte) || !MiArchPteIsHardwareWritable(Pte) ||
                MiArchPteIsCopyOnWrite(Pte) || MiArchPteIsExecutable(Pte, TRUE))
            {
                return FALSE;
            }
            ++Copies;
        }
    }

    if (!Copies || Space->CopyOnWriteFaults - InitialCopies != Copies ||
        MiFault(Space, Entry, MiFaultWrite, TRUE) != STATUS_ACCESS_VIOLATION)
    {
        return FALSE;
    }
    MiArchTlbInvalidateAll(FALSE);
    Crc = RtlComputeCrc32(0, (PVOID)View->Base, View->ImageSize);
    if (!KiCheckSessionFunctions(View, Entry, &Functions))
        return FALSE;
    DbgPrint("LA64 SMSS mapped=0x%016I64X entry=0x%016I64X length=0x%016I64X crc=0x%016I64X copies=0x%016I64X "
             "functions=0x%016I64X startupEnd=0x%016I64X handlers=0x%016I64X thunk=0x%016I64X\r\n",
             View->Base,
             Entry,
             (ULONG64)View->ImageSize,
             (ULONG64)Crc,
             (ULONG64)Copies,
             Functions.Count,
             Functions.StartupEnd,
             Functions.Handlers,
             Functions.Thunk);
    return TRUE;
}

static BOOLEAN
KiTestShortPageRead(KI_PROBE_VIEW *Image, PIMAGE_NT_HEADERS Headers)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    KI_BOOT_FILE *File = Image->File;
    ULONG64 Available = MiPfnAvailablePages(&Space->System->Pfn);
    LONG64 Initial = Space->HardFaults;
    ULONG64 Physical;
    NTSTATUS Status;

    ASSERT(File != NULL);
    ASSERT(File->ReadLimit == PAGE_SIZE);
    ASSERT(Headers->OptionalHeader.SizeOfHeaders > 1);
    File->ReadLimit = Headers->OptionalHeader.SizeOfHeaders - 1;
    Status = MiFault(Space, Image->Base, MiFaultRead, TRUE);
    File->ReadLimit = PAGE_SIZE;
    MiPtFlushEmpty(Space);
    return Status == STATUS_IN_PAGE_ERROR && File->ShortBytes == Headers->OptionalHeader.SizeOfHeaders - 1 &&
           !File->PageReads && !File->BytesRead && Space->ResidentPages == 1 && Space->HardFaults == Initial &&
           !MiPtTranslate(Space, Image->Base, &Physical, NULL) &&
           MiPfnAvailablePages(&Space->System->Pfn) == Available && !MiPtCheck(Space);
}

BOOLEAN
KiTestSessionImage(KI_BOOT_FILE *File)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    ULONG64 Available = MiPfnAvailablePages(&Space->System->Pfn);
    LONG64 Committed = Space->System->CommittedPages;
    LONG64 Tables = Space->PageTablePages;
    KI_PROBE_VIEW Image = {.File = File};
    PIMAGE_NT_HEADERS Headers;
    POOL_HEAP_STATISTICS Before, After;
    BOOLEAN Passed;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Space->VadRoot.NodeCount == 1);
    ASSERT(Space->ResidentPages == 1);
    PoolHeapQueryStatistics(MiLaBootPool(), &Before);
    ASSERT(File != NULL);
    ASSERT(!File->PageReads);
    Headers = KiMapProbeImage(&Image, FALSE);
    Passed = Headers && !File->PageReads && KiTestShortPageRead(&Image, Headers) &&
             KiCheckSessionImage(&Image, Headers) && !MiPtCheck(Space) && !MiVadCheck(&Space->VadRoot);
    if (!KiUnmapProbeView(&Image, FALSE))
        Passed = FALSE;
    MiPtFlushEmpty(Space);
    PoolHeapQueryStatistics(MiLaBootPool(), &After);
    return Passed && Space->VadRoot.NodeCount == 1 && Space->ResidentPages == 1 &&
           Before.BytesInUse == After.BytesInUse && !After.Failures && After.Allocations > Before.Allocations &&
           After.Allocations - Before.Allocations == After.Frees - Before.Frees &&
           !Space->ResidentPrivatePages && !Space->CommittedPages && Space->System->CommittedPages == Committed &&
           Space->PageTablePages == Tables && MiPfnAvailablePages(&Space->System->Pfn) == Available &&
           !MiPtCheck(Space) && !MiVadCheck(&Space->VadRoot);
}

BOOLEAN
KiTestUserMappings(PLOADER_PARAMETER_BLOCK Block)
{
    ULONG Config;

    __asm__ volatile ("cpucfg %0, %1" : "=r"(Config) : "r"(2));
    return (Config & 7) == 7 && KiRunDiskProbe(Block, NULL, NULL) && KiOpenBootHive(Block) &&
           KiTestBootDisk(Block) && KiTestSessionMappings();
}
