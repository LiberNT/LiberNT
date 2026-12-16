# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check which handles IOCTL_AFD_ACCEPT takes for the new connection
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define AFD_DbgPrint(...) ((void)0)
#define ASSERT(x) ((void)0)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_OBJECT_TYPE_MISMATCH ((NTSTATUS)0xC0000024)
#define FILE_READ_DATA 1
#define FILE_WRITE_DATA 2
#define FILE_ALL_ACCESS 0x1F01FF
#define SOCKET_STATE_CREATED 0
#define SOCKET_STATE_BOUND 1
#define SOCKET_STATE_LISTENING 4
#define AFD_ENDPOINT_CONNECTIONLESS 1
#define AFD_EVENT_ACCEPT 0x80
#define FD_ACCEPT_BIT 3
#define TAG_AFD_ACCEPT_QUEUE 0
#define UlongToHandle(x) ((HANDLE)(uintptr_t)(x))
typedef int NTSTATUS;
typedef unsigned int ULONG, UINT, ACCESS_MASK;
typedef unsigned char BOOLEAN;
typedef void *PVOID, *HANDLE;
enum { KernelMode, UserMode };
enum { TRUE = 1, FALSE = 0 };
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Name; } TYPE, *POBJECT_TYPE;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT DeviceObject; void *FsContext; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { int Unused; } AFD_DEVICE_EXTENSION, *PAFD_DEVICE_EXTENSION;
typedef struct { ULONG SequenceNumber; HANDLE ListenHandle; } AFD_ACCEPT_DATA, *PAFD_ACCEPT_DATA;
typedef struct { ULONG SequenceNumber, ListenHandle; } AFD_ACCEPT_DATA32, *PAFD_ACCEPT_DATA32;
typedef struct { LIST_ENTRY ListEntry; UINT Seq; } AFD_TDI_OBJECT_QELT, *PAFD_TDI_OBJECT_QELT;
typedef struct { struct { int State; } SharedData; ULONG Flags; PVOID SuperAcceptIrp; BOOLEAN CleanedUp; LIST_ENTRY PendingConnections; ULONG EventSelectDisabled, PollState; NTSTATUS PollStatus[10]; void *DeviceExt; PFILE_OBJECT FileObject; } AFD_FCB, *PAFD_FCB;
typedef struct { struct { void *SystemBuffer; } AssociatedIrp; char RequestorMode; } IRP, *PIRP;
typedef struct { PFILE_OBJECT FileObject; struct { struct { ULONG InputBufferLength; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
static TYPE FileType, EventType;
static POBJECT_TYPE FileTypePointer = &FileType, *IoFileObjectType = &FileTypePointer;
static struct { POBJECT_TYPE Type; ACCESS_MASK Access; PVOID Object; BOOLEAN Kernel; } Handles[11];
static int References, Accepted, Freed, Locks;
static NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, int Mode, PVOID *Object, PVOID Information)
{
    uintptr_t i = (uintptr_t)Handle;
    if (i >= 11 || !Handles[i].Object || (Handles[i].Kernel && Mode != KernelMode)) return STATUS_INVALID_HANDLE;
    if (Type && Type != Handles[i].Type) return STATUS_OBJECT_TYPE_MISMATCH;
    if (Mode != KernelMode && (Access & ~Handles[i].Access)) return STATUS_ACCESS_DENIED;
    *Object = Handles[i].Object;
    References++;
    return STATUS_SUCCESS;
}
static void ObDereferenceObject(PVOID Object) { References--; }
static BOOLEAN SocketAcquireStateLock(PAFD_FCB FCB) { Locks++; return TRUE; }
static void SocketStateUnlock(PAFD_FCB FCB) { Locks--; }
static NTSTATUS LostSocket(PIRP Irp) { abort(); }
static NTSTATUS UnlockAndMaybeComplete(PAFD_FCB FCB, NTSTATUS Status, PIRP Irp, ULONG n) { Locks--; return Status; }
static NTSTATUS SatisfyAccept(PAFD_DEVICE_EXTENSION e, PIRP Irp, PFILE_OBJECT File, PAFD_TDI_OBJECT_QELT q) { Accepted++; return STATUS_SUCCESS; }
static void ExFreePoolWithTag(PVOID p, ULONG t) { Freed++; }
static void AfdFreeQueuedConnection(PAFD_TDI_OBJECT_QELT Qelt, BOOLEAN CloseConnection) { ExFreePoolWithTag(Qelt, 0); }
static void PollReeval(PVOID d, PFILE_OBJECT f) { }
static BOOLEAN AfdIs32bitIoctl(PIRP Irp) { return FALSE; }
static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void RemoveEntryList(PLIST_ENTRY Entry) { Entry->Blink->Flink = Entry->Flink; Entry->Flink->Blink = Entry->Blink; }
'''

MAIN = r'''
int main(int Count, char **Arguments)
{
    static DEVICE_OBJECT Afd, Other;
    static AFD_FCB Listener = {{SOCKET_STATE_LISTENING}}, Fresh, Bound = {{SOCKET_STATE_BOUND}};
    static AFD_FCB Datagram = {.Flags = AFD_ENDPOINT_CONNECTIONLESS}, Target = {.SuperAcceptIrp = &Listener};
    static FILE_OBJECT BoundFile = {&Afd, &Bound}, DatagramFile = {&Afd, &Datagram}, TargetFile = {&Afd, &Target};
    static FILE_OBJECT ListenFile = {&Afd, &Listener}, NewFile = {&Afd, &Fresh}, HelperFile = {&Afd, NULL}, DiskFile = {&Other, &Fresh};
    static TYPE Event[4];
    static AFD_TDI_OBJECT_QELT Pending = {.Seq = 5};
    AFD_ACCEPT_DATA Data = {5, (HANDLE)(uintptr_t)atoi(Arguments[1])};
    IRP Irp = {{&Data}, UserMode};
    IO_STACK_LOCATION Stack = {&ListenFile, {{sizeof(Data)}}};
    NTSTATUS Expected = (NTSTATUS)strtoul(Arguments[2], NULL, 0);
    NTSTATUS Status;

    Handles[1].Type = &FileType, Handles[1].Access = 0x12019F, Handles[1].Object = &NewFile;
    Handles[2].Type = &EventType, Handles[2].Access = FILE_ALL_ACCESS, Handles[2].Object = Event;
    Handles[3].Type = &FileType, Handles[3].Access = FILE_ALL_ACCESS, Handles[3].Object = &DiskFile;
    Handles[4].Type = &FileType, Handles[4].Access = FILE_ALL_ACCESS, Handles[4].Object = &ListenFile;
    Handles[5].Type = &FileType, Handles[5].Access = FILE_ALL_ACCESS, Handles[5].Object = &HelperFile;
    Handles[6].Type = &FileType, Handles[6].Access = FILE_ALL_ACCESS, Handles[6].Object = &NewFile, Handles[6].Kernel = TRUE;
    Handles[7].Type = &FileType, Handles[7].Access = 0x120080, Handles[7].Object = &NewFile;
    Handles[8].Type = &FileType, Handles[8].Access = FILE_ALL_ACCESS, Handles[8].Object = &BoundFile;
    Handles[9].Type = &FileType, Handles[9].Access = FILE_ALL_ACCESS, Handles[9].Object = &DatagramFile;
    Handles[10].Type = &FileType, Handles[10].Access = FILE_ALL_ACCESS, Handles[10].Object = &TargetFile;
    Listener.PendingConnections.Flink = Listener.PendingConnections.Blink = &Pending.ListEntry;
    Pending.ListEntry.Flink = Pending.ListEntry.Blink = &Listener.PendingConnections;

    Status = AfdAccept(&Afd, &Irp, &Stack);
    assert(!References && !Locks);
    if (Expected == STATUS_SUCCESS)
        return Status || Accepted != 1 || Freed != 1 || !IsListEmpty(&Listener.PendingConnections);
    if (Accepted)
        puts("FAIL the object was used as a socket");
    else if (IsListEmpty(&Listener.PendingConnections))
        puts("FAIL the pending connection was lost");
    if (Status != Expected)
        printf("FAIL the accept returned 0x%x\n", Status);
    return Status != Expected || Accepted || Freed || IsListEmpty(&Listener.PendingConnections);
}
'''

INVALID_HANDLE, INVALID_PARAMETER, TYPE_MISMATCH = 0xC0000008, 0xC000000D, 0xC0000024
CASES = {'new_socket': (1, 0), 'event': (2, TYPE_MISMATCH), 'file_of_another_driver': (3, INVALID_HANDLE),
         'listening_socket': (4, INVALID_PARAMETER), 'afd_helper': (5, INVALID_PARAMETER),
         'kernel_handle': (6, INVALID_HANDLE), 'no_data_access': (7, 0), 'closed_handle': (0, INVALID_HANDLE),
         'bound_socket': (8, INVALID_PARAMETER), 'datagram_socket': (9, INVALID_PARAMETER),
         'accept_ex_socket': (10, INVALID_PARAMETER)}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
options = parser.parse_args()
source = (options.root / 'drivers/network/afd/afd/listen.c').read_text(errors='replace').replace('\r\n', '\n')
accept = ''.join(re.findall(r'^static BOOLEAN Afd\w+NewStreamSocket\(.*?^\}\n', source, re.M | re.S))
accept += re.search(r'^NTSTATUS AfdAccept\(.*?^\}\n', source, re.M | re.S).group(0)
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text(PREFIX + accept + MAIN)
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-o', str(binary), str(path)],
                   check=True)
    raise SystemExit(1 if subprocess.run([str(binary), *map(str, CASES[options.case])]).returncode else 0)
