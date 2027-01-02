/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LANRegisterAdapter registers RFC 1112 all-hosts multicast MAC (01-00-5E-00-00-01)
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "drivers/network/inet/adapter.c"
#include <hostrt.h>

PDEVICE_OBJECT TCPDeviceObject;
LIST_ENTRY InterfaceListHead;
KSPIN_LOCK InterfaceListLock;

static DEVICE_OBJECT DummyTcpDev;
static IP_INTERFACE MockInterface;
static ULONG CallSeq;
static ULONG FilterSetCalls;
static ULONG FilterSetSeq;
static ULONG LastFilterValue;
static NDIS_STATUS MockFilterStatus;
static ULONG McastCalls;
static ULONG McastSeq;
static UCHAR LastMcastMac[IEEE_802_ADDR_LENGTH];
static BOOLEAN LastMcastAdd;
static NDIS_STATUS MockMcastStatus;
static ULONG CloseAdapterCalls;
static ULONG FreePoolCalls;
static ULONG RegisterIfCalls;

NDIS_STATUS LANUpdateMulticastList(PVOID Context, const UCHAR *Address, BOOLEAN Add)
{
    HOST_CHECK(Context != NULL);
    McastCalls++;
    McastSeq = ++CallSeq;
    memcpy(LastMcastMac, Address, IEEE_802_ADDR_LENGTH);
    LastMcastAdd = Add;
    return MockMcastStatus;
}

VOID LANFreeMulticastList(PLAN_ADAPTER Adapter) { UNREFERENCED_PARAMETER(Adapter); }
VOID LANPrepareOpen(PINET_OPEN Open, PNDIS_STRING Name) { RtlZeroMemory(Open, sizeof(*Open)); UNREFERENCED_PARAMETER(Name); }
BOOLEAN LANMediaState(PLAN_ADAPTER Adapter, NDIS_STATUS Status) { UNREFERENCED_PARAMETER(Adapter); UNREFERENCED_PARAMETER(Status); return TRUE; }
NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    UNREFERENCED_PARAMETER(KeyHandle); UNREFERENCED_PARAMETER(DesiredAccess); UNREFERENCED_PARAMETER(ObjectAttributes);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NDIS_STATUS NTAPI NdisOpenAdapterEx(
    NDIS_HANDLE NdisProtocolHandle,
    NDIS_HANDLE ProtocolBindingContext,
    PNDIS_OPEN_PARAMETERS OpenParameters,
    NDIS_HANDLE BindContext,
    PNDIS_HANDLE NdisBindingHandle)
{
    UNREFERENCED_PARAMETER(NdisProtocolHandle);
    UNREFERENCED_PARAMETER(ProtocolBindingContext);
    UNREFERENCED_PARAMETER(OpenParameters);
    UNREFERENCED_PARAMETER(BindContext);
    *NdisBindingHandle = (NDIS_HANDLE)(ULONG_PTR)0xBEEF;
    return NDIS_STATUS_SUCCESS;
}

NDIS_STATUS NTAPI NdisCloseAdapterEx(NDIS_HANDLE NdisBindingHandle)
{
    UNREFERENCED_PARAMETER(NdisBindingHandle);
    CloseAdapterCalls++;
    return NDIS_STATUS_SUCCESS;
}

NDIS_HANDLE NTAPI NdisAllocateNetBufferListPool(NDIS_HANDLE NdisHandle, PNET_BUFFER_LIST_POOL_PARAMETERS Parameters)
{
    UNREFERENCED_PARAMETER(NdisHandle);
    UNREFERENCED_PARAMETER(Parameters);
    return (NDIS_HANDLE)(ULONG_PTR)0xCAFE;
}

VOID NTAPI NdisFreeNetBufferListPool(NDIS_HANDLE PoolHandle)
{
    UNREFERENCED_PARAMETER(PoolHandle);
    FreePoolCalls++;
}

NDIS_STATUS NTAPI NdisOidRequest(NDIS_HANDLE NdisBindingHandle, PNDIS_OID_REQUEST OidRequest)
{
    UNREFERENCED_PARAMETER(NdisBindingHandle);
    if (OidRequest != NULL &&
        OidRequest->RequestType == NdisRequestSetInformation &&
        OidRequest->DATA.SET_INFORMATION.Oid == OID_GEN_CURRENT_PACKET_FILTER)
    {
        FilterSetCalls++;
        FilterSetSeq = ++CallSeq;
        if (OidRequest->DATA.SET_INFORMATION.InformationBuffer != NULL &&
            OidRequest->DATA.SET_INFORMATION.InformationBufferLength >= sizeof(ULONG))
        {
            LastFilterValue = *(const ULONG *)OidRequest->DATA.SET_INFORMATION.InformationBuffer;
        }
        return MockFilterStatus;
    }
    return NDIS_STATUS_SUCCESS;
}

VOID NTAPI NdisReturnNetBufferLists(NDIS_HANDLE NdisBindingHandle, PNET_BUFFER_LIST NetBufferLists, ULONG ReturnFlags)
{
    UNREFERENCED_PARAMETER(NdisBindingHandle);
    UNREFERENCED_PARAMETER(NetBufferLists);
    UNREFERENCED_PARAMETER(ReturnFlags);
}

VOID NTAPI NdisSendNetBufferLists(NDIS_HANDLE NdisBindingHandle, PNET_BUFFER_LIST NetBufferLists, NDIS_PORT_NUMBER PortNumber, ULONG SendFlags)
{
    UNREFERENCED_PARAMETER(NdisBindingHandle);
    UNREFERENCED_PARAMETER(NetBufferLists);
    UNREFERENCED_PARAMETER(PortNumber);
    UNREFERENCED_PARAMETER(SendFlags);
}

PNET_BUFFER_LIST NTAPI NdisAllocateNetBufferAndNetBufferList(NDIS_HANDLE PoolHandle, USHORT ContextSize, USHORT ContextBackFill, PMDL MdlChain, ULONG DataOffset, SIZE_T DataLength)
{
    UNREFERENCED_PARAMETER(PoolHandle); UNREFERENCED_PARAMETER(ContextSize); UNREFERENCED_PARAMETER(ContextBackFill);
    UNREFERENCED_PARAMETER(MdlChain); UNREFERENCED_PARAMETER(DataOffset); UNREFERENCED_PARAMETER(DataLength);
    return NULL;
}

VOID NTAPI NdisFreeNetBufferList(PNET_BUFFER_LIST NetBufferList) { UNREFERENCED_PARAMETER(NetBufferList); }
NDIS_STATUS NTAPI NdisRegisterProtocolDriver(NDIS_HANDLE ProtocolDriverContext, PNDIS_PROTOCOL_DRIVER_CHARACTERISTICS ProtocolCharacteristics, PNDIS_HANDLE NdisProtocolHandle)
{
    UNREFERENCED_PARAMETER(ProtocolDriverContext); UNREFERENCED_PARAMETER(ProtocolCharacteristics); UNREFERENCED_PARAMETER(NdisProtocolHandle);
    return NDIS_STATUS_SUCCESS;
}
VOID NTAPI NdisDeregisterProtocolDriver(NDIS_HANDLE NdisProtocolHandle) { UNREFERENCED_PARAMETER(NdisProtocolHandle); }
VOID NTAPI NdisCompleteBindAdapterEx(NDIS_HANDLE BindAdapterContext, NDIS_STATUS Status) { UNREFERENCED_PARAMETER(BindAdapterContext); UNREFERENCED_PARAMETER(Status); }
VOID NTAPI NdisCompleteUnbindAdapterEx(NDIS_HANDLE UnbindContext) { UNREFERENCED_PARAMETER(UnbindContext); }
VOID NTAPI NdisCompleteNetPnPEvent(NDIS_HANDLE NdisBindingHandle, PNET_PNP_EVENT_NOTIFICATION NetPnPEvent, NDIS_STATUS Status)
{
    UNREFERENCED_PARAMETER(NdisBindingHandle); UNREFERENCED_PARAMETER(NetPnPEvent); UNREFERENCED_PARAMETER(Status);
}

PIP_INTERFACE IPCreateInterface(PLLIP_BIND_INFO BindInfo)
{
    RtlZeroMemory(&MockInterface, sizeof(MockInterface));
    MockInterface.Context = BindInfo->Context;
    return &MockInterface;
}
BOOLEAN IPRegisterInterface(PIP_INTERFACE IF) { UNREFERENCED_PARAMETER(IF); RegisterIfCalls++; return TRUE; }
VOID IPUnregisterInterface(PIP_INTERFACE IF) { UNREFERENCED_PARAMETER(IF); }
VOID IPDestroyInterface(PIP_INTERFACE IF) { UNREFERENCED_PARAMETER(IF); }
VOID IPReceive(PIP_INTERFACE IF, PIP_PACKET IPPacket) { UNREFERENCED_PARAMETER(IF); UNREFERENCED_PARAMETER(IPPacket); }
VOID ARPReceive(PVOID Context, PIP_PACKET Packet) { UNREFERENCED_PARAMETER(Context); UNREFERENCED_PARAMETER(Packet); }
VOID TCPUpdateInterfaceIPInformation(PIP_INTERFACE IF) { UNREFERENCED_PARAMETER(IF); }
VOID TCPUpdateInterfaceLinkStatus(PIP_INTERFACE IF) { UNREFERENCED_PARAMETER(IF); }
VOID TiSignalChange(VOID) {}
VOID IPv4FlushDynamicRoutes(PIP_INTERFACE IF) { UNREFERENCED_PARAMETER(IF); }
VOID IPv4EnsureDefaultRoute(PIP_INTERFACE IF) { UNREFERENCED_PARAMETER(IF); }
VOID FreeNdisPacket(PNDIS_PACKET Packet) { UNREFERENCED_PARAMETER(Packet); }
VOID DestroyPacket(PNDIS_PACKET Packet) { UNREFERENCED_PARAMETER(Packet); }

static NDIS_STATUS RunBind(NDIS_STATUS FilterReturn, NDIS_STATUS McastReturn)
{
    static WCHAR NameBuf[] = L"\\Device\\{11111111-2222-3333-4444-555555555555}";
    UNICODE_STRING Name;
    NDIS_BIND_PARAMETERS Params;

    RtlInitUnicodeString(&Name, NameBuf);
    RtlZeroMemory(&Params, sizeof(Params));
    Params.MediaType = NdisMedium802_3;
    Params.MacAddressLength = IEEE_802_ADDR_LENGTH;
    Params.MtuSize = 1500;
    Params.AdapterName = &Name;
    Params.MediaConnectState = MediaConnectStateConnected;
    Params.XmitLinkSpeed = 1000000000ULL;

    CallSeq = 0;
    FilterSetCalls = 0;
    FilterSetSeq = 0;
    LastFilterValue = 0;
    MockFilterStatus = FilterReturn;
    McastCalls = 0;
    McastSeq = 0;
    RtlZeroMemory(LastMcastMac, sizeof(LastMcastMac));
    LastMcastAdd = FALSE;
    MockMcastStatus = McastReturn;
    CloseAdapterCalls = 0;
    FreePoolCalls = 0;
    RegisterIfCalls = 0;

    return LANRegisterAdapter((NDIS_HANDLE)(ULONG_PTR)1, &Params);
}

int main(void)
{
    static const UCHAR ExpectedMac[IEEE_802_ADDR_LENGTH] = {0x01, 0x00, 0x5E, 0x00, 0x00, 0x01};

    TCPDeviceObject = &DummyTcpDev;
    InitializeListHead(&InterfaceListHead);
    KeInitializeSpinLock(&InterfaceListLock);

    HOST_CHECK(RunBind(NDIS_STATUS_SUCCESS, NDIS_STATUS_SUCCESS) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(FilterSetCalls == 1 && (LastFilterValue & NDIS_PACKET_TYPE_MULTICAST) != 0);
    HOST_CHECK(McastCalls == 1 && LastMcastAdd == TRUE);
    HOST_CHECK(FilterSetSeq > 0 && McastSeq > FilterSetSeq);
    HOST_CHECK(memcmp(LastMcastMac, ExpectedMac, IEEE_802_ADDR_LENGTH) == 0);
    HOST_CHECK(RegisterIfCalls == 1 && CloseAdapterCalls == 0 && FreePoolCalls == 0);

    HOST_CHECK(RunBind(NDIS_STATUS_FAILURE, NDIS_STATUS_SUCCESS) == NDIS_STATUS_FAILURE);
    HOST_CHECK(FilterSetCalls == 1 && McastCalls == 0 && RegisterIfCalls == 0);
    HOST_CHECK(CloseAdapterCalls == 1 && FreePoolCalls == 1);

    HOST_CHECK(RunBind(NDIS_STATUS_NOT_SUPPORTED, NDIS_STATUS_SUCCESS) == NDIS_STATUS_NOT_SUPPORTED);
    HOST_CHECK(FilterSetCalls == 1 && McastCalls == 0 && RegisterIfCalls == 0);
    HOST_CHECK(CloseAdapterCalls == 1 && FreePoolCalls == 1);

    HOST_CHECK(RunBind(NDIS_STATUS_SUCCESS, NDIS_STATUS_NOT_SUPPORTED) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(FilterSetCalls == 1 && McastCalls == 1 && McastSeq > FilterSetSeq);
    HOST_CHECK(RegisterIfCalls == 1 && CloseAdapterCalls == 0 && FreePoolCalls == 0);

    HOST_CHECK(RunBind(NDIS_STATUS_SUCCESS, NDIS_STATUS_INVALID_OID) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(FilterSetCalls == 1 && McastCalls == 1 && McastSeq > FilterSetSeq);
    HOST_CHECK(RegisterIfCalls == 1 && CloseAdapterCalls == 0 && FreePoolCalls == 0);

    HOST_CHECK(RunBind(NDIS_STATUS_SUCCESS, NDIS_STATUS_RESOURCES) == NDIS_STATUS_RESOURCES);
    HOST_CHECK(FilterSetCalls == 1 && McastCalls == 1 && McastSeq > FilterSetSeq);
    HOST_CHECK(RegisterIfCalls == 0 && CloseAdapterCalls == 1 && FreePoolCalls == 1);

    return HOST_CHECK_DONE();
}
