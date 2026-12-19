/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists of the resources of a device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "portcls.hpp"

/* Both lists have one full descriptor, and an entry has the same index in both */
class CResourceList : public IResourceList, public CUnknown
{
private:
    PCM_RESOURCE_LIST m_Translated;
    PCM_RESOURCE_LIST m_Untranslated;
    ULONG m_MaximumEntries;

    PCM_PARTIAL_RESOURCE_DESCRIPTOR FindEntry(_In_ PCM_RESOURCE_LIST List, _In_ CM_RESOURCE_TYPE Type, _In_ ULONG Index) const;

public:
    DECLARE_STD_UNKNOWN();
    DEFINE_STD_CONSTRUCTOR(CResourceList);

    ~CResourceList()
    {
        if (m_Translated != NULL)
            ExFreePoolWithTag(m_Translated, PCP_TAG);
        if (m_Untranslated != NULL)
            ExFreePoolWithTag(m_Untranslated, PCP_TAG);
    }

    NTSTATUS Initialize(_In_ POOL_TYPE PoolType, _In_ ULONG MaximumEntries, _In_opt_ PCM_RESOURCE_LIST Translated, _In_opt_ PCM_RESOURCE_LIST Untranslated);

    IMP_IResourceList;
};

static
ULONG
PcpCountEntries(
    _In_opt_ PCM_RESOURCE_LIST List)
{
    return List != NULL && List->Count != 0 ? List->List[0].PartialResourceList.Count : 0;
}

static
PCM_RESOURCE_LIST
PcpCopyResources(
    _In_ POOL_TYPE PoolType,
    _In_ ULONG MaximumEntries,
    _In_opt_ PCM_RESOURCE_LIST Source)
{
    ULONG Count = PcpCountEntries(Source);
    SIZE_T Size = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + MaximumEntries * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
    PCM_RESOURCE_LIST List;

    ASSERT(Count <= MaximumEntries);
    Size = max(Size, sizeof(CM_RESOURCE_LIST));
    List = static_cast<PCM_RESOURCE_LIST>(ExAllocatePoolWithTag(PoolType, Size, PCP_TAG));
    if (List == NULL)
        return NULL;
    RtlZeroMemory(List, Size);
    if (Count != 0)
        RtlCopyMemory(List, Source, FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + Count * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR));
    List->Count = 1;
    return List;
}

NTSTATUS
CResourceList::Initialize(
    _In_ POOL_TYPE PoolType,
    _In_ ULONG MaximumEntries,
    _In_opt_ PCM_RESOURCE_LIST Translated,
    _In_opt_ PCM_RESOURCE_LIST Untranslated)
{
    PAGED_CODE();
    m_MaximumEntries = MaximumEntries;
    m_Translated = PcpCopyResources(PoolType, MaximumEntries, Translated);
    m_Untranslated = PcpCopyResources(PoolType, MaximumEntries, Untranslated);
    return m_Translated != NULL && m_Untranslated != NULL ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

STDMETHODIMP_(NTSTATUS)
CResourceList::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    return PcpQueryInterface<IResourceList>(this, IID_IResourceList, InterfaceId, Interface);
}

PCM_PARTIAL_RESOURCE_DESCRIPTOR
CResourceList::FindEntry(
    _In_ PCM_RESOURCE_LIST List,
    _In_ CM_RESOURCE_TYPE Type,
    _In_ ULONG Index) const
{
    PCM_PARTIAL_RESOURCE_LIST Entries = &List->List[0].PartialResourceList;
    ULONG i;

    for (i = 0; i < Entries->Count; i++)
    {
        if (Entries->PartialDescriptors[i].Type == Type && Index-- == 0)
            return &Entries->PartialDescriptors[i];
    }
    return NULL;
}

STDMETHODIMP_(ULONG)
CResourceList::NumberOfEntries()
{
    return PcpCountEntries(m_Translated);
}

STDMETHODIMP_(ULONG)
CResourceList::NumberOfEntriesOfType(
    _In_ CM_RESOURCE_TYPE Type)
{
    ULONG Count = 0;

    while (FindEntry(m_Translated, Type, Count) != NULL)
        Count++;
    return Count;
}

STDMETHODIMP_(PCM_PARTIAL_RESOURCE_DESCRIPTOR)
CResourceList::FindTranslatedEntry(
    _In_ CM_RESOURCE_TYPE Type,
    _In_ ULONG Index)
{
    return FindEntry(m_Translated, Type, Index);
}

STDMETHODIMP_(PCM_PARTIAL_RESOURCE_DESCRIPTOR)
CResourceList::FindUntranslatedEntry(
    _In_ CM_RESOURCE_TYPE Type,
    _In_ ULONG Index)
{
    return FindEntry(m_Untranslated, Type, Index);
}

STDMETHODIMP_(NTSTATUS)
CResourceList::AddEntry(
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Translated,
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Untranslated)
{
    PCM_PARTIAL_RESOURCE_LIST Raw = &m_Untranslated->List[0].PartialResourceList, List = &m_Translated->List[0].PartialResourceList;

    PAGED_CODE();
    ASSERT(Raw->Count == List->Count);
    if (List->Count >= m_MaximumEntries)
        return STATUS_INSUFFICIENT_RESOURCES;
    List->PartialDescriptors[List->Count++] = *Translated;
    Raw->PartialDescriptors[Raw->Count++] = *Untranslated;
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CResourceList::AddEntryFromParent(
    _In_ IResourceList *Parent,
    _In_ CM_RESOURCE_TYPE Type,
    _In_ ULONG Index)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Translated, Untranslated;

    PAGED_CODE();
    Translated = Parent->FindTranslatedEntry(Type, Index);
    Untranslated = Parent->FindUntranslatedEntry(Type, Index);
    if (Translated == NULL || Untranslated == NULL)
        return STATUS_INVALID_PARAMETER;
    return AddEntry(Translated, Untranslated);
}

STDMETHODIMP_(PCM_RESOURCE_LIST)
CResourceList::TranslatedList()
{
    return m_Translated;
}

STDMETHODIMP_(PCM_RESOURCE_LIST)
CResourceList::UntranslatedList()
{
    return m_Untranslated;
}

static
NTSTATUS
PcpNewResourceList(
    _Out_ PRESOURCELIST *OutResourceList,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ POOL_TYPE PoolType,
    _In_ ULONG MaximumEntries,
    _In_opt_ PCM_RESOURCE_LIST Translated,
    _In_opt_ PCM_RESOURCE_LIST Untranslated)
{
    CResourceList *Object = new(PoolType, PCP_TAG) CResourceList(OuterUnknown);
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;

    if (Object != NULL)
        Status = Object->Initialize(PoolType, MaximumEntries, Translated, Untranslated);
    return PcpReturnNew<CResourceList, IResourceList>(Object, Status, OutResourceList);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcNewResourceList(
    _Out_ PRESOURCELIST *OutResourceList,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ POOL_TYPE PoolType,
    _In_opt_ PCM_RESOURCE_LIST TranslatedResources,
    _In_opt_ PCM_RESOURCE_LIST UntranslatedResources)
{
    ULONG Count = PcpCountEntries(TranslatedResources);

    PAGED_CODE();
    if (Count != PcpCountEntries(UntranslatedResources))
        return STATUS_INVALID_PARAMETER;
    return PcpNewResourceList(OutResourceList, OuterUnknown, PoolType, Count, TranslatedResources, UntranslatedResources);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcNewResourceSublist(
    _Out_ PRESOURCELIST *OutResourceList,
    _In_opt_ PUNKNOWN OuterUnknown,
    _In_ POOL_TYPE PoolType,
    _In_ PRESOURCELIST ParentList,
    _In_ ULONG MaximumEntries)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(MaximumEntries != 0);
    Status = PcpNewResourceList(OutResourceList, OuterUnknown, PoolType, MaximumEntries, NULL, NULL);
    if (!NT_SUCCESS(Status) || ParentList->TranslatedList()->Count == 0)
        return Status;

    /* The entries are on the bus of the parent */
    (*OutResourceList)->TranslatedList()->List[0].InterfaceType = ParentList->TranslatedList()->List[0].InterfaceType;
    (*OutResourceList)->TranslatedList()->List[0].BusNumber = ParentList->TranslatedList()->List[0].BusNumber;
    (*OutResourceList)->UntranslatedList()->List[0].InterfaceType = ParentList->UntranslatedList()->List[0].InterfaceType;
    (*OutResourceList)->UntranslatedList()->List[0].BusNumber = ParentList->UntranslatedList()->List[0].BusNumber;
    return Status;
}
