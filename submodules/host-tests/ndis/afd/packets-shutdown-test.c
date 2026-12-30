/*
 * PROJECT:     LiberNT host-native network tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the socket send side open when AFD rejects TransmitPackets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef int BOOL, NTSTATUS;
typedef unsigned int DWORD;
typedef uintptr_t SOCKET, ULONG_PTR;
typedef void *PVOID, *HANDLE;
typedef struct { int64_t QuadPart; } LARGE_INTEGER;
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef struct { IO_STATUS_BLOCK Io; HANDLE hEvent; } OVERLAPPED, *LPOVERLAPPED;
typedef struct { DWORD dwElFlags, cLength; PVOID pBuffer; LARGE_INTEGER nFileOffset; HANDLE hFile; }
    TRANSMIT_PACKETS_ELEMENT, *LPTRANSMIT_PACKETS_ELEMENT;
typedef struct { DWORD Flags, Length; LARGE_INTEGER FileOffset; ULONG_PTR Address; } *PAFD_TRANSMIT_PACKET_ELEMENT_INFO;
typedef struct { ULONG_PTR Elements; DWORD ElementCount, SendPacketLength, Flags; } AFD_TRANSMIT_PACKETS_INFO;
typedef struct { DWORD ServiceFlags1, State; BOOL SendShutdown; } SHARED;
typedef struct { SHARED *SharedData; } SOCKET_INFO, *PSOCKET_INFORMATION;

#define IN
#define WSPAPI
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 1
#define STATUS_INVALID_PARAMETER (-1)
#define STATUS_ACCESS_DENIED (-2)
#define STATUS_END_OF_FILE (-3)
#define TP_ELEMENT_MEMORY 1
#define TP_ELEMENT_FILE 2
#define TP_DISCONNECT 1
#define TP_REUSE_SOCKET 2
#define XP1_CONNECTIONLESS 1
#define SocketConnected 1
#define GetSocketStructure(s) NULL
#define SockFindAndReferenceSocket(s) (++References, &SocketInfo)
#define SockDereferenceSocket(s) (--References)
#define SetLastError(e) ((void)0)
#define RtlAllocateHeap(h,f,n) malloc(n)
#define RtlFreeHeap(h,f,p) free(p)
#define RtlZeroMemory(p,n) memset(p,0,n)
#define NtCreateEvent(e,a,o,t,i) (*(e) = &Shared, STATUS_SUCCESS)
#define NtClose(e) ((void)0)
#define MsafdWaitForAlert(e) ((void)0)
#define NtDeviceIoControlFile(h,e,a,c,io,k,in,l,out,n) Submit(h,e,c,io,in)

static int References;
static SHARED Shared;
static SOCKET_INFO SocketInfo = { &Shared };
static NTSTATUS Submission, Completion;

static NTSTATUS Submit(HANDLE Socket, HANDLE Event, PVOID Context, PIO_STATUS_BLOCK Io, AFD_TRANSMIT_PACKETS_INFO *Info)
{
    assert(References == 1);
    assert(Socket && Event && Info->ElementCount == 1);
    assert(Context == NULL || Context == (void *)Io);
    Io->Status = Completion;
    return Submission;
}

#include "packets-shutdown.h"

static void Check(DWORD Flags, BOOL Async, NTSTATUS Initial, NTSTATUS Final, BOOL AlreadyClosed, BOOL Expected)
{
    TRANSMIT_PACKETS_ELEMENT Element = {0};
    OVERLAPPED Overlap = {0};

    Element.dwElFlags = TP_ELEMENT_MEMORY;
    Element.cLength = 1;
    Element.pBuffer = &Element;
    Overlap.hEvent = &Shared;
    Shared.State = SocketConnected;
    Shared.SendShutdown = AlreadyClosed;
    Submission = Initial;
    Completion = Final;
    WSPTransmitPackets(1, &Element, 1, 0, Async ? &Overlap : NULL, Flags);
    assert(Shared.SendShutdown == Expected);
    assert(References == 0);
}

int main(void)
{
    Check(TP_DISCONNECT, FALSE, STATUS_INVALID_PARAMETER, STATUS_INVALID_PARAMETER, FALSE, FALSE);
    Check(TP_DISCONNECT, TRUE, STATUS_INVALID_PARAMETER, STATUS_INVALID_PARAMETER, FALSE, FALSE);
    Check(TP_DISCONNECT, FALSE, STATUS_PENDING, STATUS_END_OF_FILE, FALSE, FALSE);
    Check(TP_DISCONNECT, FALSE, STATUS_PENDING, STATUS_SUCCESS, FALSE, TRUE);
    Check(TP_DISCONNECT, TRUE, STATUS_SUCCESS, STATUS_SUCCESS, FALSE, TRUE);
    Check(TP_DISCONNECT, TRUE, STATUS_PENDING, STATUS_PENDING, FALSE, FALSE);
    Check(TP_DISCONNECT, FALSE, STATUS_ACCESS_DENIED, STATUS_ACCESS_DENIED, TRUE, TRUE);
    Check(0, FALSE, STATUS_SUCCESS, STATUS_SUCCESS, FALSE, FALSE);
    return 0;
}
