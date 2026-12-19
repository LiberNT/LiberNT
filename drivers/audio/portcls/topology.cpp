/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Port driver of mixers and jacks, which have no streams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "port.hpp"

class CPortTopology : public IPortTopology, public CPortBase
{
protected:
    NTSTATUS NewPin(_In_ ULONG PinId, _In_ PKSDATAFORMAT Format, _Outptr_ CPin **Pin)
    {
        UNREFERENCED_PARAMETER(PinId);
        UNREFERENCED_PARAMETER(Format);
        *Pin = NULL;
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    BOOLEAN IsTopologyPort() const
    {
        return TRUE;
    }

    VOID GetPinSets(_Out_ PPCP_PROPERTY_SETS Sets) const
    {
        RtlZeroMemory(Sets, sizeof(*Sets));
    }

public:
    DECLARE_STD_UNKNOWN();

    CPortTopology(_In_opt_ PUNKNOWN OuterUnknown) : CPortBase(OuterUnknown)
    {
    }

    ~CPortTopology()
    {
    }

    IMP_IPortTopology;
};

IMPLEMENT_PORT_BASICS(CPortTopology)

STDMETHODIMP_(NTSTATUS)
CPortTopology::NonDelegatingQueryInterface(
    _In_ REFIID InterfaceId,
    _COM_Outptr_ PVOID *Interface)
{
    if (!IsEqualGUIDAligned(InterfaceId, IID_IPort) && !IsEqualGUIDAligned(InterfaceId, IID_IPortTopology))
        return QueryBase(InterfaceId, Interface);
    *Interface = static_cast<IPortTopology *>(this);
    AddRef();
    return STATUS_SUCCESS;
}

STDMETHODIMP_(NTSTATUS)
CPortTopology::Init(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PUNKNOWN UnknownMiniport,
    _In_opt_ PUNKNOWN UnknownAdapter,
    _In_ PRESOURCELIST ResourceList)
{
    CReference<IMiniportTopology> Miniport;
    NTSTATUS Status;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Irp);
    Status = Miniport.Query(UnknownMiniport, IID_IMiniportTopology);
    if (!NT_SUCCESS(Status))
    {
        (VOID)Miniport.Detach();
        return Status;
    }
    Status = Miniport->Init(UnknownAdapter, ResourceList, this);
    return NT_SUCCESS(Status) ? FinishInit(DeviceObject, UnknownMiniport, Miniport.Get()) : Status;
}

NTSTATUS
PcpNewPortTopology(
    _Outptr_ PPORT *Port)
{
    CPortTopology *Object = new(NonPagedPoolNx, PCP_TAG) CPortTopology(NULL);

    return PcpReturnNew<CPortTopology, IPort>(Object, STATUS_SUCCESS, Port);
}
