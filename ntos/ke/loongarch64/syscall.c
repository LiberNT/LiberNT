/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 system service dispatch from the SYSCALL code field
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#define KI_LA_MAX_SERVICE_ARGUMENTS 32
#define KI_LA_REGISTER_ARGUMENTS 8

C_ASSERT(KI_LA_MAX_SERVICE_ARGUMENTS == KI_LA_REGISTER_ARGUMENTS + 24);

static
VOID
KiLaFlushGdiBatch(_In_ PKTHREAD Thread)
{
    ULONG Pending = 0;

    if (NT_SUCCESS(KiLaCopyFromUser(&Pending, &((PTEB)Thread->Teb)->GdiBatchCount, sizeof(Pending))) &&
        (Pending != 0))
    {
        KeGdiFlushUserBatch();
    }
}

static
ULONG_PTR
KiLaDispatchService(_Inout_ PKTRAP_FRAME Frame, _In_ KPROCESSOR_MODE Mode)
{
    ULONG Service = (ULONG)(Frame->Badi & 0x7FFF);
    ULONG Table = Service >> TABLE_OFFSET_BITS;
    ULONG Index = Service & SERVICE_NUMBER_MASK;
    ULONG_PTR Arguments[KI_LA_MAX_SERVICE_ARGUMENTS] = {0};
    PKTHREAD Thread = KeGetCurrentThread();
    PKSERVICE_TABLE_DESCRIPTOR Descriptor;
    ULONG Count;
    NTSTATUS Status;

    Thread->SystemCallNumber = Service;
    Thread->FirstArgument = (PVOID)Frame->A0;

    if ((Table >= SSDT_MAX_ENTRIES) || (Table && !Thread->GuiThread))
        return (LONG_PTR)STATUS_INVALID_SYSTEM_SERVICE;
    Descriptor = &(Thread->GuiThread ? KeServiceDescriptorTableShadow : KeServiceDescriptorTable)[Table];
    if (!Descriptor->Base || !Descriptor->Number || (Index >= Descriptor->Limit))
        return (LONG_PTR)STATUS_INVALID_SYSTEM_SERVICE;
    Count = Descriptor->Number[Index];
    if ((Count % sizeof(ULONG_PTR)) || (Count / sizeof(ULONG_PTR) > KI_LA_MAX_SERVICE_ARGUMENTS) ||
        (Descriptor->Base[Index] < (ULONG_PTR)MmSystemRangeStart))
    {
        return (LONG_PTR)STATUS_INVALID_SYSTEM_SERVICE;
    }
    Count /= sizeof(ULONG_PTR);

    if ((Mode == UserMode) && (Table == WIN32K_SERVICE_INDEX) && (KeGdiFlushUserBatch != NULL))
        KiLaFlushGdiBatch(Thread);

    RtlCopyMemory(Arguments, &Frame->A0, KI_LA_REGISTER_ARGUMENTS * sizeof(ULONG_PTR));
    if (Count > KI_LA_REGISTER_ARGUMENTS)
    {
        SIZE_T Bytes = (Count - KI_LA_REGISTER_ARGUMENTS) * sizeof(ULONG_PTR);

        if (Frame->Sp & 15)
            return (LONG_PTR)STATUS_DATATYPE_MISALIGNMENT;
        if (Mode == UserMode)
        {
            Status = KiLaCopyFromUser(&Arguments[KI_LA_REGISTER_ARGUMENTS], (PVOID)Frame->Sp, Bytes);
            if (!NT_SUCCESS(Status))
                return (LONG_PTR)Status;
        }
        else
        {
            RtlCopyMemory(&Arguments[KI_LA_REGISTER_ARGUMENTS], (PVOID)Frame->Sp, Bytes);
        }
    }

    return KiLaCallService((PVOID)Descriptor->Base[Index], Arguments, Count);
}

BOOLEAN
NTAPI
KiLaSystemService(_Inout_ PKTRAP_FRAME Frame)
{
    PKTHREAD Thread = KeGetCurrentThread();
    KPROCESSOR_MODE Mode = KiUserTrap(Frame) ? UserMode : KernelMode;
    KIRQL Irql = KeGetCurrentIrql();
    ULONG_PTR Result;

    if ((Mode == UserMode) && (Irql != PASSIVE_LEVEL))
        KeBugCheckEx(IRQL_GT_ZERO_AT_SYSTEM_SERVICE, Frame->Badi, Irql, 0, 0);

    if ((Mode == UserMode) && !Thread->GuiThread && !Thread->Header.Minimal &&
        ((((ULONG)Frame->Badi & 0x7FFF) >> TABLE_OFFSET_BITS) == WIN32K_SERVICE_INDEX))
    {
        return TRUE;
    }

    Thread->PreviousMode = Mode;
    KeGetCurrentPrcb()->KeSystemCalls++;
    Frame->Era += sizeof(ULONG);
    if (KeGetTrapFrameInterruptState(Frame))
        _enable();

    if (Thread->Header.Minimal && (Mode == UserMode))
    {
        PspPicoSystemCallDispatch(Frame, NULL);
        return FALSE;
    }

    Result = KiLaDispatchService(Frame, Mode);
    Frame->A0 = Result;

    if (KeGetCurrentIrql() != Irql)
        KeBugCheckEx(IRQL_GT_ZERO_AT_SYSTEM_SERVICE, Frame->Badi, KeGetCurrentIrql(), Irql, 0);
    if ((Mode == UserMode) &&
        ((Thread->ApcStateIndex != OriginalApcEnvironment) || Thread->CombinedApcDisable))
    {
        KeBugCheckEx(APC_INDEX_MISMATCH, Frame->Badi, Thread->ApcStateIndex, Thread->CombinedApcDisable, 0);
    }
    return FALSE;
}

KI_LA_LARGE_STACK
NTAPI
KiLaMoveToLargeStack(_In_ PKTRAP_FRAME Frame)
{
    PKTHREAD Thread = KeGetCurrentThread();
    KI_LA_LARGE_STACK Result = { Frame, NULL };
    SIZE_T Used = (ULONG_PTR)Thread->InitialStack - (ULONG_PTR)Frame;
    PVOID Base;

    ASSERT(Used == sizeof(KTRAP_FRAME));
    if (Thread->LargeStack)
        return Result;

    _enable();
    Base = MmCreateKernelStack(TRUE, 0);
    _disable();
    if (Base == NULL)
        return Result;

    Result.TrapFrame = (PKTRAP_FRAME)((PUCHAR)Base - Used);
    RtlCopyMemory(Result.TrapFrame, Frame, Used);
    if (Thread->TrapFrame == Frame)
        Thread->TrapFrame = Result.TrapFrame;
    Result.OldStack = Thread->StackBase;
    Thread->InitialStack = Base;
    Thread->StackBase = Base;
    Thread->StackLimit = (ULONG_PTR)Base - KERNEL_LARGE_STACK_COMMIT;
    Thread->LargeStack = TRUE;
    KeGetPcr()->InitialStack = (ULONG64)(ULONG_PTR)Base;
    return Result;
}
