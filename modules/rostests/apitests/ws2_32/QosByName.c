/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The quality of service of a socket, by name and by control code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "loopback.h"

static VOID
CheckFlow(
    _In_ const FLOWSPEC *Flow,
    _In_ PCSTR Text)
{
    ok(Flow->ServiceType == SERVICETYPE_BESTEFFORT, "%s: service %#lx\n", Text, Flow->ServiceType);
    ok(Flow->TokenRate == QOS_NOT_SPECIFIED && Flow->TokenBucketSize == QOS_NOT_SPECIFIED && Flow->PeakBandwidth == QOS_NOT_SPECIFIED,
       "%s: rate %#lx, bucket %#lx, peak %#lx\n", Text, Flow->TokenRate, Flow->TokenBucketSize, Flow->PeakBandwidth);
    ok(Flow->Latency == QOS_NOT_SPECIFIED && Flow->DelayVariation == QOS_NOT_SPECIFIED, "%s: latency %#lx, variation %#lx\n", Text,
       Flow->Latency, Flow->DelayVariation);
    ok(Flow->MaxSduSize == QOS_NOT_SPECIFIED && Flow->MinimumPolicedSize == QOS_NOT_SPECIFIED, "%s: sizes %#lx, %#lx\n", Text,
       Flow->MaxSduSize, Flow->MinimumPolicedSize);
}

static VOID
CheckQuality(
    _In_ const QOS *Quality,
    _In_ PCSTR Text)
{
    CheckFlow(&Quality->SendingFlowspec, Text);
    CheckFlow(&Quality->ReceivingFlowspec, Text);
    ok(!Quality->ProviderSpecific.len && !Quality->ProviderSpecific.buf, "%s: %lu bytes at %p\n", Text, Quality->ProviderSpecific.len,
       Quality->ProviderSpecific.buf);
}

static VOID
CheckError(
    _In_ SOCKET Socket,
    _In_opt_ LPQOS Quality,
    _In_ int Expected,
    _In_ PCSTR Text)
{
    CHAR Bytes[] = "G711";
    WSABUF Name = { sizeof(Bytes), Bytes };
    BOOL Result;
    int Error;

    WSASetLastError(77);
    Result = WSAGetQOSByName(Socket, &Name, Quality);
    Error = WSAGetLastError();
    ok(!Result && Error == Expected, "%s: result %d, error %d\n", Text, Result, Error);
}

static VOID
ByName(
    _In_ SOCKET Socket)
{
    CHAR Bytes[] = "G711";
    WSABUF Name = { sizeof(Bytes), Bytes }, Empty = { 0, NULL };
    LPWSABUF const Names[] = { &Name, &Empty, NULL };
    QOS Quality;
    ULONG i;

    for (i = 0; i < _countof(Names); i++)
    {
        FillMemory(&Quality, sizeof(Quality), 0x5A);
        ok(WSAGetQOSByName(Socket, Names[i], &Quality) == TRUE, "name %lu: error %d\n", i, WSAGetLastError());
        CheckQuality(&Quality, "by name");
    }
    CheckError(Socket, NULL, WSAEFAULT, "no room");
}

static VOID
ByCode(
    _In_ SOCKET Socket)
{
    static const DWORD Sizes[] = { 0, 1, sizeof(QOS) - 1, sizeof(QOS), sizeof(QOS) + 1 };
    CHAR Room[sizeof(QOS) + 1];
    DWORD Bytes;
    ULONG i;
    int Error;

    for (i = 0; i < _countof(Sizes); i++)
    {
        FillMemory(Room, sizeof(Room), 0x5A);
        Bytes = 7;
        Error = WSAIoctl(Socket, SIO_GET_QOS, NULL, 0, Room, Sizes[i], &Bytes, NULL, NULL) ? WSAGetLastError() : 0;
        ok(Error == (Sizes[i] < sizeof(QOS) ? WSAEFAULT : 0), "%lu bytes: error %d\n", Sizes[i], Error);
        ok(Bytes == sizeof(QOS), "%lu bytes: %lu returned\n", Sizes[i], Bytes);
        if (!Error)
            CheckQuality((const QOS *)Room, "by code");
        else
            ok(Room[0] == 0x5A, "%lu bytes: the buffer has changed\n", Sizes[i]);
    }
}

START_TEST(QosByName)
{
    WSADATA Data;
    SOCKET Socket;
    QOS Quality;

    CheckError(INVALID_SOCKET, &Quality, WSANOTINITIALISED, "before the start");
    if (WSAStartup(MAKEWORD(2, 2), &Data))
    {
        skip("WSAStartup failed\n");
        return;
    }
    CheckError(INVALID_SOCKET, NULL, WSAENOTSOCK, "no socket");

    Socket = TcpSocket();
    ByName(Socket);
    ByCode(Socket);
    closesocket(Socket);
    CheckError(Socket, &Quality, WSAENOTSOCK, "closed socket");

    Socket = WSASocketW(AF_INET, SOCK_DGRAM, IPPROTO_UDP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ok(Socket != INVALID_SOCKET, "WSASocketW failed %d\n", WSAGetLastError());
    ByName(Socket);
    ByCode(Socket);
    closesocket(Socket);
    WSACleanup();
}
