/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interrupts that several service routines share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "portcls.hpp"

typedef struct _PCP_SERVICE_ROUTINE
{
    LIST_ENTRY ListEntry;
    PINTERRUPTSYNCROUTINE Routine;
    PVOID Context;
} PCP_SERVICE_ROUTINE, *PPCP_SERVICE_ROUTINE;

typedef struct _PCP_SYNCHRONIZED_CALL
{
    IInterruptSync *InterruptSync;
    PINTERRUPTSYNCROUTINE Routine;
    PVOID Context;
    NTSTATUS Status;
} PCP_SYNCHRONIZED_CALL, *PPCP_SYNCHRONIZED_CALL;

class CInterruptSync : public IInterruptSync, public CUnknown
{
private:
    INTERRUPTSYNCMODE m_Mode;
    CM_PARTIAL_RESOURCE_DESCRIPTOR m_Resource;
    PKINTERRUPT m_Interrupt;
    LIST_ENTRY m_Routines;
    KSPIN_LOCK m_Lock;

    static KSERVICE_ROUTINE ServiceInterrupt;
    static KSYNCHRONIZE_ROUTINE CallRoutine;
    static NTSTATUS NTAPI InsertRoutine(_In_ IInterruptSync *InterruptSync, _In_ PVOID Context);

    BOOLEAN RunRoutines();

public:
    DECLARE_STD_UNKNOWN();

    CInterruptSync(_In_opt_ PUNKNOWN OuterUnknown, _In_ INTERRUPTSYNCMODE Mode, _In_ const CM_PARTIAL_RESOURCE_DESCRIPTOR *Resource)
        : CUnknown(OuterUnknown), m_Mode(Mode), m_Resource(*Resource), m_Interrupt(NULL)
    {
        InitializeListHead(&m_Routines);
        KeInitializeSpinLock(&m_Lock);
    }

    ~CInterruptSync()
    {
        Disconnect();
        while (!IsListEmpty(&m_Routines))
            ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&m_Routines), PCP_SERVICE_ROUTINE, ListEntry), PCP_TAG);
    }

    IMP_IInterruptSync;
};

STDMETHODIMP_(NTSTATUS)
CInterruptSync::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    return PcpQueryInterface<IInterruptSync>(this, IID_IInterruptSync, InterfaceId, Interface);
}

/* Once through the list, until one routine has handled the interrupt or to the end, or as often as one still finds something */
BOOLEAN
CInterruptSync::RunRoutines()
{
    BOOLEAN Handled = FALSE, HandledNow;
    PPCP_SERVICE_ROUTINE Entry;
    PLIST_ENTRY Current;

    do
    {
        HandledNow = FALSE;
        for (Current = m_Routines.Flink; Current != &m_Routines; Current = Current->Flink)
        {
            Entry = CONTAINING_RECORD(Current, PCP_SERVICE_ROUTINE, ListEntry);
            if (!NT_SUCCESS(Entry->Routine(this, Entry->Context)))
                continue;
            Handled = HandledNow = TRUE;
            if (m_Mode == InterruptSyncModeNormal)
                return TRUE;
        }
    } while (HandledNow && m_Mode == InterruptSyncModeRepeat);
    return Handled;
}

BOOLEAN
NTAPI
CInterruptSync::ServiceInterrupt(
    _In_ PKINTERRUPT Interrupt,
    _In_ PVOID ServiceContext)
{
    UNREFERENCED_PARAMETER(Interrupt);
    return static_cast<CInterruptSync *>(ServiceContext)->RunRoutines();
}

BOOLEAN
NTAPI
CInterruptSync::CallRoutine(
    _In_ PVOID SynchronizeContext)
{
    PPCP_SYNCHRONIZED_CALL Call = static_cast<PPCP_SYNCHRONIZED_CALL>(SynchronizeContext);

    Call->Status = Call->Routine(Call->InterruptSync, Call->Context);
    return TRUE;
}

/* While the interrupt is not connected there is nothing to hold off but the other callers */
STDMETHODIMP_(NTSTATUS)
CInterruptSync::CallSynchronizedRoutine(
    _In_ PINTERRUPTSYNCROUTINE Routine,
    _In_ PVOID DynamicContext)
{
    PCP_SYNCHRONIZED_CALL Call = { this, Routine, DynamicContext, STATUS_UNSUCCESSFUL };

    if (m_Interrupt != NULL)
    {
        KeSynchronizeExecution(m_Interrupt, CallRoutine, &Call);
    }
    else
    {
        CLockGuard Guard(&m_Lock);

        CallRoutine(&Call);
    }
    return Call.Status;
}

STDMETHODIMP_(PKINTERRUPT)
CInterruptSync::GetKInterrupt()
{
    return m_Interrupt;
}

STDMETHODIMP_(NTSTATUS)
CInterruptSync::Connect()
{
    BOOLEAN Message = (m_Resource.Flags & CM_RESOURCE_INTERRUPT_MESSAGE) != 0;

    PAGED_CODE();
    ASSERT(m_Interrupt == NULL);
    if (IsListEmpty(&m_Routines))
        return STATUS_UNSUCCESSFUL;
    return IoConnectInterrupt(&m_Interrupt, ServiceInterrupt, this, NULL,
                              Message ? m_Resource.u.MessageInterrupt.Translated.Vector : m_Resource.u.Interrupt.Vector,
                              static_cast<KIRQL>(Message ? m_Resource.u.MessageInterrupt.Translated.Level : m_Resource.u.Interrupt.Level),
                              static_cast<KIRQL>(Message ? m_Resource.u.MessageInterrupt.Translated.Level : m_Resource.u.Interrupt.Level),
                              (m_Resource.Flags & CM_RESOURCE_INTERRUPT_LATCHED) != 0 ? Latched : LevelSensitive,
                              m_Resource.ShareDisposition != CmResourceShareDeviceExclusive,
                              Message ? m_Resource.u.MessageInterrupt.Translated.Affinity : m_Resource.u.Interrupt.Affinity, FALSE);
}

STDMETHODIMP_(void)
CInterruptSync::Disconnect()
{
    PKINTERRUPT Interrupt = m_Interrupt;

    PAGED_CODE();
    if (Interrupt == NULL)
        return;
    IoDisconnectInterrupt(Interrupt);
    m_Interrupt = NULL;
}

typedef struct _PCP_INSERTION
{
    PLIST_ENTRY List;
    PPCP_SERVICE_ROUTINE Entry;
    BOOLEAN First;
} PCP_INSERTION, *PPCP_INSERTION;

NTSTATUS
NTAPI
CInterruptSync::InsertRoutine(
    _In_ IInterruptSync *InterruptSync,
    _In_ PVOID Context)
{
    PPCP_INSERTION Insertion = static_cast<PPCP_INSERTION>(Context);

    UNREFERENCED_PARAMETER(InterruptSync);
    if (Insertion->First)
        InsertHeadList(Insertion->List, &Insertion->Entry->ListEntry);
    else
        InsertTailList(Insertion->List, &Insertion->Entry->ListEntry);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CInterruptSync::RegisterServiceRoutine(
    _In_ PINTERRUPTSYNCROUTINE Routine,
    _In_ PVOID DynamicContext,
    _In_ BOOLEAN First)
{
    PCP_INSERTION Insertion = { &m_Routines, NULL, First };

    PAGED_CODE();
    Insertion.Entry = static_cast<PPCP_SERVICE_ROUTINE>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Insertion.Entry), PCP_TAG));
    if (Insertion.Entry == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Insertion.Entry->Routine = Routine;
    Insertion.Entry->Context = DynamicContext;
    return CallSynchronizedRoutine(InsertRoutine, &Insertion);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcNewInterruptSync(
    _Out_ PINTERRUPTSYNC *OutInterruptSync,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ PRESOURCELIST ResourceList,
    _In_ ULONG ResourceIndex,
    _In_ INTERRUPTSYNCMODE Mode)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource;
    CInterruptSync *Object;

    PAGED_CODE();
    *OutInterruptSync = NULL;
    if (Mode < InterruptSyncModeNormal || Mode > InterruptSyncModeRepeat)
        return STATUS_INVALID_PARAMETER;
    Resource = ResourceList->FindTranslatedEntry(CmResourceTypeInterrupt, ResourceIndex);
    if (Resource == NULL)
        return STATUS_INVALID_PARAMETER;
    Object = new(NonPagedPoolNx, PCP_TAG) CInterruptSync(OuterUnknown, Mode, Resource);
    return PcpReturnNew<CInterruptSync, IInterruptSync>(Object, STATUS_SUCCESS, OutInterruptSync);
}
