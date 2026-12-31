/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connections, names, options and results: what the provider gets, and what the caller gets back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "submodules/host-tests/ws2_32/library.h"

static SOCKADDR_IN Name = { AF_INET };
static INT Length = sizeof(Name);
static DWORD Value;
static WSAOVERLAPPED Overlapped;
static WSABUF Buffer = { 3, "abc" };

typedef struct { const char *Name; CALL_KIND Kind; INT (*Call)(SOCKET Handle); } SIMPLE_CALL;

static INT CallBind(SOCKET s) { return bind(s, (SOCKADDR *)&Name, sizeof(Name)); }
static INT CallConnect(SOCKET s) { return connect(s, (SOCKADDR *)&Name, sizeof(Name)); }
static INT CallWsaConnect(SOCKET s) { return WSAConnect(s, (SOCKADDR *)&Name, sizeof(Name), NULL, NULL, NULL, NULL); }
static INT CallListen(SOCKET s) { return listen(s, 5); }
static INT CallShutdown(SOCKET s) { return shutdown(s, 1); }
static INT CallName(SOCKET s) { return getsockname(s, (SOCKADDR *)&Name, &Length); }
static INT CallPeer(SOCKET s) { return getpeername(s, (SOCKADDR *)&Name, &Length); }
static INT CallGet(SOCKET s) { INT Size = 4; return getsockopt(s, SOL_SOCKET, SO_ERROR, (CHAR *)&Value, &Size); }
static INT CallSet(SOCKET s) { return setsockopt(s, SOL_SOCKET, SO_BROADCAST, (CHAR *)&Value, 4); }
static INT CallAsync(SOCKET s) { return WSAAsyncSelect(s, (HWND)0x77, 0x400, FD_READ); }
static INT CallEvent(SOCKET s) { return WSAEventSelect(s, (WSAEVENT)0x88, FD_READ); }
static INT Moved(INT Count) { return Count == 3 ? 0 : Count; }
static INT CallSend(SOCKET s) { return Moved(send(s, "abc", 3, 0)); }
static INT CallSendTo(SOCKET s) { return Moved(sendto(s, "abc", 3, 0, (SOCKADDR *)&Name, sizeof(Name))); }
static INT CallReceive(SOCKET s) { return Moved(recv(s, (CHAR *)&Value, 4, 0)); }
static INT CallReceiveFrom(SOCKET s) { return Moved(recvfrom(s, (CHAR *)&Value, 4, 0, NULL, NULL)); }
static INT CallWsaSend(SOCKET s) { return WSASend(s, &Buffer, 1, &Value, 0, NULL, NULL); }
static INT CallWsaSendTo(SOCKET s) { return WSASendTo(s, &Buffer, 1, &Value, 0, NULL, 0, NULL, NULL); }
static INT CallWsaReceive(SOCKET s) { return WSARecv(s, &Buffer, 1, &Value, &Value, NULL, NULL); }
static INT CallWsaReceiveFrom(SOCKET s) { return WSARecvFrom(s, &Buffer, 1, &Value, &Value, NULL, NULL, NULL, NULL); }
static INT CallEndSend(SOCKET s) { return WSASendDisconnect(s, NULL); }
static INT CallEndReceive(SOCKET s) { return WSARecvDisconnect(s, NULL); }
static INT CallNetworkEvents(SOCKET s) { return WSAEnumNetworkEvents(s, NULL, NULL); }
static INT CallControl(SOCKET s) { return ioctlsocket(s, FIONREAD, &Value); }
static INT CallWsaControl(SOCKET s) { return WSAIoctl(s, SIO_FLUSH, NULL, 0, NULL, 0, &Value, NULL, NULL); }
static INT CallResult(SOCKET s) { return WSAGetOverlappedResult(s, &Overlapped, &Value, FALSE, &Value) ? 0 : SOCKET_ERROR; }

static const SIMPLE_CALL Simple[] =
{
    { "bind", BindCall, CallBind }, { "connect", ConnectCall, CallConnect },
    { "WSAConnect", ConnectCall, CallWsaConnect }, { "listen", ListenCall, CallListen },
    { "shutdown", ShutdownCall, CallShutdown }, { "getsockname", GetNameCall, CallName },
    { "getpeername", GetPeerCall, CallPeer }, { "getsockopt", GetOptionCall, CallGet },
    { "setsockopt", SetOptionCall, CallSet }, { "WSAAsyncSelect", AsyncSelectCall, CallAsync },
    { "WSAEventSelect", EventSelectCall, CallEvent }, { "WSAGetOverlappedResult", ResultCall, CallResult },
    { "send", SendCall, CallSend }, { "sendto", SendToCall, CallSendTo },
    { "WSASend", SendCall, CallWsaSend }, { "WSASendTo", SendToCall, CallWsaSendTo },
    { "recv", ReceiveCall, CallReceive }, { "recvfrom", ReceiveFromCall, CallReceiveFrom },
    { "WSARecv", ReceiveCall, CallWsaReceive }, { "WSARecvFrom", ReceiveFromCall, CallWsaReceiveFrom },
    { "WSASendDisconnect", EndSendCall, CallEndSend }, { "WSARecvDisconnect", EndReceiveCall, CallEndReceive },
    { "WSAEnumNetworkEvents", NetworkEventsCall, CallNetworkEvents },
    { "ioctlsocket", ControlCall, CallControl }, { "WSAIoctl", ControlCall, CallWsaControl },
};

/* Every call asks the provider of the socket once, with the socket held */
static VOID Frame(VOID)
{
    const SIMPLE_CALL *Call;
    ULONG i, Before;
    INT Result;

    for (i = 0; i < ARRAYSIZE(Simple); i++)
    {
        Call = &Simple[i];
        Before = Lib.Calls[Call->Kind];
        Lib.LastError = 77;
        Result = Call->Call(FIRST);
        HOST_CHECK_MSG(!Result && Lib.Calls[Call->Kind] == Before + 1 && Lib.Handle == FIRST && Lib.References == 2,
                       "%s: %d, %u calls, %d references", Call->Name, Result, Lib.Calls[Call->Kind], Lib.References);
        HOST_CHECK_MSG(!Lib.LastError, "%s: last error %u", Call->Name, Lib.LastError);

        Fail(WSAENOBUFS);
        Result = ERROR_OF(Call->Call(FIRST));
        HOST_CHECK_MSG(Result == WSAENOBUFS, "%s: error %d", Call->Name, Result);
        Fail(NO_ERROR);
        Result = ERROR_OF(Call->Call(FIRST));
        HOST_CHECK_MSG(Result == WSASYSCALLFAILURE, "%s without a reason: error %d", Call->Name, Result);
        HOST_CHECK_MSG(SocketOf(FIRST)->RefCount == 1, "%s: %d references", Call->Name, SocketOf(FIRST)->RefCount);

        Before = Lib.Calls[Call->Kind];
        Result = ERROR_OF(Call->Call(0x4444));
        HOST_CHECK_MSG(Result == WSAENOTSOCK, "%s of no socket: error %d", Call->Name, Result);
        CurrentWsProcess = NULL;
        Result = ERROR_OF(Call->Call(FIRST));
        CurrentWsProcess = &Process;
        HOST_CHECK_MSG(Result == WSANOTINITIALISED && Lib.Calls[Call->Kind] == Before, "%s before the start: error %d", Call->Name, Result);
    }
}

static VOID Arguments(VOID)
{
    WSABUF Caller, Callee;
    QOS Quality;

    CallBind(SECOND);
    HOST_CHECK(Lib.Handle == SECOND && Lib.Pointers[0] == &Name && Lib.Numbers[0] == sizeof(Name));
    CallConnect(SECOND);
    HOST_CHECK(Lib.Pointers[0] == &Name && !Lib.Pointers[1] && !Lib.Pointers[2] && !Lib.Pointers[3] && Lib.Numbers[0] == sizeof(Name));
    WSAConnect(SECOND, (SOCKADDR *)&Name, 9, &Caller, &Callee, &Quality, NULL);
    HOST_CHECK(Lib.Pointers[1] == &Caller && Lib.Pointers[2] == &Callee && Lib.Pointers[3] == &Quality && Lib.Numbers[0] == 9);
    CallListen(SECOND);
    HOST_CHECK(Lib.Numbers[0] == 5);
    CallShutdown(SECOND);
    HOST_CHECK(Lib.Numbers[0] == 1);
    CallName(SECOND);
    HOST_CHECK(Lib.Pointers[0] == &Name && Lib.Pointers[1] == &Length);
    CallPeer(SECOND);
    HOST_CHECK(Lib.Pointers[0] == &Name && Lib.Pointers[1] == &Length);
    CallGet(SECOND);
    HOST_CHECK(Lib.Numbers[0] == SOL_SOCKET && Lib.Numbers[1] == SO_ERROR && Lib.Pointers[0] == &Value);
    CallSet(SECOND);
    HOST_CHECK(Lib.Numbers[0] == SOL_SOCKET && Lib.Numbers[1] == SO_BROADCAST && Lib.Numbers[2] == 4 && Lib.Pointers[0] == &Value);
    CallAsync(SECOND);
    HOST_CHECK(Lib.Pointers[0] == (PVOID)0x77 && Lib.Numbers[0] == 0x400 && Lib.Numbers[1] == FD_READ);
    CallEvent(SECOND);
    HOST_CHECK(Lib.Pointers[0] == (PVOID)0x88 && Lib.Numbers[0] == FD_READ);
    HOST_CHECK(WSAGetOverlappedResult(SECOND, &Overlapped, &Value, 3, &Value) == TRUE);
    HOST_CHECK(Lib.Pointers[0] == &Overlapped && Lib.Pointers[1] == &Value && Lib.Pointers[2] == &Value && Lib.Numbers[0] == 3);
}

/* The library leaves all judgement about pointers to the provider */
static VOID ForwardedPointers(VOID)
{
    INT Short = 2;

    Fail(WSAEFAULT);
    EXPECT(WSAEFAULT, bind(FIRST, NULL, 0));
    HOST_CHECK(Lib.Calls[BindCall] == 1);
    EXPECT(0, getsockname(FIRST, NULL, &Length));
    EXPECT(0, getsockname(FIRST, (SOCKADDR *)&Name, NULL));
    EXPECT(0, getsockname(FIRST, (SOCKADDR *)&Name, &Short));
    HOST_CHECK(Lib.Calls[GetNameCall] == 3);
    EXPECT(0, setsockopt(FIRST, SOL_SOCKET, SO_BROADCAST, NULL, 4));
    HOST_CHECK(Lib.Calls[SetOptionCall] == 1);
    EXPECT(WSAENOTSOCK, setsockopt(0x4444, SOL_SOCKET, SO_BROADCAST, NULL, 4));
}
static VOID BadNameLength(VOID)
{
    EXPECT(0, getsockname(FIRST, (SOCKADDR *)&Name, BAD));
    HOST_CHECK(Lib.Calls[GetNameCall] == 1 && Lib.Pointers[1] == BAD);
}
static VOID BadConnectName(VOID)
{
    Fail(WSAEFAULT);
    EXPECT(WSAEFAULT, connect(FIRST, BAD, sizeof(Name)));
    HOST_CHECK(Lib.Calls[ConnectCall] == 1 && !Lib.Dialled);
}

/* The exception goes through to the caller, but not with the reference */
static VOID BindRaises(VOID)
{
    volatile BOOL Raised = FALSE;

    Lib.Raise = TRUE;
    _SEH2_TRY
    {
        bind(FIRST, BAD, sizeof(Name));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Raised = _SEH2_GetExceptionCode() == STATUS_ACCESS_VIOLATION;
    }
    _SEH2_END;
    HOST_CHECK(Raised && Lib.Calls[BindCall] == 1);
    HOST_CHECK_MSG(SocketOf(FIRST)->RefCount == 1, "%d references", SocketOf(FIRST)->RefCount);
}

static VOID Dialling(VOID)
{
    Fail(WSAEHOSTUNREACH);
    EXPECT(WSAEHOSTUNREACH, CallConnect(FIRST));
    HOST_CHECK(Lib.Dialled == 1 && Lib.Calls[ConnectCall] == 1);
    Lib.Dials = TRUE;
    Fail(WSAENETUNREACH);
    EXPECT(0, CallConnect(FIRST));
    HOST_CHECK(Lib.Dialled == 2 && Lib.Calls[ConnectCall] == 3 && !Lib.LastError);
    Fail(WSAEHOSTUNREACH);
    Lib.NextResult = SOCKET_ERROR;
    Lib.NextError = WSAETIMEDOUT;
    EXPECT(WSAEHOSTUNREACH, CallConnect(FIRST));
    HOST_CHECK(Lib.Dialled == 3 && Lib.Calls[ConnectCall] == 5);
    EXPECT(WSAETIMEDOUT, CallConnect(FIRST));
    Fail(WSAEHOSTUNREACH);
    Lib.NextResult = 0;
    EXPECT(WSAEHOSTUNREACH, CallWsaConnect(FIRST));
    HOST_CHECK(Lib.Dialled == 3);
}

static VOID OldVersion(VOID)
{
    Fail(WSAEALREADY);
    EXPECT(WSAEALREADY, CallConnect(FIRST));
    Process.Version = MAKEWORD(1, 1);
    Fail(WSAEALREADY);
    EXPECT(WSAEINVAL, CallConnect(FIRST));
    Fail(WSAEALREADY);
    EXPECT(WSAEALREADY, CallWsaConnect(FIRST));
}

/* The open type belongs to the thread, so the socket does not matter */
static VOID OpenType(VOID)
{
    INT Size = 8;

    Value = SO_SYNCHRONOUS_NONALERT;
    EXPECT(0, setsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, (CHAR *)&Value, 4));
    Value = 0;
    EXPECT(0, getsockopt(INVALID_SOCKET, SOL_SOCKET, SO_OPENTYPE, (CHAR *)&Value, &Size));
    HOST_CHECK(Value == SO_SYNCHRONOUS_NONALERT && Size == 4 && Thread.OpenType == Value);
    EXPECT(WSAEFAULT, setsockopt(FIRST, SOL_SOCKET, SO_OPENTYPE, (CHAR *)&Value, 3));
    EXPECT(WSAEFAULT, setsockopt(FIRST, SOL_SOCKET, SO_OPENTYPE, NULL, 4));
    EXPECT(WSAEFAULT, setsockopt(FIRST, SOL_SOCKET, SO_OPENTYPE, BAD, 4));
    Size = 3;
    EXPECT(WSAEFAULT, getsockopt(FIRST, SOL_SOCKET, SO_OPENTYPE, (CHAR *)&Value, &Size));
    HOST_CHECK(Size == 3);
    Size = 4;
    EXPECT(WSAEFAULT, getsockopt(FIRST, SOL_SOCKET, SO_OPENTYPE, NULL, &Size));
    EXPECT(WSAEFAULT, getsockopt(FIRST, SOL_SOCKET, SO_OPENTYPE, (CHAR *)&Value, NULL));
    EXPECT(WSAEFAULT, getsockopt(FIRST, SOL_SOCKET, SO_OPENTYPE, (CHAR *)&Value, BAD));
    HOST_CHECK(!Lib.Calls[GetOptionCall] && !Lib.Calls[SetOptionCall]);
    EXPECT(0, getsockopt(FIRST, IPPROTO_TCP, SO_OPENTYPE, (CHAR *)&Value, &Size));
    HOST_CHECK(Lib.Calls[GetOptionCall] == 1);
    Thread.OpenType = 0;
}

static VOID AnsiProtocolInfo(VOID)
{
    WSAPROTOCOL_INFOA Info[2];
    INT Size = sizeof(Info);

    EXPECT(0, getsockopt(FIRST, SOL_SOCKET, SO_PROTOCOL_INFOA, (CHAR *)Info, &Size));
    HOST_CHECK(Size == sizeof(Info) && Lib.Numbers[1] == SO_PROTOCOL_INFOW && Lib.Numbers[2] == sizeof(WSAPROTOCOL_INFOW));
    HOST_CHECK(Info[0].dwCatalogEntryId == 1002 && Info[0].iSocketType == SOCK_DGRAM && !strcmp(Info[0].szProtocol, "u"));
    Size = sizeof(Info[0]) - 1;
    EXPECT(WSAEFAULT, getsockopt(FIRST, SOL_SOCKET, SO_PROTOCOL_INFOA, (CHAR *)Info, &Size));
    HOST_CHECK_MSG(Size == sizeof(Info[0]), "%d bytes", Size);
    Size = 1;
    EXPECT(WSAEFAULT, getsockopt(FIRST, SOL_SOCKET, SO_PROTOCOL_INFOA, NULL, &Size));
    HOST_CHECK(Size == sizeof(Info[0]));
    EXPECT(WSAEFAULT, getsockopt(FIRST, SOL_SOCKET, SO_PROTOCOL_INFOA, (CHAR *)Info, NULL));
    EXPECT(WSAEFAULT, getsockopt(FIRST, SOL_SOCKET, SO_PROTOCOL_INFOA, (CHAR *)Info, BAD));
    HOST_CHECK(Lib.Calls[GetOptionCall] == 1);
    Fail(WSAENOBUFS);
    Size = sizeof(Info);
    EXPECT(WSAENOBUFS, getsockopt(FIRST, SOL_SOCKET, SO_PROTOCOL_INFOA, (CHAR *)Info, &Size));
    HOST_CHECK_MSG(Size == sizeof(Info), "%d bytes", Size);
}
static VOID BadAnsiProtocolInfo(VOID)
{
    INT Size = sizeof(WSAPROTOCOL_INFOA);

    EXPECT(WSAEFAULT, getsockopt(FIRST, SOL_SOCKET, SO_PROTOCOL_INFOA, BAD, &Size));
}

int main(void)
{
    RUN(Frame);
    RUN(Arguments);
    RUN(ForwardedPointers);
    RUN(BadNameLength);
    RUN(BadConnectName);
    RUN(BindRaises);
    RUN(Dialling);
    RUN(OldVersion);
    RUN(OpenType);
    RUN(AnsiProtocolInfo);
    RUN(BadAnsiProtocolInfo);
    return HOST_CHECK_DONE();
}
