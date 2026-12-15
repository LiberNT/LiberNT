# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check who owns a transport notification of the USB port driver, and what it answers without memory
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

# Memory that is freed and a request that is completed cannot be touched any more
PREFIX = r'''
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define OUT
#define VOID void
#define NTAPI
#define USB_BUSIFFN
#define TRUE 1
#define FALSE 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, l) memset(p, 0, l)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120)
#define IO_NO_INCREMENT 0
#define USB_PORT_TAG 0
#define USB_REGISTER_FOR_TRANSPORT_LATENCY_CHANGE 1
#define USB_REGISTER_FOR_TRANSPORT_BANDWIDTH_CHANGE 2
#define USB_MINIPORT_FLAGS_USB2 1
#define USB_MINIPORT_FLAGS_USB3 2
#define PLUGPLAY_REGKEY_DEVICE 1
#define PLUGPLAY_REGKEY_DRIVER 2
#define STANDARD_RIGHTS_ALL 0
typedef void *PVOID, *HANDLE;
typedef uint8_t BOOLEAN, KIRQL, UCHAR, *PUCHAR;
typedef int BOOL;
typedef uint16_t USHORT, WCHAR, *PWCHAR, *PWSTR;
typedef const uint16_t *PCWSTR;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS, LONG;
typedef uintptr_t ULONG_PTR;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
typedef int KSPIN_LOCK;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef PVOID USB_CHANGE_REGISTRATION_HANDLE;
typedef struct { USB_CHANGE_REGISTRATION_HANDLE Handle; int UsbTransportCharacteristics; } USB_TRANSPORT_CHARACTERISTICS_CHANGE_NOTIFICATION, *PUSB_TRANSPORT_CHARACTERISTICS_CHANGE_NOTIFICATION;
typedef struct { USB_CHANGE_REGISTRATION_HANDLE Handle; } USB_TRANSPORT_CHARACTERISTICS_CHANGE_UNREGISTRATION, *PUSB_TRANSPORT_CHARACTERISTICS_CHANGE_UNREGISTRATION;
enum { IOCTL_USB_NOTIFY_ON_TRANSPORT_CHARACTERISTICS_CHANGE = 1, IOCTL_USB_UNREGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE };
enum { BusQueryDeviceID, BusQueryHardwareIDs, BusQueryCompatibleIDs, BusQueryInstanceID, BusQueryDeviceSerialNumber };
enum { IRP_MN_QUERY_ID = 0x13 };
struct _IRP;
typedef struct { struct { struct { ULONG IoControlCode, InputBufferLength; } DeviceIoControl; struct { int IdType; } QueryId; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { ULONG MiniPortFlags; } Packet; } MINIPORT_INTERFACE;
typedef typeof(((MINIPORT_INTERFACE *)0)->Packet) USBPORT_REGISTRATION_PACKET, *PUSBPORT_REGISTRATION_PACKET;
typedef struct { struct { KSPIN_LOCK TransportListSpinLock; LIST_ENTRY TransportRegistrationList; } Aux; MINIPORT_INTERFACE *MiniPortInterface; USHORT VendorID, DeviceID, RevisionID; } USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef void (*CANCEL)(PDEVICE_OBJECT, struct _IRP *);
typedef struct _IRP { struct { PVOID SystemBuffer; } AssociatedIrp; struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; struct { struct { PVOID DriverContext[4]; } Overlay; } Tail; BOOLEAN Cancel; KIRQL CancelIrql; CANCEL CancelRoutine; IO_STACK_LOCATION Stack; int Pending; USB_TRANSPORT_CHARACTERISTICS_CHANGE_NOTIFICATION Buffer; } IRP, *PIRP;
typedef struct { ULONG DataOffset, DataLength, NameLength; WCHAR Name[2]; } KEY_VALUE_FULL_INFORMATION, *PKEY_VALUE_FULL_INFORMATION;
enum { KeyValueFullInformation };

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static USBPORT_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Device = {&Extension};
static int Memory, NoMemory;
static PVOID NewPage(void) { return mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); }
static PVOID ExAllocatePoolWithTag(int Pool, size_t Length, int Tag)
{
    PVOID p;
    if (NoMemory || Length > getpagesize()) return NULL;
    Memory++; p = NewPage(); memset(p, 0xAA, getpagesize());
    return p;
}
static void ExFreePoolWithTag(PVOID p, int Tag) { Memory--; mprotect(p, getpagesize(), PROT_NONE); }
enum { PagedPool, NonPagedPool };
/* Another processor gets its turn once locks were released OtherAt times */
static int Releases, OtherAt;
static void (*Other)(void);
static void Turn(void) { if (Other && !Extension.Aux.TransportListSpinLock && ++Releases == OtherAt) { void (*Run)(void) = Other; Other = NULL; Run(); } }
static KSPIN_LOCK CancelLock;
static void Lock(KSPIN_LOCK *l) { if ((*l)++) Fail("waits for a lock it holds"); }
static void Unlock(KSPIN_LOCK *l) { if (!*l) Fail("releases a lock it does not hold"); *l = 0; Turn(); }
#define KeAcquireSpinLock(l, i) (*(i) = 0, Lock(l))
#define KeReleaseSpinLock(l, i) Unlock(l)
#define IoAcquireCancelSpinLock(i) (*(i) = 0, Lock(&CancelLock))
#define IoReleaseCancelSpinLock(i) Unlock(&CancelLock)
static CANCEL IoSetCancelRoutine(PIRP i, CANCEL r) { CANCEL o = i->CancelRoutine; i->CancelRoutine = r; return o; }
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
#define IoMarkIrpPending(i) ((i)->Pending = 1)
static struct { PIRP Irp; int Done, Pending; NTSTATUS Status; ULONG_PTR Information; int Speed; } Log[2];
static void IoCompleteRequest(PIRP i, int Boost)
{
    int n = i == Log[1].Irp;
    if (Log[n].Done++) Fail("the request is completed twice");
    if (i->CancelRoutine) Fail("a completed request can still be cancelled");
    Log[n].Pending = i->Pending; Log[n].Status = i->IoStatus.Status; Log[n].Information = i->IoStatus.Information; Log[n].Speed = i->Buffer.UsbTransportCharacteristics;
    mprotect(i, getpagesize(), PROT_NONE);
}
static void IoCancelIrp(PIRP i)
{
    CANCEL r;
    Lock(&CancelLock);
    i->Cancel = TRUE;
    if ((r = IoSetCancelRoutine(i, NULL))) r(&Device, i);
    else Unlock(&CancelLock);
}
#define USBPORT_FillTransportCharacteristics(e, c) (*(c) = 480)

/* Strings, names and the registry */
static size_t wcslen16(PCWSTR s) { size_t n = 0; while (s[n]) n++; return n; }
#define wcslen wcslen16
#define RtlStringCbPrintfW(d, l, s) memcpy(d, s, sizeof(s))
#define RtlStringCbCopyW(d, l, s) memcpy(d, s, l)
static PVOID USBPORT_GetDeviceHwIds(PDEVICE_OBJECT d, USHORT v, USHORT p, USHORT r) { return ExAllocatePoolWithTag(PagedPool, 100, 0); }
static WCHAR HubText[] = u"USB#ROOT_HUB20#1";
static NTSTATUS NameStatus;
static int NamesFreed;
static __attribute__((noinline)) NTSTATUS USBPORT_GetSymbolicName(PDEVICE_OBJECT d, PUNICODE_STRING s)
{
    if (NT_SUCCESS(NameStatus)) { s->Buffer = HubText; s->Length = sizeof(HubText) - 2; s->MaximumLength = sizeof(HubText); }
    else if (NameStatus == STATUS_INSUFFICIENT_RESOURCES) memset(s, 0, sizeof(*s));
    return NameStatus;
}
static void RtlFreeUnicodeString(PUNICODE_STRING s) { if (s->Buffer != HubText) Fail("frees a name that was not made"); NamesFreed++; }
static int Keys;
static NTSTATUS QueryStatus;
static NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, int k, int a, HANDLE *h) { Keys++; *h = &Keys; return STATUS_SUCCESS; }
static void ZwClose(HANDLE h) { Keys--; }
static void RtlInitUnicodeString(PUNICODE_STRING s, PCWSTR t) { s->Buffer = (PWSTR)t; s->Length = t ? wcslen(t) * 2 : 0; }
static NTSTATUS ZwQueryValueKey(HANDLE h, PUNICODE_STRING n, int c, PVOID b, ULONG l, PULONG r)
{
    PKEY_VALUE_FULL_INFORMATION k = b;
    k->DataOffset = sizeof(*k); k->DataLength = 4; *(PULONG)(k + 1) = 7;
    return QueryStatus;
}
'''

MAIN = r'''
static PUSBPORT_TRANSPORT_REGISTRATION Entry;
static void Register(void)
{
    Entry = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Entry), 0);
    Entry->Handle = Entry; Entry->Flags = 0; Entry->PendingIrp = NULL;
    Entry->ListEntry.Flink = Entry->ListEntry.Blink = &Extension.Aux.TransportRegistrationList;
    Extension.Aux.TransportRegistrationList.Flink = Extension.Aux.TransportRegistrationList.Blink = &Entry->ListEntry;
}
static PIRP NewIrp(int Code, PVOID Handle)
{
    PIRP i = NewPage();
    i->AssociatedIrp.SystemBuffer = &i->Buffer;
    i->Buffer.Handle = Handle;
    i->Stack.Parameters.DeviceIoControl.IoControlCode = Code;
    i->Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(i->Buffer);
    return i;
}
/* What the driver returns has to match what was done to the request */
static NTSTATUS Ask(int n, PVOID Handle)
{
    Log[n].Irp = NewIrp(IOCTL_USB_NOTIFY_ON_TRANSPORT_CHARACTERISTICS_CHANGE, Handle);
    NTSTATUS s = Control(&Extension, Log[n].Irp);
    if (s != STATUS_PENDING) { if (Log[n].Done) Fail("the request is completed twice"); Log[n].Done = 1; Log[n].Status = s; Log[n].Irp->Pending ? Fail("a request marked pending is refused") : 0; }
    else if (Log[n].Done ? !Log[n].Pending : !Log[n].Irp->Pending) Fail("the request is not marked pending");
    if (Extension.Aux.TransportListSpinLock || CancelLock) Fail("a lock is still held");
    return s;
}
static void Unregister(void) { if (Control(&Extension, NewIrp(IOCTL_USB_UNREGISTER_FOR_TRANSPORT_CHARACTERISTICS_CHANGE, Entry)) != STATUS_SUCCESS) Fail("cannot unregister"); }
static void Signal(void) { USBPORT_SignalTransportChange(&Extension, 0); }
static void CancelFirst(void) { IoCancelIrp(Log[0].Irp); }
static int Ended(int n, NTSTATUS s) { return Log[n].Done == 1 && Log[n].Status == s; }
static int Signalled(void) { return Ended(0, STATUS_SUCCESS) && Log[0].Information == sizeof(Log[0].Irp->Buffer) && Log[0].Speed == 480; }

static int Change(void) { Register(); Ask(0, Entry); if (Log[0].Done) return 0; Signal(); return Signalled() && !Entry->PendingIrp && Ask(1, Entry) == STATUS_PENDING && !Log[1].Done; }
static int Busy(void) { Register(); Ask(0, Entry); Ask(1, Entry); return Ended(1, STATUS_DEVICE_BUSY) && !Log[0].Done && Entry->PendingIrp == Log[0].Irp; }
static int Unknown(void) { Register(); Ask(0, &Entry); return Ended(0, STATUS_INVALID_PARAMETER) && !Entry->PendingIrp; }
static int Cancelled(void) { Register(); Ask(0, Entry); CancelFirst(); return Ended(0, STATUS_CANCELLED) && !Entry->PendingIrp; }
static int Unregistered(void) { Register(); Ask(0, Entry); Unregister(); return Ended(0, STATUS_CANCELLED) && !Memory; }
static int ChangeMeanwhile(void) { Register(); Other = Signal; OtherAt = 1; Ask(0, Entry); if (!Log[0].Done) Fail("the change is lost"); return Signalled(); }
static int UnregisterMeanwhile(void) { Register(); Other = Unregister; OtherAt = 1; Ask(0, Entry); if (!Log[0].Done) CancelFirst(); return Ended(0, STATUS_CANCELLED) && !Memory; }
static int CancelMeanwhile(void) { Register(); Other = CancelFirst; OtherAt = 1; Ask(0, Entry); return Ended(0, STATUS_CANCELLED) && !Entry->PendingIrp; }
/* The registration goes away right after the cancel routine has let go of the cancel lock */
static int CancelAndUnregister(void) { Register(); Ask(0, Entry); Other = Unregister; Releases = 0; OtherAt = 1; CancelFirst(); return Ended(0, STATUS_CANCELLED) && !Memory; }

static NTSTATUS Id(int Type, ULONG_PTR *Information)
{
    IRP Irp = {.IoStatus = {STATUS_UNSUCCESSFUL, 0}};
    Irp.Stack.Parameters.QueryId.IdType = Type;
    NTSTATUS s = QueryId(&Device, &Extension, &Irp);
    *Information = Irp.IoStatus.Information;
    return s;
}
static int DeviceId(void) { ULONG_PTR i; return Id(BusQueryDeviceID, &i) == STATUS_SUCCESS && i && !memcmp((PVOID)i, u"USB\\ROOT_HUB", 26); }
static int HardwareIds(void) { ULONG_PTR i; return Id(BusQueryHardwareIDs, &i) == STATUS_SUCCESS && i; }
static int OtherIds(void) { ULONG_PTR i; return Id(BusQueryInstanceID, &i) == STATUS_SUCCESS && !i && Id(BusQueryDeviceSerialNumber, &i) == STATUS_UNSUCCESSFUL && !i; }
static int DeviceIdNoMemory(void) { ULONG_PTR i; NoMemory = 1; return Id(BusQueryDeviceID, &i) == STATUS_INSUFFICIENT_RESOURCES && !i; }
static int HardwareIdsNoMemory(void) { ULONG_PTR i; NoMemory = 1; return Id(BusQueryHardwareIDs, &i) == STATUS_INSUFFICIENT_RESOURCES && !i; }

static NTSTATUS Read(PULONG Value) { return USBPORT_GetRegistryKeyValueFullInfo(&Device, &Device, FALSE, u"PortAttrX", 20, Value, sizeof(*Value)); }
static int RegistryValue(void) { ULONG v = 0; return Read(&v) == STATUS_SUCCESS && v == 7 && !Memory && !Keys; }
static int RegistryMissing(void) { ULONG v = 5; QueryStatus = STATUS_OBJECT_NAME_NOT_FOUND; return Read(&v) == QueryStatus && v == 5 && !Memory && !Keys; }
static int RegistryNoMemory(void) { ULONG v = 5; NoMemory = 1; return Read(&v) == STATUS_INSUFFICIENT_RESOURCES && v == 5 && !Keys; }

/* Leave something behind where the name will be */
static __attribute__((noinline)) void Dirty(void) { volatile char b[4096]; for (int i = 0; i < 4096; i++) b[i] = 0x55; }
static __attribute__((noinline)) NTSTATUS Name(PVOID b, ULONG l, PULONG a) { Dirty(); return USBHI_GetRootHubSymbolicName(&Device, b, l, a); }
static int HubName(void) { WCHAR b[40]; ULONG a; return Name(b, sizeof(b), &a) == STATUS_SUCCESS && a == 32 && !memcmp(b, HubText, 32) && NamesFreed == 1; }
static int HubNameShort(void) { WCHAR b[4] = {9, 9, 9, 9}; ULONG a; Name(b, sizeof(b), &a); return a == 32 && !b[0] && b[1] == 9 && NamesFreed == 1; }
static int HubNameNone(void) { WCHAR b[4] = {9, 9, 9, 9}; ULONG a = 99; NameStatus = STATUS_UNSUCCESSFUL; return Name(b, sizeof(b), &a) == NameStatus && !a && b[0] == 9 && !NamesFreed; }
static int HubNameNoMemory(void) { WCHAR b[4] = {9, 9, 9, 9}; ULONG a = 99; NameStatus = STATUS_INSUFFICIENT_RESOURCES; return Name(b, sizeof(b), &a) == NameStatus && !a && b[0] == 9 && !NamesFreed; }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    int Status = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        static MINIPORT_INTERFACE Interface;
        Extension.MiniPortInterface = &Interface;
        Extension.Aux.TransportRegistrationList.Flink = Extension.Aux.TransportRegistrationList.Blink = &Extension.Aux.TransportRegistrationList;
        _exit(Test() ? 0 : 1);
    }
    Status = WaitForCase(Child);
    Cases++;
    if (!Status) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Status) || WEXITSTATUS(Status) > 1 ? " (uses memory that is not its own)" : "");
}
int main(void)
{
    Case("notification: change", Change);
    Case("notification: one is waiting already", Busy);
    Case("notification: unknown registration", Unknown);
    Case("notification: cancelled", Cancelled);
    Case("notification: unregistered", Unregistered);
    Case("notification: change while it is stored", ChangeMeanwhile);
    Case("notification: unregistered while it is stored", UnregisterMeanwhile);
    Case("notification: cancelled while it is stored", CancelMeanwhile);
    Case("notification: unregistered while it is cancelled", CancelAndUnregister);
    Case("device ID", DeviceId);
    Case("hardware IDs", HardwareIds);
    Case("other IDs", OtherIds);
    Case("device ID without memory", DeviceIdNoMemory);
    Case("hardware IDs without memory", HardwareIdsNoMemory);
    Case("registry value", RegistryValue);
    Case("registry value that is missing", RegistryMissing);
    Case("registry value without memory", RegistryNoMemory);
    Case("name of the root hub", HubName);
    Case("name of the root hub, short buffer", HubNameShort);
    Case("root hub without a name", HubNameNone);
    Case("name of the root hub without memory", HubNameNoMemory);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'drivers/usb/usbport'


def read(name):
    return (folder / name).read_text(errors='replace').replace('\r\n', '\n')


def function(source, name):
    found = re.search(r'(?m)^(NTSTATUS|VOID)\n(?:(?:NTAPI|USB_BUSIFFN)\n)?(' + name + r'\([^;{]*?\)\s*\{.*?^\}\n)', source, re.S)
    return 'static ' + found.group(1) + ' ' + found.group(2)


def between(source, start, end):
    start = source.index(start)
    return source[start:source.index(end, start)]


ioctl, pnp = read('ioctl.c'), read('pnp.c')
code = [PREFIX, between(read('usbport.h'), 'typedef struct _USBPORT_TRANSPORT_REGISTRATION', 'typedef struct _USBPORT_TIMESYNC_CONTEXT')]
code += [function(ioctl, 'USBPORT_' + n) for n in ('CompleteTransportNotificationIrp', 'SignalTransportChange', 'CancelTransportNotificationIrp')]
code += ['static NTSTATUS Control(PUSBPORT_DEVICE_EXTENSION FdoExtension, PIRP Irp)\n{\n    PIO_STACK_LOCATION IoStack = &Irp->Stack; NTSTATUS Status; ULONG_PTR Information;\n'
         '    switch (IoStack->Parameters.DeviceIoControl.IoControlCode)\n    {\n',
         between(ioctl, '        case IOCTL_USB_NOTIFY_ON_TRANSPORT_CHARACTERISTICS_CHANGE:', '        case IOCTL_USB_GET_DEVICE_CHARACTERISTICS:'), '    }\n    return Status;\n}']
code += ['static NTSTATUS QueryId(PDEVICE_OBJECT FdoDevice, PUSBPORT_DEVICE_EXTENSION FdoExtension, PIRP Irp)\n{\n    PIO_STACK_LOCATION IoStack = &Irp->Stack; NTSTATUS Status;\n'
         '    switch (IRP_MN_QUERY_ID)\n    {\n',
         re.sub(r'(?<!\w)L"', 'u"', between(pnp, '        case IRP_MN_QUERY_ID:\n        {', '        case IRP_MN_QUERY_PNP_DEVICE_STATE:')), '    }\n    return Status;\n}']
code += [function(read('usbport.c'), 'USBPORT_GetRegistryKeyValueFullInfo'), function(read('iface.c'), 'USBHI_GetRootHubSymbolicName'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
