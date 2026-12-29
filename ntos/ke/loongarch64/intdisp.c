/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 * PURPOSE:     LoongArch64 interrupt objects, interrupt dispatch and the DPC interrupt
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

#define KI_LA_DEVICE_VECTOR_LIMIT 255
#define KI_LA_SECONDARY_VECTORS 512
#define KI_LA_INTERRUPT_VECTORS (KI_LA_DEVICE_VECTOR_LIMIT + 1 + KI_LA_SECONDARY_VECTORS)

ULONG NTAPI HalpLaClaimInterrupt(VOID);

static KSPIN_LOCK KiLaInterruptTableLock;
static PKINTERRUPT KiLaBootInterruptTable[KI_LA_INTERRUPT_VECTORS];
static PKINTERRUPT *KiLaInterruptTables[MAXIMUM_PROCESSORS] = {KiLaBootInterruptTable};
static ULONG KiLaInterruptConnections[KI_LA_INTERRUPT_VECTORS];
static BOOLEAN KiSecondaryInterruptServicesEnabled;

static inline
PKINTERRUPT
KiLaLoadInterruptHead(
    _In_ ULONG Vector,
    _In_ ULONG Cpu)
{
    PKINTERRUPT *Table = (PKINTERRUPT *)ReadPointerNoFence((PVOID const volatile *)&KiLaInterruptTables[Cpu]);

    return Table ? (PKINTERRUPT)ReadPointerNoFence((PVOID const volatile *)&Table[Vector]) : NULL;
}

BOOLEAN
NTAPI
KiLaAllocateInterruptTable(
    _In_ ULONG Number)
{
    PKINTERRUPT *Table;

    if (Number >= MAXIMUM_PROCESSORS)
        return FALSE;
    if (KiLaInterruptTables[Number])
        return TRUE;
    Table = ExAllocatePoolZero(NonPagedPool, sizeof(KiLaBootInterruptTable), TAG_KERNEL);
    if (!Table)
        return FALSE;
    InterlockedExchangePointer((PVOID volatile *)&KiLaInterruptTables[Number], Table);
    return TRUE;
}

static
VOID
KiLaUpdateInterruptChain(
    _Inout_ PKINTERRUPT Interrupt,
    _In_ BOOLEAN Connect)
{
    PKINTERRUPT *Table = KiLaInterruptTables[KeGetCurrentProcessorNumber()];
    PKINTERRUPT Head;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentProcessorNumber() == (UCHAR)Interrupt->Number);
    KeRaiseIrql(HIGH_LEVEL, &OldIrql);
    Head = Table[Interrupt->Vector];
    if (Connect)
    {
        if (Head)
        {
            InsertTailList(&Head->InterruptListEntry, &Interrupt->InterruptListEntry);
        }
        else
        {
            InitializeListHead(&Interrupt->InterruptListEntry);
            KeMemoryBarrier();
            Table[Interrupt->Vector] = Interrupt;
        }
    }
    else
    {
        if (IsListEmpty(&Head->InterruptListEntry))
        {
            ASSERT(Head == Interrupt);
            Table[Interrupt->Vector] = NULL;
        }
        else
        {
            if (Head == Interrupt)
                Table[Interrupt->Vector] = CONTAINING_RECORD(Head->InterruptListEntry.Flink,
                                                             KINTERRUPT, InterruptListEntry);
            RemoveEntryList(&Interrupt->InterruptListEntry);
        }
        InitializeListHead(&Interrupt->InterruptListEntry);
    }
    Interrupt->Connected = Connect;
    KeMemoryBarrier();
    KeLowerIrql(OldIrql);
}

static
BOOLEAN
KiLaCallInterruptServiceRoutine(
    _In_ PKINTERRUPT Interrupt)
{
    KIRQL OldIrql = KeGetCurrentIrql();
    BOOLEAN Raise = (OldIrql < Interrupt->SynchronizeIrql);
    BOOLEAN Handled;

    if (Raise)
        KfRaiseIrql(Interrupt->SynchronizeIrql);
    KeAcquireSpinLockAtDpcLevel(Interrupt->ActualLock);
    Handled = Interrupt->ServiceRoutine(Interrupt, Interrupt->ServiceContext);
    KeReleaseSpinLockFromDpcLevel(Interrupt->ActualLock);
    if (Raise)
        KfLowerIrql(OldIrql);
    return Handled;
}

static
VOID
KiLaDispatchChain(
    _In_ PKINTERRUPT Head)
{
    PKINTERRUPT Interrupt = Head;
    PLIST_ENTRY Entry = &Head->InterruptListEntry;

    for (;;)
    {
        if (KiLaCallInterruptServiceRoutine(Interrupt) &&
            Interrupt->Mode == LevelSensitive)
            break;
        Entry = Entry->Flink;
        if (Entry == &Head->InterruptListEntry)
            break;
        Interrupt = CONTAINING_RECORD(Entry, KINTERRUPT, InterruptListEntry);
    }
}

VOID
NTAPI
KeInitializeInterrupt(
    PKINTERRUPT Interrupt,
    PKSERVICE_ROUTINE ServiceRoutine,
    PVOID ServiceContext,
    PKSPIN_LOCK SpinLock,
    ULONG Vector,
    KIRQL Irql,
    KIRQL SynchronizeIrql,
    KINTERRUPT_MODE InterruptMode,
    BOOLEAN ShareVector,
    CHAR ProcessorNumber,
    BOOLEAN FloatingSave)
{
    Interrupt->Type = InterruptObject;
    Interrupt->Size = sizeof(KINTERRUPT);
    KeInitializeSpinLock(&Interrupt->SpinLock);
    Interrupt->ActualLock = SpinLock ? SpinLock : &Interrupt->SpinLock;
    Interrupt->ServiceRoutine = ServiceRoutine;
    Interrupt->ServiceContext = ServiceContext;
    Interrupt->Vector = Vector;
    Interrupt->Irql = Irql;
    Interrupt->SynchronizeIrql = SynchronizeIrql;
    Interrupt->Mode = InterruptMode;
    Interrupt->ShareVector = ShareVector;
    Interrupt->Number = ProcessorNumber;
    Interrupt->FloatingSave = FloatingSave;
    Interrupt->TickCount = 0;
    Interrupt->Connected = FALSE;
    Interrupt->ServiceCount = 0;
    Interrupt->DispatchCount = 0;
    Interrupt->DispatchAddress = NULL;
    InitializeListHead(&Interrupt->InterruptListEntry);
}

BOOLEAN
NTAPI
KeConnectInterrupt(PKINTERRUPT Interrupt)
{
    KAFFINITY PreviousAffinity = 0;
    BOOLEAN RestoreAffinity = FALSE;
    BOOLEAN Connected;
    PKINTERRUPT Head;
    ULONG Vector, Cpu;
    KIRQL OldIrql;

    if (Interrupt && Interrupt->ServiceRoutine && (Interrupt->Irql == PASSIVE_LEVEL))
        return KiConnectPassiveInterrupt(Interrupt);

    if (!Interrupt || !Interrupt->ServiceRoutine)
        return FALSE;
    Vector = Interrupt->Vector;
    Cpu = (UCHAR)Interrupt->Number;
    if (Vector == 0 || Vector >= KI_LA_INTERRUPT_VECTORS ||
        Cpu >= (ULONG)KeNumberProcessors || !KiLaInterruptTables[Cpu] ||
        (Vector <= KI_LA_DEVICE_VECTOR_LIMIT && Cpu != 0) ||
        Interrupt->SynchronizeIrql < Interrupt->Irql ||
        Interrupt->SynchronizeIrql > HIGH_LEVEL)
        return FALSE;

    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
    {
        PreviousAffinity = KeSetSystemAffinityThreadEx((KAFFINITY)1 << Cpu);
        RestoreAffinity = TRUE;
    }
    else if (Cpu != KeGetCurrentProcessorNumber())
    {
        return FALSE;
    }

    KeAcquireSpinLock(&KiLaInterruptTableLock, &OldIrql);
    if (!Interrupt->Connected)
    {
        Head = KiLaInterruptTables[Cpu][Vector];
        if (!Head)
        {
            KiLaUpdateInterruptChain(Interrupt, TRUE);
            if (KiLaInterruptConnections[Vector] != 0 ||
                HalEnableSystemInterrupt(Vector, Interrupt->Irql, Interrupt->Mode))
                KiLaInterruptConnections[Vector]++;
            else
                KiLaUpdateInterruptChain(Interrupt, FALSE);
        }
        else if (Interrupt->ShareVector && Head->ShareVector &&
                 Interrupt->Mode == Head->Mode && Interrupt->Irql == Head->Irql)
        {
            KiLaUpdateInterruptChain(Interrupt, TRUE);
        }
    }
    Connected = Interrupt->Connected;
    KeReleaseSpinLock(&KiLaInterruptTableLock, OldIrql);
    if (RestoreAffinity)
        KeRevertToUserAffinityThreadEx(PreviousAffinity);
    return Connected;
}

BOOLEAN
NTAPI
KeDisconnectInterrupt(PKINTERRUPT Interrupt)
{
    KAFFINITY PreviousAffinity = 0;
    BOOLEAN RestoreAffinity = FALSE;
    BOOLEAN Connected;
    PKINTERRUPT Head;
    ULONG Vector, Cpu;
    KIRQL OldIrql;

    if (Interrupt && (Interrupt->Irql == PASSIVE_LEVEL))
        return KiDisconnectPassiveInterrupt(Interrupt);

    if (!Interrupt)
        return FALSE;
    Vector = Interrupt->Vector;
    Cpu = (UCHAR)Interrupt->Number;
    if (Vector == 0 || Vector >= KI_LA_INTERRUPT_VECTORS ||
        Cpu >= (ULONG)KeNumberProcessors || !KiLaInterruptTables[Cpu])
        return FALSE;

    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
    {
        PreviousAffinity = KeSetSystemAffinityThreadEx((KAFFINITY)1 << Cpu);
        RestoreAffinity = TRUE;
    }
    else if (Cpu != KeGetCurrentProcessorNumber())
    {
        return FALSE;
    }

    KeAcquireSpinLock(&KiLaInterruptTableLock, &OldIrql);
    Head = KiLaInterruptTables[Cpu][Vector];
    Connected = Interrupt->Connected;
    if (Head && Connected)
    {
        if (Head == Interrupt && IsListEmpty(&Head->InterruptListEntry))
        {
            ASSERT(KiLaInterruptConnections[Vector] != 0);
            if (--KiLaInterruptConnections[Vector] == 0)
                HalDisableSystemInterrupt(Vector, Interrupt->Irql);
        }
        KiLaUpdateInterruptChain(Interrupt, FALSE);
    }
    KeReleaseSpinLock(&KiLaInterruptTableLock, OldIrql);
    if (RestoreAffinity)
        KeRevertToUserAffinityThreadEx(PreviousAffinity);
    return Connected;
}

NTSTATUS
NTAPI
KeInitializeSecondaryInterruptServices(VOID)
{
    KiSecondaryInterruptServicesEnabled = TRUE;
    return STATUS_SUCCESS;
}

BOOLEAN
NTAPI
KeDispatchSecondaryInterrupt(
    _In_ ULONG Vector,
    _In_ ULONG_PTR Flags,
    _In_opt_ PVOID Reserved)
{
    PKINTERRUPT Head;
    KIRQL OldIrql;
    BOOLEAN Raised = FALSE;
    BOOLEAN IsLevel;

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Reserved);

    if (!KiSecondaryInterruptServicesEnabled || Vector >= KI_LA_INTERRUPT_VECTORS)
        return FALSE;
    if (KiDispatchPassiveInterrupt(Vector, &IsLevel))
        return !IsLevel;

    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
    {
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        Raised = TRUE;
    }
    Head = KiLaLoadInterruptHead(Vector, KeGetCurrentProcessorNumber());
    if (Head)
        KiLaDispatchChain(Head);
    if (Raised)
        KeLowerIrql(OldIrql);
    return Head != NULL;
}

/* The debugger lists connected sources with the other processors frozen. */
PKINTERRUPT
NTAPI
KiLaQueryInterrupt(_In_ ULONG Source)
{
    if ((Source == 0) || (Source >= KI_LA_INTERRUPT_VECTORS))
        return NULL;
    return KiLaLoadInterruptHead(Source, KeGetCurrentProcessorNumber());
}

static
BOOLEAN
KiLaDeviceInterrupt(_Inout_ PKTRAP_FRAME TrapFrame)
{
    BOOLEAN Claimed = FALSE;
    PKINTERRUPT Head;
    KIRQL OldIrql;
    ULONG Vector;

    UNREFERENCED_PARAMETER(TrapFrame);
    OldIrql = KfRaiseIrql(SYNCH_LEVEL);
    while ((Vector = HalpLaClaimInterrupt()) != 0)
    {
        Claimed = TRUE;
        KeGetCurrentPrcb()->InterruptCount++;
        Head = (Vector <= KI_LA_DEVICE_VECTOR_LIMIT) ?
               KiLaLoadInterruptHead(Vector, KeGetCurrentProcessorNumber()) : NULL;
        if (Head)
        {
            _enable();
            KiLaDispatchChain(Head);
            _disable();
        }
        else
        {
            BOOLEAN IsLevel = FALSE;

            if (KiDispatchPassiveInterrupt(Vector, &IsLevel) && IsLevel)
                HalDisableSystemInterrupt(Vector, PASSIVE_LEVEL);
        }
    }
    KfLowerIrql(OldIrql);
    return Claimed;
}

BOOLEAN
KiDpcWorkPending(_In_ PKPRCB Prcb)
{
    return (BOOLEAN)((Prcb->DpcData[0].DpcQueueDepth != 0) || (Prcb->DeferredReadyListHead.Next != NULL));
}

VOID
NTAPI
KiDispatchInterrupt(VOID)
{
    PKPRCB Prcb = KeGetCurrentPrcb();
    PKTHREAD NewThread, OldThread;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    _disable();
    if ((Prcb->DpcData[0].DpcQueueDepth) ||
        (Prcb->DeferredReadyListHead.Next))
    {
        KiRetireDpcListInDpcStack(Prcb, Prcb->DpcStack);
    }
    _enable();

    if (Prcb->QuantumEnd)
    {
        Prcb->QuantumEnd = FALSE;
        KiQuantumEnd();
        return;
    }

    if (Prcb->NextThread == NULL)
        return;

    KiAcquirePrcbLock(Prcb);
    OldThread = Prcb->CurrentThread;
    if ((Prcb->NextThread == NULL) || KiConsumeSelfNextThread(Prcb, OldThread))
    {
        KiReleasePrcbLock(Prcb);
        return;
    }

    ASSERT(OldThread != Prcb->IdleThread);
    NewThread = Prcb->NextThread;
    KiSetThreadSwapBusy(OldThread);
    Prcb->NextThread = NULL;
    Prcb->CurrentThread = NewThread;
    NewThread->State = Running;
    OldThread->WaitReason = WrDispatchInt;

    KxQueueReadyThread(OldThread, Prcb);
    KiWaitForThreadSwapOut(NewThread);
    KiSwapContext(APC_LEVEL, OldThread);
}

static
VOID
KiLaDispatchSoftwareInterrupt(_Inout_ PKTRAP_FRAME TrapFrame)
{
    KIRQL Irql = KeGetCurrentIrql();

    KeGetCurrentPrcb()->InterruptCount++;
    KiLaClearSoftwareInterrupt(DISPATCH_LEVEL);
    KiClearDpcInterruptRequested(KeGetCurrentPrcb());
    KeMemoryBarrier();
    KfRaiseIrql(DISPATCH_LEVEL);
    _enable();
    KiDispatchInterrupt();
    _disable();
    KfLowerIrql(Irql);
    UNREFERENCED_PARAMETER(TrapFrame);
}

static
VOID
KiLaApcSoftwareInterrupt(_Inout_ PKTRAP_FRAME TrapFrame)
{
    KIRQL Irql = KeGetCurrentIrql();

    KiLaClearSoftwareInterrupt(APC_LEVEL);
    KfRaiseIrql(APC_LEVEL);
    _enable();
    KiDeliverApc(KiUserTrap(TrapFrame) ? UserMode : KernelMode, NULL, TrapFrame);
    _disable();
    KfLowerIrql(Irql);
}

static
VOID
KiLaClockInterrupt(_Inout_ PKTRAP_FRAME TrapFrame)
{
    KIRQL OldIrql;

    KeGetCurrentPrcb()->InterruptCount++;
    OldIrql = KfRaiseIrql(CLOCK_LEVEL);
    HalpLaClockInterrupt(TrapFrame);
    KfLowerIrql(OldIrql);
}

static
VOID
KiLaIpiInterrupt(_Inout_ PKTRAP_FRAME TrapFrame)
{
    KIRQL OldIrql;

    KeGetCurrentPrcb()->InterruptCount++;
    OldIrql = KfRaiseIrql(IPI_LEVEL);
    HalpLaAcknowledgeIpi();
    KiIpiServiceRoutine(TrapFrame, NULL);
    KfLowerIrql(OldIrql);
}

VOID
NTAPI
KiLaInterruptDispatch(_Inout_ PKTRAP_FRAME TrapFrame)
{
    ULONG_PTR Estat, Ecfg, Pending;
    KIRQL Irql;

    TrapFrame->PreviousIrql = KeGetCurrentIrql();
    for (;;)
    {
        __asm__ __volatile__("csrrd %0, 0x5\n\tcsrrd %1, 0x4" : "=r"(Estat), "=r"(Ecfg) :: "memory");
        Pending = Estat & Ecfg & KI_LA_INT_MASK;
        Irql = KeGetCurrentIrql();
        if (Irql < IPI_LEVEL && KeGetCurrentPrcb()->RequestSummary != 0)
            Pending |= KI_LA_INT_IPI;
        if (Pending == 0)
            return;

        if (Pending & KI_LA_INT_PMI)
        {
            /* TODO: performance counter interrupts */
            KiLaSetInterruptEnabled(KI_LA_INT_PMI, FALSE);
            continue;
        }
        if (Pending & KI_LA_INT_IPI)
        {
            if (Irql >= IPI_LEVEL)
            {
                KiLaSynchronizeInterruptMask();
                continue;
            }
            KiLaIpiInterrupt(TrapFrame);
            continue;
        }
        if (Pending & KI_LA_INT_TI)
        {
            if (Irql >= CLOCK_LEVEL)
            {
                KiLaSynchronizeInterruptMask();
                continue;
            }
            KiLaClockInterrupt(TrapFrame);
            continue;
        }
        if (Pending & KI_LA_INT_HWI)
        {
            if (Irql >= SYNCH_LEVEL)
            {
                KiLaSynchronizeInterruptMask();
                continue;
            }
            if (!KiLaDeviceInterrupt(TrapFrame))
            {
                DPRINT1("LA64 unclaimed device lines %Ix masked\n", Pending & KI_LA_INT_HWI);
                KiLaSetInterruptEnabled(Pending & KI_LA_INT_HWI, FALSE);
            }
            continue;
        }
        if (Pending & KI_LA_INT_SWI1)
        {
            if (Irql >= DISPATCH_LEVEL)
            {
                KiLaSynchronizeInterruptMask();
                continue;
            }
            KiLaDispatchSoftwareInterrupt(TrapFrame);
            continue;
        }
        if (Pending & KI_LA_INT_SWI0)
        {
            if (Irql >= APC_LEVEL)
            {
                KiLaSynchronizeInterruptMask();
                continue;
            }
            KiLaApcSoftwareInterrupt(TrapFrame);
            continue;
        }
    }
}
