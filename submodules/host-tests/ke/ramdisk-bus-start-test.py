# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the RAM disk bus starts once and announces its own interface
# COPYRIGHT:   Copyright 2026 LiberNT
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
#define IN
#define NTAPI
#define TRUE 1
#define FALSE 0
#define VOID void
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
typedef int32_t NTSTATUS, LONG;
typedef uint32_t ULONG;
typedef uint16_t USHORT, WCHAR;
typedef unsigned char UCHAR, BOOLEAN;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct LIST { struct LIST *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Set; } KEVENT, *PKEVENT;
typedef struct { int Held; } FAST_MUTEX;
typedef struct { int Count; } IO_REMOVE_LOCK;
typedef struct { int Data; } GUID;
typedef int DEVICE_INSTALL_STATE;
typedef struct DEVICE { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct IRP IRP, *PIRP;
typedef NTSTATUS ROUTINE(PDEVICE_OBJECT, PIRP, PVOID);
typedef struct { UCHAR MinorFunction; ROUTINE *Routine; PVOID Context; union { struct { int Type; } QueryDeviceRelations; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
struct IRP { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; int At; IO_STACK_LOCATION Stack[4]; };
typedef enum { RamdiskBus, RamdiskDrive } RAMDISK_DEVICE_TYPE;
typedef enum { RamdiskStateUninitialized, RamdiskStateStarted, RamdiskStatePaused, RamdiskStateStopped, RamdiskStateRemoved, RamdiskStateBusRemoved } RAMDISK_DEVICE_STATE;
typedef struct EXTENSION
{
    RAMDISK_DEVICE_TYPE Type;
    RAMDISK_DEVICE_STATE State;
    PDEVICE_OBJECT DeviceObject, PhysicalDeviceObject, AttachedDevice;
    IO_REMOVE_LOCK RemoveLock;
    UNICODE_STRING DriveDeviceName, BusDeviceName;
    FAST_MUTEX DiskListLock;
    LIST_ENTRY DiskList;
    ULONG DiskType;
    struct { int NoDriveLetter; } DiskOptions;
} RAMDISK_BUS_EXTENSION, *PRAMDISK_BUS_EXTENSION, RAMDISK_DRIVE_EXTENSION, *PRAMDISK_DRIVE_EXTENSION;
enum { IRP_MN_START_DEVICE, IRP_MN_QUERY_REMOVE_DEVICE, IRP_MN_REMOVE_DEVICE, IRP_MN_CANCEL_REMOVE_DEVICE, IRP_MN_STOP_DEVICE,
       IRP_MN_QUERY_STOP_DEVICE, IRP_MN_CANCEL_STOP_DEVICE, IRP_MN_QUERY_DEVICE_RELATIONS, IRP_MN_QUERY_INTERFACE, IRP_MN_QUERY_CAPABILITIES,
       IRP_MN_QUERY_RESOURCES, IRP_MN_QUERY_RESOURCE_REQUIREMENTS, IRP_MN_QUERY_DEVICE_TEXT, IRP_MN_FILTER_RESOURCE_REQUIREMENTS,
       IRP_MN_READ_CONFIG = 15, IRP_MN_WRITE_CONFIG, IRP_MN_EJECT, IRP_MN_SET_LOCK, IRP_MN_QUERY_ID, IRP_MN_QUERY_PNP_DEVICE_STATE,
       IRP_MN_QUERY_BUS_INFORMATION, IRP_MN_DEVICE_USAGE_NOTIFICATION, IRP_MN_SURPRISE_REMOVAL };
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xC000000E)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_OBJECT_NAME_EXISTS ((NTSTATUS)0x40000000)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define RAMDISK_BOOT_DISK 2
#define RAMDISK_REGISTRY_DISK 1
#define NotificationEvent 0
#define Executive 0
#define KernelMode 0
#define IO_NO_INCREMENT 0
#define DevicePropertyInstallState 1
#define InstallStateInstalled 0
static GUID GUID_DEVINTERFACE_VOLUME, RamdiskDiskInterface;
static PDEVICE_OBJECT RamdiskBusFdo;
static int Sent, Completed, Detached, Deleted, Enabled, Disabled, Stuck, Known;
static NTSTATUS Answer, Ended;
static int Late;
static PIRP Waiting;
static DEVICE_OBJECT Lower;
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack[(i)->At])
#define KeInitializeEvent(e, t, s) ((e)->Set = (s))
#define KeSetEvent(e, n, w) ((e)->Set = 1)
#define IsListEmpty(h) ((h)->Flink == (h))
#define KeEnterCriticalRegion() ((void)0)
#define KeLeaveCriticalRegion() ((void)0)
#define ExAcquireFastMutex(m) ((m)->Held = 1)
#define ExReleaseFastMutex(m) ((m)->Held = 0)
#define ExFreePool(p) free(p)
#define IoAcquireRemoveLock(l, t) ((l)->Count++, STATUS_SUCCESS)
#define IoReleaseRemoveLock(l, t) ((void)(l)->Count--)
#define IoReleaseRemoveLockAndWait(l, t) ((void)(l)->Count--)
#define IoDetachDevice(d) ((void)(d), Detached++)
#define IoDeleteDevice(d) ((void)(d), Deleted++)
static void RtlFreeUnicodeString(PUNICODE_STRING s) { free(s->Buffer); memset(s, 0, sizeof(*s)); }
static void IoCopyCurrentIrpStackLocationToNext(PIRP i) { i->Stack[i->At - 1] = i->Stack[i->At]; i->Stack[i->At - 1].Routine = NULL; }
static void IoSkipCurrentIrpStackLocation(PIRP i) { i->At++; }
static void IoSetCompletionRoutine(PIRP i, ROUTINE *r, PVOID c, BOOLEAN s, BOOLEAN e, BOOLEAN n) { (void)s; (void)e; (void)n; i->Stack[i->At - 1].Routine = r; i->Stack[i->At - 1].Context = c; }
static void IoCompleteRequest(PIRP i, int b)
{
    (void)b;
    while (i->At < 3)
    {
        IO_STACK_LOCATION *s = &i->Stack[i->At++];
        if (s->Routine && s->Routine(NULL, i, s->Context) == STATUS_MORE_PROCESSING_REQUIRED) return;
    }
    Completed++;
    Ended = i->IoStatus.Status;
}
static NTSTATUS IoCallDriver(PDEVICE_OBJECT d, PIRP i)
{
    if (d != &Lower) abort();
    i->At--;
    Sent++;
    i->IoStatus.Status = Sent == 1 ? Answer : STATUS_SUCCESS;
    if (Late) { Late = 0; Waiting = i; return STATUS_PENDING; }
    NTSTATUS s = i->IoStatus.Status;
    IoCompleteRequest(i, 0);
    return s;
}
static void KeWaitForSingleObject(PKEVENT e, int a, int b, int c, void *t)
{
    (void)a; (void)b; (void)c; (void)t;
    if (Waiting) { PIRP i = Waiting; Waiting = NULL; IoCompleteRequest(i, 0); }
    if (!e->Set) Stuck++;
}
static const WCHAR BusName[] = { 'B', 'u', 's' };
static NTSTATUS IoSetDeviceInterfaceState(PUNICODE_STRING n, BOOLEAN on)
{
    if (!Known || n->Length != sizeof(BusName) || memcmp(n->Buffer, BusName, sizeof(BusName))) return on ? STATUS_OBJECT_NAME_NOT_FOUND : STATUS_SUCCESS;
    if (on) Enabled++; else Disabled++;
    return STATUS_SUCCESS;
}
static NTSTATUS IoRegisterDeviceInterface(PDEVICE_OBJECT d, const GUID *g, PVOID r, PUNICODE_STRING n) { (void)d; (void)g; (void)r; (void)n; return STATUS_UNSUCCESSFUL; }
static NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT d, int p, ULONG n, PVOID b, ULONG *r) { (void)d; (void)p; (void)n; (void)b; (void)r; return STATUS_UNSUCCESSFUL; }
#define Unused(i) (abort(), (i) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL)
#define RamdiskDeleteDiskDevice(d, i) ((void)(d), Unused(i))
#define RamdiskQueryId(d, i) ((void)(d), Unused(i))
#define RamdiskQueryBusInformation(d, i) ((void)(d), Unused(i))
#define RamdiskQueryDeviceText(d, i) ((void)(d), Unused(i))
#define RamdiskQueryCapabilities(d, i) ((void)(d), Unused(i))
#define RamdiskQueryDeviceRelations(t, d, i) ((void)(t), (void)(d), Unused(i))
'''

HARNESS = r'''
static int Cases, Failures;
static RAMDISK_BUS_EXTENSION Bus;
static DEVICE_OBJECT Device = { &Bus };
static void Check(const char *What, int Good) { Cases++; if (!Good) { Failures++; printf("FAIL %s\n", What); } }
static NTSTATUS Send(UCHAR Minor)
{
    IRP Irp;

    memset(&Irp, 0, sizeof(Irp));
    Irp.At = 2;
    Irp.Stack[2].MinorFunction = Minor;
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Sent = Completed = Enabled = Disabled = 0;
    return RamdiskPnp(&Device, &Irp);
}
static void Fresh(void)
{
    if (Bus.BusDeviceName.Buffer) free(Bus.BusDeviceName.Buffer);
    memset(&Bus, 0, sizeof(Bus));
    Bus.DeviceObject = &Device;
    Bus.AttachedDevice = &Lower;
    Bus.DiskList.Flink = Bus.DiskList.Blink = &Bus.DiskList;
    Bus.BusDeviceName.Buffer = malloc(sizeof(BusName));
    memcpy(Bus.BusDeviceName.Buffer, BusName, sizeof(BusName));
    Bus.BusDeviceName.Length = Bus.BusDeviceName.MaximumLength = sizeof(BusName);
    Known = 1;
    Answer = STATUS_SUCCESS;
    Late = 0;
}
int main(void)
{
    NTSTATUS Status;

    for (int Later = 0; Later < 2; Later++)
    {
        Fresh();
        Late = Later;
        Status = Send(IRP_MN_START_DEVICE);
        Check("the lower driver is started once", Sent == 1);
        Check("the start is completed once, with success", Completed == 1 && Ended == STATUS_SUCCESS && Status == STATUS_SUCCESS);
        Check("the interface of the bus is enabled", Enabled == 1);
        Check("the bus counts as started", Bus.State == RamdiskStateStarted && Bus.RemoveLock.Count == 0 && !Stuck);

        Fresh();
        Late = Later;
        Answer = STATUS_UNSUCCESSFUL;
        Status = Send(IRP_MN_START_DEVICE);
        Check("a start that failed below is not tried again", Sent == 1);
        Check("a start that failed below is answered with that failure", Completed == 1 && Ended == STATUS_UNSUCCESSFUL && Status == STATUS_UNSUCCESSFUL);
        Check("a bus that did not start announces nothing", Enabled == 0 && Bus.State == RamdiskStateUninitialized && Bus.RemoveLock.Count == 0);
    }

    Fresh();
    Known = 0;
    Status = Send(IRP_MN_START_DEVICE);
    Check("the bus starts without its interface", Completed == 1 && Ended == STATUS_SUCCESS && Status == STATUS_SUCCESS && Bus.State == RamdiskStateStarted);

    Fresh();
    Send(IRP_MN_START_DEVICE);
    Status = Send(IRP_MN_STOP_DEVICE);
    Check("a stop is passed down once", Sent == 1 && Completed == 1 && Status == STATUS_SUCCESS && Bus.State == RamdiskStateStopped);
    Check("a stop disables the interface", Disabled == 1);
    Send(IRP_MN_START_DEVICE);
    Check("the next start enables it again", Enabled == 1);
    Status = Send(IRP_MN_SURPRISE_REMOVAL);
    Check("a surprise removal disables the interface", Disabled == 1 && Sent == 1 && Completed == 1);

    Fresh();
    Send(IRP_MN_START_DEVICE);
    Status = Send(IRP_MN_REMOVE_DEVICE);
    Check("a removal is passed down once", Sent == 1 && Completed == 1 && Status == STATUS_SUCCESS && Detached == 1 && Deleted == 1);
    Check("a removal disables the interface and frees its name", Disabled == 1 && Bus.BusDeviceName.Buffer == NULL);

    Fresh();
    Status = Send(IRP_MN_QUERY_PNP_DEVICE_STATE);
    Check("other requests are passed down once", Sent == 1 && Completed == 1 && Status == STATUS_SUCCESS && Bus.RemoveLock.Count == 0);

    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', required=True)
    parser.add_argument('--cc', required=True)
    args = parser.parse_args()
    source = (Path(args.root) / 'drivers/storage/class/ramdisk/ramdisk.c').read_text(encoding='latin-1')
    parts = []
    for name in ('RamdiskRemoveBusDevice', 'RamdiskIoCompletionRoutine', 'RamdiskPnp'):
        match = re.search(r'(?ms)^NTSTATUS\nNTAPI\n' + name + r'\(IN .*?^\}\n', source)
        if not match:
            raise SystemExit(name + ' was not found in ramdisk.c')
        parts.append(match.group(0))
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp) / 'test.c'
        binary = Path(temp) / 'test'
        path.write_text(PREFIX + '\n'.join(parts) + HARNESS, encoding='latin-1')
        subprocess.run([args.cc, '-std=gnu11', '-w', '-o', str(binary), str(path)], check=True)
        raise SystemExit(subprocess.run([str(binary)]).returncode)


main()
