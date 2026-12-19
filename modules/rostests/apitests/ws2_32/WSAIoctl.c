/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for WSHIoctl:
 *                  - SIO_GET_INTERFACE_LIST
 *                  - SIO_BASE_HANDLE
 * PROGRAMMERS:     Andreas Maier
 */

#include "ws2_32.h"

#include <iphlpapi.h>
#include <mswsock.h>
#include <mstcpip.h>

void traceaddr(char* txt, sockaddr_gen a)
{
    trace("  %s.AddressIn.sin_family %x\n", txt, a.AddressIn.sin_family);
    trace("  %s.AddressIn.sin_port %x\n", txt, a.AddressIn.sin_port);
    trace("  %s.AddressIn.sin_addr.s_addr %lx\n", txt, a.AddressIn.sin_addr.s_addr);
}

BOOL Test_WSAIoctl_InitTest(
    OUT PMIB_IPADDRTABLE* ppTable)
{
    PMIB_IPADDRROW pRow;
    DWORD ret, i1;
    ULONG TableSize;
    PMIB_IPADDRTABLE pTable;

    TableSize = 0;
    *ppTable = NULL;
    ret = GetIpAddrTable(NULL, &TableSize, FALSE);
    if (ret != ERROR_INSUFFICIENT_BUFFER)
    {
        skip("GetIpAddrTable failed with %ld. Abort Testing.\n", ret);
        return FALSE;
    }

    /* get sorted ip-address table. Sort order is the ip-address. */
    pTable = (PMIB_IPADDRTABLE)malloc(TableSize);
    *ppTable = pTable;
    ret = GetIpAddrTable(pTable, &TableSize, TRUE);
    if (ret != NO_ERROR)
    {
        skip("GetIpAddrTable failed with %ld. Abort Testing.\n", ret);
        return FALSE;
    }

    if (winetest_debug >= 2)
    {
        trace("Result of GetIpAddrTable:\n");
        trace("Count: %ld\n", pTable->dwNumEntries);
        pRow = pTable->table;
        for (i1 = 0; i1 < pTable->dwNumEntries; i1++)
        {
            trace("** Entry %ld **\n", i1);
            trace("  dwAddr %lx\n", pRow->dwAddr);
            trace("  dwIndex %lx\n", pRow->dwIndex);
            trace("  dwMask %lx\n", pRow->dwMask);
            trace("  dwBCastAddr %lx\n", pRow->dwBCastAddr);
            trace("  dwReasmSize %lx\n", pRow->dwReasmSize);
            trace("  wType %x\n", pRow->wType);
            pRow++;
        }
        trace("END\n");
    }

    return TRUE;
}

void Test_WSAIoctl_GetInterfaceList()
{
    WSADATA wdata;
    INT iResult;
    SOCKET sck = INVALID_SOCKET;
    ULONG buflen, BytesReturned, BCastAddr;
    ULONG infoCount, i1, j1, iiFlagsExpected;
    BYTE* buf = NULL;
    LPINTERFACE_INFO ifInfo;
    PMIB_IPADDRTABLE pTable = NULL;
    PMIB_IPADDRROW pRow;

    /* Get PMIB_IPADDRTABE - these results we should get from wshtcpip.dll too. */
    /* pTable is allocated by Test_WSAIoctl_InitTest! */
    if (!Test_WSAIoctl_InitTest(&pTable))
        goto cleanup;

    /* Start up Winsock */
    iResult = WSAStartup(MAKEWORD(2, 2), &wdata);
    ok(iResult == 0, "WSAStartup failed. iResult = %d\n", iResult);

    /* Create the socket */
    sck = WSASocket(AF_INET, SOCK_STREAM, IPPROTO_IP, 0, 0, 0);
    ok(sck != INVALID_SOCKET, "WSASocket failed. sck = %d\n", (INT)sck);
    if (sck == INVALID_SOCKET)
    {
        skip("Failed to create socket!\n");
        goto cleanup;
    }

    /* Do the Ioctl (buffer to small) */
    buflen = sizeof(INTERFACE_INFO)-1;
    buf = (BYTE*)HeapAlloc(GetProcessHeap(), 0, buflen);
    if (buf == NULL)
    {
        skip("Failed to allocate memory!\n");
        goto cleanup;
    }
    BytesReturned = 0;
    iResult = WSAIoctl(sck, SIO_GET_INTERFACE_LIST, 0, 0,
                       buf, buflen, &BytesReturned, 0, 0);
    ok(iResult == -1, "WSAIoctl/SIO_GET_INTERFACE_LIST did not fail! iResult = %d.\n", iResult);
    ok_hex(WSAGetLastError(), WSAEFAULT);
    ok(BytesReturned == 0, "WSAIoctl/SIO_GET_INTERFACE_LIST: BytesReturned should be 0, not %ld.\n", BytesReturned);
    HeapFree(GetProcessHeap(), 0, buf);
    buf = NULL;

    /* Do the Ioctl
       In most cases no loop is done.
       Only if WSAIoctl fails with WSAEFAULT (buffer to small) we need to retry with a
       larger buffer */
    i1 = 0;
    while (TRUE)
    {
        if (buf != NULL)
        {
            HeapFree(GetProcessHeap(), 0, buf);
            buf = NULL;
        }

        buflen = sizeof(INTERFACE_INFO) * (i1+1) * 32;
        buf = (BYTE*)HeapAlloc(GetProcessHeap(), 0, buflen);
        if (buf == NULL)
        {
            skip("Failed to allocate memory!\n");
            goto cleanup;
        }
        BytesReturned = 0;
        iResult = WSAIoctl(sck, SIO_GET_INTERFACE_LIST, 0, 0,
                           buf, buflen, &BytesReturned, 0, 0);
        /* we have what we want ... leave loop */
        if (iResult == NO_ERROR)
            break;
        /* only retry if buffer was to small */
        /* to avoid infinite loop we maximum retry count is 4 */
        if ((i1 >= 4) || (WSAGetLastError() != WSAEFAULT))
        {
            ok_hex(iResult, NO_ERROR);
            skip("WSAIoctl / SIO_GET_INTERFACE_LIST\n");
            goto cleanup;
        }
        /* buffer to small -> retry */
        i1++;
    }

    ok_dec(BytesReturned % sizeof(INTERFACE_INFO), 0);

    /* Calculate how many INTERFACE_INFO we got */
    infoCount = BytesReturned / sizeof(INTERFACE_INFO);
    ok(infoCount == pTable->dwNumEntries,
       "Wrong count of entries! Got %ld, expected %ld.\n", pTable->dwNumEntries, infoCount);

    if (winetest_debug >= 2)
    {
        trace("WSAIoctl\n");
        trace("  BytesReturned %ld - InfoCount %ld\n ", BytesReturned, infoCount);
        ifInfo = (LPINTERFACE_INFO)buf;
        for (i1 = 0; i1 < infoCount; i1++)
        {
            trace("entry-index %ld\n", i1);
            trace("  iiFlags %ld\n", ifInfo->iiFlags);
            traceaddr("ifInfo^.iiAddress", ifInfo->iiAddress);
            traceaddr("ifInfo^.iiBroadcastAddress", ifInfo->iiBroadcastAddress);
            traceaddr("ifInfo^.iiNetmask", ifInfo->iiNetmask);
            ifInfo++;
        }
    }

    /* compare entries */
    ifInfo = (LPINTERFACE_INFO)buf;
    for (i1 = 0; i1 < infoCount; i1++)
    {
        if (winetest_debug >= 2)
            trace("Entry %ld\n", i1);
        for (j1 = 0; j1 < pTable->dwNumEntries; j1++)
        {
            if (ifInfo[i1].iiAddress.AddressIn.sin_addr.s_addr == pTable->table[j1].dwAddr)
            {
                pRow = &pTable->table[j1];
                break;
            }
        }
        if (j1 == pTable->dwNumEntries)
        {
            skip("Skipping interface\n");
            continue;
        }

        /* iiFlags
         * Don't know if this value is fix for SIO_GET_INTERFACE_LIST! */
        iiFlagsExpected = IFF_BROADCAST | IFF_MULTICAST;
        if ((pRow->wType & MIB_IPADDR_DISCONNECTED) == 0)
            iiFlagsExpected |= IFF_UP;
        if (pRow->dwAddr == ntohl(INADDR_LOOPBACK))
        {
            iiFlagsExpected |= IFF_LOOPBACK;
            /* on Windows 7 loopback has broadcast flag cleared */
            //iiFlagsExpected &= ~IFF_BROADCAST;
        }

        ok_hex(ifInfo[i1].iiFlags, iiFlagsExpected);
        ok_hex(ifInfo[i1].iiAddress.AddressIn.sin_addr.s_addr, pRow->dwAddr);
        // dwBCastAddr is not the "real" Broadcast-Address.
        BCastAddr = (pRow->dwBCastAddr == 1 && (iiFlagsExpected & IFF_BROADCAST) != 0) ? 0xFFFFFFFF : 0x0;
        ok_hex(ifInfo[i1].iiBroadcastAddress.AddressIn.sin_addr.s_addr, BCastAddr);
        ok_hex(ifInfo[i1].iiNetmask.AddressIn.sin_addr.s_addr, pRow->dwMask);
    }

cleanup:
    if (sck != INVALID_SOCKET)
        closesocket(sck);
    if (pTable != NULL)
       free(pTable);
    if (buf != NULL)
       HeapFree(GetProcessHeap(), 0, buf);
    WSACleanup();
}

static
void
Test_WSAIoctl_BaseHandle(void)
{
    WSADATA WsaData;
    SOCKET Socket, BaseSocket;
    DWORD BytesReturned;
    INT Result;

    Result = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok(Result == 0, "WSAStartup failed with %d\n", Result);
    if (Result != 0)
        return;

    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Socket != INVALID_SOCKET, "socket failed with %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET)
    {
        WSACleanup();
        return;
    }

    BaseSocket = INVALID_SOCKET;
    BytesReturned = 0;
    WSASetLastError(0xdeadbeef);
    Result = WSAIoctl(Socket, SIO_BASE_HANDLE, NULL, 0, &BaseSocket, sizeof(BaseSocket), &BytesReturned, NULL, NULL);
    ok(Result == 0, "SIO_BASE_HANDLE failed with %d\n", WSAGetLastError());
    ok(BaseSocket == Socket, "expected base socket %p, got %p\n", (PVOID)(ULONG_PTR)Socket, (PVOID)(ULONG_PTR)BaseSocket);
    ok(BytesReturned == sizeof(BaseSocket), "expected %u returned bytes, got %lu\n", (UINT)sizeof(BaseSocket), BytesReturned);

    closesocket(Socket);
    WSACleanup();
}

static void CheckLoopbackFastPath(SOCKET Socket, void *Input, DWORD Size, int Expected, const char *Name)
{
    DWORD Bytes = 0xdeadbeef;
    int Result, Error;

    Result = WSAIoctl(Socket, SIO_LOOPBACK_FAST_PATH, Input, Size, NULL, 0, &Bytes, NULL, NULL);
    Error = WSAGetLastError();
    ok(Expected ? Result == SOCKET_ERROR && Error == Expected : Result == 0,
       "%s returned %d, error %d, expected %d\n", Name, Result, Error, Expected);
    ok(Bytes == 0, "%s returned %lu bytes\n", Name, Bytes);
}

static void CheckLoopbackCompletion(void)
{
    WSAOVERLAPPED Overlapped = {0};
    LPOVERLAPPED Completed = NULL;
    DWORD Enable = 1, Bytes = 0xdeadbeef;
    ULONG_PTR Key = 0;
    HANDLE Port;
    SOCKET Socket;
    int Result, Error;
    BOOL Dequeued;

    Socket = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ok(Socket != INVALID_SOCKET, "WSASocketW failed with %d\n", WSAGetLastError());
    if (Socket == INVALID_SOCKET)
        return;

    Overlapped.hEvent = WSACreateEvent();
    ok(Overlapped.hEvent != WSA_INVALID_EVENT, "WSACreateEvent failed with %d\n", WSAGetLastError());
    if (Overlapped.hEvent != WSA_INVALID_EVENT)
    {
        Result = WSAIoctl(Socket, SIO_LOOPBACK_FAST_PATH, &Enable, sizeof(Enable), NULL, 0, NULL, &Overlapped, NULL);
        Error = WSAGetLastError();
        ok(Result == SOCKET_ERROR && Error == WSAEFAULT, "Null count returned %d, error %d\n", Result, Error);
        ok(WaitForSingleObject(Overlapped.hEvent, 0) == WAIT_TIMEOUT, "Invalid call signaled the event\n");
        WSAResetEvent(Overlapped.hEvent);
        Result = WSAIoctl(Socket, SIO_LOOPBACK_FAST_PATH, &Enable, sizeof(Enable), NULL, 0, &Bytes, &Overlapped, NULL);
        ok(!Result && !Bytes, "Event call returned %d, bytes %lu, error %d\n", Result, Bytes, WSAGetLastError());
        ok(WaitForSingleObject(Overlapped.hEvent, 0) == WAIT_OBJECT_0, "Missing event completion\n");
        WSACloseEvent(Overlapped.hEvent);
    }

    Port = CreateIoCompletionPort((HANDLE)Socket, NULL, 0x1234, 0);
    ok(Port != NULL, "CreateIoCompletionPort failed with %lu\n", GetLastError());
    if (Port)
    {
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Bytes = 0xdeadbeef;
        Result = WSAIoctl(Socket, SIO_LOOPBACK_FAST_PATH, &Enable, sizeof(Enable), NULL, 0, &Bytes, &Overlapped, NULL);
        ok(!Result && !Bytes, "Port call returned %d, bytes %lu, error %d\n", Result, Bytes, WSAGetLastError());
        Bytes = 0xdeadbeef;
        Dequeued = GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, 0);
        ok(Dequeued && !Bytes && Key == 0x1234 && Completed == &Overlapped,
           "Dequeued %d, bytes %lu, key %p, completed %p, expected %p\n", Dequeued, Bytes, (PVOID)Key, Completed, &Overlapped);
        CloseHandle(Port);
    }
    closesocket(Socket);
}

START_TEST(loopback_fast_path)
{
    WSADATA Data;
    SOCKET Listener, Client, Peer, Other;
    SOCKADDR_IN Address = {0};
    int Result, Length = sizeof(Address);
    DWORD Enable[2] = {1, 0}, Disable = 0;
    char Byte = 0;

    Result = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(!Result, "WSAStartup returned %d\n", Result);
    if (Result)
        return;

    CheckLoopbackCompletion();
    Listener = socket(AF_INET, SOCK_STREAM, 0);
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "Failed to create listener\n");
    ok(Client != INVALID_SOCKET, "Failed to create client\n");
    if (Listener == INVALID_SOCKET || Client == INVALID_SOCKET)
        goto Cleanup;

    CheckLoopbackFastPath(Listener, Enable, sizeof(DWORD), 0, "enable");
    CheckLoopbackFastPath(Listener, &Disable, sizeof(Disable), 0, "disable");
    CheckLoopbackFastPath(Listener, NULL, sizeof(DWORD), WSAEFAULT, "null");
    CheckLoopbackFastPath(Listener, Enable, 0, WSAEFAULT, "empty");
    CheckLoopbackFastPath(Listener, Enable, 1, 0, "one byte");
    CheckLoopbackFastPath(Listener, Enable, sizeof(Enable), 0, "long");

    Other = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Other != INVALID_SOCKET, "UDP socket failed with %d\n", WSAGetLastError());
    if (Other != INVALID_SOCKET)
    {
        CheckLoopbackFastPath(Other, Enable, sizeof(DWORD), WSAEOPNOTSUPP, "UDP");
        closesocket(Other);
    }

    Other = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    if (Other != INVALID_SOCKET)
    {
        CheckLoopbackFastPath(Other, Enable, sizeof(DWORD), 0, "IPv6");
        closesocket(Other);
    }
    else
        skip("IPv6 socket failed with %d\n", WSAGetLastError());

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Result = bind(Listener, (SOCKADDR *)&Address, Length);
    ok(!Result, "bind failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckLoopbackFastPath(Listener, Enable, sizeof(DWORD), 0, "bound");
    Result = listen(Listener, 1);
    ok(!Result, "listen failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckLoopbackFastPath(Listener, Enable, sizeof(DWORD), 0, "listening");
    Result = getsockname(Listener, (SOCKADDR *)&Address, &Length);
    ok(!Result && Address.sin_port, "getsockname returned %d, port %u\n", Result, ntohs(Address.sin_port));
    if (Result || !Address.sin_port)
        goto Cleanup;
    CheckLoopbackFastPath(Client, Enable, sizeof(DWORD), 0, "client");
    Result = connect(Client, (SOCKADDR *)&Address, Length);
    ok(!Result, "connect failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckLoopbackFastPath(Client, Enable, sizeof(DWORD), WSAEOPNOTSUPP, "connected");
    CheckLoopbackFastPath(Client, &Disable, sizeof(Disable), WSAEOPNOTSUPP, "connected disable");
    Peer = accept(Listener, NULL, NULL);
    ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    if (Peer != INVALID_SOCKET)
    {
        CheckLoopbackFastPath(Peer, Enable, sizeof(DWORD), WSAEOPNOTSUPP, "accepted");
        Result = send(Client, "x", 1, 0);
        ok(Result == 1, "send returned %d\n", Result);
        if (Result == 1)
        {
            Result = recv(Peer, &Byte, 1, 0);
            ok(Result == 1 && Byte == 'x', "recv returned %d, byte %d\n", Result, Byte);
        }
        closesocket(Peer);
    }

Cleanup:
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
    WSACleanup();
}

START_TEST(WSAIoctl)
{
    Test_WSAIoctl_GetInterfaceList();
    Test_WSAIoctl_BaseHandle();
}

static void
CheckInitialRto(SOCKET Socket, PVOID Input, DWORD Size, INT Expected, const char *Name)
{
    DWORD Bytes = 0xdeadbeef;
    INT Result, Error;

    WSASetLastError(0xdeadbeef);
    Result = WSAIoctl(Socket, SIO_TCP_INITIAL_RTO, Input, Size, NULL, 0, &Bytes, NULL, NULL);
    Error = WSAGetLastError();
    ok(Result == (Expected ? SOCKET_ERROR : 0), "%s: result %d, error %d\n", Name, Result, Error);
    ok(Error == Expected, "%s: error %d, expected %d\n", Name, Error, Expected);
    ok(Bytes == 0, "%s: returned %lu bytes\n", Name, Bytes);
}

START_TEST(tcp_initial_rto)
{
    TCP_INITIAL_RTO_PARAMETERS Params[2] = {{1000, 2}};
    const DWORD Size = sizeof(Params[0]);
    SOCKADDR_IN Address = {0};
    INT Length = sizeof(Address);
    SOCKET Client, Listener, Peer, Other;
    WSADATA Data;
    INT Result;

    C_ASSERT(sizeof(TCP_INITIAL_RTO_PARAMETERS) == 4);
    Result = WSAStartup(MAKEWORD(2, 2), &Data);
    ok(!Result, "WSAStartup failed with %d\n", Result);
    if (Result)
        return;

    Other = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ok(Other != INVALID_SOCKET, "UDP socket failed with %d\n", WSAGetLastError());
    if (Other != INVALID_SOCKET)
    {
        CheckInitialRto(Other, Params, Size, WSAEOPNOTSUPP, "UDP");
        CheckInitialRto(Other, Params, 1, WSAEOPNOTSUPP, "UDP short");
        closesocket(Other);
    }

    Other = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
    ok(Other != INVALID_SOCKET, "IPv6 socket failed with %d\n", WSAGetLastError());
    if (Other != INVALID_SOCKET)
    {
        CheckInitialRto(Other, Params, Size, 0, "IPv6");
        closesocket(Other);
    }

    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Client != INVALID_SOCKET, "client socket failed with %d\n", WSAGetLastError());
    ok(Listener != INVALID_SOCKET, "listener socket failed with %d\n", WSAGetLastError());
    if (Client == INVALID_SOCKET || Listener == INVALID_SOCKET)
        goto Cleanup;

    CheckInitialRto(Client, NULL, Size, WSAEFAULT, "NULL");
    CheckInitialRto(Client, Params, Size - 1, WSAEFAULT, "short");
    CheckInitialRto(Client, Params, sizeof(Params), 0, "extra bytes");
    Params[0].Rtt = TCP_INITIAL_RTO_UNSPECIFIED_RTT;
    Params[0].MaxSynRetransmissions = TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS;
    CheckInitialRto(Client, Params, Size, 0, "no retries");
    Params[0].Rtt = 1;
    Params[0].MaxSynRetransmissions = TCP_INITIAL_RTO_UNSPECIFIED_MAX_SYN_RETRANSMISSIONS;
    CheckInitialRto(Client, Params, Size, 0, "RTT only");
    Params[0].Rtt = TCP_INITIAL_RTO_DEFAULT_RTT;
    Params[0].MaxSynRetransmissions = TCP_INITIAL_RTO_DEFAULT_MAX_SYN_RETRANSMISSIONS;
    CheckInitialRto(Client, Params, Size, 0, "restore defaults");
    Params[0].Rtt = 1000;
    Params[0].MaxSynRetransmissions = 2;
    CheckInitialRto(Client, Params, Size, 0, "unbound");

    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Result = bind(Listener, (SOCKADDR *)&Address, Length);
    ok(!Result, "bind failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckInitialRto(Listener, Params, Size, 0, "bound");
    Result = listen(Listener, 1);
    ok(!Result, "listen failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckInitialRto(Listener, Params, Size, 0, "listening");
    Result = getsockname(Listener, (SOCKADDR *)&Address, &Length);
    ok(!Result && Address.sin_port, "getsockname returned %d, port %u\n", Result, ntohs(Address.sin_port));
    if (Result || !Address.sin_port)
        goto Cleanup;
    Result = connect(Client, (SOCKADDR *)&Address, Length);
    ok(!Result, "connect failed with %d\n", WSAGetLastError());
    if (Result)
        goto Cleanup;
    CheckInitialRto(Client, Params, Size, WSAEINVAL, "connected");
    CheckInitialRto(Client, Params, 1, WSAEINVAL, "connected short");
    Peer = accept(Listener, NULL, NULL);
    ok(Peer != INVALID_SOCKET, "accept failed with %d\n", WSAGetLastError());
    if (Peer != INVALID_SOCKET)
    {
        CheckInitialRto(Peer, Params, Size, WSAEINVAL, "accepted");
        closesocket(Peer);
    }

Cleanup:
    if (Client != INVALID_SOCKET)
        closesocket(Client);
    if (Listener != INVALID_SOCKET)
        closesocket(Listener);
    WSACleanup();
}
