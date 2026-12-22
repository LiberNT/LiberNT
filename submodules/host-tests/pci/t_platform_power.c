/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check PCI PDO ACPI platform D3hot/D3cold transitions and DISPATCH_LEVEL deferral
 * COPYRIGHT:   Copyright 2026 Thanadis Charoenrujijin <name49843@gmail.com>
 */

#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define _Out_opt_
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define ASSERT(x) do { if (!(x)) { printf("  ASSERT %s\n", #x); fflush(stdout); abort(); } } while (0)
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define PAGED_CODE() ASSERT(CurrentIrql <= 1)
#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_PENDING ((NTSTATUS)0x00000103)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define NT_SUCCESS(s) ((s) >= 0)
#define IO_NO_INCREMENT 0
#define DelayedWorkQueue 1
#define KernelMode 0
#define PCI_INVALID_VENDORID 0xFFFF
#define ACPI_PCI_SET_POWER_FLAG_D3COLD 0x00000002
#define ACPI_PCI_POWER_STATE_D3HOT 3
#define ACPI_PCI_POWER_STATE_D3COLD 4
#define IRP_MN_WAIT_WAKE 0
#define IRP_MN_POWER_SEQUENCE 1
#define IRP_MN_SET_POWER 2
#define IRP_MN_QUERY_POWER 3

typedef void VOID, *PVOID;
typedef unsigned char UCHAR, BOOLEAN, KIRQL;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef unsigned long ULONG_PTR;
typedef int NTSTATUS;
typedef int LONG;
typedef unsigned short WCHAR;
typedef struct { const WCHAR *Buffer; } UNICODE_STRING;
typedef long long LONGLONG;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER;

typedef enum { SystemPowerState = 0, DevicePowerState = 1 } POWER_STATE_TYPE;
typedef enum { PowerSystemUnspecified, PowerSystemWorking, PowerSystemSleeping1, PowerSystemSleeping2, PowerSystemSleeping3, PowerSystemHibernate, PowerSystemShutdown } SYSTEM_POWER_STATE;
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;
typedef enum { PowerActionNone, PowerActionReserved, PowerActionSleep, PowerActionHibernate, PowerActionShutdown, PowerActionShutdownReset, PowerActionShutdownOff } POWER_ACTION;
typedef enum { LastDStateTransitionStatusUnknown, LastDStateTransitionD3hot, LastDStateTransitionD3cold } D3COLD_LAST_TRANSITION_STATUS;
typedef union { SYSTEM_POWER_STATE SystemState; DEVICE_POWER_STATE DeviceState; } POWER_STATE;

typedef enum { DeviceUsageTypeUndefined, DeviceUsageTypePaging, DeviceUsageTypeHibernation, DeviceUsageTypeDumpFile } DEVICE_USAGE_NOTIFICATION_TYPE;

typedef struct _DEVICE_OBJECT { PVOID DeviceExtension; PVOID DriverObject; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _IO_WORKITEM { int Dummy; } IO_WORKITEM, *PIO_WORKITEM;
typedef VOID (NTAPI *PIO_WORKITEM_ROUTINE)(PDEVICE_OBJECT DeviceObject, PVOID Context);

typedef struct _IO_STACK_LOCATION
{
    UCHAR MinorFunction;
    struct
    {
        struct
        {
            POWER_STATE_TYPE Type;
            POWER_STATE State;
            POWER_ACTION ShutdownType;
        } Power;
        struct
        {
            BOOLEAN InPath;
            DEVICE_USAGE_NOTIFICATION_TYPE Type;
        } UsageNotification;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

typedef struct _IRP
{
    struct { NTSTATUS Status; } IoStatus;
    IO_STACK_LOCATION Stack;
    BOOLEAN Pending;
    BOOLEAN Completed;
    BOOLEAN StartedNext;
} IRP, *PIRP;

typedef struct _PCI_SLOT_NUMBER
{
    union
    {
        struct { ULONG DeviceNumber : 5; ULONG FunctionNumber : 3; ULONG Reserved : 24; } bits;
        ULONG AsULONG;
    } u;
} PCI_SLOT_NUMBER;

typedef struct _PCI_DEVICE
{
    ULONG BusNumber;
    PCI_SLOT_NUMBER SlotNumber;
    BOOLEAN IsDebuggingDevice;
    BOOLEAN SleepStateSaved;
    PDEVICE_OBJECT Pdo;
} PCI_DEVICE, *PPCI_DEVICE;

typedef struct _COMMON_DEVICE_EXTENSION
{
    PDEVICE_OBJECT DeviceObject;
    DEVICE_POWER_STATE DevicePowerState;
} COMMON_DEVICE_EXTENSION;

typedef struct _PDO_DEVICE_EXTENSION
{
    COMMON_DEVICE_EXTENSION Common;
    PDEVICE_OBJECT Fdo;
    PPCI_DEVICE PciDevice;
    BOOLEAN D3ColdEnabled;
    BOOLEAN PlatformPoweredDown;
    D3COLD_LAST_TRANSITION_STATUS D3ColdLastTransition;
    PIO_WORKITEM D3ColdWorkItem;
    SYSTEM_POWER_STATE SystemPowerState;
    volatile LONG HibernationFiles;
} PDO_DEVICE_EXTENSION, *PPDO_DEVICE_EXTENSION;

typedef struct _FDO_DEVICE_EXTENSION { PPDO_DEVICE_EXTENSION ParentPdo; } FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;

static KIRQL CurrentIrql;
static int EventCount;
static char Events[16][32];
static ULONG LastAcpiState, LastAcpiFlags;
static NTSTATUS AcpiReturnStatus;
static ULONG AcpiReturnReached;
static int AcpiCalls;
static int WorkItemAllocs;
static BOOLEAN WorkItemAllocFails;
static PIO_WORKITEM QueuedWorkItem;
static PIO_WORKITEM_ROUTINE QueuedRoutine;
static PVOID QueuedContext;
static PDEVICE_OBJECT QueuedDevice;
static DEVICE_POWER_STATE ReportedPowerState;

static void Record(const char *What)
{
    if (EventCount < 16)
    {
        strncpy(Events[EventCount], What, sizeof(Events[0]) - 1);
        Events[EventCount][sizeof(Events[0]) - 1] = '\0';
    }
    EventCount++;
}

static KIRQL KeGetCurrentIrql(VOID) { return CurrentIrql; }
static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Stack; }
static VOID IoMarkIrpPending(PIRP Irp) { Irp->Pending = TRUE; }
static VOID PoStartNextPowerIrp(PIRP Irp) { Irp->StartedNext = TRUE; }
static VOID IoCompleteRequest(PIRP Irp, int Boost) { UNREFERENCED_PARAMETER(Boost); Irp->Completed = TRUE; }
static VOID PoSetPowerState(PDEVICE_OBJECT Dev, POWER_STATE_TYPE Type, POWER_STATE State)
{
    UNREFERENCED_PARAMETER(Dev);
    if (Type == DevicePowerState) ReportedPowerState = State.DeviceState;
}
static PIO_WORKITEM IoAllocateWorkItem(PDEVICE_OBJECT Dev)
{
    UNREFERENCED_PARAMETER(Dev);
    ASSERT(CurrentIrql <= DISPATCH_LEVEL);
    WorkItemAllocs++;
    if (WorkItemAllocFails) return NULL;
    return calloc(1, sizeof(IO_WORKITEM));
}
static VOID IoQueueWorkItem(PIO_WORKITEM WorkItem, PIO_WORKITEM_ROUTINE Routine, int QueueType, PVOID Context)
{
    UNREFERENCED_PARAMETER(QueueType);
    ASSERT(WorkItem != NULL);
    QueuedWorkItem = WorkItem;
    QueuedRoutine = Routine;
    QueuedContext = Context;
    Record("QueueWork");
}
static VOID KeDelayExecutionThread(int Mode, BOOLEAN Alertable, LARGE_INTEGER *Interval)
{
    UNREFERENCED_PARAMETER(Mode); UNREFERENCED_PARAMETER(Alertable); UNREFERENCED_PARAMETER(Interval);
    ASSERT(CurrentIrql <= 1);
    Record("Delay");
}
static ULONG PciPdoGetSegment(PPDO_DEVICE_EXTENSION Ext) { UNREFERENCED_PARAMETER(Ext); return 0; }
static ULONG PciReadDeviceConfig(PPCI_DEVICE Dev, PVOID Buf, ULONG Off, ULONG Len)
{
    UNREFERENCED_PARAMETER(Dev); UNREFERENCED_PARAMETER(Off);
    if (Len == sizeof(USHORT)) *(USHORT *)Buf = 0x1022;
    return Len;
}
static VOID PciSaveDeviceConfig(PPCI_DEVICE Dev) { UNREFERENCED_PARAMETER(Dev); Record("SaveCfg"); }
static VOID PciRestoreDeviceConfig(PPCI_DEVICE Dev) { UNREFERENCED_PARAMETER(Dev); Record("RestoreCfg"); }
static VOID PciSaveMsiState(PPDO_DEVICE_EXTENSION Ext) { UNREFERENCED_PARAMETER(Ext); Record("SaveMsi"); }
static VOID PciRestoreMsiState(PPDO_DEVICE_EXTENSION Ext) { UNREFERENCED_PARAMETER(Ext); Record("RestoreMsi"); }
static VOID PciDecodeEnable(PPCI_DEVICE Dev, PVOID Enable) { UNREFERENCED_PARAMETER(Dev); UNREFERENCED_PARAMETER(Enable); }
static VOID PciExecuteIpiConfig(VOID (*Fn)(PPCI_DEVICE, PVOID), PPCI_DEVICE Dev, PVOID Ctx) { Fn(Dev, Ctx); }
static VOID KdDisableDebugger(VOID) { }
static VOID KdEnableDebugger(VOID) { }
static VOID PdoApplyWakeForSystemState(PPDO_DEVICE_EXTENSION Ext, SYSTEM_POWER_STATE State) { UNREFERENCED_PARAMETER(Ext); UNREFERENCED_PARAMETER(State); }
static NTSTATUS PdoWaitWake(PDEVICE_OBJECT Dev, PIRP Irp) { UNREFERENCED_PARAMETER(Dev); UNREFERENCED_PARAMETER(Irp); return STATUS_NOT_SUPPORTED; }

static VOID PciSetPowerLevel(PPCI_DEVICE Dev, DEVICE_POWER_STATE State)
{
    UNREFERENCED_PARAMETER(Dev);
    Record(State == PowerDeviceD0 ? "PmcsrD0" : "PmcsrD3");
}

static NTSTATUS PciAcpiSetPower(ULONG Segment, ULONG Bus, ULONG Dev, ULONG Func, ULONG State, ULONG Flags, PULONG ReachedState)
{
    UNREFERENCED_PARAMETER(Segment); UNREFERENCED_PARAMETER(Bus); UNREFERENCED_PARAMETER(Dev); UNREFERENCED_PARAMETER(Func);
    ASSERT(CurrentIrql == PASSIVE_LEVEL);
    AcpiCalls++;
    LastAcpiState = State;
    LastAcpiFlags = Flags;
    Record(State == 0 ? "AcpiD0" : "AcpiD3");
    if (ReachedState) *ReachedState = AcpiReturnReached;
    return AcpiReturnStatus;
}

static LONG PciPdoSequenceNumber = -1;
static NTSTATUS CreateStatus;
static int DevicesCreated, DevicesDeleted;
#define FILE_DEVICE_CONTROLLER 4
#define InterlockedIncrement(p) __sync_add_and_fetch(p, 1)
#define InterlockedDecrement(p) __sync_sub_and_fetch(p, 1)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlStringCbPrintfW(...) ((void)0)
#define RtlInitUnicodeString(s, b) ((s)->Buffer = (b))
static NTSTATUS IoCreateDevice(PVOID Driver, ULONG Size, UNICODE_STRING *Name, ULONG Type, ULONG Flags, BOOLEAN Exclusive, PDEVICE_OBJECT *Out)
{
    if (!NT_SUCCESS(CreateStatus)) return CreateStatus;
    DevicesCreated++;
    *Out = calloc(1, sizeof(DEVICE_OBJECT));
    (*Out)->DeviceExtension = malloc(Size);
    memset((*Out)->DeviceExtension, 0xA5, Size);
    return STATUS_SUCCESS;
}
static VOID IoDeleteDevice(PDEVICE_OBJECT Dev) { DevicesDeleted++; free(Dev->DeviceExtension); free(Dev); }

#include "pci_platform_power_pdo.h"
#include "pci_platform_power_fdo.h"

static DEVICE_OBJECT DevObj;
static PDO_DEVICE_EXTENSION Ext;
static PCI_DEVICE PciDev;
static DEVICE_OBJECT RootFdo;
static FDO_DEVICE_EXTENSION RootFdoExt;

static void Setup(BOOLEAN D3ColdEnabled, BOOLEAN IsDebug)
{
    memset(&DevObj, 0, sizeof(DevObj));
    memset(&Ext, 0, sizeof(Ext));
    memset(&PciDev, 0, sizeof(PciDev));
    DevObj.DeviceExtension = &Ext;
    Ext.Common.DeviceObject = &DevObj;
    Ext.Common.DevicePowerState = PowerDeviceD0;
    Ext.PciDevice = &PciDev;
    Ext.D3ColdEnabled = D3ColdEnabled;
    PciDev.BusNumber = 0x79;
    PciDev.SlotNumber.u.bits.DeviceNumber = 0;
    PciDev.SlotNumber.u.bits.FunctionNumber = 5;
    PciDev.IsDebuggingDevice = IsDebug;
    Ext.D3ColdWorkItem = calloc(1, sizeof(IO_WORKITEM));
    Ext.SystemPowerState = PowerSystemWorking;
    memset(&RootFdoExt, 0, sizeof(RootFdoExt));
    RootFdo.DeviceExtension = &RootFdoExt;
    Ext.Fdo = &RootFdo;
    CreateStatus = STATUS_SUCCESS;
    DevicesCreated = DevicesDeleted = 0;
    CurrentIrql = PASSIVE_LEVEL;
    EventCount = 0;
    AcpiCalls = 0;
    WorkItemAllocs = 0;
    WorkItemAllocFails = FALSE;
    LastAcpiState = 99;
    LastAcpiFlags = 99;
    AcpiReturnStatus = STATUS_SUCCESS;
    AcpiReturnReached = ACPI_PCI_POWER_STATE_D3HOT;
    QueuedWorkItem = NULL;
    QueuedRoutine = NULL;
    QueuedContext = NULL;
    QueuedDevice = &DevObj;
    ReportedPowerState = PowerDeviceUnspecified;
}

static NTSTATUS SendDevicePower(DEVICE_POWER_STATE State, POWER_ACTION ShutdownType, IRP *Irp)
{
    memset(Irp, 0, sizeof(*Irp));
    Irp->Stack.MinorFunction = IRP_MN_SET_POWER;
    Irp->Stack.Parameters.Power.Type = DevicePowerState;
    Irp->Stack.Parameters.Power.State.DeviceState = State;
    Irp->Stack.Parameters.Power.ShutdownType = ShutdownType;
    return PdoPowerControl(&DevObj, Irp);
}

static NTSTATUS SendSystemPower(SYSTEM_POWER_STATE State, POWER_ACTION ShutdownType)
{
    IRP Irp;

    memset(&Irp, 0, sizeof(Irp));
    Irp.Stack.MinorFunction = IRP_MN_SET_POWER;
    Irp.Stack.Parameters.Power.Type = SystemPowerState;
    Irp.Stack.Parameters.Power.State.SystemState = State;
    Irp.Stack.Parameters.Power.ShutdownType = ShutdownType;
    return PdoPowerControl(&DevObj, &Irp);
}

static void SendUsage(PPDO_DEVICE_EXTENSION Pdo, DEVICE_USAGE_NOTIFICATION_TYPE Type, BOOLEAN InPath)
{
    IO_STACK_LOCATION Stack;

    memset(&Stack, 0, sizeof(Stack));
    Stack.Parameters.UsageNotification.Type = Type;
    Stack.Parameters.UsageNotification.InPath = InPath;
    PdoAdjustHibernationPath(Pdo, &Stack);
}

static int FindEvent(const char *Name)
{
    int i;
    for (i = 0; i < EventCount; i++)
        if (!strcmp(Events[i], Name)) return i;
    return -1;
}

static int D3HotWithoutD3ColdRunsAcpiD3AndD0(void)
{
    IRP Irp;
    int PmD3, AcpiD3, AcpiD0, PmD0;

    Setup(FALSE, FALSE);
    if (SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_SUCCESS || !Irp.Completed)
        return 0;
    PmD3 = FindEvent("PmcsrD3");
    AcpiD3 = FindEvent("AcpiD3");
    if (AcpiCalls != 1 || LastAcpiState != 3 || (LastAcpiFlags & ACPI_PCI_SET_POWER_FLAG_D3COLD) != 0 ||
        PmD3 < 0 || AcpiD3 < 0 || PmD3 >= AcpiD3 || !Ext.PlatformPoweredDown ||
        Ext.D3ColdLastTransition != LastDStateTransitionD3hot)
    {
        printf("  D3hot failed: acpi=%d st=%u fl=0x%x pm=%d acpi_idx=%d down=%d last=%d\n",
               AcpiCalls, LastAcpiState, LastAcpiFlags, PmD3, AcpiD3, Ext.PlatformPoweredDown, Ext.D3ColdLastTransition);
        return 0;
    }

    EventCount = 0;
    if (SendDevicePower(PowerDeviceD0, PowerActionNone, &Irp) != STATUS_SUCCESS || !Irp.Completed)
        return 0;
    AcpiD0 = FindEvent("AcpiD0");
    PmD0 = FindEvent("PmcsrD0");
    if (AcpiCalls != 2 || LastAcpiState != 0 || AcpiD0 < 0 || PmD0 < 0 || AcpiD0 >= PmD0 || Ext.PlatformPoweredDown)
    {
        printf("  D0 failed: acpi=%d st=%u acpi_idx=%d pm=%d down=%d\n",
               AcpiCalls, LastAcpiState, AcpiD0, PmD0, Ext.PlatformPoweredDown);
        return 0;
    }
    return 1;
}

static int ShutdownRunsD3HotWithoutD3ColdFlag(void)
{
    IRP Irp;

    Setup(TRUE, FALSE);
    if (SendDevicePower(PowerDeviceD3, PowerActionShutdownOff, &Irp) != STATUS_SUCCESS || !Irp.Completed)
        return 0;
    if (AcpiCalls != 1 || LastAcpiState != 3 || (LastAcpiFlags & ACPI_PCI_SET_POWER_FLAG_D3COLD) != 0 ||
        !Ext.PlatformPoweredDown || Ext.D3ColdLastTransition != LastDStateTransitionD3hot)
    {
        printf("  shutdown D3 failed: acpi=%d st=%u fl=0x%x down=%d last=%d\n",
               AcpiCalls, LastAcpiState, LastAcpiFlags, Ext.PlatformPoweredDown, Ext.D3ColdLastTransition);
        return 0;
    }
    return 1;
}

static int RuntimeD3ColdEnabledRequestsD3Cold(void)
{
    IRP Irp;

    Setup(TRUE, FALSE);
    AcpiReturnReached = ACPI_PCI_POWER_STATE_D3COLD;
    if (SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_SUCCESS || !Irp.Completed)
        return 0;
    if (AcpiCalls != 1 || LastAcpiState != 3 || (LastAcpiFlags & ACPI_PCI_SET_POWER_FLAG_D3COLD) == 0 ||
        !Ext.PlatformPoweredDown || Ext.D3ColdLastTransition != LastDStateTransitionD3cold)
    {
        printf("  D3cold failed: acpi=%d st=%u fl=0x%x down=%d last=%d\n",
               AcpiCalls, LastAcpiState, LastAcpiFlags, Ext.PlatformPoweredDown, Ext.D3ColdLastTransition);
        return 0;
    }
    EventCount = 0;
    if (SendDevicePower(PowerDeviceD0, PowerActionNone, &Irp) != STATUS_SUCCESS || !Irp.Completed)
        return 0;
    if (AcpiCalls != 2 || FindEvent("Delay") < 0 || Ext.PlatformPoweredDown)
    {
        printf("  D3cold wake failed: acpi=%d delay=%d down=%d\n", AcpiCalls, FindEvent("Delay"), Ext.PlatformPoweredDown);
        return 0;
    }
    return 1;
}

static int DispatchLevelD3AndD0DeferToWorkItem(void)
{
    IRP Irp;

    Setup(FALSE, FALSE);
    CurrentIrql = DISPATCH_LEVEL;
    if (SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_PENDING || !Irp.Pending || Irp.Completed ||
        QueuedRoutine == NULL || AcpiCalls != 0)
    {
        printf("  D3 at DISPATCH_LEVEL did not defer: pending=%d done=%d q=%p acpi=%d\n",
               Irp.Pending, Irp.Completed, (void *)QueuedRoutine, AcpiCalls);
        return 0;
    }
    CurrentIrql = PASSIVE_LEVEL;
    QueuedRoutine(QueuedDevice, QueuedContext);
    QueuedRoutine = NULL;
    if (!Irp.Completed || !Irp.StartedNext || AcpiCalls != 1 || LastAcpiState != 3 ||
        !Ext.PlatformPoweredDown || Ext.Common.DevicePowerState != PowerDeviceD3 ||
        ReportedPowerState != PowerDeviceD3)
    {
        printf("  deferred D3 worker failed: done=%d next=%d acpi=%d down=%d st=%d\n",
               Irp.Completed, Irp.StartedNext, AcpiCalls, Ext.PlatformPoweredDown, Ext.Common.DevicePowerState);
        return 0;
    }

    CurrentIrql = DISPATCH_LEVEL;
    if (SendDevicePower(PowerDeviceD0, PowerActionNone, &Irp) != STATUS_PENDING || !Irp.Pending || Irp.Completed ||
        QueuedRoutine == NULL || AcpiCalls != 1)
    {
        printf("  D0 at DISPATCH_LEVEL did not defer: pending=%d done=%d q=%p acpi=%d\n",
               Irp.Pending, Irp.Completed, (void *)QueuedRoutine, AcpiCalls);
        return 0;
    }
    CurrentIrql = PASSIVE_LEVEL;
    QueuedRoutine(QueuedDevice, QueuedContext);
    if (!Irp.Completed || !Irp.StartedNext || AcpiCalls != 2 || LastAcpiState != 0 ||
        Ext.PlatformPoweredDown || Ext.Common.DevicePowerState != PowerDeviceD0)
    {
        printf("  deferred D0 worker failed: done=%d next=%d acpi=%d down=%d st=%d\n",
               Irp.Completed, Irp.StartedNext, AcpiCalls, Ext.PlatformPoweredDown, Ext.Common.DevicePowerState);
        return 0;
    }
    return 1;
}

static int D3NeverAllocates(void)
{
    static const KIRQL Levels[] = { PASSIVE_LEVEL, DISPATCH_LEVEL };
    PPDO_DEVICE_EXTENSION Pdo;
    NTSTATUS Status;
    IRP Irp;
    int i;

    for (i = 0; i < 2; i++)
    {
        Setup(FALSE, FALSE);
        if (FdoCreatePdo(&RootFdo, &PciDev) != STATUS_SUCCESS || PciDev.Pdo == NULL)
            return 0;
        Pdo = PciDev.Pdo->DeviceExtension;
        if (Pdo->D3ColdWorkItem == NULL || Pdo->SystemPowerState != PowerSystemWorking || Pdo->HibernationFiles != 0)
            return 0;
        Pdo->Common.DevicePowerState = PowerDeviceD0;
        Pdo->PciDevice = &PciDev;
        Pdo->Fdo = &RootFdo;
        QueuedDevice = PciDev.Pdo;
        WorkItemAllocs = 0;
        WorkItemAllocFails = TRUE;
        CurrentIrql = Levels[i];
        memset(&Irp, 0, sizeof(Irp));
        Irp.Stack.MinorFunction = IRP_MN_SET_POWER;
        Irp.Stack.Parameters.Power.Type = DevicePowerState;
        Irp.Stack.Parameters.Power.State.DeviceState = PowerDeviceD3;
        Status = PdoPowerControl(PciDev.Pdo, &Irp);
        if (Levels[i] > PASSIVE_LEVEL)
        {
            if (Status != STATUS_PENDING || QueuedRoutine == NULL)
                return 0;
            CurrentIrql = PASSIVE_LEVEL;
            QueuedRoutine(QueuedDevice, QueuedContext);
        }
        if (!Irp.Completed || Irp.IoStatus.Status != STATUS_SUCCESS || WorkItemAllocs != 0 || AcpiCalls != 1 ||
            Pdo->Common.DevicePowerState != PowerDeviceD3)
        {
            printf("  D3 at IRQL %d: status=0x%x allocs=%d acpi=%d\n", Levels[i], (unsigned)Irp.IoStatus.Status, WorkItemAllocs, AcpiCalls);
            return 0;
        }
    }
    return 1;
}

static int PdoWithoutWorkItemIsNotCreated(void)
{
    Setup(FALSE, FALSE);
    WorkItemAllocFails = TRUE;
    if (FdoCreatePdo(&RootFdo, &PciDev) != STATUS_INSUFFICIENT_RESOURCES || PciDev.Pdo != NULL || DevicesCreated != 1 ||
        DevicesDeleted != 1)
        return 0;
    CreateStatus = STATUS_NOT_SUPPORTED;
    if (FdoCreatePdo(&RootFdo, &PciDev) != STATUS_NOT_SUPPORTED || PciDev.Pdo != NULL || DevicesDeleted != 1)
        return 0;
    CreateStatus = STATUS_SUCCESS;
    WorkItemAllocFails = FALSE;
    return FdoCreatePdo(&RootFdo, &PciDev) == STATUS_SUCCESS && PciDev.Pdo != NULL && DevicesDeleted == 1;
}

/* The power manager sends PowerActionNone with every device request: only the system request tells */
static int SystemShutdownDoesNotRequestD3Cold(void)
{
    IRP Irp;

    Setup(TRUE, FALSE);
    if (SendSystemPower(PowerSystemShutdown, PowerActionShutdownOff) != STATUS_SUCCESS ||
        SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_SUCCESS)
        return 0;
    return AcpiCalls == 1 && LastAcpiState == 3 && (LastAcpiFlags & ACPI_PCI_SET_POWER_FLAG_D3COLD) == 0 && Ext.PlatformPoweredDown;
}

static int HibernationPathDeviceStaysPowered(void)
{
    IRP Irp;

    Setup(TRUE, FALSE);
    SendUsage(&Ext, DeviceUsageTypeHibernation, TRUE);
    if (SendSystemPower(PowerSystemHibernate, PowerActionHibernate) != STATUS_SUCCESS)
        return 0;
    EventCount = 0;
    if (SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_SUCCESS || !Irp.Completed)
        return 0;
    if (AcpiCalls != 0 || FindEvent("PmcsrD3") >= 0 || FindEvent("SaveCfg") < 0 || Ext.PlatformPoweredDown ||
        ReportedPowerState != PowerDeviceD3 || Ext.Common.DevicePowerState != PowerDeviceD3)
    {
        printf("  hibernation D3: acpi=%d pmcsr=%d save=%d reported=%d\n", AcpiCalls, FindEvent("PmcsrD3"), FindEvent("SaveCfg"),
               ReportedPowerState);
        return 0;
    }
    if (SendSystemPower(PowerSystemWorking, PowerActionHibernate) != STATUS_SUCCESS)
        return 0;
    EventCount = 0;
    if (SendDevicePower(PowerDeviceD0, PowerActionNone, &Irp) != STATUS_SUCCESS || FindEvent("PmcsrD0") < 0 || FindEvent("RestoreCfg") < 0)
        return 0;
    if (SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_SUCCESS || AcpiCalls != 1 || !Ext.PlatformPoweredDown)
    {
        printf("  runtime D3 after the resume: acpi=%d\n", AcpiCalls);
        return 0;
    }
    return 1;
}

static int OtherDevicesPowerDownForHibernation(void)
{
    IRP Irp;

    Setup(FALSE, FALSE);
    SendUsage(&Ext, DeviceUsageTypePaging, TRUE);
    SendUsage(&Ext, DeviceUsageTypeHibernation, TRUE);
    SendUsage(&Ext, DeviceUsageTypeHibernation, FALSE);
    if (SendSystemPower(PowerSystemHibernate, PowerActionHibernate) != STATUS_SUCCESS ||
        SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_SUCCESS)
        return 0;
    return AcpiCalls == 1 && FindEvent("PmcsrD3") >= 0 && Ext.PlatformPoweredDown;
}

static int BridgesAboveTheHibernationFileStayPowered(void)
{
    static PDO_DEVICE_EXTENSION Disk;
    static FDO_DEVICE_EXTENSION BridgeFdoExt;
    static DEVICE_OBJECT BridgeFdo;
    IRP Irp;

    Setup(FALSE, FALSE);
    BridgeFdoExt.ParentPdo = &Ext;
    BridgeFdo.DeviceExtension = &BridgeFdoExt;
    Disk.Fdo = &BridgeFdo;
    SendUsage(&Disk, DeviceUsageTypeHibernation, TRUE);
    if (Disk.HibernationFiles != 1 || Ext.HibernationFiles != 1)
        return 0;
    if (SendSystemPower(PowerSystemHibernate, PowerActionHibernate) != STATUS_SUCCESS ||
        SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_SUCCESS || AcpiCalls != 0 || FindEvent("PmcsrD3") >= 0)
        return 0;
    SendUsage(&Disk, DeviceUsageTypeHibernation, FALSE);
    return Disk.HibernationFiles == 0 && Ext.HibernationFiles == 0;
}

static int DebugDeviceSkipsPlatformPower(void)
{
    IRP Irp;

    Setup(TRUE, TRUE);
    if (SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_SUCCESS || !Irp.Completed)
        return 0;
    return AcpiCalls == 0 && !Ext.PlatformPoweredDown;
}

static int NonAcpiDeviceLeavesPlatformPoweredDownFalse(void)
{
    IRP Irp;

    Setup(FALSE, FALSE);
    AcpiReturnStatus = STATUS_NOT_FOUND;
    if (SendDevicePower(PowerDeviceD3, PowerActionNone, &Irp) != STATUS_SUCCESS || !Irp.Completed)
        return 0;
    if (AcpiCalls != 1 || Ext.PlatformPoweredDown)
        return 0;
    if (SendDevicePower(PowerDeviceD0, PowerActionNone, &Irp) != STATUS_SUCCESS || !Irp.Completed)
        return 0;
    return AcpiCalls == 1;
}

static int Cases, Failures;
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
    if (!Child) { Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) ? " (crashed)" : "");
}

int main(void)
{
    Case("D3hot without D3cold enabled runs ACPI D3 after PMCSR and ACPI D0 before PMCSR", D3HotWithoutD3ColdRunsAcpiD3AndD0);
    Case("shutdown D3 runs ACPI D3hot without the D3cold flag even when D3cold is enabled", ShutdownRunsD3HotWithoutD3ColdFlag);
    Case("runtime D3 with D3cold enabled requests D3cold and recovers on D0", RuntimeD3ColdEnabledRequestsD3Cold);
    Case("D3 and D0 at DISPATCH_LEVEL defer ACPI transitions to the work item", DispatchLevelD3AndD0DeferToWorkItem);
    Case("D3 of a created PDO never allocates, at PASSIVE_LEVEL and at DISPATCH_LEVEL", D3NeverAllocates);
    Case("a PDO whose work item cannot be reserved is not created", PdoWithoutWorkItemIsNotCreated);
    Case("system shutdown does not request D3cold", SystemShutdownDoesNotRequestD3Cold);
    Case("a device in the hibernation path reports D3 but stays powered", HibernationPathDeviceStaysPowered);
    Case("a device outside the hibernation path powers down for hibernation", OtherDevicesPowerDownForHibernation);
    Case("the bridges above the hibernation file stay powered", BridgesAboveTheHibernationFileStayPowered);
    Case("debugging device skips ACPI platform power down", DebugDeviceSkipsPlatformPower);
    Case("device without ACPI node leaves PlatformPoweredDown false", NonAcpiDeviceLeavesPlatformPoweredDownFalse);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
