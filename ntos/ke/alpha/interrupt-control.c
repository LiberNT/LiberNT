/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve disabled-scope ownership across logical priority changes
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ntifs.h>
#include <ndk/ketypes.h>
#include <internal/alpha/ke.h>
#include <internal/alpha/interrupt-control.h>

typedef struct _KI_ALPHA_INTERRUPT_ROUTING
{
    PKI_ALPHA_INTERRUPT_ROUTINE Routine;
    PVOID Context;
    ULONG_PTR Ipl;
    KIRQL Irql;
} KI_ALPHA_INTERRUPT_ROUTING;

typedef struct _KI_ALPHA_INTERRUPT_CONTROL
{
    ULONG Registration;
    PKPCR Pcr;
    ULONG_PTR HardwareCpu;
    ULONG LogicalNumber;
    ULONG_PTR Depth;
    ULONG_PTR OriginalIpl;
    ULONG_PTR OriginalFloor;
    KIRQL OriginalIrql;
    BOOLEAN BootMask;
    BOOLEAN Configured;
    BOOLEAN IrqlFailureActive;
    BOOLEAN SwitchActive;
    ULONG_PTR Policy[HIGH_LEVEL + 1];
    KI_ALPHA_INTERRUPT_ROUTING Routes[2];
    PKTRAP_FRAME InterruptFrame;
} KI_ALPHA_INTERRUPT_CONTROL;

enum { KiAlphaControlVacant, KiAlphaControlInitializing, KiAlphaControlReady };
static KI_ALPHA_INTERRUPT_CONTROL KiAlphaInterruptControls[MAXIMUM_PROCESSORS];

static KI_ALPHA_INTERRUPT_CONTROL *KiAlphaCurrentInterruptControl(VOID)
{
    PKPCR Pcr = KeGetPcr();
    KI_ALPHA_INTERRUPT_CONTROL *Control;
    ULONG_PTR Cpu = KiAlphaReadHardwareCpu();
    ULONG Start = Cpu % RTL_NUMBER_OF(KiAlphaInterruptControls);
    ULONG Index, Registration;
    if (!Pcr) return NULL;
    for (Index = 0; Index < RTL_NUMBER_OF(KiAlphaInterruptControls); ++Index)
    {
        Control = &KiAlphaInterruptControls[(Start + Index) % RTL_NUMBER_OF(KiAlphaInterruptControls)];
        Registration = __atomic_load_n(&Control->Registration, __ATOMIC_ACQUIRE);
        if (Registration == KiAlphaControlVacant) return NULL;
        if (Registration == KiAlphaControlReady && Control->HardwareCpu == Cpu && Control->Pcr == Pcr)
            return Pcr->Prcb.Number == Control->LogicalNumber ? Control : NULL;
    }
    return NULL;
}

static NTSTATUS KiAlphaControlError(NTSTATUS Status, ULONG_PTR Prior,
                                    const KI_ALPHA_INTERRUPT_CONTROL *Control)
{
    KI_ALPHA_INTERRUPT_STATE State;
    State.Ipl = Control && (Control->Depth || Control->BootMask ||
        Control->Pcr->CurrentIrql > HIGH_LEVEL || (Control->Configured &&
        Prior < Control->Policy[Control->Pcr->CurrentIrql])) ? 7 : Prior;
    (void)KiAlphaRestoreInterrupts(State);
    return Status;
}

static NTSTATUS KiAlphaFindInterruptControlSlot(ULONG_PTR Cpu, KI_ALPHA_INTERRUPT_CONTROL **Slot)
{
    KI_ALPHA_INTERRUPT_CONTROL *Control;
    ULONG Registration, Index, Start = Cpu % RTL_NUMBER_OF(KiAlphaInterruptControls);
    for (Index = 0; Index < RTL_NUMBER_OF(KiAlphaInterruptControls); ++Index)
    {
        Control = &KiAlphaInterruptControls[(Start + Index) % RTL_NUMBER_OF(KiAlphaInterruptControls)];
        Registration = __atomic_load_n(&Control->Registration, __ATOMIC_ACQUIRE);
        if (Registration == KiAlphaControlReady)
        {
            if (Control->HardwareCpu == Cpu) return STATUS_ALREADY_REGISTERED;
            continue;
        }
        if (Registration != KiAlphaControlVacant) return STATUS_INVALID_DEVICE_STATE;
        *Slot = Control;
        return STATUS_SUCCESS;
    }
    return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS NTAPI KiAlphaCheckInterruptControlRegistration(VOID)
{
    KI_ALPHA_INTERRUPT_CONTROL *Control;
    if (KiAlphaReadIpl() != 7) return STATUS_INVALID_DEVICE_STATE;
    return KiAlphaFindInterruptControlSlot(KiAlphaReadHardwareCpu(), &Control);
}

NTSTATUS NTAPI KiAlphaRegisterInterruptControl(PKPCR Pcr)
{
    KI_ALPHA_INTERRUPT_CONTROL *Control;
    ULONG Expected = KiAlphaControlVacant;
    ULONG_PTR Cpu;
    NTSTATUS Status;
    if (!Pcr || Pcr->Prcb.Number >= RTL_NUMBER_OF(KiAlphaInterruptControls) ||
        Pcr->CurrentIrql > HIGH_LEVEL || KiAlphaReadIpl() != 7) return STATUS_INVALID_PARAMETER;
    Cpu = KiAlphaReadHardwareCpu();
    Status = KiAlphaFindInterruptControlSlot(Cpu, &Control);
    if (!NT_SUCCESS(Status)) return Status;
    if (!__atomic_compare_exchange_n(&Control->Registration, &Expected, KiAlphaControlInitializing,
                                     FALSE, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return STATUS_INVALID_DEVICE_STATE;
    Control->Pcr = Pcr;
    Control->HardwareCpu = Cpu;
    Control->LogicalNumber = Pcr->Prcb.Number;
    Control->BootMask = TRUE;
    __atomic_store_n(&Control->Registration, KiAlphaControlReady, __ATOMIC_RELEASE);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KiAlphaConfigureInterruptPolicy(const ULONG_PTR *IplByIrql)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    ULONG_PTR Policy[HIGH_LEVEL + 1];
    ULONG Index;
    if (!Control) return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    if (!IplByIrql)
        return KiAlphaControlError(STATUS_INVALID_PARAMETER, Prior.Ipl, Control);
    if (!Control->BootMask || Control->Depth || Control->Configured || Prior.Ipl != 7)
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    for (Index = 0; Index <= HIGH_LEVEL; ++Index) Policy[Index] = IplByIrql[Index];
    for (Index = 0; Index <= HIGH_LEVEL; ++Index)
        if (Policy[Index] > 7 || (Index && Policy[Index] < Policy[Index - 1]))
            return KiAlphaControlError(STATUS_INVALID_PARAMETER, Prior.Ipl, Control);
    if (Policy[HIGH_LEVEL] != 7) return KiAlphaControlError(STATUS_INVALID_PARAMETER, Prior.Ipl, Control);
    for (Index = 0; Index <= HIGH_LEVEL; ++Index) Control->Policy[Index] = Policy[Index];
    Control->Configured = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KiAlphaReleaseBootInterruptMask(VOID)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    KI_ALPHA_INTERRUPT_STATE Target;
    if (!Control || !Control->Configured || !Control->BootMask || Control->Depth ||
        Prior.Ipl != 7 || Control->Pcr->CurrentIrql > HIGH_LEVEL)
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    Target.Ipl = Control->Policy[Control->Pcr->CurrentIrql];
    Control->BootMask = FALSE;
    return KiAlphaRestoreInterrupts(Target);
}

NTSTATUS NTAPI KiAlphaBeginInterruptScope(PULONG_PTR Token)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    if (!Control) return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    if (!Token || Control->Pcr->CurrentIrql > HIGH_LEVEL)
        return KiAlphaControlError(STATUS_INVALID_PARAMETER, Prior.Ipl, Control);
    if (Control->Depth >= (((ULONG_PTR)-1 >> 3) - 1))
        return KiAlphaControlError(STATUS_INTEGER_OVERFLOW, Prior.Ipl, Control);
    if (((Control->Depth || Control->BootMask) && Prior.Ipl != 7) ||
        (Control->Configured && Prior.Ipl < Control->Policy[Control->Pcr->CurrentIrql]))
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    if (!Control->Depth)
    {
        Control->OriginalIpl = Prior.Ipl;
        Control->OriginalIrql = Control->Pcr->CurrentIrql;
        Control->OriginalFloor = Control->Configured && !Control->BootMask &&
            Prior.Ipl > Control->Policy[Control->OriginalIrql] ? Prior.Ipl : 0;
    }
    ++Control->Depth;
    *Token = (Control->Depth << 3) | Prior.Ipl;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KiAlphaEndInterruptScope(ULONG_PTR Token)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    KI_ALPHA_INTERRUPT_STATE Target;
    if (!Control) return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    if (!Control->Depth || (Control->Depth == 1 && Control->SwitchActive) ||
        (Token >> 3) != Control->Depth ||
        (Token & 7) != (Control->Depth == 1 ? Control->OriginalIpl : 7))
        return KiAlphaControlError(STATUS_INVALID_PARAMETER, Prior.Ipl, Control);
    if (Prior.Ipl != 7 || Control->Pcr->CurrentIrql > HIGH_LEVEL)
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    Target.Ipl = 7;
    if (Control->Depth == 1 && !Control->BootMask)
    {
        if (Control->Pcr->CurrentIrql == Control->OriginalIrql) Target.Ipl = Control->OriginalIpl;
        else
        {
            if (!Control->Configured) return KiAlphaControlError(STATUS_NOT_SUPPORTED, Prior.Ipl, Control);
            Target.Ipl = Control->Policy[Control->Pcr->CurrentIrql];
            if (Target.Ipl < Control->OriginalFloor) Target.Ipl = Control->OriginalFloor;
        }
    }
    --Control->Depth;
    return KiAlphaRestoreInterrupts(Target);
}

NTSTATUS NTAPI KiAlphaPrepareIrqlFailure(VOID)
{
    KI_ALPHA_INTERRUPT_CONTROL *Control;
    ULONG_PTR Token;
    (void)KiAlphaSaveAndDisableInterrupts();
    Control = KiAlphaCurrentInterruptControl();
    if (!Control || !Control->Configured || Control->IrqlFailureActive ||
        Control->Pcr->CurrentIrql > HIGH_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    Control->IrqlFailureActive = TRUE;
    return KiAlphaBeginInterruptScope(&Token);
}

NTSTATUS NTAPI KiAlphaQueryLogicalIrql(PKIRQL Irql)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    if (!Control) return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    if (!Irql || Irql == &Control->Pcr->CurrentIrql)
        return KiAlphaControlError(STATUS_INVALID_PARAMETER, Prior.Ipl, Control);
    if (Control->Pcr->CurrentIrql > HIGH_LEVEL ||
        ((Control->Depth || Control->BootMask) && Prior.Ipl != 7) ||
        (Control->Configured && Prior.Ipl < Control->Policy[Control->Pcr->CurrentIrql]))
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    *Irql = Control->Pcr->CurrentIrql;
    return KiAlphaRestoreInterrupts(Prior);
}

NTSTATUS NTAPI KiAlphaChangeLogicalIrql(KIRQL NewIrql, BOOLEAN Raise, PKIRQL OldIrql)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    KI_ALPHA_INTERRUPT_STATE Target;
    KIRQL Old;
    if (!Control) return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    Old = Control->Pcr->CurrentIrql;
    if (!OldIrql || OldIrql == &Control->Pcr->CurrentIrql || Old > HIGH_LEVEL ||
        NewIrql > HIGH_LEVEL || (Raise ? NewIrql < Old : NewIrql > Old))
        return KiAlphaControlError(STATUS_INVALID_PARAMETER, Prior.Ipl, Control);
    if (!Control->Configured && !Control->BootMask)
        return KiAlphaControlError(STATUS_NOT_SUPPORTED, Prior.Ipl, Control);
    if (Prior.Ipl != (Control->Depth || Control->BootMask ? 7 : Control->Policy[Old]))
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    Target.Ipl = Control->Depth || Control->BootMask ? 7 : Control->Policy[NewIrql];
    Control->Pcr->CurrentIrql = NewIrql;
    *OldIrql = Old;
    return KiAlphaRestoreInterrupts(Target);
}

NTSTATUS NTAPI KiAlphaRegisterInterruptRoutine(ULONG Class, KIRQL Irql, ULONG_PTR Ipl,
    PKI_ALPHA_INTERRUPT_ROUTINE Routine, PVOID Context)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    KI_ALPHA_INTERRUPT_ROUTING *Route;
    if (!Control) return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    if (Class >= RTL_NUMBER_OF(Control->Routes) || !Routine || !Ipl || Ipl >= 7 ||
        Irql != (Class == 0 ? IPI_LEVEL : CLOCK_LEVEL))
        return KiAlphaControlError(STATUS_INVALID_PARAMETER, Prior.Ipl, Control);
    if (!Control->Configured || !Control->BootMask || Control->Depth || Control->InterruptFrame ||
        Prior.Ipl != 7 || Control->Pcr->CurrentIrql != HIGH_LEVEL || Control->Policy[Irql] != Ipl)
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    Route = &Control->Routes[Class];
    if (Route->Routine) return KiAlphaControlError(STATUS_ALREADY_REGISTERED, Prior.Ipl, Control);
    Route->Context = Context;
    Route->Irql = Irql;
    Route->Ipl = Ipl;
    Route->Routine = Routine;
    return STATUS_SUCCESS;
}

int NTAPI KiAlphaDispatchInterrupt(PKTRAP_FRAME Frame, ULONG_PTR EntryIpl, PVOID Context)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    KI_ALPHA_INTERRUPT_ROUTING *Route;
    PKTRAP_FRAME Previous;
    ULONG_PTR Ps, Class;
    KIRQL OldIrql;
    BOOLEAN Handled;
    if (!Control || !Frame || Context || !Control->Configured || Control->BootMask || Control->Depth ||
        Frame->EntryKind != AlphaInterrupt || Frame->Flags || Frame == Control->InterruptFrame ||
        Frame->Arguments[0] >= RTL_NUMBER_OF(Control->Routes)) return 0;
    Class = Frame->Arguments[0];
    Route = &Control->Routes[Class];
    Ps = Frame->Pal.Ps;
    OldIrql = Control->Pcr->CurrentIrql;
    Previous = Control->InterruptFrame;
    if (!Route->Routine || OldIrql > HIGH_LEVEL || Route->Irql <= OldIrql ||
        ((Ps & 8) ? (Ps != 8 || OldIrql != PASSIVE_LEVEL || Control->Policy[PASSIVE_LEVEL] ||
         Frame->Previous || Previous != NULL) : ((Ps & ~((ULONG_PTR)7)) != 0)) ||
        Frame->Context.Psr != Ps ||
        (Ps & 7) < Control->Policy[OldIrql] || Prior.Ipl != 7 ||
        EntryIpl != Route->Ipl || EntryIpl <= (Ps & 7)) return 0;
    Control->InterruptFrame = Frame;
    Control->Pcr->CurrentIrql = Route->Irql;
    Prior.Ipl = EntryIpl;
    (void)KiAlphaRestoreInterrupts(Prior);
    Handled = Route->Routine(Frame, Route->Context);
    Prior = KiAlphaSaveAndDisableInterrupts();
    if (KiAlphaCurrentInterruptControl() != Control || Control->InterruptFrame != Frame ||
        Control->Depth || Control->BootMask || Control->Pcr->CurrentIrql != Route->Irql ||
        Prior.Ipl != Route->Ipl || Frame->Pal.Ps != Ps || Frame->Context.Psr != Ps ||
        Frame->Flags || Frame->EntryKind != AlphaInterrupt || Frame->Arguments[0] != Class) return 0;
    Control->InterruptFrame = Previous;
    Control->Pcr->CurrentIrql = OldIrql;
    return Handled;
}

static BOOLEAN KiAlphaThreadSwitchReady(const KI_ALPHA_INTERRUPT_CONTROL *Control, ULONG_PTR Ipl)
{
    if (!Control || Control->HardwareCpu >= MAXIMUM_PROCESSORS || Control->LogicalNumber >= MAXIMUM_PROCESSORS || Control->Depth ||
        Control->SwitchActive || Control->InterruptFrame || Control->IrqlFailureActive ||
        Control->Pcr->CurrentIrql < DISPATCH_LEVEL || Control->Pcr->CurrentIrql > HIGH_LEVEL)
        return FALSE;
    if (Control->BootMask) return Ipl == 7;
    return Control->Configured && !Control->Policy[PASSIVE_LEVEL] &&
        Ipl == Control->Policy[Control->Pcr->CurrentIrql];
}

NTSTATUS NTAPI KiAlphaCheckBootThreadSwitch(VOID)
{
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    if (!Control || Control->HardwareCpu || Control->LogicalNumber || !Control->BootMask ||
        Control->Depth || Control->SwitchActive || Control->InterruptFrame || Control->IrqlFailureActive ||
        Control->Pcr->CurrentIrql < DISPATCH_LEVEL || Control->Pcr->CurrentIrql > HIGH_LEVEL ||
        KiAlphaReadIpl() != 7) return STATUS_INVALID_DEVICE_STATE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KiAlphaCheckThreadSwitch(VOID)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    if (!KiAlphaThreadSwitchReady(Control, Prior.Ipl))
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    return KiAlphaRestoreInterrupts(Prior);
}

NTSTATUS NTAPI KiAlphaBeginThreadSwitch(VOID)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    if (!KiAlphaThreadSwitchReady(Control, Prior.Ipl))
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    Control->OriginalIpl = Prior.Ipl;
    Control->OriginalIrql = Control->Pcr->CurrentIrql;
    Control->OriginalFloor = 0;
    Control->SwitchActive = TRUE;
    Control->Depth = 1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KiAlphaCheckActiveThreadSwitch(VOID)
{
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    if (!Control || Control->HardwareCpu >= MAXIMUM_PROCESSORS || Control->LogicalNumber >= MAXIMUM_PROCESSORS || !Control->SwitchActive ||
        Control->Depth != 1 || Control->InterruptFrame || Control->IrqlFailureActive ||
        Control->Pcr->CurrentIrql < DISPATCH_LEVEL || Control->Pcr->CurrentIrql > HIGH_LEVEL ||
        (!Control->BootMask && (!Control->Configured || Control->Policy[PASSIVE_LEVEL])) ||
        KiAlphaReadIpl() != 7) return STATUS_INVALID_DEVICE_STATE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KiAlphaFinishThreadSwitch(VOID)
{
    KI_ALPHA_INTERRUPT_STATE Prior = KiAlphaSaveAndDisableInterrupts();
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    KI_ALPHA_INTERRUPT_STATE Target;
    if (!Control || Control->HardwareCpu >= MAXIMUM_PROCESSORS || Control->LogicalNumber >= MAXIMUM_PROCESSORS || !Control->SwitchActive ||
        Control->Depth != 1 || Control->InterruptFrame || Control->IrqlFailureActive ||
        Control->Pcr->CurrentIrql < DISPATCH_LEVEL || Control->Pcr->CurrentIrql > HIGH_LEVEL ||
        (!Control->BootMask && (!Control->Configured || Control->Policy[PASSIVE_LEVEL])) ||
        Prior.Ipl != 7)
        return KiAlphaControlError(STATUS_INVALID_DEVICE_STATE, Prior.Ipl, Control);
    Target.Ipl = Control->BootMask ? 7 : Control->Policy[Control->Pcr->CurrentIrql];
    Control->SwitchActive = FALSE;
    Control->Depth = 0;
    return KiAlphaRestoreInterrupts(Target);
}

NTSTATUS NTAPI KiAlphaCheckUserReturn(ULONG_PTR PriorIpl)
{
    KI_ALPHA_INTERRUPT_CONTROL *Control = KiAlphaCurrentInterruptControl();
    if (!Control || !Control->Configured || Control->BootMask || Control->Depth ||
        Control->SwitchActive || Control->InterruptFrame || Control->IrqlFailureActive ||
        Control->Pcr->CurrentIrql != PASSIVE_LEVEL || Control->Policy[PASSIVE_LEVEL] ||
        PriorIpl || KiAlphaReadIpl() != 7) return STATUS_INVALID_DEVICE_STATE;
    return STATUS_SUCCESS;
}
