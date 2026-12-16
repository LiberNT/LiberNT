# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the mount manager and the RAM disk driver stay inside the requests they are given
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

# Every request and every allocation ends at a page that cannot be touched
PREFIX = r'''
#include <errno.h>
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
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define DbgPrintEx(...) ((void)0)
#define MAXSHORT 0x7fff
#define UNICODE_NULL ((WCHAR)0)
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define RTL_CONSTANT_STRING(s) {sizeof(s) - sizeof(WCHAR), sizeof(s), (PWSTR)(s)}
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define MAX(a, b) ((a > b) ? a : b)
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT, WCHAR, *PWSTR, *PWCHAR;
typedef unsigned int ULONG, *PULONG;
typedef int NTSTATUS, LONG;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { ULONG Data[4]; } GUID;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
typedef struct { struct { struct { ULONG InputBufferLength, OutputBufferLength; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { PVOID SystemBuffer; } AssociatedIrp; struct { ULONG_PTR Information; } IoStatus; IO_STACK_LOCATION Stack; } IRP, *PIRP;
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
static void *Guarded(size_t Size)
{
    size_t Page = getpagesize(), Pages = (Size + Page - 1) / Page * Page;
    char *p = mmap(NULL, Pages + Page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED || mprotect(p + Pages, Page, PROT_NONE)) exit(3);
    memset(p, 0xEE, Pages);
    return p + Pages - Size;
}
#define AllocatePool(Size) Guarded(Size)
#define FreePool(p) ((void)(p))
static BOOLEAN RtlPrefixUnicodeString(const UNICODE_STRING *a, const UNICODE_STRING *b, BOOLEAN i)
{
    return a->Length <= b->Length && !memcmp(a->Buffer, b->Buffer, a->Length);
}
'''

MOUNTMGR = r'''
#define PsGetCurrentThread() NULL
#define PsGetThreadHardErrorsAreDisabled(t) FALSE
#define PsSetThreadHardErrorsAreDisabled(t, v) ((void)0)
#define IoCreateSymbolicLink(n, d) (Made = *(n), STATUS_SUCCESS)
#define GlobalDeleteSymbolicLink(n) STATUS_SUCCESS
#define DeleteSymbolicLinkNameFromMemory(...) ((void)0)
#define RtlDeleteRegistryValue(...) ((void)0)
#define MountMgrNotifyNameChange(...) ((void)0)
#define MountMgrNotify(d) ((void)0)
#define CreateNoDriveLetterEntry(u) ((void)0)
typedef struct { int Dummy; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
typedef struct { LIST_ENTRY SymbolicLinksListHead, ReplicatedUniqueIdsListHead, AssociatedDevicesHead; UNICODE_STRING SymbolicName; BOOLEAN ManuallyRegistered; PDEVICE_EXTENSION DeviceExtension; } DEVICE_INFORMATION, *PDEVICE_INFORMATION;
static UNICODE_STRING DosDevices = RTL_CONSTANT_STRING(u"\\DosDevices\\");
static UNICODE_STRING DosGlobal = RTL_CONSTANT_STRING(u"\\GLOBAL??\\");
static UNICODE_STRING Global = RTL_CONSTANT_STRING(u"\\??\\");
static UNICODE_STRING Made, Asked;
static UCHAR AskedId[16], Deleted[16];
static USHORT AskedIdLength, DeletedLength;
static DEVICE_EXTENSION Extension;
static NTSTATUS GlobalCreateSymbolicLink(PUNICODE_STRING DosName, PUNICODE_STRING DeviceName);
/* The worker finds the device first; what matters here is the link it then makes */
static NTSTATUS MountMgrCreatePointWorker(PDEVICE_EXTENSION e, PUNICODE_STRING Link, PUNICODE_STRING Device) { return GlobalCreateSymbolicLink(Link, Device); }
static NTSTATUS QueryPointsFromSymbolicLinkName(PDEVICE_EXTENSION e, PUNICODE_STRING Name, PIRP Irp) { Asked = *Name; return STATUS_SUCCESS; }
static NTSTATUS QueryPointsFromMemory(PDEVICE_EXTENSION e, PIRP Irp, PMOUNTDEV_UNIQUE_ID Id, PUNICODE_STRING Name)
{
    static const UCHAR Bytes[6] = {0x34, 0x02, 3, 4, 5, 6};
    PMOUNTMGR_MOUNT_POINTS Out = Irp->AssociatedIrp.SystemBuffer;
    if (Name) Asked = *Name;
    if (Id) { AskedIdLength = Id->UniqueIdLength; memcpy(AskedId, Id->UniqueId, sizeof(AskedId) < AskedIdLength ? sizeof(AskedId) : AskedIdLength); }
    if (Id || Name) return STATUS_SUCCESS;
    /* One point whose identifier starts with bytes that make a large number */
    memset(Out, 0, sizeof(*Out) + 64);
    Out->NumberOfMountPoints = 1;
    Out->MountPoints[0].UniqueIdOffset = sizeof(*Out);
    Out->MountPoints[0].UniqueIdLength = sizeof(Bytes);
    memcpy(Out + 1, Bytes, sizeof(Bytes));
    Out->MountPoints[0].SymbolicLinkNameOffset = sizeof(*Out) + 8;
    Out->MountPoints[0].SymbolicLinkNameLength = 4;
    return STATUS_SUCCESS;
}
static void DeleteNoDriveLetterEntry(PMOUNTDEV_UNIQUE_ID Id) { DeletedLength = Id->UniqueIdLength; memcpy(Deleted, Id->UniqueId, 6); }
'''

RAMDISK = r'''
#define STATUS_PASSED 0
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PVOID PhysicalDeviceObject; } RAMDISK_BUS_EXTENSION, *PRAMDISK_BUS_EXTENSION;
typedef struct { int Dummy; } RAMDISK_DRIVE_EXTENSION, *PRAMDISK_DRIVE_EXTENSION;
static PVOID KeLoaderBlock;
static BOOLEAN ExportBootDiskAsCd, IsWinPEBoot;
static int Created;
#define RamdiskCreateDiskDevice(...) (Created++, STATUS_SUCCESS)
#define IoInvalidateDeviceRelations(...) ((void)0)
'''

MAIN = r'''
static IRP Irp;
static void *Request(const void *Header, size_t HeaderSize, size_t Size)
{
    void *p = Guarded(Size);
    memset(p, 'a', Size);
    memcpy(p, Header, HeaderSize);
    Irp.AssociatedIrp.SystemBuffer = p;
    Irp.Stack.Parameters.DeviceIoControl.InputBufferLength = Size;
    Irp.Stack.Parameters.DeviceIoControl.OutputBufferLength = 4096;
    return p;
}
static int Link(const WCHAR *Prefix, USHORT Length)
{
    MOUNTMGR_CREATE_POINT_INPUT h = {sizeof(h), Length, 0, 8};
    char *p = Request(&h, sizeof(h), 0x10000 + 64);
    memcpy(p + sizeof(h), Prefix, 8);
    return MountMgrCreatePoint(&Extension, &Irp);
}
static int CreateShort(void)
{
    MOUNTMGR_CREATE_POINT_INPUT h = {sizeof(h), 12, 0, 8};
    char *p = Request(&h, sizeof(h), sizeof(h) + 12);
    memcpy(p + sizeof(h), u"\\??\\C:", 12);
    return MountMgrCreatePoint(&Extension, &Irp) == STATUS_SUCCESS && Made.Length == 24 && !memcmp(Made.Buffer, u"\\GLOBAL??\\C:", 26);
}
static int CreateLongest(void) { return Link(u"\\??\\", 0x7ffe) == STATUS_SUCCESS && Made.Length == 0x7ffe + 12; }
static int CreateGrows(void) { return Link(u"\\??\\", 0xfff4) == STATUS_INVALID_PARAMETER; }
static int CreateEnds(void) { return Link(u"\\??\\", 0xfff2) == STATUS_INVALID_PARAMETER; }
static int CreateOdd(void) { return Link(u"\\??\\", 13) == STATUS_INVALID_PARAMETER; }

static NTSTATUS Arrive(USHORT Length)
{
    Request(&Length, sizeof(Length), sizeof(MOUNTMGR_TARGET_NAME) + Length);
    return MountMgrVolumeArrivalNotification(&Extension, &Irp);
}
static int ArriveShort(void) { return Arrive(20) == STATUS_SUCCESS && Arrived && Arrived->SymbolicName.Length == 20 && !Arrived->SymbolicName.Buffer[10]; }
static int ArriveLongest(void) { return Arrive(0x7ffe) == STATUS_SUCCESS && Arrived; }
static int ArriveWraps(void) { return Arrive(0xfffe) == STATUS_INVALID_PARAMETER && !Arrived; }
static int ArriveWrapsOdd(void) { return Arrive(0xffff) == STATUS_INVALID_PARAMETER && !Arrived; }

/* Which: 0 symbolic link, 1 unique identifier, 2 device name */
static NTSTATUS Query(int Which, ULONG Offset, USHORT Length, ULONG Extra)
{
    MOUNTMGR_MOUNT_POINT h;
    memset(&h, 0, sizeof(h));
    if (Which == 0) h.SymbolicLinkNameOffset = Offset, h.SymbolicLinkNameLength = Length;
    if (Which == 1) h.UniqueIdOffset = Offset, h.UniqueIdLength = Length;
    if (Which == 2) h.DeviceNameOffset = Offset, h.DeviceNameLength = Length;
    Request(&h, sizeof(h), sizeof(h) + Extra);
    return MountMgrQueryPoints(&Extension, &Irp);
}
#define H ((ULONG)sizeof(MOUNTMGR_MOUNT_POINT))
static int QueryInside(void)
{
    return Query(0, H, 8, 8) == STATUS_SUCCESS && Asked.Length == 8 && !memcmp(Asked.Buffer, "aaaaaaaa", 8) &&
           Query(1, H, 8, 8) == STATUS_SUCCESS && AskedIdLength == 8 && !memcmp(AskedId, "aaaaaaaa", 8) &&
           Query(2, H, 8, 8) == STATUS_SUCCESS && Asked.Length == 8;
}
static int Outside(int Which) { return Query(Which, H + 2, 8, 8) == STATUS_INVALID_PARAMETER; }
static int QueryLink(void) { return Outside(0); }
static int QueryId(void) { return Outside(1); }
static int QueryDevice(void) { return Outside(2); }
static int QueryFar(void) { return Query(1, 0x100000, 8, 8) == STATUS_INVALID_PARAMETER; }
static int QueryWraps(void) { return Query(2, 0xfffffffe, 8, 8) == STATUS_INVALID_PARAMETER; }

static int DeleteAll(void)
{
    MOUNTMGR_MOUNT_POINT h;
    memset(&h, 0, sizeof(h));
    Request(&h, sizeof(h), 4096);
    return MountMgrDeletePoints(&Extension, &Irp) == STATUS_SUCCESS && DeletedLength == 6 && !memcmp(Deleted, "\x34\x02\x03\x04\x05\x06", 6);
}

static NTSTATUS Disk(ULONG Extra, int Ends)
{
    static RAMDISK_BUS_EXTENSION Bus;
    DEVICE_OBJECT Device = {&Bus};
    RAMDISK_CREATE_INPUT h;
    ULONG Size = sizeof(h) + Extra;
    memset(&h, 'a', sizeof(h));
    h.Version = sizeof(h);
    h.DiskType = RAMDISK_REGISTRY_DISK;
    memset(&h.Options, 0, sizeof(h.Options));
    char *p = Request(&h, sizeof(h), Size);
    if (Ends) memset(p + (Size & ~1u) - 2, 0, 2);
    return RamdiskCreateRamdisk(&Device, &Irp, FALSE);
}
static int DiskEnds(void) { return Disk(8, 1) == STATUS_SUCCESS && Created == 1; }
static int DiskOddEnds(void) { return Disk(9, 1) == STATUS_SUCCESS && Created == 1; }
static int DiskOpen(void) { return Disk(8, 0) == STATUS_INVALID_PARAMETER && !Created; }
static int DiskOddOpen(void) { return Disk(9, 0) == STATUS_INVALID_PARAMETER && !Created; }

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
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child) _exit(Test() ? 0 : 1);
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (leaves the memory)" : "");
}
int main(void)
{
    Case("mount point with a short name", CreateShort);
    Case("mount point with the longest name", CreateLongest);
    Case("mount point whose name grows past a USHORT", CreateGrows);
    Case("mount point whose terminator does not fit", CreateEnds);
    Case("mount point with an odd name", CreateOdd);
    Case("arrival with a short name", ArriveShort);
    Case("arrival with the longest name", ArriveLongest);
    Case("arrival whose terminator does not fit", ArriveWraps);
    Case("arrival with an odd name", ArriveWrapsOdd);
    Case("query inside the request", QueryInside);
    Case("query with a link outside the request", QueryLink);
    Case("query with an identifier outside the request", QueryId);
    Case("query with a device outside the request", QueryDevice);
    Case("query far outside the request", QueryFar);
    Case("query whose offset wraps", QueryWraps);
    Case("delete of all points of a volume", DeleteAll);
    Case("RAM disk file name that ends", DiskEnds);
    Case("RAM disk file name that ends in an odd request", DiskOddEnds);
    Case("RAM disk file name without an end", DiskOpen);
    Case("RAM disk file name without an end in an odd request", DiskOddOpen);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()


def read(path):
    return (options.root / path).read_text(errors='replace').replace('\r\n', '\n')


def function(source, name):
    return 'static NTSTATUS ' + re.search(r'(?m)^' + name + r'\([^;{]*?\)\s*\{.*?^\}\n', source, re.S).group(0)


def structure(header, name):
    return re.search(r'typedef struct _' + name + r'\s*\{.*?^\}\s*' + name + r'\b[^;]*;\n', header, re.M | re.S).group(0)


manager = 'drivers/storage/mountmgr/'
public, device_header, disk_header = read('sdk/include/ddk/mountmgr.h'), read('sdk/include/ddk/mountdev.h'), read('sdk/include/libernt/drivers/ntddrdsk.h')
types = [structure(public, name) for name in ('MOUNTMGR_CREATE_POINT_INPUT', 'MOUNTMGR_MOUNT_POINT', 'MOUNTMGR_MOUNT_POINTS', 'MOUNTMGR_TARGET_NAME')]
types.append(structure(device_header, 'MOUNTDEV_UNIQUE_ID'))
types.append('#define ANYSIZE_ARRAY 1\n' + '\n'.join(re.findall(r'(?m)^#define RAMDISK_\w+_DISK\s+\d', disk_header)) + '\n')
types += [structure(disk_header, 'RAMDISK_CREATE_OPTIONS'), structure(disk_header, 'RAMDISK_CREATE_INPUT')]
device, links = read(manager + 'device.c'), read(manager + 'symlink.c')
arrival = function(read(manager + 'mountmgr.c'), 'MountMgrMountedDeviceArrival')
# The part that copies the name; the rest queries the device
arrival = arrival[:arrival.index('    /* Query as much data as possible about device */')]
arrival = (arrival[:arrival.index('{')] + '{\n    PDEVICE_INFORMATION DeviceInformation;\n\n' + arrival[arrival.index('    /* New device = new structure'):]
           + '    Arrived = DeviceInformation;\n    return STATUS_SUCCESS;\n}\n')
drive_letter = 'static BOOLEAN ' + re.search(r'(?m)^IsDriveLetter\(.*?^\}\n', read(manager + 'mountmgr.c') + links, re.S).group(0)
code = [PREFIX, *types, MOUNTMGR, 'static PDEVICE_INFORMATION Arrived;\n', drive_letter,
        function(links, 'CreateStringWithGlobal'), function(links, 'GlobalCreateSymbolicLink'), arrival,
        *(function(device, name) for name in ('MountMgrCreatePoint', 'MountMgrVolumeArrivalNotification', 'MountMgrQueryPoints', 'MountMgrDeletePoints')),
        RAMDISK, function(read('drivers/storage/class/ramdisk/ramdisk.c'), 'RamdiskCreateRamdisk'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
