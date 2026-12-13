# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Find SCSI adapters of which some cannot be started
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wchar.h>
#define IN
#define OUT
#define _In_
#define NTAPI
#define VOID void
#define CONST const
#define TRUE 1
#define FALSE 0
#define ASSERT(x) do { if (!(x)) Fail("an assertion does not hold: " #x); } while (0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNIMPLEMENTED ((void)0)
#define __debugbreak() Fail("the driver stops in the debugger")
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_REVISION_MISMATCH ((NTSTATUS)0xC0000059)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_ADAPTER_HARDWARE_ERROR ((NTSTATUS)0xC00000C2)
#define STATUS_INTERNAL_ERROR ((NTSTATUS)0xC00000E5)
#define ALIGN_UP(n, t) (((n) + sizeof(t) - 1) & ~(sizeof(t) - 1))
#define ALIGN_UP_POINTER(p, t) ((PVOID)ALIGN_UP((uintptr_t)(p), t))
#define BYTES_TO_PAGES(n) (((n) + 4095) / 4096)
#define SP_UNINITIALIZED_VALUE ((ULONG)~0)
#define TAG_SCSIPORT 0
#define SCSI_MAXIMUM_TARGETS_PER_BUS 128
#define SCSI_MAXIMUM_LOGICAL_UNITS 8
#define SCSI_PORT_DISCONNECT_ALLOWED 1
#define SCSI_PORT_NOTIFICATION_NEEDED 1
#define SRBEV_SCSI_ASYNC_NOTIFICATION 2
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory memcpy
#define RtlFreeUnicodeString(s) ((void)0)
#define RtlInitUnicodeString(s, b) ((s)->Buffer = (b))
#define RtlCopyUnicodeString(a, b) ((void)0)
#define _swprintf(...) ((void)0)
#define KeRaiseIrql(a, b) (*(b) = 0)
#define KeLowerIrql(a) ((void)(a))
#define IoStopTimer(d) ((void)0)
#define IoInitializeTimer(a, b, c) ((void)0)
#define IoInitializeDpcRequest(a, b) ((void)0)
#define KeInitializeTimer(a) ((void)0)
#define KeInitializeDpc(a, b, c) ((void)0)
#define KeInitializeSpinLock(a) ((void)0)
#define IoSetDeviceInterfaceState(a, b) STATUS_SUCCESS
#define IoDeleteSymbolicLink(a) ((void)0)
#define ZwDeleteKey(a) ((void)0)
#define ZwClose(a) ((void)0)
#define MmUnmapIoSpace(a, b) ((void)0)
#define HalFreeCommonBuffer(a, b, c, d, e) ((void)0)
#define SpiInitOpenKeys(a, b) ((b)->IsLegacyDriver = TRUE)
#define SpiGetPciConfigData(...) FALSE
#define ScsiPortDpcForIsr(...) ((void)0)
enum { PagedPool, NonPagedPool, FILE_DEVICE_CONTROLLER, FILE_DEVICE_SECURE_OPEN, DO_DIRECT_IO = 1, DO_DEVICE_INITIALIZING = 2, FILE_WORD_ALIGNMENT = 1, DISPATCH_LEVEL = 2 };
enum { IRP_MJ_CREATE, IRP_MJ_CLOSE, IRP_MJ_DEVICE_CONTROL, IRP_MJ_SCSI, IRP_MJ_PNP, IRP_MJ_POWER };
enum { SP_RETURN_NOT_FOUND, SP_RETURN_FOUND, SP_RETURN_ERROR };
enum { PCIBus = 5, MicroChannel = 3 };
typedef enum { LevelSensitive, Latched } KINTERRUPT_MODE;
typedef void *PVOID, *HANDLE;
typedef uint8_t BOOLEAN, UCHAR, UINT8, KIRQL;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef uint64_t KAFFINITY;
typedef size_t SIZE_T;
typedef int64_t INT64;
typedef wchar_t WCHAR;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { ULONG LowPart; } PHYSICAL_ADDRESS;
typedef struct { PHYSICAL_ADDRESS RangeStart; } ACCESS_RANGE, *PACCESS_RANGE;
typedef struct { struct { ULONG AsULONG; } u; } PCI_SLOT_NUMBER;
typedef struct { ULONG Count; } *PCM_RESOURCE_LIST;
typedef struct { ULONG ScsiPortCount; } CONFIGURATION_INFORMATION, *PCONFIGURATION_INFORMATION;
typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; struct _DEVICE_OBJECT *AttachedDevice; ULONG Flags, AlignmentRequirement; int Deleted; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PVOID AddDevice; } DRIVER_EXTENSION;
typedef struct { PVOID DriverUnload, DriverStartIo, MajorFunction[6]; DRIVER_EXTENSION *DriverExtension; } DRIVER_OBJECT, *PDRIVER_OBJECT;
typedef struct { ULONG Length, MaximumTransferLength, MaximumPhysicalPages, SupportedAsynchronousEvents, AlignmentMask; BOOLEAN TaggedQueuing, AdapterScansDown, AdapterUsesPio; } IO_SCSI_CAPABILITIES, *PIO_SCSI_CAPABILITIES;
typedef struct {
    ULONG SystemIoBusNumber, BusInterruptLevel, BusInterruptVector, BusInterruptLevel2, BusInterruptVector2, DmaChannel, NumberOfAccessRanges, SlotNumber, SrbExtensionSize, SpecificLuExtensionSize, MaximumTransferLength, NumberOfPhysicalBreaks, AlignmentMask;
    int AdapterInterfaceType; KINTERRUPT_MODE InterruptMode, InterruptMode2; ACCESS_RANGE (*AccessRanges)[];
    UCHAR NumberOfBuses, InitiatorBusId[8], MaximumNumberOfTargets; BOOLEAN Master, NeedPhysicalAddresses, CachesData, ReceiveEvent, TaggedQueuing, MultipleRequestPerLu, MapBuffers, AutoRequestSense, AdapterScansDown;
} PORT_CONFIGURATION_INFORMATION, *PPORT_CONFIGURATION_INFORMATION;
typedef BOOLEAN (*ROUTINE)(PVOID);
typedef struct _HW_INITIALIZATION_DATA {
    int AdapterInterfaceType; ROUTINE HwInitialize, HwStartIo, HwInterrupt, HwResetBus, HwDmaStarted;
    ULONG (*HwFindAdapter)(PVOID, PVOID, PVOID, PVOID, PPORT_CONFIGURATION_INFORMATION, BOOLEAN *);
    ULONG DeviceExtensionSize, SpecificLuExtensionSize, SrbExtensionSize, NumberOfAccessRanges; USHORT VendorIdLength, DeviceIdLength; PVOID VendorId, DeviceId;
} HW_INITIALIZATION_DATA;
typedef struct { LIST_ENTRY LunsListHead; UCHAR BusIdentifier; HANDLE RegistryMapKey; } SCSI_BUS_INFO, *PSCSI_BUS_INFO;
typedef struct { LIST_ENTRY Requests; } SCSI_REQUEST_BLOCK_INFO, *PSCSI_REQUEST_BLOCK_INFO;
typedef struct _MAPPED_ADDRESS { struct _MAPPED_ADDRESS *NextMappedAddress; PVOID MappedAddress; ULONG NumberOfBytes; } *PMAPPED_ADDRESS;
typedef struct { int Connected; } *PKINTERRUPT;
typedef int KSPIN_LOCK, KTIMER, KDPC;
typedef struct _SCSI_PORT_DEVICE_EXTENSION {
    struct { PDEVICE_OBJECT DeviceObject, LowerDevice; BOOLEAN IsFDO; } Common;
    ULONG Length, MiniPortExtensionSize, PortNumber, Flags, MaxTargetIds, MaxLunCount, LunExtensionSize, SrbExtensionSize, SrbDataCount, CommonBufferLength, InterruptLevel[2], IoAddress, RequestsNumber, InterruptCount;
    PPORT_CONFIGURATION_INFORMATION PortConfig; PSCSI_BUS_INFO Buses; PVOID NonCachedExtension, SrbExtensionBuffer, AdapterObject, MapRegisterBase; LONG ActiveRequestCounter, TimerCount; UCHAR NumberOfBuses; KSPIN_LOCK IrqLock, SpinLock;
    PKINTERRUPT Interrupt[2]; KTIMER MiniportTimer; KDPC MiniportTimerDpc; BOOLEAN Removing; PMAPPED_ADDRESS MappedAddressList; struct { ULONG Flags; } InterruptData; PSCSI_REQUEST_BLOCK_INFO SrbInfo, FreeSrbInfo; IO_SCSI_CAPABILITIES PortCapabilities;
    ROUTINE HwInitialize, HwStartIo, HwInterrupt, HwResetBus, HwDmaStarted; BOOLEAN MapBuffers, MapRegisters, CachesData, SupportsTaggedQueuing, SupportsAutoSense, MultipleReqsPerLun, ReceiveEvent, NeedSrbExtensionAlloc, NeedSrbDataAlloc, DeviceStarted;
    PHYSICAL_ADDRESS PhysicalAddress; UNICODE_STRING DeviceName, InterfaceName; _Alignas(8) UCHAR MiniPortDeviceExtension[8];
} SCSI_PORT_DEVICE_EXTENSION, *PSCSI_PORT_DEVICE_EXTENSION;
#define KeAcquireSpinLock(l, i) ((void)(l), (void)(*(i) = 0))
#define KeReleaseSpinLock(l, i) ((void)(l))
#define KeCancelTimer(t) ((void)(t))
#define KeFlushQueuedDpcs() ((void)0)

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static int Blocks, FailAllocation, Allocations, Interrupts, FailInterrupt, Connects, FailInitialize, Initialized, FailStart, FailBuffer, FailReport, Adapters = 1, Found, Scanned, Detected, Devices, TwoInterrupts;
static DEVICE_OBJECT Device[8], Pdo[8];
static CONFIGURATION_INFORMATION System;
static PVOID ExAllocatePoolWithTag(int Pool, SIZE_T Size, ULONG Tag)
{
    if (++Allocations == FailAllocation) return NULL;
    Blocks++;
    return memset(malloc(Size), 0xAA, Size);
}
static PVOID ExAllocatePoolZero(int Pool, SIZE_T Size, ULONG Tag) { PVOID Block = ExAllocatePoolWithTag(Pool, Size, Tag); return Block ? memset(Block, 0, Size) : NULL; }
static VOID ExFreePoolWithTag(PVOID Block, ULONG Tag) { Blocks--; free(Block); }
static VOID ExFreePool(PVOID Block) { ExFreePoolWithTag(Block, 0); }
static BOOLEAN RtlCreateUnicodeString(PUNICODE_STRING String, const WCHAR *Text) { return TRUE; }
static VOID InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static PCONFIGURATION_INFORMATION IoGetConfigurationInformation(void) { return &System; }
static NTSTATUS IoCreateDevice(PDRIVER_OBJECT Driver, ULONG Size, PUNICODE_STRING Name, ULONG Type, ULONG Characteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *Object)
{
    if (Devices == 8) Fail("the search for adapters does not end");
    *Object = &Device[Devices++];
    (*Object)->DeviceExtension = calloc(1, Size);
    return STATUS_SUCCESS;
}
static VOID IoDeleteDevice(PDEVICE_OBJECT Object)
{
    if (Object->Deleted++) Fail("a device is deleted twice");
    for (int n = 0; n < 8; n++) if (Pdo[n].AttachedDevice == Object) Fail("the device below still points to the deleted one");
    memset(Object->DeviceExtension, 0xDD, sizeof(SCSI_PORT_DEVICE_EXTENSION));
}
static PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT Source, PDEVICE_OBJECT Target) { Target->AttachedDevice = Source; return Target; }
static VOID IoDetachDevice(PDEVICE_OBJECT Target) { if (!Target->AttachedDevice) Fail("a device is detached that was not attached"); Target->AttachedDevice = NULL; }
static NTSTATUS IoReportDetectedDevice(PDRIVER_OBJECT Driver, int Type, ULONG Bus, ULONG Slot, PCM_RESOURCE_LIST List, PVOID Requirements, BOOLEAN Assigned, PDEVICE_OBJECT *Object) { *Object = &Pdo[Detected++]; return STATUS_SUCCESS; }
static PVOID IoGetDriverObjectExtension(PDRIVER_OBJECT Driver, PVOID Id) { return NULL; }
static NTSTATUS IoAllocateDriverObjectExtension(PDRIVER_OBJECT Driver, PVOID Id, ULONG Size, PVOID *Extension) { *Extension = calloc(1, Size); return STATUS_SUCCESS; }
static ULONG HalGetInterruptVector(int Type, ULONG Bus, ULONG Level, ULONG Vector, KIRQL *Irql, KAFFINITY *Affinity) { *Irql = 5; *Affinity = 1; return Vector; }
static BOOLEAN ScsiPortIsr(PVOID a) { return FALSE; }
static NTSTATUS IoConnectInterrupt(PKINTERRUPT *Interrupt, ROUTINE Isr, PVOID Context, KSPIN_LOCK *Lock, ULONG Vector, KIRQL Irql, KIRQL Synchronize, KINTERRUPT_MODE Mode, BOOLEAN Share, KAFFINITY Affinity, BOOLEAN Float)
{
    if (++Connects == FailInterrupt) return STATUS_INSUFFICIENT_RESOURCES;
    *Interrupt = calloc(1, sizeof(**Interrupt));
    Interrupts++;
    return STATUS_SUCCESS;
}
static VOID IoDisconnectInterrupt(PKINTERRUPT Interrupt) { Interrupts--; free(Interrupt); }
static BOOLEAN KeSynchronizeExecution(PKINTERRUPT Interrupt, ROUTINE Routine, PVOID Context) { if (!Interrupt) Fail("an interrupt is used that was not connected"); return Routine(Context); }
static NTSTATUS SpiCreatePortConfig(PSCSI_PORT_DEVICE_EXTENSION Extension, HW_INITIALIZATION_DATA *Data, PVOID Info, PPORT_CONFIGURATION_INFORMATION Config, BOOLEAN First)
{
    memset(Config, 0, sizeof(*Config));
    Config->DmaChannel = SP_UNINITIALIZED_VALUE;
    Config->BusInterruptLevel = Config->BusInterruptVector = 11;
    Config->BusInterruptLevel2 = TwoInterrupts ? 12 : 0;
    Config->NumberOfAccessRanges = 1;
    Config->NumberOfBuses = 2;
    Config->TaggedQueuing = Config->AutoRequestSense = TRUE;
    return STATUS_SUCCESS;
}
static PCM_RESOURCE_LIST SpiConfigToResource(PSCSI_PORT_DEVICE_EXTENSION Extension, PPORT_CONFIGURATION_INFORMATION Config) { PCM_RESOURCE_LIST List = malloc(sizeof(*List)); Blocks++; return List; }
static NTSTATUS SpiAllocateCommonBuffer(PSCSI_PORT_DEVICE_EXTENSION Extension, ULONG Size)
{
    if (FailBuffer) return STATUS_INSUFFICIENT_RESOURCES;
    Extension->SrbExtensionBuffer = malloc(64);
    Extension->CommonBufferLength = 64;
    Blocks++;
    return STATUS_SUCCESS;
}
static NTSTATUS FdoStartAdapter(PSCSI_PORT_DEVICE_EXTENSION Extension)
{
    if (FailStart) return STATUS_INSUFFICIENT_RESOURCES;
    Extension->DeviceStarted = TRUE;
    System.ScsiPortCount++;
    return STATUS_SUCCESS;
}
static VOID FdoScanAdapter(PSCSI_PORT_DEVICE_EXTENSION Extension)
{
    if (!Extension->Interrupt[0]) Fail("requests are sent to an adapter without its interrupt");
    if (!*(int *)Extension->MiniPortDeviceExtension) Fail("requests are sent to an adapter that could not be initialized");
    Scanned++;
}
static BOOLEAN ScsiPortUnload(void) { return 0; }
#define ScsiPortStartIo ScsiPortUnload
#define ScsiPortAddDevice ScsiPortUnload
#define ScsiPortCreateClose ScsiPortUnload
#define ScsiPortDeviceControl ScsiPortUnload
#define ScsiPortDispatchScsi ScsiPortUnload
#define ScsiPortDispatchPnp ScsiPortUnload
#define ScsiPortDispatchPower ScsiPortUnload
'''

MAIN = r'''
static BOOLEAN Initialize(PVOID Extension)
{
    if (++Initialized == FailInitialize) return FALSE;
    *(int *)Extension = 1;
    return TRUE;
}
static ULONG FindAdapter(PVOID Extension, PVOID Context, PVOID Bus, PVOID Argument, PPORT_CONFIGURATION_INFORMATION Config, BOOLEAN *Again)
{
    if (Found == Adapters) return SP_RETURN_ERROR;
    Found++;
    return SP_RETURN_FOUND;
}
/* Works: how many adapters work in the end */
static void Run(int Works)
{
    DRIVER_EXTENSION Extension = {0};
    DRIVER_OBJECT Driver = {.DriverExtension = &Extension};
    UNICODE_STRING Path = {4, 4, L"ab"};
    HW_INITIALIZATION_DATA Data = {1, Initialize, ScsiPortIsr, ScsiPortIsr, ScsiPortIsr, NULL, FindAdapter, 8, 8, 8, 1};
    int Left = 0, Attached = 0;
    NTSTATUS Status = ScsiPortInitialize(&Driver, &Path, &Data, NULL);
    if (NT_SUCCESS(Status) != (Works != 0)) Fail("the status is wrong");
    for (int n = 0; n < 8; n++)
    {
        Attached += Pdo[n].AttachedDevice != NULL;
        Left += n < Devices && !Device[n].Deleted;
    }
    if (Left != Works) Fail("a device is left that has no adapter, or one is missing");
    if (Attached != Works) Fail("a device is attached that has no adapter, or one is not attached");
    if (Scanned != Works || System.ScsiPortCount != Works) Fail("the number of adapters is wrong");
    if (Interrupts != Works * (1 + TwoInterrupts)) Fail("an interrupt is left connected, or one is missing");
    /* The path in the driver extension, and for each adapter its configuration, buses, common buffer and requests */
    if (Blocks != 1 + 4 * Works) Fail("memory is left behind");
}
static void One(void) { Run(1); }
static void Two(void) { Adapters = 2; TwoInterrupts = 1; Run(2); }
static void None(void) { Adapters = 0; Run(0); }
static void NotInitialized(void) { FailInitialize = 1; Run(0); }
static void NoInterrupt(void) { FailInterrupt = 1; Run(0); }
static void NoSecondInterrupt(void) { TwoInterrupts = 1; FailInterrupt = 2; Run(0); }
static void FirstFails(void) { Adapters = 2; FailInitialize = 1; Run(1); }
static void SecondFails(void) { Adapters = 2; FailInitialize = 2; Run(1); }
static void FirstInterrupt(void) { Adapters = 3; FailInterrupt = 1; Run(2); }
/* Path, access ranges and configuration come first */
static void NoBuses(void) { FailAllocation = 4; Run(0); }
static void NoRequests(void) { FailAllocation = 5; Run(0); }
static void NoBuffer(void) { FailBuffer = 1; Run(0); }
static void NotStarted(void) { FailStart = 1; Run(0); }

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
static void Case(const char *What, void (*Test)(void))
{
    int Result;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        Test();
        _exit(0);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}
int main(void)
{
    Case("one adapter", One);
    Case("two adapters with two interrupts each", Two);
    Case("no adapter", None);
    Case("adapter that does not initialize", NotInitialized);
    Case("adapter without its interrupt", NoInterrupt);
    Case("adapter without its second interrupt", NoSecondInterrupt);
    Case("first of two adapters does not initialize", FirstFails);
    Case("second of two adapters does not initialize", SecondFails);
    Case("first of three adapters without its interrupt", FirstInterrupt);
    Case("no memory for the buses", NoBuses);
    Case("no memory for the requests", NoRequests);
    Case("no common buffer", NoBuffer);
    Case("adapter that does not start", NotStarted);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
header, adapter, port = ((options.root / 'drivers/storage/port/scsiport' / name).read_text(errors='replace').replace('\r\n', '\n') for name in ('scsiport.h', 'fdo.c', 'scsiport.c'))


def structure(name):
    return re.search(r'(?m)^typedef struct _' + name + r'\n\{.*?^\}[^;]*;\n', header, re.S).group(0)


def function(source, result, name):
    return 'static ' + result + ' ' + re.search(r'(?m)^(?:ULONG NTAPI\n)?(' + name + r'\([^;{]*?\)\s*\{.*?^\}\n)', source, re.S).group(1)


code = [PREFIX, structure('CONFIGURATION_INFO'), structure('SCSIPORT_DRIVER_EXTENSION'), function(adapter, 'NTSTATUS', 'FdoCallHWInitialize'),
        function(adapter, 'NTSTATUS', 'FdoRemoveAdapter'), function(port, 'ULONG', 'ScsiPortInitialize'), MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
