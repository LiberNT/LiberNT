# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A completed listen whose connection cannot be queued closes it, and pending connections are freed whole
# COPYRIGHT:   Copyright 2026 LiberNT
#
# ListenComplete runs when the transport has accepted a connection on the listening socket's connection
# endpoint. It queues the connection for an accept and opens a new endpoint for the next listen. The test
# fails the allocation of the queue element or of its connection information, and the opening of the next
# endpoint, and counts every handle, object reference and pool block.
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define AFD_DbgPrint(...) ((void)0)
#define ASSERT(x) ((void)0)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_FILE_CLOSED ((NTSTATUS)0xC0000128)
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define NonPagedPool 0
#define TAG_AFD_ACCEPT_QUEUE 'qafA'
#define TAG_AFD_TDI_CONNECTION_INFORMATION 'cTfA'
#define SOCKET_STATE_CLOSED 7
#define SOCKET_STATE_LISTENING 4
#define FUNCTION_PREACCEPT 0
#define MAX_FUNCTIONS 1
#define FD_ACCEPT_BIT 3
#define AFD_EVENT_ACCEPT 0x8
#define IO_NETWORK_INCREMENT 2
typedef int NTSTATUS, BOOLEAN;
typedef unsigned int ULONG, UINT;
typedef void *PVOID, *HANDLE;
typedef uintptr_t ULONG_PTR;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Unused; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { int Id; PVOID FsContext; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { struct { ULONG_PTR Information; NTSTATUS Status; } IoStatus; struct { struct { LIST_ENTRY ListEntry; } Overlay; } Tail; PVOID MdlAddress; } IRP, *PIRP;
typedef struct { PFILE_OBJECT FileObject; struct { struct { ULONG InputBufferLength; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { int AddressCount; } TRANSPORT_ADDRESS, *PTRANSPORT_ADDRESS;
typedef struct { PTRANSPORT_ADDRESS RemoteAddress; } TDI_CONNECTION_INFORMATION, *PTDI_CONNECTION_INFORMATION;
typedef struct { PFILE_OBJECT Object; HANDLE Handle; } AFD_TDI_OBJECT;
typedef struct { LIST_ENTRY ListEntry; UINT Seq; PTDI_CONNECTION_INFORMATION ConnInfo; AFD_TDI_OBJECT Object; } AFD_TDI_OBJECT_QELT, *PAFD_TDI_OBJECT_QELT;
typedef struct { ULONG SequenceNumber; BOOLEAN RejectConnection; } AFD_DEFER_ACCEPT_DATA, *PAFD_DEFER_ACCEPT_DATA;
typedef struct { struct { UINT AddressType; } Address[1]; } LOCAL_ADDRESS;
typedef struct {
    struct { PIRP InFlightRequest; PTDI_CONNECTION_INFORMATION ConnectionCallInfo, ConnectionReturnInfo; } ListenIrp;
    struct { int State; } SharedData;
    LIST_ENTRY PendingIrpList[MAX_FUNCTIONS];
    PVOID TdiRundownEvent;
    LOCAL_ADDRESS *LocalAddress;
    AFD_TDI_OBJECT Connection;
    UINT ConnSeq;
    LIST_ENTRY PendingConnections;
    ULONG PollState;
    NTSTATUS PollStatus[10];
    PVOID DeviceExt;
    PFILE_OBJECT FileObject;
} AFD_FCB, *PAFD_FCB;

static int IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; h->Flink = e->Flink; e->Flink->Blink = h; return e; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }

/* Pool blocks, handles and object references are counted */
static int Blocks, FailQelt, FailConnInfo, FailWarm, Listens;
static FILE_OBJECT Objects[8];
static int References[8], Associated[8], Open[8], NextEndpoint;
static PVOID ExAllocatePoolWithTag(int Type, size_t Size, ULONG Tag)
{
    (void)Type;
    if (Tag == TAG_AFD_ACCEPT_QUEUE && FailQelt)
        return NULL;
    Blocks++;
    return calloc(1, Size);
}
static VOID ExFreePoolWithTag(PVOID P, ULONG Tag) { (void)Tag; Blocks--; free(P); }
static NTSTATUS TdiBuildNullConnectionInfo(PTDI_CONNECTION_INFORMATION *ConnInfo, UINT Type)
{
    (void)Type;
    if (FailConnInfo)
    {
        *ConnInfo = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    *ConnInfo = ExAllocatePoolWithTag(NonPagedPool, sizeof(TDI_CONNECTION_INFORMATION) + sizeof(TRANSPORT_ADDRESS), TAG_AFD_TDI_CONNECTION_INFORMATION);
    (*ConnInfo)->RemoteAddress = (PTRANSPORT_ADDRESS)&(*ConnInfo)[1];
    return STATUS_SUCCESS;
}
static NTSTATUS TdiBuildNullConnectionInfoInPlace(PTDI_CONNECTION_INFORMATION ConnInfo, UINT Type) { (void)ConnInfo; (void)Type; return STATUS_SUCCESS; }
static VOID TaCopyTransportAddressInPlace(PTRANSPORT_ADDRESS Target, PTRANSPORT_ADDRESS Source) { *Target = *Source; }
static int Index(PFILE_OBJECT Object) { return (int)(Object - Objects); }
static NTSTATUS TdiDisassociateAddressFile(PFILE_OBJECT Object) { Associated[Index(Object)]--; return STATUS_SUCCESS; }
static VOID ObDereferenceObject(PVOID Object) { References[Index(Object)]--; }
static NTSTATUS ZwClose(HANDLE Handle) { Open[(intptr_t)Handle]--; return STATUS_SUCCESS; }
static NTSTATUS WarmSocketForConnection(PAFD_FCB FCB)
{
    int i;
    if (FailWarm)
        return STATUS_INSUFFICIENT_RESOURCES;
    i = ++NextEndpoint;
    References[i] = Associated[i] = Open[i] = 1;
    FCB->Connection.Object = &Objects[i];
    FCB->Connection.Handle = (HANDLE)(intptr_t)i;
    return STATUS_SUCCESS;
}
static NTSTATUS TdiListen(PIRP *Irp, PFILE_OBJECT Object, PTDI_CONNECTION_INFORMATION *Call, PTDI_CONNECTION_INFORMATION *Return, PVOID Routine, PVOID Context)
{
    (void)Irp; (void)Object; (void)Call; (void)Return; (void)Routine; (void)Context;
    Listens++;
    return STATUS_PENDING;
}
static BOOLEAN SocketAcquireStateLock(PAFD_FCB FCB) { (void)FCB; return TRUE; }
static VOID SocketStateUnlock(PAFD_FCB FCB) { (void)FCB; }
static VOID AfdSignalTdiRundown(PAFD_FCB FCB) { (void)FCB; }
static BOOLEAN IsSuperAcceptIrp(PIRP Irp) { (void)Irp; return FALSE; }
static VOID AfdSuperAcceptRelease(PIRP Irp) { (void)Irp; }
static VOID UnlockRequest(PIRP Irp, PIO_STACK_LOCATION IrpSp) { (void)Irp; (void)IrpSp; }
static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { (void)Irp; return NULL; }
static PVOID IoSetCancelRoutine(PIRP Irp, PVOID Routine) { (void)Irp; (void)Routine; return NULL; }
static VOID IoCompleteRequest(PIRP Irp, int Boost) { (void)Irp; (void)Boost; }
static VOID PollReeval(PVOID DeviceExt, PFILE_OBJECT FileObject) { (void)DeviceExt; (void)FileObject; }
static NTSTATUS SatisfySuperAccept(PAFD_FCB FCB, PIRP Irp, PAFD_TDI_OBJECT_QELT Qelt) { (void)FCB; (void)Irp; (void)Qelt; return STATUS_SUCCESS; }
static NTSTATUS SatisfyPreAccept(PIRP Irp, PAFD_TDI_OBJECT_QELT Qelt) { (void)Irp; (void)Qelt; return STATUS_SUCCESS; }
static NTSTATUS LostSocket(PIRP Irp) { (void)Irp; return STATUS_FILE_CLOSED; }
static AFD_DEFER_ACCEPT_DATA DeferData;
static PVOID LockRequest(PIRP Irp, PIO_STACK_LOCATION IrpSp, BOOLEAN Output, PVOID Lock) { (void)Irp; (void)IrpSp; (void)Output; (void)Lock; return &DeferData; }
static NTSTATUS UnlockAndMaybeComplete(PAFD_FCB FCB, NTSTATUS Status, PIRP Irp, ULONG_PTR Information) { (void)FCB; (void)Irp; (void)Information; return Status; }
'''

MAIN = r'''
static AFD_FCB FCB;
static LOCAL_ADDRESS Local;
static TDI_CONNECTION_INFORMATION ReturnInfo;
static TRANSPORT_ADDRESS Remote;
static IRP ListenIrp;
static int Checks, Failures;

static void Check(int Condition, const char *What)
{
    Checks++;
    if (!Condition)
        Failures++;
    printf("%s %s\n", Condition ? "ok  " : "fail", What);
}

/* The transport accepted a connection on endpoint 0 */
static void Listen(int Qelt, int ConnInfo, int Warm)
{
    memset(&FCB, 0, sizeof(FCB));
    memset(References, 0, sizeof(References));
    memset(Associated, 0, sizeof(Associated));
    memset(Open, 0, sizeof(Open));
    Blocks = Listens = NextEndpoint = 0;
    InitializeListHead(&FCB.PendingConnections);
    InitializeListHead(&FCB.PendingIrpList[FUNCTION_PREACCEPT]);
    FCB.SharedData.State = SOCKET_STATE_LISTENING;
    FCB.LocalAddress = &Local;
    ReturnInfo.RemoteAddress = &Remote;
    FCB.ListenIrp.ConnectionReturnInfo = &ReturnInfo;
    FCB.ListenIrp.ConnectionCallInfo = &ReturnInfo;
    FCB.ListenIrp.InFlightRequest = &ListenIrp;
    FCB.Connection.Object = &Objects[0];
    FCB.Connection.Handle = (HANDLE)0;
    References[0] = Associated[0] = Open[0] = 1;
    FailQelt = !Qelt;
    FailConnInfo = !ConnInfo;
    FailWarm = !Warm;
    ListenIrp.IoStatus.Status = STATUS_SUCCESS;
    ListenComplete(NULL, &ListenIrp, &FCB);
}

int main(void)
{
    Listen(1, 1, 1);
    Check(!IsListEmpty(&FCB.PendingConnections) && Open[0] == 1 && References[0] == 1 && Blocks == 2 &&
          FCB.Connection.Object == &Objects[1] && Listens == 1,
          "an accepted connection is queued and the next listen starts on a new endpoint");
    {
        PAFD_TDI_OBJECT_QELT Qelt = CONTAINING_RECORD(FCB.PendingConnections.Flink, AFD_TDI_OBJECT_QELT, ListEntry);
        IO_STACK_LOCATION Stack;
        FILE_OBJECT ListenFile;
        memset(&Stack, 0, sizeof(Stack));
        Stack.FileObject = &ListenFile;
        Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(AFD_DEFER_ACCEPT_DATA);
        ListenFile.FsContext = &FCB;
        DeferData.SequenceNumber = Qelt->Seq;
        DeferData.RejectConnection = TRUE;
        AfdDeferAccept(NULL, &ListenIrp, &Stack);
        Check(IsListEmpty(&FCB.PendingConnections) && Open[0] == 0 && References[0] == 0 && Associated[0] == 0 && Blocks == 0,
              "a rejected pending connection is closed and its queue element and connection information are freed");
    }

    Listen(0, 1, 1);
    Check(Open[0] == 0 && References[0] == 0 && Associated[0] == 0 && Blocks == 0 &&
          FCB.Connection.Object == &Objects[1] && Listens == 1,
          "an accepted connection whose queue element cannot be allocated is closed and the listen goes on");

    Listen(1, 0, 1);
    Check(IsListEmpty(&FCB.PendingConnections) && Open[0] == 0 && References[0] == 0 && Associated[0] == 0 &&
          Blocks == 0 && Listens == 1,
          "an accepted connection whose connection information cannot be built is closed and its queue element freed");

    Listen(0, 1, 0);
    Check(Open[0] == 0 && References[0] == 0 && FCB.Connection.Object != &Objects[0] &&
          FCB.Connection.Handle != (HANDLE)0,
          "when no new endpoint can be opened either, the socket keeps no handle of the closed connection");

    Listen(1, 1, 0);
    Check(!IsListEmpty(&FCB.PendingConnections) && Open[0] == 1 && FCB.Connection.Object != &Objects[0] &&
          FCB.Connection.Handle != (HANDLE)0,
          "when no new endpoint can be opened, the queued connection is not also left in the socket");

    printf("checks: %d failures: %d\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(text, pattern):
    match = re.search(pattern, text, re.M | re.S)
    return match.group(0) if match else ''


parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True, type=Path)
parser.add_argument('--cc', required=True)
options = parser.parse_args()

listen = (options.root / 'drivers/network/afd/afd/listen.c').read_text(encoding='latin-1')
source = '\n'.join([PREFIX,
                    'VOID AfdFreeQueuedConnection( PAFD_TDI_OBJECT_QELT Qelt, BOOLEAN CloseConnection );',
                    function(listen, r'^VOID AfdFreeQueuedConnection\(.*?^\}\n'),
                    function(listen, r'^static NTSTATUS NTAPI ListenComplete\(.*?^\}\n'),
                    function(listen, r'^NTSTATUS AfdDeferAccept\(.*?^\}\n'),
                    MAIN])
with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    (work / 'listen.c').write_text(source)
    subprocess.run([options.cc, '-O1', '-w', str(work / 'listen.c'), '-o', str(work / 'listen')], check=True)
    result = subprocess.run([str(work / 'listen')])
raise SystemExit(result.returncode)
