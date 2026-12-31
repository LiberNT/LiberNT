/*
 * PROJECT:     LiberNT NetIO driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private interface between the WFP filter engine and the TCP/IP stack
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _WFPSHIM_H_
#define _WFPSHIM_H_

typedef struct _WFP_SHIM_TAG
{
    PVOID Handle;
    PVOID Context;
    PVOID Previous;
} WFP_SHIM_TAG, *PWFP_SHIM_TAG;

typedef struct _WFP_SHIM_DATAGRAM
{
    ULONG64 EndpointId;
    BOOLEAN Outbound;
    BOOLEAN Loopback;
    UCHAR Protocol;
    ULONG LocalAddress;
    ULONG RemoteAddress;
    USHORT LocalPort;
    USHORT RemotePort;
    ULONG InterfaceIndex;
    ULONG InterfaceType;
    HANDLE ProcessId;
    const VOID *IpHeader;
    ULONG IpHeaderSize;
    const VOID *TransportHeader;
    ULONG TransportHeaderSize;
    const VOID *Data;
    ULONG DataLength;
    WFP_SHIM_TAG Tag;
} WFP_SHIM_DATAGRAM, *PWFP_SHIM_DATAGRAM;

#define WFP_SHIM_STREAM_SEND       0x1
#define WFP_SHIM_STREAM_PUSH       0x2
#define WFP_SHIM_STREAM_DISCONNECT 0x4
#define WFP_SHIM_STREAM_ABORT      0x8

typedef struct _WFP_SHIM_FLOW
{
    ULONG64 EndpointId;
    BOOLEAN Outbound;
    BOOLEAN Loopback;
    UCHAR Protocol;
    ULONG LocalAddress;
    ULONG RemoteAddress;
    USHORT LocalPort;
    USHORT RemotePort;
    ULONG InterfaceType;
    HANDLE ProcessId;
    ULONG InterfaceIndex;
    BOOLEAN Ipv6;
    UCHAR LocalAddressV6[16];
    UCHAR RemoteAddressV6[16];
    BOOLEAN Reauthorize;
} WFP_SHIM_FLOW, *PWFP_SHIM_FLOW;

typedef struct _WFP_SHIM_ENDPOINT
{
    ULONG64 EndpointId;
    BOOLEAN WildcardAddress;
    BOOLEAN WildcardPort;
    BOOLEAN Raw;
    UCHAR Protocol;
    ULONG LocalAddress;
    USHORT LocalPort;
    ULONG InterfaceType;
    HANDLE ProcessId;
} WFP_SHIM_ENDPOINT, *PWFP_SHIM_ENDPOINT;

typedef
VOID
(NTAPI WFP_SHIM_COMPLETE)(
    _In_ PVOID Context,
    _In_ NTSTATUS Status);
typedef WFP_SHIM_COMPLETE *PWFP_SHIM_COMPLETE;

typedef
NTSTATUS
(NTAPI WFP_SHIM_INJECT_SEND)(
    _In_ ULONG64 EndpointId,
    _In_ ULONG RemoteAddress,
    _In_reads_bytes_(Length) const VOID *Datagram,
    _In_ ULONG Length,
    _In_ const WFP_SHIM_TAG *Tag,
    _In_ PWFP_SHIM_COMPLETE Complete,
    _In_ PVOID Context);
typedef WFP_SHIM_INJECT_SEND *PWFP_SHIM_INJECT_SEND;

typedef
NTSTATUS
(NTAPI WFP_SHIM_INJECT_RECEIVE)(
    _In_ ULONG InterfaceIndex,
    _In_reads_bytes_(Length) const VOID *Packet,
    _In_ ULONG Length,
    _In_ const WFP_SHIM_TAG *Tag,
    _In_ PWFP_SHIM_COMPLETE Complete,
    _In_ PVOID Context);
typedef WFP_SHIM_INJECT_RECEIVE *PWFP_SHIM_INJECT_RECEIVE;

typedef
NTSTATUS
(NTAPI WFP_SHIM_INJECT_STREAM)(
    _In_ ULONG64 EndpointId,
    _In_ ULONG StreamFlags,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ ULONG Length,
    _In_ PWFP_SHIM_COMPLETE Complete,
    _In_ PVOID Context);
typedef WFP_SHIM_INJECT_STREAM *PWFP_SHIM_INJECT_STREAM;

typedef struct _WFP_SHIM_DISPATCH
{
    PWFP_SHIM_INJECT_SEND InjectSend;
    PWFP_SHIM_INJECT_RECEIVE InjectReceive;
    PWFP_SHIM_INJECT_STREAM InjectStream;
} WFP_SHIM_DISPATCH, *PWFP_SHIM_DISPATCH;

VOID
NTAPI
WfpShimRegister(
    _In_opt_ const WFP_SHIM_DISPATCH *Dispatch);

BOOLEAN
NTAPI
WfpShimDatagramActive(VOID);

BOOLEAN
NTAPI
WfpShimClassifyDatagram(
    _In_ const WFP_SHIM_DATAGRAM *Datagram);

BOOLEAN
NTAPI
WfpShimStreamActive(VOID);

BOOLEAN
NTAPI
WfpShimEstablishFlow(
    _In_ const WFP_SHIM_FLOW *Flow);

typedef enum _WFP_SHIM_STREAM_ACTION
{
    WfpShimStreamPermit,
    WfpShimStreamBlock, /* The callout keeps the segment and may inject it later */
    WfpShimStreamDrop   /* The connection has to be aborted */
} WFP_SHIM_STREAM_ACTION;

WFP_SHIM_STREAM_ACTION
NTAPI
WfpShimClassifyStream(
    _In_ ULONG64 EndpointId,
    _In_ ULONG StreamFlags,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ ULONG Length);

BOOLEAN
NTAPI
WfpShimAuthorizeBind(
    _In_ const WFP_SHIM_ENDPOINT *Endpoint);

BOOLEAN
NTAPI
WfpShimAuthorizeListen(
    _In_ const WFP_SHIM_ENDPOINT *Endpoint);

BOOLEAN
NTAPI
WfpShimAuthorizeConnection(
    _In_ const WFP_SHIM_FLOW *Flow);

/* Authorizes an open connection again when the policy changed since *Generation */
BOOLEAN
NTAPI
WfpShimReauthorizeConnection(
    _In_ const WFP_SHIM_FLOW *Flow,
    _Inout_ PULONG Generation);

ULONG
NTAPI
WfpShimPolicyGeneration(VOID);

VOID
NTAPI
WfpShimEndpointClosed(
    _In_ ULONG64 EndpointId);

#endif
