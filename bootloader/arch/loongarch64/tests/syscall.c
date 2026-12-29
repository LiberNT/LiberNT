/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Dispatch boot probes through the kernel service list and NVS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mm.h>
#include <mm/include/miproc.h>
#include <ndk/mmtypes.h>
#include <mm/nt/ntprotect.h>
#include <mm/nt/ntbasic.h>
#include <ex/exbasic.h>
#include <usercontext.h>
#include "service.h"

#define SVC_(Name, Count) KiService##Name,
#define SVC_WRAP_(Name, Count) SVC_(Name, Count)
enum
{
#include <sysfuncs.h>
    KiServiceCount
};
#undef SVC_WRAP_
#undef SVC_

C_ASSERT(KiServiceCount < (1 << 15));

C_ASSERT(MI_MEM_COMMIT == MEM_COMMIT);
C_ASSERT(MI_MEM_RESERVE == MEM_RESERVE);
C_ASSERT(MI_MEM_TOP_DOWN == MEM_TOP_DOWN);
C_ASSERT(MI_MEM_RELEASE == MEM_RELEASE);
C_ASSERT(MI_MEM_DECOMMIT == MEM_DECOMMIT);

NTSTATUS
KiPinBootBuffer(ULONG64 Address, ULONG Bytes, BOOLEAN Write, KI_BOOT_BUFFER *Buffer)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    PMI_MDL Mdl;
    ULONG64 Mapping;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Buffer != NULL);
    ASSERT(!Buffer->Mdl && !Buffer->Mapping);
    ASSERT(!Space->IsSystem);
    if (!Bytes || Address < Space->LowestVa || Address > Space->HighestVa ||
        Space->HighestVa - Address < Bytes - 1)
    {
        return STATUS_ACCESS_VIOLATION;
    }

    Mdl = MiMdlAllocate(Space, Address, Bytes);
    if (!Mdl)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = MiProbeAndLockPages(Mdl, TRUE, Write);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Mdl->Locked);
        ASSERT(Mdl->WriteAccess == Write);
        Status = MiMapLockedPages(Mdl, MiCacheFull, &Mapping);
        if (NT_SUCCESS(Status))
        {
            ASSERT(Mapping == Mdl->MappedSystemVa + Mdl->ByteOffset);
            Buffer->Mdl = Mdl;
            Buffer->Mapping = (PVOID)Mapping;
            return STATUS_SUCCESS;
        }
        MiUnlockPages(Mdl);
    }
    MiMdlFree(Mdl);
    return Status;
}

NTSTATUS
KiMapBootBuffer(ULONG64 Address, ULONG Bytes, KI_BOOT_BUFFER *Buffer)
{
    return KiPinBootBuffer(Address, Bytes, TRUE, Buffer);
}

VOID
KiReleaseBootBuffer(KI_BOOT_BUFFER *Buffer)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Buffer != NULL);
    ASSERT(!Buffer->Mdl == !Buffer->Mapping);
    if (Buffer->Mdl)
    {
        ASSERT(Buffer->Mdl->Locked);
        MiUnlockPages(Buffer->Mdl);
        MiMdlFree(Buffer->Mdl);
        Buffer->Mdl = NULL;
        Buffer->Mapping = NULL;
    }
}

NTSTATUS
KiCaptureBootInput(ULONG_PTR Address, PVOID Local, ULONG Bytes)
{
    KI_BOOT_BUFFER Buffer = {0};
    NTSTATUS Status;

    ASSERT(Local != NULL);
    Status = KiPinBootBuffer(Address, Bytes, FALSE, &Buffer);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Local, Buffer.Mapping, Bytes);
        KiReleaseBootBuffer(&Buffer);
    }
    return Status;
}

NTSTATUS
KiPinBootName(ULONG_PTR Address, PUNICODE_STRING Name, KI_BOOT_BUFFER *Buffer)
{
    NTSTATUS Status;

    ASSERT(Name != NULL);
    ASSERT(Buffer != NULL);
    Status = KiCaptureBootInput(Address, Name, sizeof(*Name));
    if (!NT_SUCCESS(Status))
        return Status;
    if ((Name->Length & 1) || Name->Length > Name->MaximumLength)
        return STATUS_OBJECT_NAME_INVALID;
    if (!Name->Length)
    {
        Name->Buffer = L"";
        return STATUS_SUCCESS;
    }
    if ((ULONG_PTR)Name->Buffer & 1)
        return STATUS_DATATYPE_MISALIGNMENT;
    Status = KiPinBootBuffer((ULONG_PTR)Name->Buffer, Name->Length, FALSE, Buffer);
    if (NT_SUCCESS(Status))
    {
        Name->Buffer = Buffer->Mapping;
        Name->MaximumLength = Name->Length;
    }
    return Status;
}

static NTSTATUS
KiQueryBootClock(BOOLEAN SystemTime, ULONG64 Output, ULONG64 Frequency)
{
    KI_BOOT_BUFFER First = {0}, Second = {0};
    LARGE_INTEGER Value, Hertz;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!SystemTime || !Frequency);
    Status = KiMapBootBuffer(Output, sizeof(Value), &First);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Frequency)
        Status = KiMapBootBuffer(Frequency, sizeof(Hertz), &Second);
    if (NT_SUCCESS(Status))
    {
        if (SystemTime)
            KeQuerySystemTime(&Value);
        else
            Value = KeQueryPerformanceCounter(&Hertz);
        RtlCopyMemory(First.Mapping, &Value, sizeof(Value));
        if (Second.Mdl)
        {
            ASSERT(!SystemTime);
            ASSERT(Hertz.QuadPart > 0);
            RtlCopyMemory(Second.Mapping, &Hertz, sizeof(Hertz));
        }
    }
    KiReleaseBootBuffer(&Second);
    KiReleaseBootBuffer(&First);
    return Status;
}

static NTSTATUS
KiQueryBootSystem(ULONG Class, ULONG64 Output, ULONG Length, ULONG64 Returned)
{
    KI_BOOT_BUFFER Info = {0}, Count = {0};
    SYSTEM_BASIC_INFORMATION Basic;
    const ULONG Bytes = sizeof(Basic);
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KeGetCurrentProcessorNumber() == 0);
    ASSERT(MiLaBootSharedData->ActiveProcessorCount == 1);
    ASSERT(MiLaBootSharedData->NumberOfPhysicalPages == MmNumberOfPhysicalPages);
    if (Class != SystemBasicInformation)
        return STATUS_INVALID_INFO_CLASS;
    if ((Length && Output % sizeof(ULONG)) || Returned % sizeof(ULONG))
        return STATUS_DATATYPE_MISALIGNMENT;
    if (Length == Bytes)
    {
        Status = KiMapBootBuffer(Output, Bytes, &Info);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (Returned)
        Status = KiMapBootBuffer(Returned, sizeof(Bytes), &Count);
    if (NT_SUCCESS(Status))
    {
        if (Length == Bytes)
        {
            ASSERT(Info.Mapping != NULL);
            ExpFillBasicInformation(&Basic, 1, (CCHAR)MiLaBootSharedData->ActiveProcessorCount);
            RtlCopyMemory(Info.Mapping, &Basic, Bytes);
        }
        else
        {
            Status = STATUS_INFO_LENGTH_MISMATCH;
        }
        if (Count.Mdl)
            RtlCopyMemory(Count.Mapping, &Bytes, sizeof(Bytes));
    }
    KiReleaseBootBuffer(&Count);
    KiReleaseBootBuffer(&Info);
    return Status;
}

static NTSTATUS
KiQueryBootMemory(ULONG64 Address, ULONG Class, ULONG64 Output, SIZE_T Length, ULONG64 Returned)
{
    KI_BOOT_BUFFER Info = {0}, Count = {0};
    MEMORY_BASIC_INFORMATION Basic;
    const SIZE_T Bytes = sizeof(Basic);
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Class != MemoryBasicInformation)
        return STATUS_NOT_SUPPORTED;
    if (Length < Bytes)
        return STATUS_INFO_LENGTH_MISMATCH;
    Status = KiMapBootBuffer(Output, sizeof(Basic), &Info);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Returned)
        Status = KiMapBootBuffer(Returned, sizeof(Bytes), &Count);
    if (NT_SUCCESS(Status))
        Status = MiQueryBasicInformation(&MiLaBootProcess()->Space, (PVOID)Address, &Basic);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Info.Mapping, &Basic, sizeof(Basic));
        if (Count.Mdl)
            RtlCopyMemory(Count.Mapping, &Bytes, sizeof(Bytes));
    }
    KiReleaseBootBuffer(&Count);
    KiReleaseBootBuffer(&Info);
    return Status;
}

/* The probe runs one thread and has no process handle table. Limit changes to private memory. */
static NTSTATUS
KiChangeBootMemory(ULONG Number, ULONG64 Address, ULONG64 Length, ULONG Type, ULONG Protect, ULONG64 Previous)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    KI_BOOT_BUFFER Pointer = {0}, Region = {0}, Old = {0};
    ULONG64 Base, Size;
    ULONG Protection = 0, Original;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Space->IsSystem);
    if (Number == KiServiceAllocateVirtualMemory)
    {
        if (!(Type & (MEM_COMMIT | MEM_RESERVE)) || (Type & ~(MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN)))
            return STATUS_INVALID_PARAMETER;
        if (!MiAllocationProtectionFromWin32(Protect, &Protection))
            return STATUS_INVALID_PAGE_PROTECTION;
    }
    else if (Number == KiServiceProtectVirtualMemory)
    {
        Status = MiProtectChangeFromWin32(Protect, &Protection);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    else
    {
        ASSERT(Number == KiServiceFreeVirtualMemory);
        if (Type != MEM_DECOMMIT && Type != MEM_RELEASE)
            return STATUS_INVALID_PARAMETER_4;
    }

    Status = KiMapBootBuffer(Address, sizeof(Base), &Pointer);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KiMapBootBuffer(Length, sizeof(Size), &Region);
    if (NT_SUCCESS(Status) && Number == KiServiceProtectVirtualMemory)
        Status = KiMapBootBuffer(Previous, sizeof(Original), &Old);
    if (!NT_SUCCESS(Status))
        goto Exit;

    RtlCopyMemory(&Base, Pointer.Mapping, sizeof(Base));
    RtlCopyMemory(&Size, Region.Mapping, sizeof(Size));
    if (Base > Space->HighestVa || Size > Space->HighestVa + 1 - Base)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Exit;
    }
    if (Base)
    {
        MI_MEMORY_INFORMATION Info;

        Status = MiQueryVirtualMemory(Space, Base, &Info);
        if (!NT_SUCCESS(Status))
            goto Exit;
        if (Info.State != MI_MEM_FREE && Info.Type != MI_MEM_PRIVATE)
        {
            Status = STATUS_INVALID_PAGE_PROTECTION;
            goto Exit;
        }
    }

    if (Number == KiServiceAllocateVirtualMemory)
    {
        Status = MiAllocateVirtualMemory(Space,
                                         &Base,
                                         &Size,
                                         Type,
                                         Protection);
    }
    else if (Number == KiServiceProtectVirtualMemory)
    {
        Status = MiProtectVirtualMemory(Space,
                                        &Base,
                                        &Size,
                                        Protection,
                                        &Original);
        if (NT_SUCCESS(Status))
        {
            ASSERT(Old.Mdl != NULL);
            Original = MiProtectionToWin32(Original);
            RtlCopyMemory(Old.Mapping, &Original, sizeof(Original));
        }
    }
    else
    {
        Status = MiFreeVirtualMemory(Space,
                                     &Base,
                                     &Size,
                                     Type);
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Pointer.Mapping, &Base, sizeof(Base));
        RtlCopyMemory(Region.Mapping, &Size, sizeof(Size));
    }
Exit:
    KiReleaseBootBuffer(&Old);
    KiReleaseBootBuffer(&Region);
    KiReleaseBootBuffer(&Pointer);
    return Status;
}

BOOLEAN
KiDeliverBootException(ULONG Reason, ULONG64 Address, KI_PROBE_RESULT *Result, PCONTEXT Frame)
{
    KI_BOOT_BUFFER Buffer = {0};
    KI_PROBE_EXCEPTION *Event;
    PEXCEPTION_RECORD Record;
    PCONTEXT Context;
    ULONG_PTR Access, Stack;
    const ULONG RecordBytes = (sizeof(*Record) + 15) & ~15u;
    const ULONG Bytes = RecordBytes + sizeof(*Context);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Result != NULL);
    ASSERT(Frame != NULL);
    ASSERT(Result->FaultStatus == STATUS_ACCESS_VIOLATION);
    ASSERT(Frame->ContextFlags == CONTEXT_FULL);
    C_ASSERT((sizeof(CONTEXT) & 15) == 0);
    if (!Result->Dispatcher || Result->Dispatches >= RTL_NUMBER_OF(Result->Exceptions) ||
        Frame->Sp > Result->StackBase || Frame->Sp < Result->StackLimit ||
        Frame->Sp - Result->StackLimit < Bytes || (Frame->Sp & 15))
    {
        return FALSE;
    }

    switch (Reason)
    {
        case 1: /* PIL */
        case 5: /* PNR */
            Access = 0;
            break;
        case 2: /* PIS */
        case 4: /* PME */
            Access = 1;
            break;
        case 3: /* PIF */
        case 6: /* PNX */
            Access = 8;
            break;
        default:
            return FALSE;
    }
    Stack = Frame->Sp - Bytes;
    if (!NT_SUCCESS(KiMapBootBuffer(Stack, Bytes, &Buffer)))
        return FALSE;
    ASSERT(Buffer.Mapping != NULL);
    ASSERT(!((ULONG_PTR)Buffer.Mapping & 15));
    RtlZeroMemory(Buffer.Mapping, RecordBytes);
    Record = Buffer.Mapping;
    Record->ExceptionCode = Result->FaultStatus;
    Record->ExceptionAddress = (PVOID)Frame->Pc;
    Record->NumberParameters = 2;
    Record->ExceptionInformation[0] = Access;
    Record->ExceptionInformation[1] = Address;
    Context = (PCONTEXT)((PUCHAR)Buffer.Mapping + RecordBytes);
    KiLaCopyScalarContext(Context, Frame);
    KiReleaseBootBuffer(&Buffer);

    Event = &Result->Exceptions[Result->Dispatches++];
    Event->Pc = Frame->Pc;
    Event->Address = Address;
    Event->Reason = Reason;
    Event->Status = Result->FaultStatus;
    Frame->Sp = Stack;
    Frame->Ra = 0;
    Frame->A0 = Stack;
    Frame->A1 = Stack + RecordBytes;
    Frame->Pc = Result->Dispatcher;
    return TRUE;
}

static NTSTATUS
KiContinueBootThread(PCONTEXT Frame, KI_PROBE_RESULT *Result)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    KI_BOOT_BUFFER Input = {0};
    CONTEXT Target;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Space->IsSystem);
    if ((BOOLEAN)Frame->A1)
        return STATUS_NOT_SUPPORTED;
    if (Frame->A0 & 15)
        return STATUS_DATATYPE_MISALIGNMENT;
    Status = KiPinBootBuffer(Frame->A0, sizeof(Target), FALSE, &Input);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlCopyMemory(&Target, Input.Mapping, sizeof(Target));
    KiReleaseBootBuffer(&Input);
    Status = KiLaValidateUserContext(&Target, Space->LowestVa, Space->HighestVa);
    if (!NT_SUCCESS(Status))
        return Status;
    *Frame = Target;
    if (!Result->Continuations)
        Result->ResumePc = Target.Pc;
    ASSERT(Result->Dispatches <= RTL_NUMBER_OF(Result->Exceptions));
    if (Result->Dispatches && Result->Dispatches <= RTL_NUMBER_OF(Result->Exceptions))
    {
        Result->Exceptions[Result->Dispatches - 1].Landing = Target.Pc;
    }
    ++Result->Continuations;
    return STATUS_SUCCESS;
}

static ULONG
KiCallBootService(ULONG Number,
                  ULONG64 First,
                  ULONG64 Second,
                  ULONG64 Third,
                  ULONG64 Fourth,
                  ULONG64 Fifth,
                  ULONG64 Sixth)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Number == KiServiceGetCurrentProcessorNumber)
        return KeGetCurrentProcessorNumber();
    if (Number == KiServiceQuerySystemTime)
        return (ULONG)KiQueryBootClock(TRUE, First, 0);
    if (Number == KiServiceQueryPerformanceCounter)
        return (ULONG)KiQueryBootClock(FALSE, First, Second);
    if (Number == KiServiceQuerySystemInformation)
        return (ULONG)KiQueryBootSystem((ULONG)First,
                                        Second,
                                        (ULONG)Third,
                                        Fourth);

    if (Number != KiServiceAllocateVirtualMemory && Number != KiServiceProtectVirtualMemory &&
        Number != KiServiceQueryVirtualMemory && Number != KiServiceFreeVirtualMemory)
        return (ULONG)STATUS_INVALID_SYSTEM_SERVICE;
    if ((HANDLE)First != NtCurrentProcess())
        return (ULONG)STATUS_NOT_SUPPORTED;
    if (Number == KiServiceQueryVirtualMemory)
        return (ULONG)KiQueryBootMemory(Second,
                                        (ULONG)Third,
                                        Fourth,
                                        Fifth,
                                        Sixth);
    if (Number == KiServiceAllocateVirtualMemory && Third)
        return (ULONG)STATUS_NOT_SUPPORTED;
    return (ULONG)KiChangeBootMemory(Number,
                                     Second,
                                     Number == KiServiceAllocateVirtualMemory ? Fourth : Third,
                                     (ULONG)(Number == KiServiceAllocateVirtualMemory ? Fifth : Fourth),
                                     (ULONG)(Number == KiServiceAllocateVirtualMemory ? Sixth : Fourth),
                                     Fifth);
}

BOOLEAN
KiDispatchBootService(PCONTEXT Frame, KI_PROBE_RESULT *Result, ULONG Number)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Frame != NULL);
    ASSERT(Result != NULL);
    ASSERT(Frame->ContextFlags == CONTEXT_FULL);
    ASSERT(!(Frame->Pc & 3));
    if (!Result->FirstServicePc)
        Result->FirstServicePc = Frame->Pc;
    ASSERT(!Result->Terminated);
    if (Number == KiServiceTerminateProcess)
    {
        if ((HANDLE)Frame->A0 == NtCurrentProcess())
        {
            Result->Terminated = TRUE;
            Result->ExitStatus = (NTSTATUS)Frame->A1;
            Result->ExitCaller = Frame->Ra;
            return FALSE;
        }
        Status = STATUS_NOT_SUPPORTED;
    }
    else if (Number == KiServiceRaiseException && !(BOOLEAN)Frame->A2)
    {
        /* No debugger can claim a second-chance failure during this probe. */
        return FALSE;
    }
    else if (Number == KiServiceOpenFile)
    {
        Status = KiOpenBootFile(&Result->Files, Frame);
    }
    else if (Number == KiServiceQueryInformationFile)
    {
        Status = KiQueryBootFile(&Result->Files, Frame);
    }
    else if (Number == KiServiceQueryAttributesFile)
    {
        Status = KiQueryBootAttributes(&Result->Files, Frame);
    }
    else if (Number == KiServiceReadFile)
    {
        Status = KiReadBootHandle(&Result->Files, Frame);
    }
    else if (Number == KiServiceOpenKey)
    {
        Status = KiOpenBootKey(&Result->Keys, Frame);
    }
    else if (Number == KiServiceClose)
    {
        Status = KiCloseBootKey(&Result->Keys, Frame->A0);
        if (Status == STATUS_INVALID_HANDLE)
            Status = KiCloseBootFile(&Result->Files, Frame->A0);
    }
    else if (Number == KiServiceQueryValueKey || Number == KiServiceEnumerateValueKey)
    {
        Status = KiQueryBootValue(&Result->Keys, Frame, Number == KiServiceEnumerateValueKey);
    }
    else if (Number == KiServiceContinue)
    {
        Status = KiContinueBootThread(Frame, Result);
        if (NT_SUCCESS(Status))
            return TRUE;
    }
    else
    {
        PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
        LONG64 Before = Space->ResidentPrivatePages;

        Status = (NTSTATUS)KiCallBootService(Number,
                                             Frame->A0,
                                             Frame->A1,
                                             Frame->A2,
                                             Frame->A3,
                                             Frame->A4,
                                             Frame->A5);
        if (Number == KiServiceFreeVirtualMemory && NT_SUCCESS(Status) && Space->ResidentPrivatePages < Before)
            Result->ReleasedPages += Before - Space->ResidentPrivatePages;
    }
    Frame->A0 = (LONG64)Status;
    Frame->Pc += 4;
    return TRUE;
}
