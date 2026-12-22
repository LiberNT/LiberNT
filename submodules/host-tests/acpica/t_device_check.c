/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device Check, Bus Check and table unloads add and remove the devices that come and go at run time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <acpi.h>
#include <accommon.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include "device_check_aml.h"
#include "wdsa_aml.h"
#include "hostosl.h"

static unsigned Checks, Failures;
static const char *Scenario;
#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: [%s] check failed: %s: ", __FILE__, __LINE__, Scenario, #e); printf(__VA_ARGS__); putchar('\n'); } } while (0)

#define NTAPI
#define VOID void
#define _In_
#define _In_opt_
#define UNREFERENCED_PARAMETER(x) (void)(x)
#undef ASSERT
#define ASSERT(x) do { if (!(x)) { printf("[%s] ASSERT %s failed\n", Scenario, #x); exit(1); } } while (0)
#define DPRINT1(...) do { } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define PASSIVE_LEVEL 0
#define Executive 0
#define KernelMode 0
#define DelayedWorkQueue 1
#define ReadPointerAcquire(P) __atomic_load_n((P), __ATOMIC_ACQUIRE)
#define WritePointerRelease(P, V) __atomic_store_n((P), (V), __ATOMIC_RELEASE)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef int32_t NTSTATUS;
typedef uint8_t KIRQL;
typedef void *PVOID;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { void *OwnerThread; int Initialized; } KMUTEX;
typedef struct { void *Owner; int Initialized; } FAST_MUTEX;
typedef struct { int Held; } KSPIN_LOCK;
typedef void (*PWORKER_THREAD_ROUTINE)(PVOID);
typedef struct { PWORKER_THREAD_ROUTINE WorkerRoutine; PVOID Parameter; int Queued; } WORK_QUEUE_ITEM;
static int CurrentThread;
#define KeGetCurrentThread() ((void *)&CurrentThread)
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT Self; } COMMON_DEVICE_DATA;
typedef struct { COMMON_DEVICE_DATA Common; LIST_ENTRY Link; ACPI_HANDLE AcpiHandle; BOOLEAN Missing; BOOLEAN PciRoot; } PDO_DEVICE_DATA, *PPDO_DEVICE_DATA;
typedef struct { LIST_ENTRY ListOfPDOs; FAST_MUTEX Mutex; } FDO_DEVICE_DATA, *PFDO_DEVICE_DATA;

static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;

    Head->Flink = Entry->Flink;
    Entry->Flink->Blink = Head;
    return Entry;
}

enum { ACPI_BUS_TYPE_DEVICE = 0 };
struct acpi_device_status { UINT32 present:1; UINT32 enabled:1; UINT32 show_in_ui:1; UINT32 functional:1; UINT32 reserved:28; };
struct acpi_device_flags { UINT32 hardware_id:1; };
struct acpi_device
{
    ACPI_HANDLE handle;
    PDEVICE_OBJECT pdo;
    struct acpi_device *parent;
    LIST_ENTRY departed;
    struct acpi_device_status status;
    struct acpi_device_flags flags;
    int detached;
};

static KIRQL KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }
static void KeInitializeMutex(KMUTEX *Mutex, int Level) { Mutex->OwnerThread = NULL; Mutex->Initialized = 1; }
static NTSTATUS KeWaitForSingleObject(KMUTEX *Mutex, int Reason, int Mode, int Alertable, void *Timeout)
{
    ASSERT(Mutex->Initialized && Mutex->OwnerThread == NULL);
    Mutex->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}
static void KeReleaseMutex(KMUTEX *Mutex, int Wait) { ASSERT(Mutex->OwnerThread == KeGetCurrentThread()); Mutex->OwnerThread = NULL; }
static void ExInitializeFastMutex(FAST_MUTEX *Mutex) { Mutex->Owner = NULL; Mutex->Initialized = 1; }
static void ExAcquireFastMutex(FAST_MUTEX *Mutex)
{
    ASSERT(Mutex->Initialized && Mutex->Owner == NULL);
    Mutex->Owner = KeGetCurrentThread();
}
static void ExReleaseFastMutex(FAST_MUTEX *Mutex) { ASSERT(Mutex->Owner == KeGetCurrentThread()); Mutex->Owner = NULL; }
static void KeInitializeSpinLock(KSPIN_LOCK *Lock) { Lock->Held = 0; }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *OldIrql) { ASSERT(!Lock->Held); Lock->Held = 1; *OldIrql = 0; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL OldIrql) { ASSERT(Lock->Held); Lock->Held = 0; }

static WORK_QUEUE_ITEM *QueuedWork;
static int WorkQueued;
#define ExInitializeWorkItem(Item, Routine, Context) ((Item)->WorkerRoutine = (Routine), (Item)->Parameter = (Context), (Item)->Queued = 0)
static void ExQueueWorkItem(WORK_QUEUE_ITEM *Item, int Queue)
{
    ASSERT(Queue == DelayedWorkQueue);
    ASSERT(!Item->Queued);
    Item->Queued = 1;
    QueuedWork = Item;
    WorkQueued++;
}

/* busmgr: the tree of struct acpi_device that acpi_bus_scan builds at boot, and the PDOs made from it */
#define MAX_DEVICES 32
static struct acpi_device Devices[MAX_DEVICES];
static DEVICE_OBJECT PdoObjects[MAX_DEVICES];
static PDO_DEVICE_DATA PdoData[MAX_DEVICES];
static int DeviceCount, PdoCount, Adds, PlugIns, Invalidations, Forwarded, FailAdd, Detaches;
static UINT32 ForwardedType;
static ACPI_HANDLE ForwardedHandle;
static PFDO_DEVICE_DATA PluggedFdo;
static KMUTEX *HeldLock;
static FDO_DEVICE_DATA Fdo;

void acpi_bus_data_handler(ACPI_HANDLE handle, void *context);

static int acpi_bus_get_device(ACPI_HANDLE handle, struct acpi_device **device)
{
    ACPI_STATUS Status = AcpiGetData(handle, acpi_bus_data_handler, (void **)device);

    if (ACPI_FAILURE(Status) || *device == NULL)
        return AE_NOT_FOUND;
    ASSERT(!(*device)->detached);
    return 0;
}

static int acpi_bus_get_status(struct acpi_device *device)
{
    UINT64 Sta = ACPI_STA_DEVICE_PRESENT | ACPI_STA_DEVICE_ENABLED | ACPI_STA_DEVICE_UI | ACPI_STA_DEVICE_FUNCTIONING;
    ACPI_OBJECT Result;
    ACPI_BUFFER Buffer = { sizeof(Result), &Result };
    ACPI_STATUS Status = AcpiEvaluateObjectTyped(device->handle, "_STA", NULL, &Buffer, ACPI_TYPE_INTEGER);

    if (ACPI_SUCCESS(Status))
        Sta = Result.Integer.Value;
    else if (Status != AE_NOT_FOUND)
        return -1;
    device->status.present = !!(Sta & ACPI_STA_DEVICE_PRESENT);
    device->status.enabled = !!(Sta & ACPI_STA_DEVICE_ENABLED);
    device->status.show_in_ui = !!(Sta & ACPI_STA_DEVICE_UI);
    device->status.functional = !!(Sta & ACPI_STA_DEVICE_FUNCTIONING);
    return 0;
}

static struct acpi_device *AddDevice(struct acpi_device *parent, ACPI_HANDLE handle)
{
    struct acpi_device *Device;
    ACPI_DEVICE_INFO *Info;

    ASSERT(DeviceCount < MAX_DEVICES);
    Device = &Devices[DeviceCount++];
    memset(Device, 0, sizeof(*Device));
    Device->handle = handle;
    Device->parent = parent;
    acpi_bus_get_status(Device);
    if (ACPI_SUCCESS(AcpiGetObjectInfo(handle, &Info)))
    {
        Device->flags.hardware_id = !!(Info->Valid & ACPI_VALID_HID);
        ACPI_FREE(Info);
    }
    if (handle != ACPI_ROOT_OBJECT)
        ASSERT(AcpiAttachData(handle, acpi_bus_data_handler, Device) == AE_OK);
    return Device;
}

/* The Device Check walk holds the namespace reader lock, so a table unload cannot free the nodes under it */
static void ExpectWalkLocked(void)
{
    ASSERT(HeldLock != NULL && HeldLock->OwnerThread == KeGetCurrentThread());
    CHECK(AcpiGbl_NamespaceRwLock.NumReaders != 0, "Device Check works on the namespace without the reader lock");
}

static int acpi_bus_add(struct acpi_device **child, struct acpi_device *parent, ACPI_HANDLE handle, int type)
{
    struct acpi_device *Existing;

    ASSERT(type == ACPI_BUS_TYPE_DEVICE);
    ASSERT(parent != NULL);
    ExpectWalkLocked();
    CHECK(acpi_bus_get_device(handle, &Existing) != 0, "acpi_bus_add for a node that already has a device");
    Adds++;
    if (FailAdd)
        return -12;
    *child = AddDevice(parent, handle);
    return 0;
}

static PDEVICE_OBJECT NewPdo(struct acpi_device *Device)
{
    PDEVICE_OBJECT Pdo;
    PPDO_DEVICE_DATA Data;

    ASSERT(PdoCount < MAX_DEVICES);
    Pdo = &PdoObjects[PdoCount];
    Data = &PdoData[PdoCount++];
    memset(Data, 0, sizeof(*Data));
    Pdo->DeviceExtension = Data;
    Data->Common.Self = Pdo;
    Data->AcpiHandle = Device->handle;
    ExAcquireFastMutex(&Fdo.Mutex);
    InsertTailList(&Fdo.ListOfPDOs, &Data->Link);
    ExReleaseFastMutex(&Fdo.Mutex);
    Device->pdo = Pdo;
    return Pdo;
}

static NTSTATUS Bus_PlugInDevice(struct acpi_device *Device, PFDO_DEVICE_DATA FdoData)
{
    ExpectWalkLocked();
    ASSERT(Device->pdo == NULL);
    PlugIns++;
    PluggedFdo = FdoData;
    NewPdo(Device);
    return STATUS_SUCCESS;
}

/* acpienum.c: the link devices, the debugger's device and inactive processor slots get no PDO */
static ACPI_HANDLE Unexposed;
static BOOLEAN Bus_ShouldPlugInDevice(struct acpi_device *Device)
{
    ExpectWalkLocked();
    return Device->status.present && Device->status.enabled && Device->flags.hardware_id && Device->handle != Unexposed;
}

static BOOLEAN BuspIsPciRootDevice(PPDO_DEVICE_DATA DeviceData)
{
    return DeviceData->PciRoot;
}

/* wake.c: the wait-wake IRP of a device whose PDO goes missing is completed */
#define MAX_WAKE_CANCELS 8
static ACPI_HANDLE WakeCancels[MAX_WAKE_CANCELS];
static int WakeCancelCount;
static void AcpiWakeCancelDevice(ACPI_HANDLE Handle)
{
    ExpectWalkLocked();
    ASSERT(WakeCancelCount < MAX_WAKE_CANCELS);
    WakeCancels[WakeCancelCount++] = Handle;
}

static BOOLEAN WakeCancelled(ACPI_HANDLE Handle)
{
    for (int Index = 0; Index < WakeCancelCount; Index++)
    {
        if (WakeCancels[Index] == Handle)
            return TRUE;
    }
    return FALSE;
}

static void Bus_InvalidateUnreportedRelations(PFDO_DEVICE_DATA FdoData)
{
    ASSERT(FdoData == &Fdo);
    Invalidations++;
}

static void acpi_bus_notify(ACPI_HANDLE handle, UINT32 type, void *data)
{
    Forwarded++;
    ForwardedType = type;
    ForwardedHandle = handle;
}

/* bus.c: frees a device whose namespace node is gone, outside the ACPICA locks */
static void acpi_bus_detach(struct acpi_device *device)
{
    ASSERT(HeldLock != NULL && HeldLock->OwnerThread == KeGetCurrentThread());
    ASSERT(AcpiGbl_MutexInfo[ACPI_MTX_NAMESPACE].ThreadId == ACPI_MUTEX_NOT_ACQUIRED);
    ASSERT(!device->detached);
    CHECK(device->pdo == NULL, "device detached with a PDO");
    Detaches++;
    device->detached = 1;
}

#include "device_check_code.h"

static ACPI_HANDLE Handle(const char *Path)
{
    ACPI_HANDLE Result = NULL;

    CHECK(AcpiGetHandle(NULL, (ACPI_STRING)Path, &Result) == AE_OK, "no %s", Path);
    return Result;
}

static struct acpi_device *DeviceOf(const char *Path)
{
    ACPI_HANDLE Node;
    struct acpi_device *Device = NULL;

    if (ACPI_FAILURE(AcpiGetHandle(NULL, (ACPI_STRING)Path, &Node)))
        return NULL;
    acpi_bus_get_device(Node, &Device);
    return Device;
}

static void Run(const char *Method)
{
    ACPI_STATUS Status = AcpiEvaluateObject(NULL, (ACPI_STRING)Method, NULL, NULL);

    CHECK(Status == AE_OK, "%s: %s", Method, AcpiFormatException(Status));
    HostOslRunQueued();
}

static void Reset(void)
{
    Adds = PlugIns = Invalidations = Forwarded = FailAdd = Detaches = WorkQueued = WakeCancelCount = 0;
    ForwardedType = 0xFFFFFFFF;
    ForwardedHandle = NULL;
}

static PPDO_DEVICE_DATA PdoOf(struct acpi_device *Device)
{
    return Device != NULL && Device->pdo != NULL ? Device->pdo->DeviceExtension : NULL;
}

static void RunDeparture(void)
{
    WORK_QUEUE_ITEM *Item = QueuedWork;

    CHECK(Item != NULL && Item->Queued, "no departure work queued");
    if (Item == NULL || !Item->Queued)
        return;
    Item->Queued = 0;
    QueuedWork = NULL;
    Item->WorkerRoutine(Item->Parameter);
    CHECK(AcpiDeviceCheckLock.OwnerThread == NULL, "lock left held");
    CHECK(Fdo.Mutex.Owner == NULL, "FDO mutex left held");
}

/* A handle of a deleted node must read as one ACPICA rejects, never as the freed node or as NULL (the root) */
static void ExpectDeparted(ACPI_HANDLE Handle, const char *What)
{
    struct acpi_device *Device;

    CHECK(Handle == AcpiDepartedHandle, "%s still holds handle %p", What, Handle);
    CHECK(Handle != NULL && Handle != ACPI_ROOT_OBJECT, "%s reads as the root", What);
    CHECK(AcpiEvaluateObject(Handle, "_STA", NULL, NULL) == AE_BAD_PARAMETER, "%s: _STA evaluated", What);
    CHECK(acpi_bus_get_device(Handle, &Device) != 0, "%s still has a device", What);
}

int main(void)
{
    struct acpi_device *Root, *Sb, *I2c1, *I2c2, *I2c3, *Tchp, *Tchb, *Acmu, *Acm2, *Pci0, *Gpu0;
    PPDO_DEVICE_DATA I2c1Pdo, AcmuPdo, OldAcmuPdo, TchpPdo, TchbPdo, Pci0Pdo, Gpu0Pdo;
    ACPI_HANDLE Node, AcmuNode;
    ACPI_STATUS Status;

    Scenario = "setup";
    HostOslBuildTables(DeviceCheckAml, WdsaAml);
    CHECK(AcpiInitializeSubsystem() == AE_OK, "subsystem");
    CHECK(AcpiInitializeTables(NULL, 4, FALSE) == AE_OK, "tables");
    Status = AcpiLoadTables();
    CHECK(Status == AE_OK, "loading the table: %s", AcpiFormatException(Status));
    CHECK(AcpiInitializeObjects(ACPI_FULL_INITIALIZATION) == AE_OK, "objects");
    CHECK(AcpiInstallNotifyHandler(ACPI_ROOT_OBJECT, ACPI_SYSTEM_NOTIFY, AcpiSystemNotify, NULL) == AE_OK, "notify handler");
    CHECK(ACPI_FAILURE(AcpiGetHandle(NULL, "\\_SB.I2C1.ACMU", &Node)), "ACMU exists before LoadTable");
    if (Failures != 0)
        return 1;

    InitializeListHead(&Fdo.ListOfPDOs);
    ExInitializeFastMutex(&Fdo.Mutex);
    AcpiDeviceCheckInitialize(&Fdo);
    HeldLock = &AcpiDeviceCheckLock;

    /* The tree acpi_bus_scan leaves at boot: TCHP is absent, so neither it nor its child got a PDO */
    Root = AddDevice(NULL, ACPI_ROOT_OBJECT);
    Sb = AddDevice(Root, Handle("\\_SB"));
    I2c1 = AddDevice(Sb, Handle("\\_SB.I2C1"));
    I2c1Pdo = NewPdo(I2c1)->DeviceExtension;
    I2c2 = AddDevice(Sb, Handle("\\_SB.I2C2"));
    NewPdo(I2c2);
    Tchp = AddDevice(I2c2, Handle("\\_SB.I2C2.TCHP"));
    Tchb = AddDevice(Tchp, Handle("\\_SB.I2C2.TCHP.TCHB"));
    Pci0 = AddDevice(Sb, Handle("\\_SB.PCI0"));
    Pci0Pdo = NewPdo(Pci0)->DeviceExtension;
    Pci0Pdo->PciRoot = TRUE;
    Gpu0 = AddDevice(Pci0, Handle("\\_SB.PCI0.GPU0"));
    Gpu0Pdo = NewPdo(Gpu0)->DeviceExtension;
    I2c3 = AddDevice(Sb, Handle("\\_SB.I2C3"));
    CHECK(!Tchp->status.present && Tchb->status.present, "boot status of TCHP and TCHB");

    Scenario = "before the boot enumeration";
    Reset();
    Run("\\_SB.I2C1.NSLF");
    CHECK(Adds == 0 && PlugIns == 0 && Invalidations == 0,
          "Device Check acted on before the boot enumeration was done: %d adds, %d PDOs", Adds, PlugIns);
    CHECK(Forwarded == 1 && ForwardedType == ACPI_NOTIFY_DEVICE_CHECK && ForwardedHandle == I2c1->handle,
          "not forwarded to busmgr: %d", Forwarded);

    AcpiDeviceCheckStart();
    CHECK(AcpiDeviceCheckLock.OwnerThread == NULL, "lock left held");

    Scenario = "Device Check on a device with nothing new";
    Reset();
    Run("\\_SB.I2C1.NSLF");
    CHECK(Adds == 0 && PlugIns == 0 && Invalidations == 0, "%d adds, %d PDOs, %d invalidations", Adds, PlugIns, Invalidations);
    CHECK(Forwarded == 1, "not forwarded");

    Scenario = "Device Check after LoadTable";
    Reset();
    Run("\\_SB.I2C1.LATB");
    Acmu = DeviceOf("\\_SB.I2C1.ACMU");
    Acm2 = DeviceOf("\\_SB.I2C1.ACM2");
    CHECK(Acmu != NULL && Acmu->parent == I2c1, "ACMU not added under I2C1");
    CHECK(Acmu != NULL && Acmu->pdo != NULL, "ACMU has no PDO");
    CHECK(Acm2 != NULL && Acm2->parent == I2c1 && Acm2->pdo == NULL, "absent ACM2: device %p, PDO %p", (void *)Acm2,
          Acm2 ? (void *)Acm2->pdo : NULL);
    CHECK(Adds == 2 && PlugIns == 1, "%d adds, %d PDOs, expected 2 and 1", Adds, PlugIns);
    CHECK(PluggedFdo == &Fdo, "PDO made on another FDO");
    CHECK(Invalidations == 1, "%d bus relation invalidations, expected 1", Invalidations);
    CHECK(Forwarded == 1 && ForwardedType == ACPI_NOTIFY_DEVICE_CHECK && Acmu != NULL && ForwardedHandle == Acmu->handle,
          "not forwarded to busmgr");
    CHECK(I2c1->pdo == I2c1Pdo->Common.Self && Tchp->pdo == NULL && Tchb->pdo == NULL && I2c3->pdo == NULL,
          "another scope was touched");
    CHECK(AcpiDeviceCheckLock.OwnerThread == NULL, "lock left held");
    if (Acmu == NULL || Acm2 == NULL)
        return 1;

    Scenario = "second Device Check";
    Reset();
    Run("\\_SB.I2C1.NACM");
    CHECK(Adds == 0 && PlugIns == 0 && Invalidations == 0, "repeated: %d adds, %d PDOs, %d invalidations", Adds, PlugIns,
          Invalidations);
    CHECK(Forwarded == 1, "not forwarded");

    Scenario = "Unload of the table, Device Check queued (Surface cover detach)";
    Reset();
    AcmuPdo = PdoOf(Acmu);
    AcmuNode = Acmu->handle;
    Run("\\_SB.I2C1.ULTB");
    CHECK(ACPI_FAILURE(AcpiGetHandle(NULL, "\\_SB.I2C1.ACMU", &Node)), "ACMU still in the namespace");
    ExpectDeparted(Acmu->handle, "ACMU device");
    ExpectDeparted(Acm2->handle, "ACM2 device");
    ExpectDeparted(AcmuPdo->AcpiHandle, "ACMU PDO");
    CHECK(AcmuPdo->Missing, "ACMU PDO not missing");
    CHECK(Acmu->pdo == NULL, "ACMU device still points to its PDO");
    CHECK(!I2c1Pdo->Missing && I2c1Pdo->AcpiHandle == I2c1->handle, "I2C1 PDO touched");
    CHECK(Adds == 0 && PlugIns == 0 && Detaches == 0 && Invalidations == 0,
          "work done inside the unload: %d adds, %d PDOs, %d detaches, %d invalidations", Adds, PlugIns, Detaches, Invalidations);
    CHECK(WorkQueued == 1, "%d departure work items queued, expected 1", WorkQueued);
    RunDeparture();
    CHECK(Detaches == 2 && Acmu->detached && Acm2->detached, "%d devices detached, expected ACMU and ACM2", Detaches);
    CHECK(Invalidations == 1, "%d bus relation invalidations, expected 1", Invalidations);
    CHECK(!I2c1->detached && !Tchp->detached, "a device of another table detached");

    Scenario = "LoadTable again after the Unload";
    Reset();
    OldAcmuPdo = AcmuPdo;
    Run("\\_SB.I2C1.LATB");
    Acmu = DeviceOf("\\_SB.I2C1.ACMU");
    Acm2 = DeviceOf("\\_SB.I2C1.ACM2");
    AcmuPdo = PdoOf(Acmu);
    CHECK(Acmu != NULL && Acm2 != NULL && Adds == 2 && PlugIns == 1, "%d adds, %d PDOs, expected 2 and 1", Adds, PlugIns);
    CHECK(AcmuPdo != NULL && AcmuPdo != OldAcmuPdo && !AcmuPdo->Missing, "ACMU not exposed again");
    CHECK(OldAcmuPdo->Missing && OldAcmuPdo->AcpiHandle == AcpiDepartedHandle, "old ACMU PDO revived");
    CHECK(Invalidations == 1 && WorkQueued == 0, "%d invalidations, %d work items", Invalidations, WorkQueued);
    if (Acmu == NULL || Acm2 == NULL || AcmuPdo == NULL)
        return 1;

    Scenario = "Device Check finds ACMU gone (_STA)";
    Reset();
    AcmuNode = Acmu->handle;
    Run("\\_SB.I2C1.DACM");
    CHECK(AcmuPdo->Missing, "ACMU PDO not missing");
    ExpectDeparted(AcmuPdo->AcpiHandle, "missing ACMU PDO, whose device a new PDO gets when it comes back");
    CHECK(Acmu->handle == AcmuNode, "ACMU device handle dropped while the node exists");
    CHECK(WakeCancelCount == 1 && WakeCancelled(AcmuNode), "wait-wake of the missing PDO left pending: %d cancels", WakeCancelCount);
    CHECK(Acmu->pdo == NULL, "ACMU device still points to its missing PDO");
    CHECK(DeviceOf("\\_SB.I2C1.ACMU") == Acmu, "ACMU device dropped while the node exists");
    CHECK(Adds == 0 && PlugIns == 0 && Detaches == 0 && WorkQueued == 0, "%d adds, %d PDOs, %d detaches", Adds, PlugIns, Detaches);
    CHECK(Invalidations == 1, "%d bus relation invalidations, expected 1", Invalidations);
    CHECK(!I2c1Pdo->Missing, "I2C1 PDO missing");

    Scenario = "Unload of the table while ACMU's PDO is missing";
    Reset();
    Run("\\_SB.I2C1.ULTB");
    ExpectDeparted(AcmuPdo->AcpiHandle, "missing ACMU PDO");
    ExpectDeparted(Acmu->handle, "ACMU device");
    CHECK(WorkQueued == 1, "%d departure work items queued", WorkQueued);
    RunDeparture();
    CHECK(Detaches == 2, "%d devices detached, expected 2", Detaches);

    Scenario = "Bus Check after a _STA change";
    Reset();
    Run("\\_SB.I2C2.ATCH");
    CHECK(Tchp->pdo != NULL, "TCHP present now, no PDO");
    CHECK(Tchb->pdo != NULL, "child of TCHP has no PDO");
    CHECK(Adds == 0 && PlugIns == 2 && Invalidations == 1, "%d adds, %d PDOs, %d invalidations", Adds, PlugIns, Invalidations);
    CHECK(Forwarded == 1 && ForwardedType == ACPI_NOTIFY_BUS_CHECK, "not forwarded");
    CHECK(I2c3->pdo == NULL, "Bus Check on I2C2 exposed its sibling I2C3");

    Scenario = "Bus Check finds TCHP gone: its child goes with it";
    Reset();
    TchpPdo = PdoOf(Tchp);
    TchbPdo = PdoOf(Tchb);
    Run("\\_SB.I2C2.DTCH");
    CHECK(TchpPdo != NULL && TchpPdo->Missing && Tchp->pdo == NULL, "TCHP PDO not missing");
    CHECK(TchbPdo != NULL && TchbPdo->Missing && Tchb->pdo == NULL, "TCHB PDO, under an absent TCHP, not missing");
    CHECK(TchpPdo != NULL && TchpPdo->AcpiHandle == AcpiDepartedHandle && TchbPdo != NULL && TchbPdo->AcpiHandle == AcpiDepartedHandle,
          "missing PDOs still reach the devices");
    CHECK(WakeCancelCount == 2 && WakeCancelled(Tchp->handle) && WakeCancelled(Tchb->handle), "%d wait-wake cancels", WakeCancelCount);
    CHECK(PdoOf(I2c2) != NULL && !PdoOf(I2c2)->Missing, "I2C2 PDO missing");
    CHECK(Adds == 0 && PlugIns == 0 && Invalidations == 1 && WorkQueued == 0, "%d adds, %d PDOs, %d invalidations", Adds,
          PlugIns, Invalidations);

    Scenario = "Bus Check finds TCHP back";
    Reset();
    Run("\\_SB.I2C2.ATCH");
    CHECK(PdoOf(Tchp) != NULL && PdoOf(Tchp) != TchpPdo, "TCHP not exposed again");
    CHECK(PdoOf(Tchb) != NULL && PdoOf(Tchb) != TchbPdo, "TCHB not exposed again");
    CHECK(PlugIns == 2 && Invalidations == 1, "%d PDOs, %d invalidations", PlugIns, Invalidations);
    CHECK(TchpPdo->AcpiHandle != Tchp->handle && TchbPdo->AcpiHandle != Tchb->handle,
          "the old PDOs share the devices of the new ones: their REMOVE would power them down");

    Scenario = "Device Check skips the devices the boot enumeration does not expose";
    Reset();
    Unexposed = I2c3->handle;
    Run("\\_SB.I2C1.NSLF");
    Unexposed = NULL;
    CHECK(I2c3->pdo == NULL, "a device the boot enumeration leaves out exposed by a Device Check");
    CHECK(PlugIns == 0, "%d PDOs", PlugIns);

    Scenario = "Device Check re-enumerates the parent";
    Reset();
    Run("\\_SB.I2C1.NSLF");
    CHECK(I2c3->pdo != NULL, "I2C3, present now, not exposed by a Device Check on its sibling");
    CHECK(Adds == 0 && PlugIns == 1 && Invalidations == 1, "%d adds, %d PDOs, %d invalidations", Adds, PlugIns, Invalidations);

    Scenario = "Device Check finds a PCI root absent but functioning: its children go with it";
    Reset();
    Run("\\_SB.PCI0.DPCI");
    CHECK(Pci0Pdo->Missing && Pci0->pdo == NULL, "PCI root PDO not missing");
    CHECK(Gpu0Pdo->Missing && Gpu0->pdo == NULL, "PDO under the missing PCI root, whose PDO it is a child of, not missing");
    CHECK(Pci0Pdo->AcpiHandle == AcpiDepartedHandle && Gpu0Pdo->AcpiHandle == AcpiDepartedHandle, "missing PDOs still reach the devices");
    CHECK(PdoOf(I2c1) != NULL && !PdoOf(I2c1)->Missing && PdoOf(I2c2) != NULL && !PdoOf(I2c2)->Missing, "a sibling went missing");
    CHECK(PlugIns == 0 && Invalidations == 1, "%d PDOs, %d invalidations", PlugIns, Invalidations);

    Scenario = "other notifications";
    Reset();
    Run("\\_SB.I2C1.NWAK");
    CHECK(Adds == 0 && PlugIns == 0 && Invalidations == 0 && Forwarded == 1 && ForwardedType == ACPI_NOTIFY_DEVICE_WAKE,
          "Device Wake: %d adds, %d PDOs, %d forwarded", Adds, PlugIns, Forwarded);

    Scenario = "AcpiTerminate deletes the namespace";
    Reset();
    QueuedWork = NULL;
    CHECK(AcpiTerminate() == AE_OK, "terminate");
    CHECK(WorkQueued == 0, "termination taken for a departure: %d work items", WorkQueued);
    CHECK(!I2c1Pdo->Missing, "termination marked a PDO missing");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
