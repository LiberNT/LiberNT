/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sockets of the complete socket driver on a transport that the test plays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "afd.h"
#include <ws2ipdef.h>
#include <hostrt.h>

#define QUEUE_SIZE   0x40000
#define MOST_MARKS   0x100
#define MOST_BUFFERS 8

typedef struct _TEST_SOCKET
{
    FILE_OBJECT File;
    FILE_OBJECT Transport;
    PAFD_FCB Fcb;

    /* What the transport has and the driver has not taken: a stream with the places of its urgent bytes */
    PUCHAR Queue;
    ULONG Head, Tail;
    ULONG Marks[MOST_MARKS], MarkCount;
    BOOLEAN Ended;
    NTSTATUS EndStatus;

    /* The receive that waits, and how many of which kind came */
    PIRP Waiting;
    ULONG Receives, Peeks, LongestReceive;
    NTSTATUS Refuse, SendStatus;

    /* Everything the transport was given to send. While the test holds them, a send and a disconnect wait */
    PUCHAR Sent;
    ULONG SentLength, UrgentSends;
    BOOLEAN HoldSends, HoldDisconnects, KeepWhenCancelled, Aborted, Sending;
    PIRP Send, Disconnecting;

    USHORT Disconnects, DisconnectFlags;
    LARGE_INTEGER DisconnectTimeout;
    BOOLEAN CleanedUp;
    LONG References;

    /* The last datagram that was sent; its data is in Sent */
    ULONG Datagrams, SentControlLength;
    USHORT SentPort;
    UCHAR SentControl[128];

    /* Bytes that come back with a connect or a disconnect */
    const CHAR *PeerBytes;

    /* A connect that waits for its answer, what the driver gave with it, and what goes back */
    PIRP Connecting;
    PTDI_CONNECTION_INFORMATION Call, Return;

    /* Only for a connection that a listener has opened. It stays with the test when a socket accepts it */
    struct _TEST_SOCKET *Listener;
    LIST_ENTRY Link;
    PIRP Listen;
    PTDI_CONNECTION_INFORMATION Caller;
    USHORT AddressType;
    BOOLEAN Associated, Connected, Closed;

    /* References to the file apart from those of the program and its requests */
    LIST_ENTRY Open;
    LONG FileReferences;
    BOOLEAN Closing;
} TEST_SOCKET, *PTEST_SOCKET;

/* One request of a program; Io.Status is STATUS_PENDING until it is completed */
typedef struct _CALL
{
    PTEST_SOCKET Socket;
    PIRP Irp;
    NTSTATUS Returned;
    IO_STATUS_BLOCK Io;
    PIO_COMPLETION_ROUTINE OnCompletion;
    BOOLEAN Submitting;
    AFD_WSABUF Buffers[MOST_BUFFERS];
    union
    {
        AFD_RECV_INFO Stream;
        AFD_RECV_INFO_UDP Datagram;
        AFD_RECV_MSG_INFO Message;
        AFD_DISCONNECT_INFO Disconnect;
        AFD_EVENT_SELECT_INFO Select;
        AFD_ENUM_NETWORK_EVENTS_INFO Enumerate;
        AFD_INFO Info;
        AFD_POLL_INFO Poll;
        AFD_SEND_INFO Send;
        AFD_SEND_INFO_UDP SendTo;
        AFD_LISTEN_DATA Listen;
        AFD_ACCEPT_DATA Accept;
        AFD_DEFER_ACCEPT_DATA Defer;
        AFD_RECEIVED_ACCEPT_DATA Received;
        UCHAR Raw[256];
    } Request;
} CALL, *PCALL;

extern PDEVICE_OBJECT Afd, TransportDevice;
extern BOOLEAN MutexTaken, Caller32;
extern BOOLEAN CancelledBefore;
extern PIO_COMPLETION_ROUTINE OnCompletion;
extern LONG MapFailAfter;
extern PVOID BadPage;

/* A buffer of the program is somewhere else once it is locked, with other bytes in its place, as if the program had given it back */
extern BOOLEAN MovePages;

/* Runs before the driver checks an address of the program */
extern VOID (*OnProbe)(const VOID *Address, SIZE_T Length);

/* The socket whose address may be opened now, and what the transport and the handle table answer then */
extern PTEST_SOCKET Binding;
extern NTSTATUS BindStatus, HandleStatus;

/* The address that was opened last with its share access, and how many handles of addresses are open */
extern UCHAR OpenedName[64];
extern ULONG OpenedLength, OpenedShare;
extern LONG OpenAddresses;

/* The socket that is connected over its own transport file, and what the transport answers to a connect. STATUS_PENDING: it waits */
extern PTEST_SOCKET Joining;
extern NTSTATUS ConnectStatus;

/* The way to every address, and the source it gives */
extern NTSTATUS RouteStatus;
extern SOCKADDR_INET RouteSource;

/* What the transport answers when a listener opens a connection, associates it, listens on it or asks for its address */
extern NTSTATUS OpenStatus, AssociateStatus, ListenStatus, AddressStatus;
extern ULONG AddressQuestions, OpenConnections;
extern USHORT WrongAddressLength;

/* Runs when the driver waits for an event that is not set yet */
extern VOID (*OnWait)(VOID);

/* Runs once, before the driver gets the lock of a socket */
extern VOID (*OnLock)(VOID);

/* The attributes of the last handle that was opened for a caller, and how many handles were closed */
extern ULONG HandleAttributes, HandlesClosed;

/* How the last handle was referenced, the one that is not valid, and what a 32-bit program leaves out of an address */
extern ACCESS_MASK HandleAccess;
extern KPROCESSOR_MODE HandleMode;
extern PVOID BadHandle;
extern ULONG_PTR HandleBase;

/* The caller of the next requests, and by how much their output is too short */
extern KPROCESSOR_MODE CallerMode;
extern ULONG MissingOutput;

/* The timer that was set last */
extern PKTIMER LastTimer;
extern TDI_ADD_ADDRESS_HANDLER_V2 OnNewAddress;
extern TDI_DEL_ADDRESS_HANDLER_V2 OnLostAddress;

int StartDriver(VOID);

PTEST_SOCKET NewSocket(ULONG Flags);
PTEST_SOCKET ConnectedSocket(ULONG Window);
PTEST_SOCKET DatagramSocket(VOID);

/* A stream socket with an address of this type, and one that has begun to listen */
PTEST_SOCKET BoundSocket(USHORT Type);
PTEST_SOCKET ListeningSocket(USHORT Type);
NTSTATUS Listen(PTEST_SOCKET Socket);
VOID CleanUp(PTEST_SOCKET Socket);
VOID CloseSocket(PTEST_SOCKET Socket);

/* References that the driver has taken since the socket was connected */
LONG Held(PTEST_SOCKET Socket);

/* The address of the peer with this number, or the one it has connected to. Tells its length */
ULONG MakeAddress(PTRANSPORT_ADDRESS Address, USHORT Type, USHORT Number, BOOLEAN Local);

/* A peer connects. The connection is what Arrive and End are for; the listener may close it before */
PTEST_SOCKET Connect(PTEST_SOCKET Listener, USHORT Number);
VOID FailListen(PTEST_SOCKET Listener, NTSTATUS Status);

/* The connection over which a socket tries to connect or has connected, NULL if there is none. The transport answers it */
PTEST_SOCKET Attempt(PTEST_SOCKET Socket);
VOID AnswerConnect(PTEST_SOCKET Connection, NTSTATUS Status);

/* The driver has closed every connection */
VOID ForgetConnections(VOID);

/* The peer */
VOID Arrive(PTEST_SOCKET Socket, const VOID *Data, ULONG Length);
VOID ArriveUrgent(PTEST_SOCKET Socket, CHAR Byte);
VOID End(PTEST_SOCKET Socket, NTSTATUS Status);
VOID CompleteWaiting(PTEST_SOCKET Socket, NTSTATUS Status, ULONG_PTR Information);
VOID FinishSend(PTEST_SOCKET Socket, NTSTATUS Status);
VOID FinishDisconnect(PTEST_SOCKET Socket, NTSTATUS Status);

VOID SetAddress(PTA_IP_ADDRESS Address, USHORT Port);
VOID ArriveDatagram(PTEST_SOCKET Socket, NTSTATUS Status, USHORT Port, const VOID *Data, ULONG Length, const VOID *Control,
                    ULONG ControlLength);

/* The program. A call that is done must be given back with Done, which tells its status */
VOID Submit(PCALL Call, PTEST_SOCKET Socket, UCHAR Major, ULONG Code, ULONG Length);
VOID SubmitBuffers(PCALL Call, PTEST_SOCKET Socket, ULONG Code, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength);
VOID Receive(PCALL Call, PTEST_SOCKET Socket, PVOID Buffer, ULONG Length, ULONG AfdFlags, ULONG TdiFlags);
VOID ReceiveBuffers(PCALL Call, PTEST_SOCKET Socket, ULONG Count, ULONG AfdFlags, ULONG TdiFlags);
BOOLEAN Fast(ULONG Code, BOOLEAN Wait, PCALL Call, PTEST_SOCKET Socket, ULONG Length);
BOOLEAN FastReceive(PCALL Call, PTEST_SOCKET Socket, ULONG Count, ULONG AfdFlags, ULONG TdiFlags);

/* A socket that takes its connection with the first bytes, of which some may have come before. Arrive and End are for the connection.
   The buffer has room for the address of the peer behind them */
#define REMOTE_ROOM 0x20
PTEST_SOCKET AcceptingSocket(PCALL Call, PVOID Buffer, ULONG Length, const CHAR *Early, PTEST_SOCKET *Connection);
BOOLEAN IsWaiting(PCALL Call);
NTSTATUS Done(PCALL Call);
VOID Cancel(PCALL Call);

/* The bytes a receive that does not wait gets, or minus its status */
LONG Get(PTEST_SOCKET Socket, PVOID Buffer, ULONG Length, ULONG TdiFlags);
VOID Send(PCALL Call, PTEST_SOCKET Socket, const VOID *Data, ULONG Length, ULONG AfdFlags, ULONG TdiFlags);
NTSTATUS SendByte(PTEST_SOCKET Socket);
ULONG FillWindow(PTEST_SOCKET Socket);
BOOLEAN SentIs(PTEST_SOCKET Socket, const CHAR *Expected);
ULONG Unread(PTEST_SOCKET Socket);
VOID SetSocket(PTEST_SOCKET Socket, ULONG Class, ULONG Value);
VOID StartDisconnect(PCALL Call, PTEST_SOCKET Socket, ULONG Type, LONGLONG Timeout);
NTSTATUS Disconnect(PTEST_SOCKET Socket, ULONG Type);
ULONG Events(PTEST_SOCKET Socket);
VOID SelectEvents(PTEST_SOCKET Socket, PKEVENT Event, ULONG Events);
ULONG Enumerate(PTEST_SOCKET Socket, PKEVENT Event, PNTSTATUS CloseStatus);

/* An address where a program has no memory, and memory that a program may not name in a request once OnProbe is ProbeSystem */
#define NOWHERE ((PVOID)0x1000)
extern UCHAR KernelBytes[64];
VOID ProbeSystem(const VOID *Address, SIZE_T Length);

/* The parts of the test */
VOID TestBinding(VOID);
VOID TestContext(VOID);
VOID TestConnecting(VOID);
VOID TestConnectEx(VOID);
VOID TestConnectBytes(VOID);
VOID TestCapture(VOID);
VOID TestStream(VOID);
VOID TestPolling(VOID);
VOID TestEnding(VOID);
VOID TestUrgent(VOID);
VOID TestDatagram(VOID);
VOID TestShutdown(VOID);
VOID TestSending(VOID);
VOID TestClosing(VOID);
VOID TestDriver(VOID);
VOID TestAccepting(VOID);
