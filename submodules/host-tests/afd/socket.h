/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sockets of the complete socket driver on a transport that the test plays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "afd.h"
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

    USHORT Disconnects, DisconnectFlags;
} TEST_SOCKET, *PTEST_SOCKET;

/* One request of a program; Io.Status is STATUS_PENDING until it is completed */
typedef struct _CALL
{
    PTEST_SOCKET Socket;
    PIRP Irp;
    NTSTATUS Returned;
    IO_STATUS_BLOCK Io;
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
        UCHAR Raw[64];
    } Request;
} CALL, *PCALL;

extern PDEVICE_OBJECT Afd, TransportDevice;
extern BOOLEAN MutexTaken, Caller32;
extern BOOLEAN CancelledBefore;
extern PIO_COMPLETION_ROUTINE OnCompletion;
extern LONG MapFailAfter;
extern PVOID BadPage;

int StartDriver(VOID);

PTEST_SOCKET NewSocket(ULONG Flags);
PTEST_SOCKET ConnectedSocket(ULONG Window);
PTEST_SOCKET DatagramSocket(VOID);
VOID CloseSocket(PTEST_SOCKET Socket);

/* The peer */
VOID Arrive(PTEST_SOCKET Socket, const VOID *Data, ULONG Length);
VOID ArriveUrgent(PTEST_SOCKET Socket, CHAR Byte);
VOID End(PTEST_SOCKET Socket, NTSTATUS Status);
VOID CompleteWaiting(PTEST_SOCKET Socket, NTSTATUS Status, ULONG_PTR Information);

VOID ArriveDatagram(PTEST_SOCKET Socket, NTSTATUS Status, USHORT Port, const VOID *Data, ULONG Length, const VOID *Control, ULONG ControlLength);

/* The program. A call that is done must be given back with Done, which tells its status */
VOID Submit(PCALL Call, PTEST_SOCKET Socket, UCHAR Major, ULONG Code, ULONG Length);
VOID Receive(PCALL Call, PTEST_SOCKET Socket, PVOID Buffer, ULONG Length, ULONG AfdFlags, ULONG TdiFlags);
VOID ReceiveBuffers(PCALL Call, PTEST_SOCKET Socket, ULONG Count, ULONG AfdFlags, ULONG TdiFlags);
BOOLEAN FastReceive(PCALL Call, PTEST_SOCKET Socket, ULONG Count, ULONG AfdFlags, ULONG TdiFlags);
VOID WaitForAcceptData(PCALL Call, PTEST_SOCKET Socket, PVOID Buffer, ULONG Length);
BOOLEAN IsWaiting(PCALL Call);
NTSTATUS Done(PCALL Call);
VOID Cancel(PCALL Call);

/* The bytes a receive that does not wait gets, or minus its status */
LONG Get(PTEST_SOCKET Socket, PVOID Buffer, ULONG Length, ULONG TdiFlags);
NTSTATUS SendByte(PTEST_SOCKET Socket);
ULONG Unread(PTEST_SOCKET Socket);
VOID SetSocket(PTEST_SOCKET Socket, ULONG Class, ULONG Value);
NTSTATUS Disconnect(PTEST_SOCKET Socket, ULONG Type);
ULONG Events(PTEST_SOCKET Socket);
VOID SelectEvents(PTEST_SOCKET Socket, PKEVENT Event, ULONG Events);
ULONG Enumerate(PTEST_SOCKET Socket, PKEVENT Event, PNTSTATUS CloseStatus);

/* The four parts of the test */
VOID TestStream(VOID);
VOID TestEnding(VOID);
VOID TestUrgent(VOID);
VOID TestDatagram(VOID);
