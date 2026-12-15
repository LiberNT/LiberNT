#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Check who may use the control codes of the video port, and what happens when a request fails
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
folder = pathlib.Path(args.root) / 'subsystems/win/win32k/drivers/videoprt'

PREFIX = r'''
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define TRUE 1
#define FALSE 0
#define IN
#define OUT
#define OPTIONAL
#define VOID void
#define NTAPI
#define _In_
#define _Out_
#define _Inout_
#define _Out_writes_bytes_(n)
#define ASSERT(x) ((void)0)
#define TRACE_(...) ((void)0)
#define INFO_(...) ((void)0)
#define WARN_(...) ((void)0)
#define ERR_(...) ((void)0)
#define DPRINT(...) ((void)0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NOT_IMPLEMENTED ((NTSTATUS)0xC0000002)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define NO_ERROR 0
#define ERROR_DEV_NOT_EXIST 55
#define MAXULONG 0xFFFFFFFFU
#define IRP_MJ_DEVICE_CONTROL 14
#define IRP_MJ_SHUTDOWN 16
#define IRP_MJ_PNP 27
#define IO_NO_INCREMENT 0
#define IO_VIDEO_INCREMENT 1
#define FILE_OPENED 1
#define PagedPool 1
#define TAG_VIDEO_PORT 1
#define NotificationEvent 0
#define Executive 0
#define KernelMode 0
#define UserMode 1
#define CTL(n) (0x230000 | ((n) << 2))
#define IOCTL_VIDEO_ENABLE_VDM CTL(0)
#define IOCTL_VIDEO_DISABLE_VDM CTL(1)
#define IOCTL_VIDEO_REGISTER_VDM CTL(2)
#define IOCTL_VIDEO_SET_OUTPUT_DEVICE_POWER_STATE CTL(3)
#define IOCTL_VIDEO_GET_OUTPUT_DEVICE_POWER_STATE CTL(4)
#define IOCTL_VIDEO_ENUM_MONITOR_PDO CTL(6)
#define IOCTL_VIDEO_INIT_WIN32K_CALLBACKS CTL(7)
#define IOCTL_VIDEO_IS_VGA_DEVICE CTL(9)
#define IOCTL_VIDEO_USE_DEVICE_IN_SESSION CTL(10)
#define IOCTL_VIDEO_PREPARE_FOR_EARECOVERY CTL(11)
#define IOCTL_VIDEO_SET_POWER_MANAGEMENT CTL(0x11b)
#define IOCTL_VIDEO_GET_POWER_MANAGEMENT CTL(0x11c)
#define IOCTL_VIDEO_QUERY_SUPPORTED_BRIGHTNESS CTL(0x125)
#define IOCTL_VIDEO_QUERY_DISPLAY_BRIGHTNESS CTL(0x126)
#define IOCTL_VIDEO_SET_DISPLAY_BRIGHTNESS CTL(0x127)
#define IOCTL_VIDEO_QUERY_CURRENT_MODE CTL(0x102)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef void *PVOID;
typedef unsigned char UCHAR, BOOLEAN, *PUCHAR;
typedef unsigned short USHORT, WCHAR, *PWSTR;
typedef int BOOL, NTSTATUS, LONG, *PLONG;
typedef unsigned int ULONG, VP_STATUS;
typedef uintptr_t ULONG_PTR, *PULONG_PTR, SIZE_T;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING;
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef struct { int Set; } KEVENT;
typedef struct { int Unused; } KPROCESS, *PKPROCESS;
typedef struct { int Unused; } VIDEO_POWER_MANAGEMENT, *PVIDEO_POWER_MANAGEMENT;
typedef struct { UCHAR MajorFunction, MinorFunction; struct { struct { ULONG OutputBufferLength, InputBufferLength, IoControlCode; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { IO_STATUS_BLOCK IoStatus; char RequestorMode; struct { PVOID SystemBuffer; } AssociatedIrp; IO_STACK_LOCATION Stack; int Completed; } IRP, *PIRP;
typedef struct _DRIVER_OBJECT *PDRIVER_OBJECT;
typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; int References, Deleted; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _DRIVER_OBJECT { PDEVICE_OBJECT DeviceObject; } DRIVER_OBJECT;
typedef enum { Internal, PCIBus = 5 } INTERFACE_TYPE;
typedef enum { LevelSensitive, Latched } KINTERRUPT_MODE;
typedef struct { ULONG Length, SystemIoBusNumber; INTERFACE_TYPE AdapterInterfaceType; ULONG BusInterruptLevel, BusInterruptVector; KINTERRUPT_MODE InterruptMode; PWSTR DriverRegistryPath; PVOID VideoPortGetProcAddress; SIZE_T SystemMemorySize; } VIDEO_PORT_CONFIG_INFO, *PVIDEO_PORT_CONFIG_INFO;
typedef struct { ULONG PageSize, NumberOfPhysicalPages; } SYSTEM_BASIC_INFORMATION;
#define SystemBasicInformation 0
typedef struct { struct { BOOLEAN (*HwInitialize)(PVOID); PVOID HwResetHw; ULONG HwDeviceExtensionSize; } InitializationData; UNICODE_STRING RegistryPath; } VIDEO_PORT_DRIVER_EXTENSION, *PVIDEO_PORT_DRIVER_EXTENSION;
typedef struct { struct { BOOLEAN Fdo; } Common; ULONG DeviceNumber, SessionId, DeviceOpened, NumberOfSecondaryDisplays, SystemIoBusNumber, SystemIoSlotNumber, InterruptLevel, InterruptVector; USHORT AdapterNumber; KINTERRUPT_MODE InterruptMode; INTERFACE_TYPE AdapterInterfaceType; PDEVICE_OBJECT PhysicalDeviceObject, NextDeviceObject; PVOID InterruptObject; PVIDEO_PORT_DRIVER_EXTENSION DriverExtension; UNICODE_STRING RegistryPath; LIST_ENTRY ChildDeviceList, HwResetListEntry; char MiniPortDeviceExtension[8]; } VIDEO_PORT_DEVICE_EXTENSION, *PVIDEO_PORT_DEVICE_EXTENSION;
typedef struct { BOOLEAN Present; PDEVICE_OBJECT PhysicalDeviceObject; LIST_ENTRY ListEntry; } VIDEO_PORT_CHILD_EXTENSION, *PVIDEO_PORT_CHILD_EXTENSION;
typedef struct { ULONG flag; PDEVICE_OBJECT pdo; ULONG HwID; } VIDEO_MONITOR_DEVICE, *PVIDEO_MONITOR_DEVICE;
typedef struct { PVOID Callout; BOOL bACPI; PDEVICE_OBJECT pPhysDeviceObject; ULONG DualviewFlags; } VIDEO_WIN32K_CALLBACKS, *PVIDEO_WIN32K_CALLBACKS;
typedef struct { ULONG bEnable, bSuccess; } VIDEO_DEVICE_SESSION_STATUS, *PVIDEO_DEVICE_SESSION_STATUS;

#define CHECK(c) do { if (!(c)) { printf("FAIL %s: %s\n", Title, #c); fflush(stdout); _exit(1); } } while (0)
static const char *Title = "";
static int Cases, Failures, Resets, Forwarded, AddressSpaceFails, AllocationFails, AdapterFails, NoHardware, Blocks;
static DRIVER_OBJECT Driver;
static VIDEO_PORT_DRIVER_EXTENSION DriverData;
static VIDEO_PORT_DEVICE_EXTENSION Extension, SecondExtension;
static DEVICE_OBJECT Device = { &Extension }, Second = { &SecondExtension }, Monitor, Top, Physical;
static KPROCESS Process;
static int ProcessReferences;
static PKPROCESS CsrProcess;
static PVOID Win32kCallout;
static LIST_ENTRY HwResetAdaptersList;
static int HwResetAdaptersLock;

static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Stack; }
static PIO_STACK_LOCATION IoGetNextIrpStackLocation(PIRP Irp) { return &Irp->Stack; }
static void IoCompleteRequest(PIRP Irp, int Boost) { CHECK(!Irp->Completed); Irp->Completed = 1; }
static PVOID ExAllocatePoolZero(int Type, SIZE_T Length, ULONG Tag) { Blocks++; return calloc(1, Length); }
static PVOID PsGetCurrentProcess(void) { return &Process; }
static ULONG PsGetCurrentProcessSessionId(void) { return 3; }
#define ObReferenceObject(x) Reference((x), 1)
#define ObDereferenceObject(x) Reference((x), -1)
static void Reference(PVOID Object, int Change)
{
    if (Object == &Process)
        ProcessReferences += Change;
    else
        ((PDEVICE_OBJECT)Object)->References += Change;
}
#define InterlockedIncrement(x) (++*(x))
#define InterlockedExchangePointer(p, v) Exchange((PVOID *)(p), (v))
static PVOID Exchange(PVOID *Place, PVOID Value) { PVOID Old = *Place; *Place = Value; return Old; }
static NTSTATUS IntInitializeVideoAddressSpace(void) { return AddressSpaceFails ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS; }
static void IntVideoPortInbvInitialize(void) { }
static NTSTATUS VideoPortEnumerateChildren(PVOID Data, PVOID Unused) { return STATUS_SUCCESS; }
static const char *IoctlName(ULONG Code) { return ""; }
static void IntVideoPortResetDisplayParametersEx(ULONG Columns, ULONG Rows, BOOLEAN Other) { Resets++; }
static NTSTATUS VpIoctlSetOutputDevicePowerState(PDEVICE_OBJECT Object, PVIDEO_POWER_MANAGEMENT Request, ULONG Length) { return STATUS_SUCCESS; }
static NTSTATUS VpIoctlGetOutputDevicePowerState(PDEVICE_OBJECT Object, PVIDEO_POWER_MANAGEMENT Request, ULONG Length, ULONG *Returned) { return STATUS_SUCCESS; }
static NTSTATUS VideoPortForwardDeviceControl(PDEVICE_OBJECT Object, PIRP Irp) { Forwarded++; return STATUS_SUCCESS; }

static PDEVICE_OBJECT IoGetAttachedDeviceReference(PDEVICE_OBJECT Object) { Top.References++; return &Top; }
static void KeInitializeEvent(KEVENT *Event, int Type, BOOLEAN State) { Event->Set = State; }
static void KeWaitForSingleObject(KEVENT *Event, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout) { }
static IRP PnpIrp;
static PIRP IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Object, PVOID Buffer, ULONG Length, PVOID Offset, KEVENT *Event, PIO_STATUS_BLOCK Status) { return AllocationFails ? NULL : &PnpIrp; }
static NTSTATUS IoCallDriver(PDEVICE_OBJECT Object, PIRP Irp) { CHECK(Object == &Top && Object->References == 1); return STATUS_SUCCESS; }
#define RtlMoveMemory memmove
#define RtlZeroMemory(d, n) memset((d), 0, (n))

static void IoDeleteDevice(PDEVICE_OBJECT Object) { CHECK(!Object->Deleted); Object->Deleted = 1; }
static void IoDetachDevice(PDEVICE_OBJECT Object) { }
static PVIDEO_PORT_DEVICE_EXTENSION VpGetPrimaryExtension(PVIDEO_PORT_DEVICE_EXTENSION Data) { return Data; }
static NTSTATUS IntVideoPortCreateAdapterDeviceObject(PDRIVER_OBJECT DriverObject, PVIDEO_PORT_DRIVER_EXTENSION Data, PDEVICE_OBJECT PhysicalDevice, USHORT Adapter, USHORT Display, PDEVICE_OBJECT *Object)
{
    SecondExtension.PhysicalDeviceObject = PhysicalDevice;
    SecondExtension.DriverExtension = Data;
    *Object = &Second;
    return STATUS_SUCCESS;
}
static NTSTATUS ZwQuerySystemInformation(int Class, PVOID Data, ULONG Length, ULONG *Returned) { return STATUS_UNSUCCESSFUL; }
static PVOID IntVideoPortGetProcAddress(PVOID Data, PUCHAR Name) { return NULL; }
static BOOLEAN IntIsUefiFbDriver(PDRIVER_OBJECT Object) { return FALSE; }
static BOOLEAN IntVideoPortHasEarlierVideoDevice(ULONG Number) { return FALSE; }
static NTSTATUS IntVideoPortEnumBuses(INTERFACE_TYPE Type, ULONG *Bus) { return STATUS_UNSUCCESSFUL; }
static VP_STATUS VpHwFindAdapter(PVIDEO_PORT_DRIVER_EXTENSION Data, PVIDEO_PORT_DEVICE_EXTENSION Object, PVIDEO_PORT_CONFIG_INFO Info, PUCHAR Again) { return AdapterFails ? ERROR_DEV_NOT_EXIST : NO_ERROR; }
static BOOLEAN IntVideoPortSetupInterrupt(PDEVICE_OBJECT Object, PVIDEO_PORT_DRIVER_EXTENSION Data, PVIDEO_PORT_CONFIG_INFO Info) { return TRUE; }
static BOOLEAN IntVideoPortSetupTimer(PDEVICE_OBJECT Object, PVIDEO_PORT_DRIVER_EXTENSION Data) { return TRUE; }
static void IoDisconnectInterrupt(PVOID Interrupt) { }
static void InitializeListHead(PLIST_ENTRY List) { List->Flink = List->Blink = List; }
static void ExInterlockedInsertTailList(PLIST_ENTRY List, PLIST_ENTRY Entry, int *Lock) { }
static NTSTATUS IoReportDetectedDevice(PDRIVER_OBJECT Object, INTERFACE_TYPE Type, ULONG Bus, ULONG Slot, PVOID List, PVOID Requirements, BOOLEAN Assigned, PDEVICE_OBJECT *Result) { return STATUS_SUCCESS; }
static void IntVideoPortRemoveDeviceMapLink(PVIDEO_PORT_DEVICE_EXTENSION Data) { }
static void RtlFreeUnicodeString(UNICODE_STRING *String) { }
NTSTATUS NTAPI IntVideoPortFindAdapter(PDRIVER_OBJECT DriverObject, PVIDEO_PORT_DRIVER_EXTENSION DriverExtension, PDEVICE_OBJECT DeviceObject);
'''

DRIVER = r'''
static BOOLEAN Hardware(PVOID Data) { return !NoHardware; }
static IRP Request;
static unsigned char Buffer[64];
static NTSTATUS Control(ULONG Code, int Mode, ULONG In, ULONG Out)
{
    Request.RequestorMode = Mode;
    Request.AssociatedIrp.SystemBuffer = In || Out ? Buffer : NULL;
    Request.Stack.MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Request.Stack.Parameters.DeviceIoControl.IoControlCode = Code;
    Request.Stack.Parameters.DeviceIoControl.InputBufferLength = In;
    Request.Stack.Parameters.DeviceIoControl.OutputBufferLength = Out;
    NTSTATUS Status = IntVideoPortDispatchDeviceControl(&Device, &Request);
    CHECK(Request.Completed && Request.IoStatus.Status == Status);
    return Status;
}
static BOOL Untouched(void)
{
    for (size_t n = 0; n < sizeof(Buffer); n++)
        if (Buffer[n] != 0xEE)
            return FALSE;
    return TRUE;
}

static void MonitorsGood(void)
{
    CHECK(Control(IOCTL_VIDEO_ENUM_MONITOR_PDO, KernelMode, 0, sizeof(PVOID)) == STATUS_SUCCESS);
    PVIDEO_MONITOR_DEVICE List = *(PVIDEO_MONITOR_DEVICE *)Buffer;
    CHECK(Request.IoStatus.Information == sizeof(PVOID) && List[0].pdo == &Monitor && !List[1].pdo && Monitor.References == 1);
}
static void MonitorsUser(void) { CHECK(Control(IOCTL_VIDEO_ENUM_MONITOR_PDO, UserMode, 0, sizeof(PVOID)) == STATUS_ACCESS_DENIED && !Blocks && !Monitor.References && Untouched()); }
static void MonitorsNoBuffer(void) { CHECK(Control(IOCTL_VIDEO_ENUM_MONITOR_PDO, KernelMode, 0, 0) == STATUS_BUFFER_TOO_SMALL && !Blocks && !Monitor.References); }
static void MonitorsShort(void) { CHECK(Control(IOCTL_VIDEO_ENUM_MONITOR_PDO, KernelMode, 0, 4) == STATUS_BUFFER_TOO_SMALL && !Blocks && !Monitor.References && Untouched()); }
static void CallbacksGood(void)
{
    ((PVIDEO_WIN32K_CALLBACKS)Buffer)->Callout = &Device;
    CHECK(Control(IOCTL_VIDEO_INIT_WIN32K_CALLBACKS, KernelMode, sizeof(VIDEO_WIN32K_CALLBACKS), sizeof(VIDEO_WIN32K_CALLBACKS)) == STATUS_SUCCESS);
    CHECK(Win32kCallout == &Device && ((PVIDEO_WIN32K_CALLBACKS)Buffer)->pPhysDeviceObject == &Physical);
}
static void CallbacksUser(void) { CHECK(Control(IOCTL_VIDEO_INIT_WIN32K_CALLBACKS, UserMode, sizeof(VIDEO_WIN32K_CALLBACKS), sizeof(VIDEO_WIN32K_CALLBACKS)) == STATUS_ACCESS_DENIED && !Win32kCallout && Untouched()); }
static void CallbacksShort(void) { CHECK(Control(IOCTL_VIDEO_INIT_WIN32K_CALLBACKS, KernelMode, 4, 4) == STATUS_BUFFER_TOO_SMALL && !Win32kCallout); }
static void SessionGood(void) { CHECK(Control(IOCTL_VIDEO_USE_DEVICE_IN_SESSION, KernelMode, sizeof(VIDEO_DEVICE_SESSION_STATUS), sizeof(VIDEO_DEVICE_SESSION_STATUS)) == STATUS_SUCCESS && Extension.SessionId == 3); }
static void SessionUser(void) { CHECK(Control(IOCTL_VIDEO_USE_DEVICE_IN_SESSION, UserMode, sizeof(VIDEO_DEVICE_SESSION_STATUS), sizeof(VIDEO_DEVICE_SESSION_STATUS)) == STATUS_ACCESS_DENIED && Extension.SessionId == -1 && Untouched()); }
static void RecoveryGood(void) { CHECK(Control(IOCTL_VIDEO_PREPARE_FOR_EARECOVERY, KernelMode, 0, 0) == STATUS_SUCCESS && Resets == 1); }
static void RecoveryUser(void) { CHECK(Control(IOCTL_VIDEO_PREPARE_FOR_EARECOVERY, UserMode, 0, 0) == STATUS_ACCESS_DENIED && !Resets); }
static void ModeUser(void) { CHECK(Control(IOCTL_VIDEO_QUERY_CURRENT_MODE, UserMode, 0, 64) == STATUS_SUCCESS && Forwarded == 1); }

static void OpenGood(void) { CHECK(IntVideoPortDispatchOpen(&Device, &Request) == STATUS_SUCCESS && Request.Completed && CsrProcess == &Process && ProcessReferences == 1 && Extension.DeviceOpened == 1); }
static void OpenNoHardware(void) { NoHardware = 1; CHECK(IntVideoPortDispatchOpen(&Device, &Request) == STATUS_UNSUCCESSFUL && Request.Completed && !Extension.DeviceOpened); }
static void OpenNoSpace(void)
{
    AddressSpaceFails = 1;
    CHECK(IntVideoPortDispatchOpen(&Device, &Request) == STATUS_UNSUCCESSFUL);
    CHECK(Request.Completed && Request.IoStatus.Status == STATUS_UNSUCCESSFUL && !CsrProcess && !ProcessReferences);
}

static void PnpGood(void) { IO_STATUS_BLOCK Block; CHECK(IopInitiatePnpIrp(&Device, &Block, 8, NULL) == STATUS_SUCCESS && !Top.References && PnpIrp.Stack.MinorFunction == 8); }
static void PnpNoMemory(void) { IO_STATUS_BLOCK Block; AllocationFails = 1; CHECK(IopInitiatePnpIrp(&Device, &Block, 8, NULL) == STATUS_INSUFFICIENT_RESOURCES && !Top.References); }

static void SecondGood(void) { CHECK(VpCreateSecondaryAdapter(&Driver, &DriverData, &Extension) == STATUS_SUCCESS && !Second.Deleted && Extension.NumberOfSecondaryDisplays == 1); }
static void SecondFails(void) { AdapterFails = 1; CHECK(VpCreateSecondaryAdapter(&Driver, &DriverData, &Extension) == STATUS_UNSUCCESSFUL && Second.Deleted && !Extension.NumberOfSecondaryDisplays); }

static void Run(const char *Name, void (*Case)(void))
{
    pid_t Child = fork();
    int Status;

    Cases++;
    if (!Child)
    {
        Title = Name;
        Case();
        _exit(0);
    }
    if (Child < 0 || waitpid(Child, &Status, 0) != Child)
    {
        printf("the case %s could not run\n", Name);
        exit(2);
    }
    if (!WIFEXITED(Status) || WEXITSTATUS(Status))
    {
        printf("FAIL %s\n", Name);
        Failures++;
    }
}

int main(void)
{
    static VIDEO_PORT_CHILD_EXTENSION Child = { TRUE, &Monitor };
    static VIDEO_PORT_CHILD_EXTENSION Gone = { FALSE, &Physical };

    setvbuf(stdout, NULL, _IONBF, 0);
    memset(Buffer, 0xEE, sizeof(Buffer));
    DriverData.InitializationData.HwInitialize = Hardware;
    Extension.DriverExtension = &DriverData;
    Extension.PhysicalDeviceObject = &Physical;
    Extension.SessionId = -1;
    Extension.ChildDeviceList.Flink = &Child.ListEntry;
    Child.ListEntry.Flink = &Gone.ListEntry;
    Gone.ListEntry.Flink = &Extension.ChildDeviceList;
CASES
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

CASES = '''monitors: good|MonitorsGood
monitors: from a program|MonitorsUser
monitors: no buffer|MonitorsNoBuffer
monitors: short buffer|MonitorsShort
callbacks: good|CallbacksGood
callbacks: from a program|CallbacksUser
callbacks: short buffer|CallbacksShort
session: good|SessionGood
session: from a program|SessionUser
recovery: good|RecoveryGood
recovery: from a program|RecoveryUser
other code: from a program|ModeUser
open: good|OpenGood
open: no hardware|OpenNoHardware
open: no address space|OpenNoSpace
plug and play request: good|PnpGood
plug and play request: no memory|PnpNoMemory
second adapter: good|SecondGood
second adapter: not found|SecondFails'''


def extract(name, pattern, optional=False):
    found = re.search(r'(?ms)^' + pattern + r'\(.*?^\}\n', (folder / name).read_text(encoding='latin-1'))
    if found is None and not optional:
        raise SystemExit(f'{name}: {pattern} not found')
    return found.group(0) if found else ''


parts = [PREFIX, extract('agp.c', r'NTSTATUS\nIopInitiatePnpIrp'),
         extract('videoprt.c', r'static\nNTSTATUS\nVpCreateSecondaryAdapter'),
         extract('videoprt.c', r'NTSTATUS\nNTAPI\nIntVideoPortFindAdapter'),
         extract('dispatch.c', r'NTSTATUS\nNTAPI\nIntVideoPortDispatchOpen'),
         extract('dispatch.c', r'static\nNTSTATUS\nVideoPortUseDeviceInSession'),
         extract('dispatch.c', r'static\nNTSTATUS\nVideoPortEnumMonitorPdo'),
         extract('dispatch.c', r'static\nNTSTATUS\nVideoPortInitWin32kCallbacks'),
         extract('dispatch.c', r'static\nBOOLEAN\nVpIsWin32kRequest', True),
         extract('dispatch.c', r'NTSTATUS\nNTAPI\nIntVideoPortDispatchDeviceControl'),
         DRIVER.replace('CASES\n', ''.join('    Run("%s", %s);\n' % tuple(line.split('|')) for line in CASES.split('\n')), 1)]

with tempfile.TemporaryDirectory(prefix='videoprt-requests-') as work:
    work = pathlib.Path(work)
    (work / 'test.c').write_text('\n'.join(parts), encoding='latin-1')
    subprocess.run([args.cc, '-std=gnu11', '-w', '-fshort-wchar', '-Werror=implicit-function-declaration',
                    str(work / 'test.c'), '-o', str(work / 'test')], check=True)
    raise SystemExit(subprocess.run([str(work / 'test')]).returncode)
