/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI PDOs of departed devices are reported missing, then deleted on IRP_MN_REMOVE_DEVICE
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <stdint.h>

static unsigned Checks, Failures;
static const char *Scenario;
#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: [%s] check failed: %s: ", __FILE__, __LINE__, Scenario, #e); printf(__VA_ARGS__); putchar('\n'); } } while (0)

#define VOID void
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define ASSERT(x) do { if (!(x)) { printf("[%s] ASSERT %s failed\n", Scenario, #x); exit(1); } } while (0)
#define DPRINT(...) do { } while (0)
#define DPRINT1(...) do { } while (0)
#define PAGED_CODE() do { } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define RtlCopyMemory memcpy
#define max(a, b) ((a) > (b) ? (a) : (b))
#define PagedPool 1
#define BusRelations 0
typedef int32_t NTSTATUS;
typedef uint8_t BOOLEAN, *PBOOLEAN, UCHAR;
typedef uint32_t ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID, *ACPI_HANDLE;
typedef uint16_t WCHAR, *PWCHAR;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Held; } FAST_MUTEX;
#define DO_DEVICE_INITIALIZING 0x80
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;
typedef enum { NotStarted, Started } DEVICE_PNP_STATE;
typedef struct { PVOID DeviceExtension; ULONG Flags; int References; int Deleted; int Invalidations; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct
{
    PDEVICE_OBJECT Self;
    BOOLEAN IsFDO;
    DEVICE_PNP_STATE DevicePnPState;
    DEVICE_PNP_STATE PreviousPnPState;
    DEVICE_POWER_STATE DevicePowerState;
    int SystemPowerState;
} COMMON_DEVICE_DATA;
#define INITIALIZE_PNP_STATE(_Data_) (_Data_).DevicePnPState = NotStarted; (_Data_).PreviousPnPState = NotStarted;
typedef struct
{
    COMMON_DEVICE_DATA Common;
    PDEVICE_OBJECT ParentFdo;
    LIST_ENTRY Link;
    ACPI_HANDLE AcpiHandle;
    PWCHAR HardwareIDs;
    BOOLEAN Reported;
    BOOLEAN Enumerated;
    BOOLEAN DockDevice;
    PDEVICE_OBJECT ParentPciRoot;
    BOOLEAN Missing;
    BOOLEAN ReportedMissing;
    BOOLEAN Ready;
    int ReadyQueries;
    int Cleanups;
} PDO_DEVICE_DATA, *PPDO_DEVICE_DATA;
typedef struct
{
    COMMON_DEVICE_DATA Common;
    PDEVICE_OBJECT UnderlyingPDO;
    LIST_ENTRY ListOfPDOs;
    ULONG NumPDOs;
    FAST_MUTEX Mutex;
} FDO_DEVICE_DATA, *PFDO_DEVICE_DATA;
typedef struct { ULONG Count; PDEVICE_OBJECT Objects[1]; } DEVICE_RELATIONS, *PDEVICE_RELATIONS;
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; } IRP, *PIRP;

static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}
static BOOLEAN RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
    Entry->Flink = Entry->Blink = NULL;
    return FALSE;
}
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;

    RemoveEntryList(Entry);
    return Entry;
}

static FAST_MUTEX *FdoMutex;
static int FailAt, AllocationCalls, Allocations, Deletions;
static void ExAcquireFastMutex(FAST_MUTEX *Mutex) { ASSERT(!Mutex->Held); Mutex->Held = 1; }
static PDEVICE_OBJECT WatchedPdo;
static int ListedInitializing;
static BOOLEAN Listed(PPDO_DEVICE_DATA Data);
/* Once the FDO mutex is released, another thread can find a listed PDO: it must be initialized by then */
static void ExReleaseFastMutex(FAST_MUTEX *Mutex)
{
    ASSERT(Mutex->Held);
    if (WatchedPdo != NULL && Listed(WatchedPdo->DeviceExtension) && (WatchedPdo->Flags & DO_DEVICE_INITIALIZING))
        ListedInitializing++;
    Mutex->Held = 0;
}
static void *ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{
    if (FailAt != 0 && ++AllocationCalls == FailAt)
        return NULL;
    Allocations++;
    return malloc(Size);
}
static void ExFreePool(void *P) { Allocations--; free(P); }
static void ExFreePoolWithTag(void *P, ULONG Tag) { ExFreePool(P); }
static void ObReferenceObject(PDEVICE_OBJECT Object) { ASSERT(!Object->Deleted || Object->References > 0); Object->References++; }
static void ObDereferenceObject(PDEVICE_OBJECT Object) { ASSERT(Object->References > 0); Object->References--; }
static void IoInvalidateDeviceRelations(PDEVICE_OBJECT Object, int Type)
{
    ASSERT(Type == BusRelations);
    CHECK(!Object->Deleted, "bus relations of a deleted PDO invalidated");
    Object->Invalidations++;
}
static void IoDeleteDevice(PDEVICE_OBJECT Object)
{
    PPDO_DEVICE_DATA PdoData = Object->DeviceExtension;

    ASSERT(!FdoMutex->Held);
    ASSERT(!Object->Deleted);
    ASSERT(IsListEmpty(&PdoData->Link));
    Object->Deleted = 1;
    Deletions++;
}
static BOOLEAN BuspAreConnectionControllersReady(PPDO_DEVICE_DATA PdoData)
{
    ASSERT(!FdoMutex->Held);
    ASSERT(PdoData->Common.Self->References > 0);
    PdoData->ReadyQueries++;
    return PdoData->Ready;
}
static void AcpiInterfaceResetNotifications(PPDO_DEVICE_DATA PdoData) { PdoData->Cleanups++; }
static void AcpiGsbRegionClose(PPDO_DEVICE_DATA PdoData) { }
static void AcpiGpioEventsFree(PPDO_DEVICE_DATA PdoData) { }

static NTSTATUS Bus_DestroyPdo(PDEVICE_OBJECT Device, PPDO_DEVICE_DATA PdoData);

static char DepartedNode[64];
static ACPI_HANDLE const AcpiDepartedHandle = DepartedNode;

#define ACPI_STATE_UNKNOWN 0xFF
#define ACPI_STATE_D0 0
#define ACPI_STATE_D1 1
#define ACPI_STATE_D2 2
#define ACPI_STATE_D3_HOT 3
#define ACPI_SUCCESS(s) ((s) == 0)
#define ACPI_FAILURE(s) ((s) != 0)
typedef uint32_t ACPI_STATUS, UINT32;
static int acpi_bus_get_power(ACPI_HANDLE Handle, int *State) { *State = ACPI_STATE_D0; return 0; }
static ACPI_STATUS AcpiGetHandle(ACPI_HANDLE Parent, const char *Path, ACPI_HANDLE *Handle) { return 5; }

#include "pdo_removal_code.h"
#include "pdo_snapshot_code.h"

/* busmgr's device tree, as acpi_bus_add links it */
struct list_head { struct list_head *next, *prev; };
#define list_entry(ptr, type, member) CONTAINING_RECORD(ptr, type, member)
static void INIT_LIST_HEAD(struct list_head *List) { List->next = List->prev = List; }
static int list_empty(const struct list_head *Head) { return Head->next == Head; }
static void list_add_tail(struct list_head *Entry, struct list_head *Head)
{
    Entry->next = Head;
    Entry->prev = Head->prev;
    Head->prev->next = Entry;
    Head->prev = Entry;
}
static void list_del(struct list_head *Entry)
{
    Entry->prev->next = Entry->next;
    Entry->next->prev = Entry->prev;
    Entry->next = Entry->prev = NULL;
}
static void list_del_init(struct list_head *Entry)
{
    list_del(Entry);
    INIT_LIST_HEAD(Entry);
}
#define ACPI_BUS_REMOVAL_EJECT 1
#define ACPI_NOTIFY_BUS_CHECK 0
#define ACPI_NOTIFY_DEVICE_CHECK 1
#define ACPI_NOTIFY_DEVICE_WAKE 2
#define ACPI_NOTIFY_EJECT_REQUEST 3
#define ACPI_NOTIFY_DEVICE_CHECK_LIGHT 4
#define ACPI_NOTIFY_FREQUENCY_MISMATCH 5
#define ACPI_NOTIFY_BUS_MODE_MISMATCH 6
#define ACPI_NOTIFY_POWER_FAULT 7
#define ACPI_DRIVER_ALL_NOTIFY_EVENTS 0x1
#define STRUCT_TO_INT(s) (*((int *)&s))
struct acpi_device;
struct acpi_driver { unsigned int flags; struct { void (*notify)(struct acpi_device *, UINT32); } ops; };
struct acpi_device_status { UINT32 present:1; UINT32 enabled:1; UINT32 show_in_ui:1; UINT32 functional:1; UINT32 reserved:28; };
struct acpi_device
{
    ACPI_HANDLE handle;
    PDEVICE_OBJECT pdo;
    struct acpi_device *parent;
    struct list_head children;
    struct list_head node;
    struct acpi_driver *driver;
    struct acpi_device_status status;
    struct { char bus_id[5]; } pnp;
    int removed;
};
#define NODE_TO_DEVICE(n) (list_entry(n, struct acpi_device, node))
static int Removes;
static int acpi_bus_remove(struct acpi_device *device, int type)
{
    ASSERT(type == ACPI_BUS_REMOVAL_EJECT);
    ASSERT(!device->removed);
    ASSERT(device->parent == NULL && list_empty(&device->children));
    device->removed = 1;
    Removes++;
    return 0;
}


/* Device status belongs to the Device Check walk, which holds AcpiDeviceCheckLock: busmgr's notify path must leave it */
static struct acpi_device *NotifiedDevice;
static int StatusReads, Wakes, SlotNotifies, DriverNotifies;
static int acpi_bus_get_device(ACPI_HANDLE handle, struct acpi_device **device)
{
    *device = NotifiedDevice != NULL && NotifiedDevice->handle == handle ? NotifiedDevice : NULL;
    return *device == NULL;
}
static int acpi_bus_get_status(struct acpi_device *device)
{
    StatusReads++;
    device->status.present = device->status.enabled = device->status.functional = 1;
    return 0;
}
static void AcpiPciSlotNotify(ACPI_HANDLE Handle, UINT32 Type) { SlotNotifies++; }
static void AcpiWakeSignal(ACPI_HANDLE Handle) { Wakes++; }
static void DriverNotify(struct acpi_device *Device, UINT32 Type) { DriverNotifies++; }

#include "bus_detach_code.h"

#define MAX_PDOS 16
static FDO_DEVICE_DATA Fdo;
static DEVICE_OBJECT FdoObject, UnderlyingPdo;
static DEVICE_OBJECT PdoObjects[MAX_PDOS];
static PDO_DEVICE_DATA PdoData[MAX_PDOS];
static int PdoCount;
static char Nodes[MAX_PDOS];

/* The Nth allocation from now fails */
static void FailAllocation(int Nth)
{
    FailAt = Nth;
    AllocationCalls = 0;
}

static PPDO_DEVICE_DATA NewPdo(BOOLEAN Ready, PDEVICE_OBJECT ParentPciRoot)
{
    PPDO_DEVICE_DATA Data = &PdoData[PdoCount];
    PDEVICE_OBJECT Pdo = &PdoObjects[PdoCount];

    ASSERT(PdoCount < MAX_PDOS);
    memset(Data, 0, sizeof(*Data));
    memset(Pdo, 0, sizeof(*Pdo));
    Pdo->DeviceExtension = Data;
    Data->Common.Self = Pdo;
    Data->ParentFdo = &FdoObject;
    Data->AcpiHandle = &Nodes[PdoCount];
    Data->Ready = Ready;
    Data->ParentPciRoot = ParentPciRoot;
    PdoCount++;
    ExAcquireFastMutex(&Fdo.Mutex);
    InsertTailList(&Fdo.ListOfPDOs, &Data->Link);
    Fdo.NumPDOs++;
    ExReleaseFastMutex(&Fdo.Mutex);
    return Data;
}

static BOOLEAN Listed(PPDO_DEVICE_DATA Data)
{
    PLIST_ENTRY Entry;

    for (Entry = Fdo.ListOfPDOs.Flink; Entry != &Fdo.ListOfPDOs; Entry = Entry->Flink)
    {
        if (Entry == &Data->Link)
            return TRUE;
    }
    return FALSE;
}

/* What devcheck.c does to the PDO of a device that is gone */
static void GoMissing(PPDO_DEVICE_DATA Data)
{
    ExAcquireFastMutex(&Fdo.Mutex);
    Data->Missing = TRUE;
    Data->AcpiHandle = AcpiDepartedHandle;
    ExReleaseFastMutex(&Fdo.Mutex);
}

static PDEVICE_RELATIONS Query(PDEVICE_OBJECT ParentPciRoot, NTSTATUS *Status)
{
    IRP Irp = { { ParentPciRoot ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED, 0 } };

    *Status = Bus_QueryChildRelations(&Fdo, ParentPciRoot, &Irp);
    CHECK(!Fdo.Mutex.Held, "FDO mutex left held");
    return NT_SUCCESS(*Status) ? (PDEVICE_RELATIONS)Irp.IoStatus.Information : NULL;
}

static BOOLEAN Reports(PDEVICE_RELATIONS Relations, PPDO_DEVICE_DATA Data)
{
    ULONG Index;

    for (Index = 0; Relations != NULL && Index < Relations->Count; Index++)
    {
        if (Relations->Objects[Index] == Data->Common.Self)
            return TRUE;
    }
    return FALSE;
}

static void Release(PDEVICE_RELATIONS Relations)
{
    ULONG Index;

    if (Relations == NULL)
        return;
    for (Index = 0; Index < Relations->Count; Index++)
        ObDereferenceObject(Relations->Objects[Index]);
    ExFreePool(Relations);
}

/* What the PDO's IRP_MN_REMOVE_DEVICE handler does once the IRP is completed */
static BOOLEAN Remove(PPDO_DEVICE_DATA Data)
{
    BOOLEAN Destroy = Bus_UnlinkMissingPdo(Data);

    CHECK(!Fdo.Mutex.Held, "FDO mutex left held");
    if (Destroy)
        Bus_DestroyPdo(Data->Common.Self, Data);
    return Destroy;
}

static void ExpectNoReferences(void)
{
    int Index;

    for (Index = 0; Index < PdoCount; Index++)
        CHECK(PdoObjects[Index].References == 0, "PDO %d keeps %d references", Index, PdoObjects[Index].References);
}

static struct acpi_device *TreeDevice(struct acpi_device *Device, struct acpi_device *Parent)
{
    memset(Device, 0, sizeof(*Device));
    INIT_LIST_HEAD(&Device->children);
    Device->parent = Parent;
    if (Parent)
        list_add_tail(&Device->node, &Parent->children);
    else
        INIT_LIST_HEAD(&Device->node);
    return Device;
}

int main(void)
{
    PPDO_DEVICE_DATA A, B, C, Root, D, E, F, G, H, J, Root2, K, L;
    PDEVICE_RELATIONS Relations;
    NTSTATUS Status;
    ACPI_HANDLE *Handles;
    ULONG Count;
    struct acpi_device P, X, Y, Z, W, N;
    static struct acpi_driver Driver;
    static struct acpi_driver NotifyDriver = { ACPI_DRIVER_ALL_NOTIFY_EVENTS, { DriverNotify } };
    struct acpi_device_status Before;
    static const UINT32 SystemNotifies[] = { ACPI_NOTIFY_BUS_CHECK, ACPI_NOTIFY_DEVICE_CHECK, ACPI_NOTIFY_DEVICE_WAKE };
    PDEVICE_OBJECT NewObject;
    PPDO_DEVICE_DATA NewData;

    Scenario = "setup";
    memset(&Fdo, 0, sizeof(Fdo));
    InitializeListHead(&Fdo.ListOfPDOs);
    Fdo.Common.Self = &FdoObject;
    Fdo.Common.IsFDO = TRUE;
    Fdo.UnderlyingPDO = &UnderlyingPdo;
    FdoObject.DeviceExtension = &Fdo;
    FdoMutex = &Fdo.Mutex;
    A = NewPdo(TRUE, NULL);
    B = NewPdo(TRUE, NULL);
    C = NewPdo(FALSE, NULL);
    Root = NewPdo(TRUE, NULL);
    D = NewPdo(TRUE, Root->Common.Self);
    E = NewPdo(TRUE, Root->Common.Self);

    Scenario = "first enumeration";
    Relations = Query(NULL, &Status);
    CHECK(Status == STATUS_SUCCESS && Relations != NULL && Relations->Count == 3, "status 0x%x", Status);
    CHECK(Reports(Relations, A) && Reports(Relations, B) && Reports(Relations, Root) && !Reports(Relations, C),
          "the PDOs whose controllers are ready, and only those");
    Release(Relations);
    Relations = Query(Root->Common.Self, &Status);
    CHECK(Status == STATUS_SUCCESS && Relations != NULL && Relations->Count == 2 && Reports(Relations, D) && Reports(Relations, E),
          "PCI root children");
    Release(Relations);
    ExpectNoReferences();

    Scenario = "snapshot of the exposed handles";
    A->Missing = TRUE;
    CHECK(NT_SUCCESS(Bus_SnapshotPdoHandles(&Fdo, &Handles, &Count)), "snapshot failed");
    CHECK(Count == 5 && !Fdo.Mutex.Held, "%u handles", Count);
    for (ULONG Index = 0; Index < Count; Index++)
        CHECK(Handles[Index] != A->AcpiHandle, "handle of a missing PDO in the snapshot");
    ExFreePool(Handles);
    FailAllocation(1);
    CHECK(Bus_SnapshotPdoHandles(&Fdo, &Handles, &Count) == STATUS_INSUFFICIENT_RESOURCES && Count == 0 && Handles == NULL,
          "allocation failure");
    FailAllocation(0);
    CHECK(!Fdo.Mutex.Held, "FDO mutex left held");
    A->Missing = FALSE;

    Scenario = "a reported PDO goes missing";
    UnderlyingPdo.Invalidations = 0;
    GoMissing(A);
    Bus_InvalidateUnreportedRelations(&Fdo);
    CHECK(UnderlyingPdo.Invalidations == 1, "bus relations of the root not invalidated: %d", UnderlyingPdo.Invalidations);
    CHECK(Root->Common.Self->Invalidations == 0, "PCI root invalidated for a root child");

    Scenario = "a REMOVE before the enumeration that reports it missing";
    CHECK(!Remove(A), "PDO deleted while the PnP manager still has it");
    CHECK(Listed(A) && !A->Common.Self->Deleted, "PDO unlinked");

    Scenario = "an enumeration that fails does not report it missing";
    FailAllocation(2);
    Relations = Query(NULL, &Status);
    FailAllocation(0);
    CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && !A->ReportedMissing, "status 0x%x", Status);
    CHECK(!Remove(A), "PDO deleted although no enumeration left it out");

    Scenario = "the enumeration leaves it out";
    Relations = Query(NULL, &Status);
    CHECK(Status == STATUS_SUCCESS && Relations != NULL && Relations->Count == 2, "status 0x%x", Status);
    CHECK(!Reports(Relations, A) && Reports(Relations, B), "missing PDO reported");
    CHECK(A->ReportedMissing, "not marked reported missing");
    CHECK(Listed(A) && !A->Common.Self->Deleted, "PDO deleted before its REMOVE");
    Release(Relations);

    Scenario = "REMOVE of the PDO reported missing";
    CHECK(Remove(A), "PDO kept");
    CHECK(!Listed(A) && A->Common.Self->Deleted && Fdo.NumPDOs == 5 && A->Cleanups == 1, "deleted %d, %u PDOs",
          A->Common.Self->Deleted, Fdo.NumPDOs);
    CHECK(!Remove(A) && Deletions == 1, "second REMOVE deleted it again");

    Scenario = "REMOVE of a PDO still present";
    CHECK(!Remove(B), "present PDO deleted");
    CHECK(Listed(B) && !B->Common.Self->Deleted, "present PDO unlinked");

    Scenario = "a PDO never reported goes missing";
    C->Ready = TRUE;
    C->ReadyQueries = 0;
    GoMissing(C);
    F = NewPdo(FALSE, NULL);
    FailAllocation(1);
    Bus_UpdateReportedPdos(&Fdo);
    FailAllocation(0);
    CHECK(!C->Reported, "missing PDO reported as present when out of memory");
    CHECK(F->Reported, "out of memory, the PDO waiting for its controllers is not reported anyway");
    G = NewPdo(FALSE, NULL);
    UnderlyingPdo.Invalidations = 0;
    Bus_InvalidateUnreportedRelations(&Fdo);
    CHECK(UnderlyingPdo.Invalidations == 1, "root not invalidated");
    Relations = Query(NULL, &Status);
    CHECK(Status == STATUS_SUCCESS && !Reports(Relations, C), "missing PDO reported");
    CHECK(C->ReadyQueries == 0 && G->ReadyQueries == 1, "controllers queried: missing PDO %d, waiting PDO %d", C->ReadyQueries,
          G->ReadyQueries);
    CHECK(!Listed(C) && C->Common.Self->Deleted && Fdo.NumPDOs == 6, "never reported PDO kept");
    Release(Relations);
    G->Ready = TRUE;
    Relations = Query(NULL, &Status);
    CHECK(Reports(Relations, G), "PDO with its controllers ready not reported");
    Release(Relations);

    Scenario = "a PDO under a PCI root goes missing";
    GoMissing(D);
    UnderlyingPdo.Invalidations = 0;
    Bus_InvalidateUnreportedRelations(&Fdo);
    CHECK(Root->Common.Self->Invalidations == 1 && UnderlyingPdo.Invalidations == 0, "PCI root %d, root %d",
          Root->Common.Self->Invalidations, UnderlyingPdo.Invalidations);
    Relations = Query(NULL, &Status);
    CHECK(!D->ReportedMissing, "reported missing by the root's enumeration");
    Release(Relations);
    Relations = Query(Root->Common.Self, &Status);
    CHECK(Status == STATUS_SUCCESS && Relations != NULL && Relations->Count == 1 && Reports(Relations, E), "status 0x%x", Status);
    CHECK(D->ReportedMissing, "not marked reported missing");
    Release(Relations);
    Root->Common.Self->Invalidations = 0;
    Bus_InvalidateUnreportedRelations(&Fdo);
    CHECK(Root->Common.Self->Invalidations == 0, "PCI root invalidated again once up to date");
    CHECK(Remove(D) && D->Common.Self->Deleted, "PDO kept");

    Scenario = "the last PCI root child goes missing";
    GoMissing(E);
    Relations = Query(Root->Common.Self, &Status);
    CHECK(Status == STATUS_SUCCESS && Relations == NULL && E->ReportedMissing, "status 0x%x", Status);
    CHECK(Remove(E), "PDO kept");
    ExpectNoReferences();
    CHECK(Allocations == 0, "%d allocations left", Allocations);

    Scenario = "a PDO the PnP manager never got, because the enumeration failed, goes missing";
    H = NewPdo(TRUE, NULL);
    FailAllocation(2);
    Relations = Query(NULL, &Status);
    FailAllocation(0);
    CHECK(Status == STATUS_INSUFFICIENT_RESOURCES, "status 0x%x", Status);
    UnderlyingPdo.Invalidations = 0;
    Bus_InvalidateUnreportedRelations(&Fdo);
    CHECK(UnderlyingPdo.Invalidations == 1, "PDO the failed enumeration did not deliver left for no enumeration to report");
    GoMissing(H);
    Relations = Query(NULL, &Status);
    CHECK(Status == STATUS_SUCCESS && !Reports(Relations, H), "status 0x%x", Status);
    CHECK(!Listed(H) && H->Common.Self->Deleted, "PDO no enumeration delivered kept: it waits for a REMOVE that never comes");
    Release(Relations);

    Scenario = "a PCI root child goes missing before the root is enumerated";
    J = NewPdo(TRUE, Root->Common.Self);
    Relations = Query(NULL, &Status);
    CHECK(Status == STATUS_SUCCESS && !Reports(Relations, J), "PCI root child in the root's relations");
    Release(Relations);
    GoMissing(J);
    Relations = Query(Root->Common.Self, &Status);
    CHECK(Status == STATUS_SUCCESS && !Reports(Relations, J), "status 0x%x", Status);
    CHECK(!Listed(J) && J->Common.Self->Deleted, "PDO the PCI root never reported kept");
    Release(Relations);

    Scenario = "a PCI root goes missing with its children";
    Root2 = NewPdo(TRUE, NULL);
    K = NewPdo(TRUE, Root2->Common.Self);
    L = NewPdo(FALSE, Root2->Common.Self);
    Release(Query(NULL, &Status));
    Relations = Query(Root2->Common.Self, &Status);
    CHECK(Status == STATUS_SUCCESS && Reports(Relations, K) && !Reports(Relations, L), "status 0x%x", Status);
    Release(Relations);
    GoMissing(Root2);
    GoMissing(K);
    GoMissing(L);
    Relations = Query(NULL, &Status);
    CHECK(Status == STATUS_SUCCESS && !Reports(Relations, Root2) && Root2->ReportedMissing, "status 0x%x", Status);
    Release(Relations);
    CHECK(!Remove(K), "child deleted on the REMOVE of its root's subtree before any enumeration left it out");
    CHECK(Remove(Root2), "PCI root kept");
    CHECK(!Listed(K) && K->Common.Self->Deleted, "child of a deleted PCI root kept");
    CHECK(!Listed(L) && L->Common.Self->Deleted, "never reported child of a deleted PCI root kept");
    Bus_InvalidateUnreportedRelations(&Fdo);
    ExpectNoReferences();
    CHECK(Allocations == 0, "%d allocations left", Allocations);

    Scenario = "a new PDO is initialized before it is listed";
    ASSERT(PdoCount < MAX_PDOS);
    NewObject = &PdoObjects[PdoCount];
    NewData = &PdoData[PdoCount++];
    memset(NewObject, 0, sizeof(*NewObject));
    memset(NewData, 0, sizeof(*NewData));
    NewObject->DeviceExtension = NewData;
    NewObject->Flags = DO_DEVICE_INITIALIZING;
    NewData->AcpiHandle = &Nodes[0];
    WatchedPdo = NewObject;
    Bus_InitializePdo(NewObject, &Fdo);
    WatchedPdo = NULL;
    CHECK(Listed(NewData) && !(NewObject->Flags & DO_DEVICE_INITIALIZING), "PDO not initialized");
    CHECK(ListedInitializing == 0, "PDO listed, and visible to an enumeration, while still initializing");

    Scenario = "busmgr's notify path leaves device status to the Device Check walk";
    TreeDevice(&P, NULL);
    TreeDevice(&N, &P);
    N.handle = &Nodes[1];
    N.driver = &NotifyDriver;
    N.status.present = N.status.enabled = N.status.functional = 1;
    NotifiedDevice = &N;
    for (ULONG Index = 0; Index < 2 * sizeof(SystemNotifies) / sizeof(SystemNotifies[0]); Index++)
    {
        P.status.present = Index >= sizeof(SystemNotifies) / sizeof(SystemNotifies[0]);
        N.status.present = 0;
        Before = N.status;
        acpi_bus_notify(N.handle, SystemNotifies[Index % 3], NULL);
        CHECK(StatusReads == 0, "notify 0x%x evaluated _STA outside the Device Check lock", SystemNotifies[Index % 3]);
        CHECK(STRUCT_TO_INT(Before) == STRUCT_TO_INT(N.status), "notify 0x%x wrote the device status, parent present %d",
              SystemNotifies[Index % 3], P.status.present);
    }
    CHECK(Wakes == 2 && SlotNotifies == 6 && DriverNotifies == 6, "%d wakes, %d slot notifies, %d driver notifies", Wakes,
          SlotNotifies, DriverNotifies);
    NotifiedDevice = NULL;

    Scenario = "a departed device leaves the tree";

    TreeDevice(&P, NULL);
    TreeDevice(&X, &P);
    TreeDevice(&Y, &P);
    TreeDevice(&Z, &X);
    X.handle = Z.handle = AcpiDepartedHandle;
    acpi_bus_detach(&X);
    CHECK(X.removed && Removes == 1, "departed device not freed");
    CHECK(P.children.next == &Y.node && P.children.prev == &Y.node, "departed device still a child of its parent");
    CHECK(Z.parent == NULL && list_empty(&Z.node), "child left pointing to the departed device");
    acpi_bus_detach(&Z);
    CHECK(Z.removed && Removes == 2, "orphaned child not freed");

    Scenario = "a departed device bound to a busmgr driver";
    TreeDevice(&W, &P);
    W.handle = AcpiDepartedHandle;
    W.driver = &Driver;
    acpi_bus_detach(&W);
    CHECK(!W.removed && W.parent == NULL && P.children.next == &Y.node, "bound device freed or left in the tree");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
