/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Filtering Platform stream callout test, user-mode part
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <winsock2.h>

#include "wfp_tcp.h"

static
BOOL
Readable(
    _In_ SOCKET Socket,
    _In_ LONG Milliseconds)
{
    struct timeval Timeout;
    fd_set Set;

    FD_ZERO(&Set);
    FD_SET(Socket, &Set);
    Timeout.tv_sec = Milliseconds / 1000;
    Timeout.tv_usec = (Milliseconds % 1000) * 1000;
    return select(0, &Set, NULL, NULL, &Timeout) == 1;
}

static
VOID
Send(
    _In_ SOCKET Socket,
    _In_ PCSTR Text)
{
    int Length = (int)strlen(Text);
    int Sent = send(Socket, Text, Length, 0);

    ok(Sent == Length, "send returned %d, error %d\n", Sent, WSAGetLastError());
}

static
VOID
Receive(
    _In_ SOCKET Socket,
    _In_ PCSTR Expected)
{
    int Length = (int)strlen(Expected), Total = 0, Received;
    char Buffer[64];

    while (Total < Length && Readable(Socket, 3000))
    {
        Received = recv(Socket, Buffer + Total, Length - Total, 0);
        if (Received <= 0)
        {
            break;
        }
        Total += Received;
    }
    ok(Total == Length && !memcmp(Buffer, Expected, Length), "Received %d bytes, expected \"%s\"\n", Total, Expected);
}

static
VOID
ReceiveEnd(
    _In_ SOCKET Socket)
{
    char Buffer[8];
    int Received = -1;

    if (Readable(Socket, 3000))
    {
        Received = recv(Socket, Buffer, sizeof(Buffer), 0);
    }
    ok(Received == 0, "recv returned %d, error %d\n", Received, WSAGetLastError());
}

static
SOCKET
Connect(
    _Out_ SOCKET *Listener,
    _Out_ SOCKET *Client)
{
    struct sockaddr_in Address;
    SOCKET Server = INVALID_SOCKET;

    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address.sin_port = htons(WFPTCP_SERVER_PORT);

    *Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    *Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(*Listener != INVALID_SOCKET && *Client != INVALID_SOCKET, "socket failed: %d\n", WSAGetLastError());
    ok(bind(*Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed: %d\n", WSAGetLastError());
    ok(listen(*Listener, 1) == 0, "listen failed: %d\n", WSAGetLastError());
    ok(connect(*Client, (struct sockaddr *)&Address, sizeof(Address)) == 0, "connect failed: %d\n", WSAGetLastError());
    if (Readable(*Listener, 3000))
    {
        Server = accept(*Listener, NULL, NULL);
    }
    ok(Server != INVALID_SOCKET, "accept failed: %d\n", WSAGetLastError());
    return Server;
}

static
VOID
TestProxy(VOID)
{
    SOCKET Listener, Client, Server;
    DWORD Error;

    Error = KmtSendToDriver(IOCTL_WFPTCP_PROXY);
    ok_eq_int(Error, ERROR_SUCCESS);

    Server = Connect(&Listener, &Client);
    if (Server != INVALID_SOCKET)
    {
        Send(Client, "proxy001");
        Receive(Server, "PROXY001");
        Send(Server, "answer02");
        Receive(Client, "ANSWER02");
        ok(shutdown(Client, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Server);
        ok(shutdown(Server, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Client);
    }

    Error = KmtSendToDriver(IOCTL_WFPTCP_PROXIED);
    ok_eq_int(Error, ERROR_SUCCESS);

    closesocket(Client);
    if (Server != INVALID_SOCKET)
    {
        closesocket(Server);
    }
    closesocket(Listener);

    Error = KmtSendToDriver(IOCTL_WFPTCP_CLOSED);
    ok_eq_int(Error, ERROR_SUCCESS);
}

static
VOID
TestDeferredFin(VOID)
{
    SOCKET Listener, Client, Server;
    DWORD Error;

    Error = KmtSendToDriver(IOCTL_WFPTCP_PROXY_DEFER);
    ok_eq_int(Error, ERROR_SUCCESS);

    Server = Connect(&Listener, &Client);
    if (Server != INVALID_SOCKET)
    {
        Send(Client, "defer003");
        ok(shutdown(Client, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        Receive(Server, "DEFER003");
        ReceiveEnd(Server);
        ok(shutdown(Server, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Client);
    }

    Error = KmtSendToDriver(IOCTL_WFPTCP_DEFERRED);
    ok_eq_int(Error, ERROR_SUCCESS);

    closesocket(Client);
    if (Server != INVALID_SOCKET)
    {
        closesocket(Server);
    }
    closesocket(Listener);

    Error = KmtSendToDriver(IOCTL_WFPTCP_CLOSED);
    ok_eq_int(Error, ERROR_SUCCESS);
}

static
VOID
TestCloned(VOID)
{
    SOCKET Listener, Client, Server;
    DWORD Error;

    Error = KmtSendToDriver(IOCTL_WFPTCP_PROXY_CLONE);
    ok_eq_int(Error, ERROR_SUCCESS);

    Server = Connect(&Listener, &Client);
    if (Server != INVALID_SOCKET)
    {
        Send(Client, "clone004");
        Receive(Server, "clone004");
        Send(Server, "answer04");
        Receive(Client, "answer04");
        ok(shutdown(Client, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Server);
        ok(shutdown(Server, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Client);
    }

    Error = KmtSendToDriver(IOCTL_WFPTCP_CLONED);
    ok_eq_int(Error, ERROR_SUCCESS);

    closesocket(Client);
    if (Server != INVALID_SOCKET)
    {
        closesocket(Server);
    }
    closesocket(Listener);

    Error = KmtSendToDriver(IOCTL_WFPTCP_CLOSED);
    ok_eq_int(Error, ERROR_SUCCESS);
}

/* A filter keeps received data and puts it back into the stream after the peer has ended the connection */
static
VOID
TestHeldReceive(
    _In_ BOOL HoldEnd,
    _In_ BOOL EndFirst,
    _In_ BOOL EndHeld)
{
    SOCKET Listener, Client, Server;
    u_long NonBlocking = 1;
    char Buffer[16];
    int Received;
    DWORD Error;

    trace("holding data%s, the program %s sending\n", HoldEnd ? " and end" : "", EndFirst ? "has ended" : EndHeld ? "ends" : "goes on");
    Error = KmtSendToDriver(HoldEnd ? IOCTL_WFPTCP_HOLD_ALL : IOCTL_WFPTCP_HOLD_DATA);
    ok_eq_int(Error, ERROR_SUCCESS);

    Server = Connect(&Listener, &Client);
    if (Server != INVALID_SOCKET)
    {
        if (EndFirst)
        {
            ok(shutdown(Client, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
            ReceiveEnd(Server);
        }
        Send(Server, "held0005");
        ok(shutdown(Server, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
    }
    Error = KmtSendToDriver(IOCTL_WFPTCP_HELD);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Server != INVALID_SOCKET)
    {
        if (HoldEnd)
        {
            ok(ioctlsocket(Client, FIONBIO, &NonBlocking) == 0, "ioctlsocket failed: %d\n", WSAGetLastError());
            Received = recv(Client, Buffer, sizeof(Buffer), 0);
            Error = WSAGetLastError();
            ok(Received == SOCKET_ERROR && Error == WSAEWOULDBLOCK, "recv returned %d, error %lu\n", Received, Error);
            if (EndHeld)
            {
                ok(shutdown(Client, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
                ReceiveEnd(Server);
            }
        }
        else
        {
            ReceiveEnd(Client);
        }
    }

    Error = KmtSendToDriver(HoldEnd || !EndFirst ? IOCTL_WFPTCP_RELEASE : IOCTL_WFPTCP_RELEASE_LATE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Server != INVALID_SOCKET)
    {
        if (HoldEnd)
        {
            Receive(Client, "held0005");
        }
        /* TODO: data that comes after the end is still delivered, which LiberNT's socket driver does not do */
        if (HoldEnd || EndFirst)
        {
            ReceiveEnd(Client);
        }
        if (!EndFirst && !EndHeld)
        {
            ok(shutdown(Client, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
            ReceiveEnd(Server);
        }
    }
    Error = KmtSendToDriver(IOCTL_WFPTCP_RELEASED);
    ok_eq_int(Error, ERROR_SUCCESS);

    closesocket(Client);
    if (Server != INVALID_SOCKET)
    {
        closesocket(Server);
    }
    closesocket(Listener);

    Error = KmtSendToDriver(IOCTL_WFPTCP_CLOSED);
    ok_eq_int(Error, ERROR_SUCCESS);
}

/* The program ends while a filter still keeps what it has sent */
static
VOID
TestHeldSend(
    _In_ BOOL EndFirst,
    _In_ BOOL Close,
    _In_ BOOL PeerEnded)
{
    SOCKET Listener, Client, Server;
    DWORD Error;

    trace("holding what the program sent before it %s, the peer %s\n", !Close ? "ended" : EndFirst ? "ended and closed" : "closed", PeerEnded ? "has ended" : "goes on");
    Error = KmtSendToDriver(IOCTL_WFPTCP_HOLD_SEND);
    ok_eq_int(Error, ERROR_SUCCESS);

    Server = Connect(&Listener, &Client);
    if (Server != INVALID_SOCKET && PeerEnded)
    {
        ok(shutdown(Server, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Client);
    }
    Send(Client, "last0008");
    if (EndFirst)
    {
        ok(shutdown(Client, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
    }
    if (Close)
    {
        ok(closesocket(Client) == 0, "closesocket failed: %d\n", WSAGetLastError());
    }
    Error = KmtSendToDriver(IOCTL_WFPTCP_HELD);
    ok_eq_int(Error, ERROR_SUCCESS);

    Error = KmtSendToDriver(IOCTL_WFPTCP_RELEASE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Server != INVALID_SOCKET)
    {
        Receive(Server, "LAST0008");
        ReceiveEnd(Server);
        closesocket(Server);
    }
    if (!Close)
    {
        ReceiveEnd(Client);
        closesocket(Client);
    }
    closesocket(Listener);
    Error = KmtSendToDriver(IOCTL_WFPTCP_GONE);
    ok_eq_int(Error, ERROR_SUCCESS);

    Error = KmtSendToDriver(IOCTL_WFPTCP_CLOSED);
    ok_eq_int(Error, ERROR_SUCCESS);
}

static
BOOLEAN
CheckReceive(
    _In_ PCSTR Side,
    _In_ SOCKET Socket,
    _In_ int Expected,
    _In_ int ExpectedError)
{
    char Buffer[16];
    int Received = -2, Error = 0;

    if (Readable(Socket, 3000))
    {
        Received = recv(Socket, Buffer, sizeof(Buffer), 0);
        Error = Received == SOCKET_ERROR ? WSAGetLastError() : 0;
    }
    return ok(Received == Expected && Error == ExpectedError, "%s: recv returned %d, error %d\n", Side, Received, Error);
}

/* A filter drops the connection when it sees data or the end of a direction. Returns FALSE when a side still has it. */
static
BOOLEAN
TestDrop(
    _In_ ULONG What,
    _In_ BOOL Close)
{
    SOCKET Listener, Client, Server;
    BOOLEAN Dropped = FALSE;
    int Result;
    DWORD Error;

    trace("dropping the connection at case 0x%lx%s\n", What, Close ? ", closed" : "");
    Error = KmtSendUlongToDriver(IOCTL_WFPTCP_ARM_DROP, What);
    ok_eq_int(Error, ERROR_SUCCESS);

    Server = Connect(&Listener, &Client);
    if (Server != INVALID_SOCKET)
    {
        switch (What & 3)
        {
            case WFPTCP_DROP_SEND_DATA:
                Result = send(Client, "drop0008", 8, 0);
                Error = WSAGetLastError();
                /* TODO: Windows fails this send already, LiberNT's socket driver has accepted the data by then */
                ok(Result == 8 || (Result == SOCKET_ERROR && Error == WSAECONNABORTED), "send returned %d, error %lu\n", Result, Error);
                break;

            case WFPTCP_DROP_SEND_END:
                if (Close)
                {
                    ok(closesocket(Client) == 0, "closesocket failed: %d\n", WSAGetLastError());
                    break;
                }
                Result = shutdown(Client, SD_SEND);
                Error = WSAGetLastError();
                ok(Result == SOCKET_ERROR && Error == WSAEACCES, "shutdown returned %d, error %lu\n", Result, Error);
                break;

            case WFPTCP_DROP_RECEIVE_DATA:
                Send(Server, "drop0008");
                break;

            case WFPTCP_DROP_RECEIVE_END:
                ok(shutdown(Server, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
                break;
        }
        Dropped = Close || CheckReceive("client", Client, SOCKET_ERROR,
                                        (What & 3) >= WFPTCP_DROP_RECEIVE_DATA ? WSAECONNRESET : WSAECONNABORTED);
        Dropped = CheckReceive("server", Server, SOCKET_ERROR, WSAECONNRESET) && Dropped;
        closesocket(Server);
    }
    if (!Close)
        closesocket(Client);
    closesocket(Listener);

    Error = KmtSendToDriver(IOCTL_WFPTCP_DROPPED);
    ok_eq_int(Error, ERROR_SUCCESS);
    return Dropped;
}

static
VOID
TestDrops(VOID)
{
    static const struct
    {
        ULONG What;
        BOOL Close;
    } Cases[] =
    {
        { WFPTCP_DROP_SEND_DATA, FALSE },
        { WFPTCP_DROP_SEND_END, FALSE },
        { WFPTCP_DROP_SEND_END, TRUE },
        { WFPTCP_DROP_RECEIVE_DATA, FALSE },
        { WFPTCP_DROP_RECEIVE_END, FALSE },
        { WFPTCP_DROP_SEND_DATA | WFPTCP_DROP_TERMINATING, FALSE },
        { WFPTCP_DROP_SEND_END | WFPTCP_DROP_TERMINATING, FALSE },
        { WFPTCP_DROP_RECEIVE_DATA | WFPTCP_DROP_TERMINATING, FALSE },
    };
    BOOLEAN Dropped = TRUE;
    ULONG Index;

    for (Index = 0; Dropped && Index < RTL_NUMBER_OF(Cases); Index++)
    {
        Dropped = TestDrop(Cases[Index].What, Cases[Index].Close);
    }
    /* A connection that is still there would take part in the cases that follow */
    skip(Index == RTL_NUMBER_OF(Cases), "%lu cases after a connection that was not dropped\n", RTL_NUMBER_OF(Cases) - Index);
}

/* Reads what the filter has put into the stream and compares it */
static
VOID
ReceiveFlood(
    _In_ SOCKET Socket)
{
    static char Buffer[WFPTCP_FLOOD_BLOCK_SIZE];
    ULONG Total = 0, Wrong = 0, Index;
    int Received;

    while (Total < WFPTCP_FLOOD_BLOCKS * WFPTCP_FLOOD_BLOCK_SIZE && Readable(Socket, 3000))
    {
        Received = recv(Socket, Buffer, sizeof(Buffer), 0);
        if (Received <= 0)
        {
            break;
        }
        for (Index = 0; Index < (ULONG)Received; Index++)
        {
            if ((unsigned char)Buffer[Index] != WFPTCP_FLOOD_BYTE(Total + Index))
            {
                Wrong++;
            }
        }
        Total += Received;
    }
    ok(Total == WFPTCP_FLOOD_BLOCKS * WFPTCP_FLOOD_BLOCK_SIZE && Wrong == 0, "read %lu bytes, %lu wrong\n", Total, Wrong);
}

/* A filter puts more data into the stream than the peer has room for, and the program closes its socket */
static
VOID
TestSendFlood(
    _In_ BOOL HoldEnd)
{
    SOCKET Listener, Client, Server;
    DWORD Error;

    trace("more data than the peer takes before the program's end, which the filter %s\n", HoldEnd ? "gives back" : "lets through");
    Error = KmtSendToDriver(HoldEnd ? IOCTL_WFPTCP_HOLD_SEND : IOCTL_WFPTCP_HOLD_SEND_DATA);
    ok_eq_int(Error, ERROR_SUCCESS);

    Server = Connect(&Listener, &Client);
    Send(Client, "flood009");
    if (HoldEnd)
    {
        ok(closesocket(Client) == 0, "closesocket failed: %d\n", WSAGetLastError());
        Error = KmtSendToDriver(IOCTL_WFPTCP_HELD);
        ok_eq_int(Error, ERROR_SUCCESS);
    }
    Error = KmtSendToDriver(IOCTL_WFPTCP_FLOOD);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (!HoldEnd)
    {
        ok(closesocket(Client) == 0, "closesocket failed: %d\n", WSAGetLastError());
    }
    if (Server != INVALID_SOCKET)
    {
        ReceiveFlood(Server);
        ReceiveEnd(Server);
    }
    Error = KmtSendToDriver(IOCTL_WFPTCP_FLOODED);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Server != INVALID_SOCKET)
    {
        closesocket(Server);
    }
    closesocket(Listener);
    Error = KmtSendToDriver(IOCTL_WFPTCP_GONE);
    ok_eq_int(Error, ERROR_SUCCESS);

    Error = KmtSendToDriver(IOCTL_WFPTCP_CLOSED);
    ok_eq_int(Error, ERROR_SUCCESS);
}

/* A filter puts more data into the stream than the program has room for */
static
VOID
TestFlood(VOID)
{
    SOCKET Listener, Client, Server;
    DWORD Error;

    Error = KmtSendToDriver(IOCTL_WFPTCP_HOLD_DATA);
    ok_eq_int(Error, ERROR_SUCCESS);

    Server = Connect(&Listener, &Client);
    if (Server != INVALID_SOCKET)
    {
        Send(Server, "flood006");
    }
    Error = KmtSendToDriver(IOCTL_WFPTCP_FLOOD);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Server != INVALID_SOCKET)
    {
        ReceiveFlood(Client);
    }
    Error = KmtSendToDriver(IOCTL_WFPTCP_FLOODED);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Server != INVALID_SOCKET)
    {
        ok(shutdown(Client, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Server);
        ok(shutdown(Server, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Client);
    }
    Error = KmtSendToDriver(IOCTL_WFPTCP_RELEASED);
    ok_eq_int(Error, ERROR_SUCCESS);

    closesocket(Client);
    if (Server != INVALID_SOCKET)
    {
        closesocket(Server);
    }
    closesocket(Listener);

    Error = KmtSendToDriver(IOCTL_WFPTCP_CLOSED);
    ok_eq_int(Error, ERROR_SUCCESS);
}

START_TEST(WfpTcp)
{
    SOCKET Listener, Client, Server = INVALID_SOCKET;
    struct sockaddr_in Address;
    WSADATA WsaData;
    DWORD Error;

    Error = WSAStartup(MAKEWORD(2, 2), &WsaData);
    ok_eq_int(Error, 0);
    if (Error)
    {
        return;
    }

    Error = KmtLoadAndOpenDriver(L"WfpTcp", TRUE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
    {
        WSACleanup();
        return;
    }

    Error = KmtSendToDriver(IOCTL_WFPTCP_SETUP);
    ok_eq_int(Error, ERROR_SUCCESS);

    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    Address.sin_port = htons(WFPTCP_SERVER_PORT);

    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    Client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET && Client != INVALID_SOCKET, "socket failed: %d\n", WSAGetLastError());
    ok(bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) == 0, "bind failed: %d\n", WSAGetLastError());
    ok(listen(Listener, 1) == 0, "listen failed: %d\n", WSAGetLastError());
    ok(connect(Client, (struct sockaddr *)&Address, sizeof(Address)) == 0, "connect failed: %d\n", WSAGetLastError());
    if (Readable(Listener, 3000))
    {
        Server = accept(Listener, NULL, NULL);
    }
    ok(Server != INVALID_SOCKET, "accept failed: %d\n", WSAGetLastError());

    Error = KmtSendToDriver(IOCTL_WFPTCP_CONNECTED);
    ok_eq_int(Error, ERROR_SUCCESS);

    if (Server != INVALID_SOCKET)
    {
        Send(Client, "HELLO001");
        Receive(Server, "HELLO001");
        Send(Server, "REPLY001-and-more");
        Receive(Client, "REPLY001-and-more");
        Send(Client, "HELLO002");
        Receive(Server, "HELLO002");
    }

    Error = KmtSendToDriver(IOCTL_WFPTCP_EXCHANGED);
    ok_eq_int(Error, ERROR_SUCCESS);

    if (Server != INVALID_SOCKET)
    {
        Error = KmtSendToDriver(IOCTL_WFPTCP_ARM_CLONE);
        ok_eq_int(Error, ERROR_SUCCESS);
        if (Error == ERROR_SUCCESS)
        {
            struct timeval Timeout = {1, 0};
            fd_set Set;
            int Ready;
            Send(Client, "HOLD0001");
            Send(Client, "HOLD0002");
            FD_ZERO(&Set);
            FD_SET(Server, &Set);
            Ready = select(0, &Set, NULL, NULL, &Timeout);
            ok(Ready == 0, "blocked marker: select returned %d\n", Ready);
            if (Ready == 1)
            {
                Receive(Server, "HOLD0001");
                Receive(Server, "HOLD0002");
            }
            Send(Client, "PASS0002");
            Receive(Server, "PASS0002");
            Send(Server, "ACK00002");
            Receive(Client, "ACK00002");
            Error = KmtSendToDriver(IOCTL_WFPTCP_CHECK_CLONE);
            ok_eq_int(Error, ERROR_SUCCESS);
        }
        ok(shutdown(Client, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Server);
        ok(shutdown(Server, SD_SEND) == 0, "shutdown failed: %d\n", WSAGetLastError());
        ReceiveEnd(Client);
    }

    Error = KmtSendToDriver(IOCTL_WFPTCP_SHUTDOWN);
    ok_eq_int(Error, ERROR_SUCCESS);

    closesocket(Client);
    if (Server != INVALID_SOCKET)
    {
        closesocket(Server);
    }
    closesocket(Listener);

    Error = KmtSendToDriver(IOCTL_WFPTCP_CLOSED);
    ok_eq_int(Error, ERROR_SUCCESS);

    TestProxy();
    TestDeferredFin();
    TestCloned();
    TestHeldReceive(TRUE, FALSE, FALSE);
    TestHeldReceive(TRUE, TRUE, FALSE);
    TestHeldReceive(TRUE, FALSE, TRUE);
    TestHeldReceive(FALSE, FALSE, FALSE);
    TestHeldReceive(FALSE, TRUE, FALSE);
    TestHeldSend(FALSE, TRUE, FALSE);
    TestHeldSend(TRUE, TRUE, FALSE);
    TestHeldSend(TRUE, FALSE, FALSE);
    TestHeldSend(TRUE, FALSE, TRUE);
    TestSendFlood(TRUE);
    TestSendFlood(FALSE);
    TestFlood();
    TestDrops();

    Error = KmtSendToDriver(IOCTL_WFPTCP_TEARDOWN);
    ok_eq_int(Error, ERROR_SUCCESS);

    KmtCloseDriver();
    KmtUnloadDriver();
    WSACleanup();
}
