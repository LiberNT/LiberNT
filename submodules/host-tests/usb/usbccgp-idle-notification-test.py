#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A composite function's idle and wait-wake requests are held and completed as the bus contract says
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root) / 'drivers/usb/usbccgp'
header = (root / 'usbccgp.h').read_text()
source = (root / 'pdo.c').read_text()

structs = ''
for name in ('COMMON_DEVICE_EXTENSION', 'FDO_DEVICE_EXTENSION', 'PDO_DEVICE_EXTENSION'):
    match = re.search(r'(?ms)^typedef struct\n\{\n(?:(?!^typedef).)*?^\}\s*' + name + r', \*P' + name + r';\n', header)
    if not match:
        print('FAIL: %s not found in usbccgp.h' % name)
        sys.exit(1)
    structs += re.sub(r'//[^\n]*', '', match.group(0)) + '\n'

def extract(name):
    match = re.search(r'(?ms)^(?:static\n)?(?:\w+\n)+' + name + r'\(.*?^\}\n', source)
    if not match:
        print('FAIL: %s not found in pdo.c' % name)
        sys.exit(1)
    return match.group(0)

names = []
for match in re.finditer(r'(?m)^(USBCCGP_Pdo\w*(?:Idle|WaitWake)\w*)\(', source):
    if match.group(1) not in names:
        names.append(match.group(1))
names += ['PDO_HandlePnp', 'PDO_HandleInternalDeviceControl', 'PDO_HandlePower']
functions = ''.join(extract(name) + '\n' for name in names)

fixture = r'''
#include <stdio.h>
#include <string.h>
#include <stddef.h>
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR, *PKIRQL;
typedef unsigned short USHORT;
typedef unsigned int ULONG;
typedef int LONG, NTSTATUS;
typedef unsigned long long ULONG_PTR, KSPIN_LOCK, *PKSPIN_LOCK;
typedef void VOID, *PVOID;
typedef unsigned short LANGID;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define IN
#define OUT
#define _In_
#define _In_opt_
#define _Inout_
#define MAXULONG 0xFFFFFFFFu
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define IO_NO_INCREMENT 0
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_PENDING ((NTSTATUS)0x103)
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define STATUS_NO_CALLBACK_ACTIVE ((NTSTATUS)0xC000022C)
#define STATUS_NOT_IMPLEMENTED ((NTSTATUS)0xC0000002)
#define STATUS_DEVICE_REMOVED ((NTSTATUS)0xC00002B6)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INVALID_BUFFER_SIZE ((NTSTATUS)0xC0000206)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(d, l) memset((d), 0, (l))
#define min(a, b) ((a) < (b) ? (a) : (b))
static int Failures;
#define CHECK(x) do { if (!(x)) { printf("FAIL: %s (line %d)\n", #x, __LINE__); Failures++; } } while (0)
#define ASSERT(x) do { if (!(x)) { printf("FAIL: assertion %s (line %d)\n", #x, __LINE__); Failures++; } } while (0)

#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0x0f
#define IRP_MJ_POWER 0x16
#define IRP_MJ_PNP 0x1b
#define IRP_MN_WAIT_WAKE 0x00
#define IRP_MN_POWER_SEQUENCE 0x01
#define IRP_MN_SET_POWER 0x02
#define IRP_MN_QUERY_POWER 0x03
#define IRP_MN_START_DEVICE 0x00
#define IRP_MN_QUERY_REMOVE_DEVICE 0x01
#define IRP_MN_REMOVE_DEVICE 0x02
#define IRP_MN_QUERY_STOP_DEVICE 0x05
#define IRP_MN_QUERY_DEVICE_RELATIONS 0x07
#define IRP_MN_QUERY_INTERFACE 0x08
#define IRP_MN_QUERY_CAPABILITIES 0x09
#define IRP_MN_QUERY_DEVICE_TEXT 0x0C
#define IRP_MN_QUERY_ID 0x13
#define IRP_MN_SURPRISE_REMOVAL 0x17
#define CTL_CODE(t, f, m, a) (((t) << 16) | ((a) << 14) | ((f) << 2) | (m))
#define FILE_DEVICE_USB 0x22
#define METHOD_NEITHER 3
#define FILE_ANY_ACCESS 0
#define IOCTL_INTERNAL_USB_SUBMIT_URB CTL_CODE(FILE_DEVICE_USB, 0, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_RESET_PORT CTL_CODE(FILE_DEVICE_USB, 1, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_PORT_STATUS CTL_CODE(FILE_DEVICE_USB, 4, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_CYCLE_PORT CTL_CODE(FILE_DEVICE_USB, 7, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_SUBMIT_IDLE_NOTIFICATION CTL_CODE(FILE_DEVICE_USB, 9, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_HUB_COUNT CTL_CODE(FILE_DEVICE_USB, 6, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_ROOTHUB_PDO CTL_CODE(FILE_DEVICE_USB, 3, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_CONTROLLER_NAME CTL_CODE(FILE_DEVICE_USB, 8, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_BUS_INFO CTL_CODE(FILE_DEVICE_USB, 264, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_DEVICE_HANDLE CTL_CODE(FILE_DEVICE_USB, 255, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_PARENT_HUB_INFO CTL_CODE(FILE_DEVICE_USB, 266, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_TOPOLOGY_ADDRESS CTL_CODE(FILE_DEVICE_USB, 271, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_DEVICE_CONFIG_INFO CTL_CODE(FILE_DEVICE_USB, 276, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_USB_GET_PORT_STATUS_EX CTL_CODE(FILE_DEVICE_USB, 277, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_REACTOS_USB_GET_KEYBOARD_INTERFACE CTL_CODE(FILE_DEVICE_USB, 0x7F0, METHOD_NEITHER, FILE_ANY_ACCESS)
#define IOCTL_INTERNAL_REACTOS_USB_QUERY_CAPABILITY CTL_CODE(FILE_DEVICE_USB, 0x7F1, METHOD_NEITHER, FILE_ANY_ACCESS)
#define URB_FUNCTION_SELECT_CONFIGURATION 0x0000
#define URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE 0x000B
#define USB_DEVICE_DESCRIPTOR_TYPE 1
#define USB_CONFIGURATION_DESCRIPTOR_TYPE 2
#define USB_STRING_DESCRIPTOR_TYPE 3

typedef enum { DevicePowerState = 1, SystemPowerState = 0 } POWER_STATE_TYPE;
typedef enum { PowerSystemUnspecified, PowerSystemWorking, PowerSystemSleeping1, PowerSystemSleeping2,
               PowerSystemSleeping3, PowerSystemHibernate, PowerSystemShutdown } SYSTEM_POWER_STATE;
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;
typedef union { SYSTEM_POWER_STATE SystemState; DEVICE_POWER_STATE DeviceState; } POWER_STATE;
typedef enum { DelayedWorkQueue = 1 } WORK_QUEUE_TYPE;

typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY;
typedef struct { ULONG Size; BOOLEAN Removable, UniqueID, SurpriseRemovalOK; ULONG Address; DEVICE_POWER_STATE DeviceWake; } DEVICE_CAPABILITIES, *PDEVICE_CAPABILITIES;
typedef struct { UCHAR bLength; UCHAR bDescriptorType; } USB_DEVICE_DESCRIPTOR, *PUSB_DEVICE_DESCRIPTOR;
typedef struct { UCHAR bLength; UCHAR bDescriptorType; USHORT bString[1]; } USB_STRING_DESCRIPTOR, *PUSB_STRING_DESCRIPTOR;
typedef struct { UCHAR bLength; } USB_CONFIGURATION_DESCRIPTOR, *PUSB_CONFIGURATION_DESCRIPTOR;
typedef PVOID USBD_CONFIGURATION_HANDLE, PUSBD_INTERFACE_LIST_ENTRY, PUSBC_FUNCTION_DESCRIPTOR, PDRIVER_OBJECT;
typedef struct { PVOID Context; } USBC_DEVICE_CONFIGURATION_INTERFACE_V1;
typedef VOID (*USB_IDLE_CALLBACK)(PVOID Context);
typedef struct _USB_IDLE_CALLBACK_INFO { USB_IDLE_CALLBACK IdleCallback; PVOID IdleContext; } USB_IDLE_CALLBACK_INFO, *PUSB_IDLE_CALLBACK_INFO;

typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _IO_STACK_LOCATION
{
    UCHAR MajorFunction;
    UCHAR MinorFunction;
    union
    {
        struct { ULONG OutputBufferLength; ULONG InputBufferLength; ULONG IoControlCode; PVOID Type3InputBuffer; } DeviceIoControl;
        struct { ULONG SystemContext; POWER_STATE_TYPE Type; POWER_STATE State; int ShutdownType; } Power;
        struct { PDEVICE_CAPABILITIES Capabilities; } DeviceCapabilities;
        struct { SYSTEM_POWER_STATE PowerState; } WaitWake;
        struct { PVOID Argument1; } Others;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;
struct _IRP;
typedef VOID (*PDRIVER_CANCEL)(PDEVICE_OBJECT DeviceObject, struct _IRP *Irp);
typedef struct _IRP
{
    struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus;
    BOOLEAN Cancel;
    KIRQL CancelIrql;
    PDRIVER_CANCEL CancelRoutine;
    BOOLEAN MarkedPending;
    int Completions;
    int Forwarded;
    IO_STACK_LOCATION Stack;
} IRP, *PIRP;
typedef struct _IO_WORKITEM
{
    PDEVICE_OBJECT DeviceObject;
    VOID (*Routine)(PDEVICE_OBJECT, PVOID);
    PVOID Context;
    BOOLEAN Queued;
    BOOLEAN Freed;
} IO_WORKITEM, *PIO_WORKITEM;
typedef VOID IO_WORKITEM_ROUTINE(PDEVICE_OBJECT DeviceObject, PVOID Context);
typedef IO_WORKITEM_ROUTINE *PIO_WORKITEM_ROUTINE;
typedef VOID DRIVER_CANCEL(PDEVICE_OBJECT DeviceObject, PIRP Irp);

typedef struct
{
    struct { USHORT Length; USHORT Function; } UrbHeader;
    struct { ULONG TransferBufferLength; PVOID TransferBuffer; UCHAR Index; UCHAR DescriptorType; LANGID LanguageId; } UrbControlDescriptorRequest;
} URB, *PURB;
''' + structs + r'''
static KIRQL CurrentIrql;
static int SpinLocksHeld;
static int CancelLockHeld;
static int WorkItemsAllocated, WorkItemsFreed;
static PIO_WORKITEM WorkQueue[8];
static int WorkQueueCount;
static int FailWorkItemAllocation;

static KIRQL KeGetCurrentIrql(VOID) { return CurrentIrql; }
static VOID KeInitializeSpinLock(PKSPIN_LOCK Lock) { *Lock = 0; }
static VOID KeAcquireSpinLock(PKSPIN_LOCK Lock, PKIRQL OldIrql)
{
    CHECK(*Lock == 0);
    *Lock = 1;
    SpinLocksHeld++;
    *OldIrql = CurrentIrql;
    CurrentIrql = DISPATCH_LEVEL;
}
static VOID KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL OldIrql)
{
    CHECK(*Lock == 1);
    *Lock = 0;
    SpinLocksHeld--;
    CurrentIrql = OldIrql;
}
static VOID IoAcquireCancelSpinLock(PKIRQL Irql)
{
    CHECK(!CancelLockHeld);
    CancelLockHeld = 1;
    *Irql = CurrentIrql;
    CurrentIrql = DISPATCH_LEVEL;
}
static VOID IoReleaseCancelSpinLock(KIRQL Irql)
{
    CHECK(CancelLockHeld);
    CancelLockHeld = 0;
    CurrentIrql = Irql;
}
static PDRIVER_CANCEL IoSetCancelRoutine(PIRP Irp, PDRIVER_CANCEL Routine)
{
    PDRIVER_CANCEL Old = Irp->CancelRoutine;
    Irp->CancelRoutine = Routine;
    return Old;
}
static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Stack; }
static VOID IoMarkIrpPending(PIRP Irp) { Irp->MarkedPending = TRUE; }
static VOID IoSkipCurrentIrpStackLocation(PIRP Irp) { UNREFERENCED_PARAMETER(Irp); }
static NTSTATUS IoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp) { UNREFERENCED_PARAMETER(DeviceObject); Irp->Forwarded++; return STATUS_SUCCESS; }
static VOID PoStartNextPowerIrp(PIRP Irp) { UNREFERENCED_PARAMETER(Irp); }
static VOID IoCompleteRequest(PIRP Irp, int Boost)
{
    UNREFERENCED_PARAMETER(Boost);
    CHECK(Irp->Completions == 0);
    CHECK(Irp->CancelRoutine == NULL);
    CHECK(SpinLocksHeld == 0);
    Irp->Completions++;
}
static PIO_WORKITEM IoAllocateWorkItem(PDEVICE_OBJECT DeviceObject)
{
    static IO_WORKITEM Items[16];
    PIO_WORKITEM Item;
    if (FailWorkItemAllocation || WorkItemsAllocated == 16)
        return NULL;
    Item = &Items[WorkItemsAllocated++];
    memset(Item, 0, sizeof(*Item));
    Item->DeviceObject = DeviceObject;
    return Item;
}
static VOID IoQueueWorkItem(PIO_WORKITEM Item, PIO_WORKITEM_ROUTINE Routine, WORK_QUEUE_TYPE Type, PVOID Context)
{
    UNREFERENCED_PARAMETER(Type);
    CHECK(!Item->Queued);
    CHECK(!Item->Freed);
    Item->Routine = Routine;
    Item->Context = Context;
    Item->Queued = TRUE;
    WorkQueue[WorkQueueCount++] = Item;
}
static VOID IoFreeWorkItem(PIO_WORKITEM Item)
{
    CHECK(!Item->Freed);
    Item->Freed = TRUE;
    WorkItemsFreed++;
}
static VOID RunWorkItems(VOID)
{
    int Index;
    for (Index = 0; Index < WorkQueueCount; Index++)
    {
        PIO_WORKITEM Item = WorkQueue[Index];
        CHECK(Item->Queued);
        Item->Queued = FALSE;
        CHECK(CurrentIrql == PASSIVE_LEVEL);
        Item->Routine(Item->DeviceObject, Item->Context);
        CHECK(CurrentIrql == PASSIVE_LEVEL);
        CHECK(SpinLocksHeld == 0);
    }
    WorkQueueCount = 0;
}
static VOID IoCancelIrp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PDRIVER_CANCEL Routine;
    KIRQL Irql;
    Irp->Cancel = TRUE;
    Routine = IoSetCancelRoutine(Irp, NULL);
    if (!Routine)
        return;
    IoAcquireCancelSpinLock(&Irql);
    Irp->CancelIrql = Irql;
    Routine(DeviceObject, Irp);
    CHECK(!CancelLockHeld);
}

static NTSTATUS USBCCGP_PDOSelectConfiguration(PDEVICE_OBJECT D, PIRP I) { (void)D; (void)I; return STATUS_SUCCESS; }
static NTSTATUS USBCCGP_BuildConfigurationDescriptor(PDEVICE_OBJECT D, PIRP I) { (void)D; (void)I; return STATUS_SUCCESS; }
static NTSTATUS USBCCGP_GetDescriptor(PDEVICE_OBJECT D, UCHAR T, ULONG L, UCHAR X, LANGID G, PVOID *O)
{ (void)D; (void)T; (void)L; (void)X; (void)G; *O = NULL; return STATUS_NOT_IMPLEMENTED; }
static VOID FreeItem(PVOID Item) { (void)Item; }
static NTSTATUS USBCCGP_PdoHandleDeviceRelations(PDEVICE_OBJECT D, PIRP I) { (void)D; (void)I; return STATUS_SUCCESS; }
static NTSTATUS USBCCGP_PdoHandleQueryDeviceText(PDEVICE_OBJECT D, PIRP I) { (void)D; (void)I; return STATUS_SUCCESS; }
static NTSTATUS USBCCGP_PdoHandleQueryId(PDEVICE_OBJECT D, PIRP I) { (void)D; (void)I; return STATUS_SUCCESS; }
static VOID USBCCGP_ApplyMsOs20Properties(PDEVICE_OBJECT D, PPDO_DEVICE_EXTENSION E) { (void)D; (void)E; }
static VOID USBCCGP_FdoReleaseResources(PFDO_DEVICE_EXTENSION E, BOOLEAN F) { (void)E; (void)F; }
static int DevicesDeleted;
static VOID IoDeleteDevice(PDEVICE_OBJECT D) { (void)D; DevicesDeleted++; }
static VOID ObDereferenceObject(PVOID O) { (void)O; }

NTSTATUS PDO_HandlePnp(PDEVICE_OBJECT DeviceObject, PIRP Irp);
NTSTATUS PDO_HandleInternalDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp);
NTSTATUS PDO_HandlePower(PDEVICE_OBJECT DeviceObject, PIRP Irp);
''' + functions + r'''
static DEVICE_OBJECT Pdo;
static PDO_DEVICE_EXTENSION PdoExtension;
static FDO_DEVICE_EXTENSION FdoExtension;
static DEVICE_OBJECT Fdo;
static int Callbacks;
static PVOID CallbackContext;
static PIRP CancelInCallback;
static int IrpCompletionsSeenInCallback;
static int SendD2InCallback;

static VOID InitIrp(PIRP Irp, UCHAR Major, UCHAR Minor)
{
    memset(Irp, 0, sizeof(*Irp));
    Irp->Stack.MajorFunction = Major;
    Irp->Stack.MinorFunction = Minor;
    Irp->IoStatus.Status = STATUS_NOT_IMPLEMENTED;
}

static VOID SetPower(POWER_STATE_TYPE Type, int State)
{
    IRP Irp;
    InitIrp(&Irp, IRP_MJ_POWER, IRP_MN_SET_POWER);
    Irp.Stack.Parameters.Power.Type = Type;
    if (Type == DevicePowerState)
        Irp.Stack.Parameters.Power.State.DeviceState = (DEVICE_POWER_STATE)State;
    else
        Irp.Stack.Parameters.Power.State.SystemState = (SYSTEM_POWER_STATE)State;
    CHECK(PDO_HandlePower(&Pdo, &Irp) == STATUS_SUCCESS);
    CHECK(Irp.Completions == 1);
    CHECK(Irp.IoStatus.Status == STATUS_SUCCESS);
}

static VOID SendPnp(UCHAR Minor)
{
    IRP Irp;
    InitIrp(&Irp, IRP_MJ_PNP, Minor);
    CHECK(PDO_HandlePnp(&Pdo, &Irp) == STATUS_SUCCESS);
    CHECK(Irp.Completions == 1);
}

static NTSTATUS WaitWake(PIRP Irp)
{
    InitIrp(Irp, IRP_MJ_POWER, IRP_MN_WAIT_WAKE);
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->Stack.Parameters.WaitWake.PowerState = PowerSystemSleeping3;
    return PDO_HandlePower(&Pdo, Irp);
}

static VOID IdleCallback(PVOID Context)
{
    Callbacks++;
    CallbackContext = Context;
    CHECK(CurrentIrql == PASSIVE_LEVEL);
    if (SendD2InCallback)
        SetPower(DevicePowerState, PowerDeviceD2);
    if (CancelInCallback)
    {
        IoCancelIrp(&Pdo, CancelInCallback);
        IrpCompletionsSeenInCallback = CancelInCallback->Completions;
    }
}

static NTSTATUS SubmitIdle(PIRP Irp, PUSB_IDLE_CALLBACK_INFO Info)
{
    InitIrp(Irp, IRP_MJ_INTERNAL_DEVICE_CONTROL, 0);
    Irp->Stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_IDLE_NOTIFICATION;
    Irp->Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(*Info);
    Irp->Stack.Parameters.DeviceIoControl.Type3InputBuffer = Info;
    return PDO_HandleInternalDeviceControl(&Pdo, Irp);
}

static VOID Reset(VOID)
{
    Callbacks = 0;
    CallbackContext = NULL;
    CancelInCallback = NULL;
    IrpCompletionsSeenInCallback = -1;
    SendD2InCallback = 0;
}

int main(void)
{
    USB_IDLE_CALLBACK_INFO Info = { IdleCallback, (PVOID)0x1234 };
    USB_IDLE_CALLBACK_INFO NoCallback = { NULL, NULL };
    IRP Idle, Busy;
    int Pass;

    memset(&PdoExtension, 0, sizeof(PdoExtension));
    memset(&FdoExtension, 0, sizeof(FdoExtension));
    Pdo.DeviceExtension = &PdoExtension;
    Fdo.DeviceExtension = &FdoExtension;
    PdoExtension.Common.IsFDO = FALSE;
    PdoExtension.FDODeviceExtension = &FdoExtension;
    PdoExtension.NextDeviceObject = &Fdo;
    PdoExtension.Present = TRUE;

    /* held, called back once at PASSIVE_LEVEL, survives the function's D2, completed by D0 */
    for (Pass = 0; Pass < 2; Pass++)
    {
        Reset();
        SendD2InCallback = 1;
        CHECK(SubmitIdle(&Idle, &Info) == STATUS_PENDING);
        CHECK(Idle.MarkedPending);
        CHECK(Idle.Completions == 0);
        CHECK(Idle.Forwarded == 0);
        RunWorkItems();
        CHECK(Callbacks == 1);
        CHECK(CallbackContext == (PVOID)0x1234);
        CHECK(Idle.Completions == 0);
        SetPower(DevicePowerState, PowerDeviceD0);
        CHECK(Idle.Completions == 1);
        CHECK(Idle.IoStatus.Status == STATUS_SUCCESS);
    }

    /* one idle request per function: a second one is refused, the first stays held until cancelled */
    Reset();
    CHECK(SubmitIdle(&Idle, &Info) == STATUS_PENDING);
    CHECK(SubmitIdle(&Busy, &Info) == STATUS_DEVICE_BUSY);
    CHECK(Busy.Completions == 1);
    CHECK(Busy.IoStatus.Status == STATUS_DEVICE_BUSY);
    CHECK(Idle.Completions == 0);
    RunWorkItems();
    CHECK(Callbacks == 1);
    IoCancelIrp(&Pdo, &Idle);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);

    /* cancelled before the callback ran: completed at once, never called back */
    Reset();
    CHECK(SubmitIdle(&Idle, &Info) == STATUS_PENDING);
    IoCancelIrp(&Pdo, &Idle);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);
    RunWorkItems();
    CHECK(Callbacks == 0);

    /* cancelled inside the callback: completed only once the callback returned */
    Reset();
    CHECK(SubmitIdle(&Idle, &Info) == STATUS_PENDING);
    CancelInCallback = &Idle;
    RunWorkItems();
    CHECK(Callbacks == 1);
    CHECK(IrpCompletionsSeenInCallback == 0);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);

    /* a system power change cancels it: the request a shutdown waits for */
    Reset();
    CHECK(SubmitIdle(&Idle, &Info) == STATUS_PENDING);
    RunWorkItems();
    SetPower(SystemPowerState, PowerSystemShutdown);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);

    /* a system power request to S0 leaves it held */
    Reset();
    CHECK(SubmitIdle(&Idle, &Info) == STATUS_PENDING);
    RunWorkItems();
    SetPower(SystemPowerState, PowerSystemWorking);
    CHECK(Idle.Completions == 0);
    SendPnp(IRP_MN_SURPRISE_REMOVAL);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);
    PdoExtension.Present = TRUE;

    /* removal cancels it */
    Reset();
    CHECK(SubmitIdle(&Idle, &Info) == STATUS_PENDING);
    SendPnp(IRP_MN_REMOVE_DEVICE);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);
    CHECK(DevicesDeleted == 0);
    PdoExtension.Removed = FALSE;
    RunWorkItems();
    CHECK(Callbacks == 0);

    /* arrives already cancelled */
    Reset();
    InitIrp(&Idle, IRP_MJ_INTERNAL_DEVICE_CONTROL, 0);
    Idle.Cancel = TRUE;
    Idle.Stack.Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_IDLE_NOTIFICATION;
    Idle.Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(Info);
    Idle.Stack.Parameters.DeviceIoControl.Type3InputBuffer = &Info;
    PDO_HandleInternalDeviceControl(&Pdo, &Idle);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);
    RunWorkItems();
    CHECK(Callbacks == 0);

    /* no callback to call */
    Reset();
    CHECK(SubmitIdle(&Idle, &NoCallback) == STATUS_NO_CALLBACK_ACTIVE);
    CHECK(Idle.Completions == 1);
    CHECK(SubmitIdle(&Idle, NULL) == STATUS_NO_CALLBACK_ACTIVE);
    CHECK(Idle.Completions == 1);

    /* no work item */
    Reset();
    FailWorkItemAllocation = 1;
    CHECK(SubmitIdle(&Idle, &Info) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(Idle.Completions == 1);
    FailWorkItemAllocation = 0;

    /* the slot is free again afterwards */
    Reset();
    CHECK(SubmitIdle(&Idle, &Info) == STATUS_PENDING);
    RunWorkItems();
    SetPower(DevicePowerState, PowerDeviceD0);
    CHECK(Idle.Completions == 1);

    /* a function's wait-wake is held until it is cancelled or the function goes away */
    PdoExtension.Capabilities.DeviceWake = PowerDeviceD2;
    for (Pass = 0; Pass < 2; Pass++)
    {
        CHECK(WaitWake(&Idle) == STATUS_PENDING);
        CHECK(Idle.MarkedPending);
        CHECK(Idle.Completions == 0);
        SetPower(DevicePowerState, PowerDeviceD2);
        SetPower(DevicePowerState, PowerDeviceD0);
        CHECK(Idle.Completions == 0);
        CHECK(WaitWake(&Busy) == STATUS_DEVICE_BUSY);
        CHECK(Busy.Completions == 1);
        CHECK(Busy.IoStatus.Status == STATUS_DEVICE_BUSY);
        CHECK(Idle.Completions == 0);
        IoCancelIrp(&Pdo, &Idle);
        CHECK(Idle.Completions == 1);
        CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);
    }
    CHECK(WaitWake(&Idle) == STATUS_PENDING);
    SendPnp(IRP_MN_SURPRISE_REMOVAL);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);
    PdoExtension.Present = TRUE;
    CHECK(WaitWake(&Idle) == STATUS_PENDING);
    SendPnp(IRP_MN_REMOVE_DEVICE);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);
    PdoExtension.Removed = FALSE;
    InitIrp(&Idle, IRP_MJ_POWER, IRP_MN_WAIT_WAKE);
    Idle.Cancel = TRUE;
    PDO_HandlePower(&Pdo, &Idle);
    CHECK(Idle.Completions == 1);
    CHECK(Idle.IoStatus.Status == STATUS_CANCELLED);
    PdoExtension.Capabilities.DeviceWake = PowerDeviceUnspecified;
    CHECK(WaitWake(&Idle) == STATUS_NOT_SUPPORTED);
    CHECK(Idle.Completions == 1);

    CHECK(WorkItemsAllocated == WorkItemsFreed);
    CHECK(SpinLocksHeld == 0);
    CHECK(!CancelLockHeld);
    if (Failures)
        return 1;
    printf("PASS: the composite idle request follows the selective suspend contract\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    src = pathlib.Path(tmp) / 'test.c'
    exe = pathlib.Path(tmp) / 'test'
    src.write_text(fixture)
    build = subprocess.run([args.cc, '-std=gnu99', '-Wall', '-Wno-unused-function', '-Wno-unused-variable',
                            '-o', str(exe), str(src)], capture_output=True, text=True)
    if build.returncode != 0:
        print(build.stdout + build.stderr)
        print('FAIL: fixture did not compile')
        sys.exit(1)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(run.stdout)
    sys.exit(run.returncode)
