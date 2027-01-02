/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Making, accepting and closing sockets, and the handles that a provider makes known
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/ws2_32/library.h"

static VOID Create(VOID)
{
    PWSSOCKET New = Add(NEW_SOCKET, TRUE);

    Lib.LastError = 77;
    HOST_CHECK(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) == NEW_SOCKET && New->ApiSocket && !Lib.LastError);
    HOST_CHECK(Lib.Numbers[0] == AF_INET && Lib.Numbers[1] == SOCK_STREAM && Lib.Numbers[2] == IPPROTO_TCP);
    HOST_CHECK(Lib.Numbers[3] == WSA_FLAG_OVERLAPPED && !Lib.OpenType && Lib.Info == &Entries[0].ProtocolInfo);
    Thread.OpenType = SO_SYNCHRONOUS_NONALERT;
    HOST_CHECK(socket(AF_INET, SOCK_STREAM, 0) == NEW_SOCKET);
    HOST_CHECK(!Lib.Numbers[3] && Lib.OpenType == SO_SYNCHRONOUS_NONALERT && Thread.OpenType == SO_SYNCHRONOUS_NONALERT);
    HOST_CHECK(WSASocketW(AF_INET, SOCK_STREAM, 0, NULL, 0, WSA_FLAG_OVERLAPPED) == NEW_SOCKET && !Lib.OpenType);
    Thread.OpenType = 0;
    HOST_CHECK(WSASocketW(AF_INET, SOCK_STREAM, 0, NULL, 0, 0) == NEW_SOCKET && Lib.OpenType == SO_SYNCHRONOUS_NONALERT);
    socket(AF_NETBIOS, SOCK_SEQPACKET, 3);
    HOST_CHECK(Lib.Numbers[2] == -3);
    socket(AF_NETBIOS, SOCK_SEQPACKET, -3);
    HOST_CHECK(Lib.Numbers[2] == -3);
}

static VOID CreateFails(VOID)
{
    EXPECT(WSAEINVAL, socket(AF_UNSPEC, SOCK_STREAM, 0) == INVALID_SOCKET);
    HOST_CHECK(!Lib.Lookups);
    Lib.TripletError = WSAEPROTONOSUPPORT;
    EXPECT(WSAEPROTONOSUPPORT, socket(AF_INET, SOCK_STREAM, 99) == INVALID_SOCKET);
    HOST_CHECK(!Lib.Calls[SocketCall]);
    Lib.TripletError = 0;
    Fail(WSAEMFILE);
    EXPECT(WSAEMFILE, socket(AF_INET, SOCK_STREAM, 0) == INVALID_SOCKET);
    CurrentWsProcess = NULL;
    EXPECT(WSANOTINITIALISED, socket(AF_INET, SOCK_STREAM, 0) == INVALID_SOCKET);
    EXPECT(WSANOTINITIALISED, WSASocketW(AF_UNSPEC, 0, 0, NULL, 0, 0) == INVALID_SOCKET);
    CurrentWsProcess = &Process;
}

/* A provider that answers "in progress" is skipped */
static VOID NextProvider(VOID)
{
    Lib.InProgress = 1;
    HOST_CHECK(socket(AF_INET, SOCK_STREAM, 0) == NEW_SOCKET);
    HOST_CHECK(Lib.Calls[SocketCall] == 2 && Lib.StartIds[0] == 0 && Lib.StartIds[1] == 1001 && Lib.Info == &Entries[1].ProtocolInfo);
    Lib.InProgress = 2;
    EXPECT(WSAEAFNOSUPPORT, socket(AF_INET, SOCK_STREAM, 0) == INVALID_SOCKET);
    Lib.InProgress = 1;
    EXPECT(WSAEINPROGRESS, WSASocketW(0, 0, 0, &Entries[1].ProtocolInfo, 0, 0) == INVALID_SOCKET);
}

static VOID CreateFromInfo(VOID)
{
    WSAPROTOCOL_INFOW Info = Entries[1].ProtocolInfo;
    WSAPROTOCOL_INFOA Narrow;

    HOST_CHECK(WSASocketW(FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, &Info, 0, 0) == NEW_SOCKET && Lib.Info == &Info);
    HOST_CHECK(Lib.Numbers[0] == AF_INET && Lib.Numbers[1] == SOCK_DGRAM && Lib.Numbers[2] == IPPROTO_UDP);
    HOST_CHECK(WSASocketW(AF_INET6, 0, 0, &Info, 0, 0) == NEW_SOCKET);
    HOST_CHECK(Lib.Triplet[0] == AF_INET6 && Lib.Triplet[1] == SOCK_DGRAM && Lib.Triplet[2] == IPPROTO_UDP);
    Lib.TripletError = WSAESOCKTNOSUPPORT;
    EXPECT(WSAESOCKTNOSUPPORT, WSASocketW(0, 0, 0, &Info, 0, 0) == INVALID_SOCKET);
    Lib.TripletError = 0;
    Info.dwCatalogEntryId = 5;
    EXPECT(WSAEINVAL, WSASocketW(0, 0, 0, &Info, 0, 0) == INVALID_SOCKET);
    Info.iAddressFamily = AF_UNSPEC;
    EXPECT(WSAEAFNOSUPPORT, WSASocketW(0, 0, 0, &Info, 0, 0) == INVALID_SOCKET);

    memcpy(&Narrow, &Entries[1].ProtocolInfo, FIELD_OFFSET(WSAPROTOCOL_INFOA, szProtocol));
    strcpy(Narrow.szProtocol, "udp");
    HOST_CHECK(WSASocketA(0, 0, 0, &Narrow, 0, 0) == NEW_SOCKET && Lib.Info != (PVOID)&Narrow);
    HOST_CHECK(Lib.Numbers[0] == AF_INET && Lib.Numbers[1] == SOCK_DGRAM && Lib.Numbers[2] == IPPROTO_UDP);
    HOST_CHECK(WSASocketA(AF_INET, SOCK_STREAM, 0, NULL, 0, 0) == NEW_SOCKET && Lib.Info == &Entries[0].ProtocolInfo);
}
static VOID BadInfo(VOID)
{
    EXPECT(WSAEFAULT, WSASocketW(AF_INET, SOCK_STREAM, 0, BAD, 0, 0) == INVALID_SOCKET);
}
static VOID BadAnsiInfo(VOID)
{
    EXPECT(WSAEFAULT, WSASocketA(AF_INET, SOCK_STREAM, 0, BAD, 0, 0) == INVALID_SOCKET);
}

static VOID Accept(VOID)
{
    PWSSOCKET New = Add(NEW_SOCKET, TRUE);
    SOCKADDR Name;
    INT Length;

    HOST_CHECK(accept(FIRST, &Name, &Length) == NEW_SOCKET && New->ApiSocket && !Lib.LastError);
    HOST_CHECK(Lib.Pointers[0] == &Name && Lib.Pointers[1] == &Length && !Lib.Pointers[2] && !Lib.Pointers[3]);
    HOST_CHECK(!Lib.OpenType && Lib.References == 2);
    HOST_CHECK(WSAAccept(FIRST, NULL, NULL, (LPCONDITIONPROC)0x30, 0x40) == NEW_SOCKET);
    HOST_CHECK(Lib.Pointers[2] == (PVOID)0x30 && Lib.Pointers[3] == (PVOID)0x40);
    SocketOf(FIRST)->Overlapped = FALSE;
    accept(FIRST, NULL, NULL);
    HOST_CHECK(Lib.OpenType == SO_SYNCHRONOUS_NONALERT && !Thread.OpenType);
    Fail(WSAEWOULDBLOCK);
    EXPECT(WSAEWOULDBLOCK, accept(FIRST, NULL, NULL) == INVALID_SOCKET);
    Fail(0);
    EXPECT(WSASYSCALLFAILURE, accept(FIRST, NULL, NULL) == INVALID_SOCKET);
    EXPECT(WSAENOTSOCK, accept(0x4444, NULL, NULL) == INVALID_SOCKET);
    CurrentWsProcess = NULL;
    EXPECT(WSANOTINITIALISED, accept(FIRST, NULL, NULL) == INVALID_SOCKET);
    CurrentWsProcess = &Process;
}

static VOID Join(VOID)
{
    PWSSOCKET New = Add(NEW_SOCKET, TRUE);
    SOCKADDR Name;

    HOST_CHECK(WSAJoinLeaf(FIRST, &Name, 16, NULL, NULL, NULL, NULL, JL_BOTH) == NEW_SOCKET && New->ApiSocket);
    HOST_CHECK(Lib.Pointers[0] == &Name && Lib.Numbers[0] == 16 && Lib.Numbers[1] == JL_BOTH);
    Lib.NewHandle = FIRST;
    HOST_CHECK(WSAJoinLeaf(FIRST, &Name, 16, NULL, NULL, NULL, NULL, JL_BOTH) == FIRST && !SocketOf(FIRST)->ApiSocket);
    Fail(WSAEADDRNOTAVAIL);
    EXPECT(WSAEADDRNOTAVAIL, WSAJoinLeaf(FIRST, &Name, 16, NULL, NULL, NULL, NULL, 0) == INVALID_SOCKET);
    Fail(0);
    EXPECT(WSASYSCALLFAILURE, WSAJoinLeaf(FIRST, &Name, 16, NULL, NULL, NULL, NULL, 0) == INVALID_SOCKET);
    EXPECT(WSAENOTSOCK, WSAJoinLeaf(0x4444, &Name, 16, NULL, NULL, NULL, NULL, 0) == INVALID_SOCKET);
}

static VOID CloseIt(VOID)
{
    Fail(WSAEWOULDBLOCK);
    EXPECT(WSAEWOULDBLOCK, closesocket(FIRST));
    HOST_CHECK(SocketOf(FIRST) != NULL);
    Fail(0);
    EXPECT(WSASYSCALLFAILURE, closesocket(FIRST));
    EXPECT(0, closesocket(FIRST));
    HOST_CHECK(!SocketOf(FIRST) && Lib.References == 2 && !Lib.LastError);
    EXPECT(WSAENOTSOCK, closesocket(FIRST));
    CurrentWsProcess = NULL;
    EXPECT(WSANOTINITIALISED, closesocket(SECOND));
    CurrentWsProcess = &Process;
}
/* The provider takes such a handle out of the table itself */
static VOID CloseOther(VOID)
{
    Add(NEW_SOCKET, FALSE);
    EXPECT(0, closesocket(NEW_SOCKET));
    HOST_CHECK(SocketOf(NEW_SOCKET) != NULL);
}

static VOID Upcalls(VOID)
{
    DWORD_PTR Context = 0;
    INT Error = 77;

    HOST_CHECK(WPUModifyIFSHandle(1002, NEW_SOCKET, &Error) == NEW_SOCKET && !Error);
    HOST_CHECK(SocketOf(NEW_SOCKET) && SocketOf(NEW_SOCKET)->IsProvider && SocketOf(NEW_SOCKET)->CatalogEntry == &Entries[1]);
    HOST_CHECK(WPUModifyIFSHandle(5, 0x300, &Error) == INVALID_SOCKET && Error == WSAEINVAL);
    Lib.TableFull = TRUE;
    HOST_CHECK(WPUModifyIFSHandle(1002, 0x300, &Error) == INVALID_SOCKET && Error == WSAENOBUFS);
    Lib.TableFull = FALSE;
    Lib.NoMemory = TRUE;
    HOST_CHECK(WPUModifyIFSHandle(1002, 0x300, &Error) == INVALID_SOCKET && Error == WSAENOBUFS);
    Lib.NoMemory = FALSE;
    CurrentWsProcess = NULL;
    HOST_CHECK(WPUModifyIFSHandle(1002, 0x300, &Error) == INVALID_SOCKET && Error == WSANOTINITIALISED);
    CurrentWsProcess = &Process;

    HOST_CHECK(WPUCloseSocketHandle(FIRST, &Error) == SOCKET_ERROR && Error == WSAEINVAL && SocketOf(FIRST));
    HOST_CHECK(WPUCloseSocketHandle(0x4444, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    HOST_CHECK(WPUQuerySocketHandleContext(FIRST, &Context, &Error) == SOCKET_ERROR && Error == WSAEINVAL);
    HOST_CHECK(WPUQuerySocketHandleContext(0x4444, &Context, &Error) == SOCKET_ERROR && Error == WSAENOTSOCK);
    HOST_CHECK(WPUCreateSocketHandle(5, 0, &Error) == INVALID_SOCKET && Error == WSAEINVAL);
    HOST_CHECK(WPUCreateSocketHandle(1002, 0, &Error) == INVALID_SOCKET && Error);
}

int main(void)
{
    RUN(Create);
    RUN(CreateFails);
    RUN(NextProvider);
    RUN(CreateFromInfo);
    RUN(BadInfo);
    RUN(BadAnsiInfo);
    RUN(Accept);
    RUN(Join);
    RUN(CloseIt);
    RUN(CloseOther);
    RUN(Upcalls);
    return HOST_CHECK_DONE();
}
