/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Groups of objects that want to hear of the same interrupt
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "portcls.hpp"

typedef struct _PCP_MEMBER
{
    LIST_ENTRY ListEntry;
    PSERVICESINK Sink;
} PCP_MEMBER, *PPCP_MEMBER;

/* Requests come from interrupt routines, the members are called at dispatch level */
class CServiceGroup : public IServiceGroup, public CUnknown
{
private:
    LIST_ENTRY m_Members;
    KSPIN_LOCK m_Lock;
    KDPC m_Dpc;
    KTIMER m_Timer;
    KDPC m_TimerDpc;
    BOOLEAN m_TimerReady;

    static KDEFERRED_ROUTINE ServeMembers;

public:
    DECLARE_STD_UNKNOWN();

    CServiceGroup(_In_opt_ PUNKNOWN OuterUnknown) : CUnknown(OuterUnknown), m_TimerReady(FALSE)
    {
        InitializeListHead(&m_Members);
        KeInitializeSpinLock(&m_Lock);
        KeInitializeDpc(&m_Dpc, ServeMembers, this);
        KeSetImportanceDpc(&m_Dpc, HighImportance);
    }

    ~CServiceGroup()
    {
        PPCP_MEMBER Member;

        if (m_TimerReady)
            KeCancelTimer(&m_Timer);
        KeRemoveQueueDpc(&m_Dpc);
        KeFlushQueuedDpcs();
        while (!IsListEmpty(&m_Members))
        {
            Member = CONTAINING_RECORD(RemoveHeadList(&m_Members), PCP_MEMBER, ListEntry);
            Member->Sink->Release();
            ExFreePoolWithTag(Member, PCP_TAG);
        }
    }

    IMP_IServiceGroup;
};

STDMETHODIMP_(NTSTATUS)
CServiceGroup::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (IsEqualGUIDAligned(InterfaceId, IID_IServiceSink))
    {
        *Interface = static_cast<IServiceSink *>(this);
        AddRef();
        return STATUS_SUCCESS;
    }
    return PcpQueryInterface<IServiceGroup>(this, IID_IServiceGroup, InterfaceId, Interface);
}

VOID
NTAPI
CServiceGroup::ServeMembers(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    CServiceGroup *Group = static_cast<CServiceGroup *>(DeferredContext);
    PLIST_ENTRY Current;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    KeAcquireSpinLockAtDpcLevel(&Group->m_Lock);
    for (Current = Group->m_Members.Flink; Current != &Group->m_Members; Current = Current->Flink)
        CONTAINING_RECORD(Current, PCP_MEMBER, ListEntry)->Sink->RequestService();
    KeReleaseSpinLockFromDpcLevel(&Group->m_Lock);
}

STDMETHODIMP_(void)
CServiceGroup::RequestService()
{
    KIRQL OldIrql;

    if (KeGetCurrentIrql() > DISPATCH_LEVEL)
    {
        KeInsertQueueDpc(&m_Dpc, NULL, NULL);
        return;
    }
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    KeInsertQueueDpc(&m_Dpc, NULL, NULL);
    KeLowerIrql(OldIrql);
}

STDMETHODIMP_(NTSTATUS)
CServiceGroup::AddMember(
    _In_ PSERVICESINK pServiceSink)
{
    PPCP_MEMBER Member;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    Member = static_cast<PPCP_MEMBER>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Member), PCP_TAG));
    if (Member == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    pServiceSink->AddRef();
    Member->Sink = pServiceSink;
    ExInterlockedInsertTailList(&m_Members, &Member->ListEntry, &m_Lock);
    return STATUS_SUCCESS;
}

STDMETHODIMP_(void)
CServiceGroup::RemoveMember(
    _In_ PSERVICESINK pServiceSink)
{
    PPCP_MEMBER Member = NULL;
    PLIST_ENTRY Current;

    {
        CLockGuard Guard(&m_Lock);

        for (Current = m_Members.Flink; Current != &m_Members; Current = Current->Flink)
        {
            if (CONTAINING_RECORD(Current, PCP_MEMBER, ListEntry)->Sink != pServiceSink)
                continue;
            Member = CONTAINING_RECORD(Current, PCP_MEMBER, ListEntry);
            RemoveEntryList(Current);
            break;
        }
    }
    if (Member == NULL)
        return;
    pServiceSink->Release();
    ExFreePoolWithTag(Member, PCP_TAG);
}

STDMETHODIMP_(void)
CServiceGroup::SupportDelayedService()
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (m_TimerReady)
        return;
    KeInitializeTimer(&m_Timer);
    KeInitializeDpc(&m_TimerDpc, ServeMembers, this);
    m_TimerReady = TRUE;
}

STDMETHODIMP_(void)
CServiceGroup::RequestDelayedService(
    _In_ ULONGLONG ullDelay)
{
    LARGE_INTEGER DueTime;

    ASSERT(m_TimerReady);
    DueTime.QuadPart = static_cast<LONGLONG>(ullDelay);
    KeSetTimer(&m_Timer, DueTime, &m_TimerDpc);
}

STDMETHODIMP_(void)
CServiceGroup::CancelDelayedService()
{
    ASSERT(m_TimerReady);
    KeCancelTimer(&m_Timer);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcNewServiceGroup(
    _Out_ PSERVICEGROUP *OutServiceGroup,
    _In_opt_ PUNKNOWN OuterUnknown)
{
    CServiceGroup *Object;

    PAGED_CODE();
    Object = new(NonPagedPoolNx, PCP_TAG) CServiceGroup(OuterUnknown);
    return PcpReturnNew<CServiceGroup, IServiceGroup>(Object, STATUS_SUCCESS, OutServiceGroup);
}
