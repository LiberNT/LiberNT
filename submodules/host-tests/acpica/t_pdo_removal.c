/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI PDOs of departed devices are reported missing, then deleted on IRP_MN_REMOVE_DEVICE
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/pnp.c"
#include "drivers/bus/acpi/acpienum.c"
#include <hostrt.h>
#include <stdio.h>

static const char *Scenario;
#define CHECK(e, Format, ...) HOST_CHECK_MSG(e, "[%s] " Format, Scenario, ##__VA_ARGS__)

typedef struct _TEST_PDO
{
    DEVICE_OBJECT Object;
    PDO_DEVICE_DATA Data;
    int References, Deleted, Invalidations, ReadyQueries, Cleanups;
    BOOLEAN Ready;
} TEST_PDO, *PTEST_PDO;

#define OBJECT(Pdo) CONTAINING_RECORD(Pdo, TEST_PDO, Object)
#define PDO(PdoData) CONTAINING_RECORD(PdoData, TEST_PDO, Data)

static UCHAR DepartedNode[64];
ACPI_HANDLE const AcpiDepartedHandle = DepartedNode;
static PFAST_MUTEX FdoMutex;
static PDEVICE_OBJECT WatchedPdo;
static int ListedInitializing, Deletions;
static BOOLEAN Listed(PPDO_DEVICE_DATA Data);

/* Once the FDO mutex is released, another thread can find a listed PDO: it must be initialized by then */
VOID FASTCALL ExReleaseFastMutex(PFAST_MUTEX Mutex)
{
    KIRQL OldIrql = Mutex->OldIrql;

    HOST_CHECK(Mutex->Owner == KeGetCurrentThread());
    if (WatchedPdo != NULL && Listed(WatchedPdo->DeviceExtension) && (WatchedPdo->Flags & DO_DEVICE_INITIALIZING))
        ListedInitializing++;
    ExReleaseFastMutexUnsafe(Mutex);
    KeLowerIrql(OldIrql);
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    HOST_CHECK(!OBJECT(Object)->Deleted || OBJECT(Object)->References > 0);
    return ++OBJECT(Object)->References;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(OBJECT(Object)->References > 0);
    return --OBJECT(Object)->References;
}

VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT Object, DEVICE_RELATION_TYPE Type)
{
    HOST_CHECK(Type == BusRelations);
    CHECK(!OBJECT(Object)->Deleted, "bus relations of a deleted PDO invalidated");
    OBJECT(Object)->Invalidations++;
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT Object)
{
    PPDO_DEVICE_DATA PdoData = Object->DeviceExtension;

    HOST_CHECK(FdoMutex->Owner == NULL && !OBJECT(Object)->Deleted && IsListEmpty(&PdoData->Link));
    OBJECT(Object)->Deleted = 1;
    Deletions++;
}

BOOLEAN BuspAreConnectionControllersReady(PPDO_DEVICE_DATA PdoData)
{
    HOST_CHECK(FdoMutex->Owner == NULL && PDO(PdoData)->References > 0);
    PDO(PdoData)->ReadyQueries++;
    return PDO(PdoData)->Ready;
}

VOID AcpiInterfaceResetNotifications(PPDO_DEVICE_DATA PdoData) { PDO(PdoData)->Cleanups++; }
VOID AcpiGsbRegionClose(PPDO_DEVICE_DATA PdoData) { }
VOID AcpiGpioEventsFree(PPDO_DEVICE_DATA PdoData) { }
int acpi_bus_get_power(ACPI_HANDLE Handle, int *State) { *State = ACPI_STATE_D0; return 0; }
ACPI_STATUS AcpiGetHandle(ACPI_HANDLE Parent, const char *Path, ACPI_HANDLE *Handle) { return AE_NOT_FOUND; }

#define MAX_PDOS 16
static FDO_DEVICE_DATA Fdo;
static TEST_PDO FdoObject, UnderlyingPdo, Pdos[MAX_PDOS];
static int PdoCount;
static char Nodes[MAX_PDOS];

/* The Nth allocation from now fails */
static void FailAllocation(int Nth)
{
    HostPoolFailAfter = Nth - 1;
}

static PPDO_DEVICE_DATA NewPdo(BOOLEAN Ready, PDEVICE_OBJECT ParentPciRoot)
{
    PPDO_DEVICE_DATA Data = &Pdos[PdoCount].Data;
    PDEVICE_OBJECT Pdo = &Pdos[PdoCount].Object;

    HOST_CHECK(PdoCount < MAX_PDOS);
    Pdo->DeviceExtension = Data;
    Data->Common.Self = Pdo;
    Data->ParentFdo = &FdoObject.Object;
    Data->AcpiHandle = &Nodes[PdoCount];
    PDO(Data)->Ready = Ready;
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
    IRP Irp = { .IoStatus.Status = ParentPciRoot ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED };

    *Status = Bus_QueryChildRelations(&Fdo, ParentPciRoot, &Irp);
    CHECK(Fdo.Mutex.Owner == NULL, "FDO mutex left held");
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

    CHECK(Fdo.Mutex.Owner == NULL, "FDO mutex left held");
    if (Destroy)
        Bus_DestroyPdo(Data->Common.Self, Data);
    return Destroy;
}

static void ExpectNoReferences(void)
{
    int Index;

    for (Index = 0; Index < PdoCount; Index++)
        CHECK(Pdos[Index].References == 0, "PDO %d keeps %d references", Index, Pdos[Index].References);
}

int main(void)
{
    PPDO_DEVICE_DATA A, B, C, Root, D, E, F, G, H, J, Root2, K, L;
    PDEVICE_RELATIONS Relations;
    NTSTATUS Status;
    ACPI_HANDLE *Handles;
    ULONG Count;
    PDEVICE_OBJECT NewObject;
    PPDO_DEVICE_DATA NewData;

    Scenario = "setup";
    memset(&Fdo, 0, sizeof(Fdo));
    InitializeListHead(&Fdo.ListOfPDOs);
    ExInitializeFastMutex(&Fdo.Mutex);
    Fdo.Common.Self = &FdoObject.Object;
    Fdo.Common.IsFDO = TRUE;
    Fdo.UnderlyingPDO = &UnderlyingPdo.Object;
    FdoObject.Object.DeviceExtension = &Fdo;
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
    CHECK(Count == 5 && Fdo.Mutex.Owner == NULL, "%u handles", Count);
    for (ULONG Index = 0; Index < Count; Index++)
        CHECK(Handles[Index] != A->AcpiHandle, "handle of a missing PDO in the snapshot");
    ExFreePool(Handles);
    FailAllocation(1);
    CHECK(Bus_SnapshotPdoHandles(&Fdo, &Handles, &Count) == STATUS_INSUFFICIENT_RESOURCES && Count == 0 && Handles == NULL,
          "allocation failure");
    FailAllocation(0);
    CHECK(Fdo.Mutex.Owner == NULL, "FDO mutex left held");
    A->Missing = FALSE;

    Scenario = "a reported PDO goes missing";
    UnderlyingPdo.Invalidations = 0;
    GoMissing(A);
    Bus_InvalidateUnreportedRelations(&Fdo);
    CHECK(UnderlyingPdo.Invalidations == 1, "bus relations of the root not invalidated: %d", UnderlyingPdo.Invalidations);
    CHECK(PDO(Root)->Invalidations == 0, "PCI root invalidated for a root child");

    Scenario = "a REMOVE before the enumeration that reports it missing";
    CHECK(!Remove(A), "PDO deleted while the PnP manager still has it");
    CHECK(Listed(A) && !PDO(A)->Deleted, "PDO unlinked");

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
    CHECK(Listed(A) && !PDO(A)->Deleted, "PDO deleted before its REMOVE");
    Release(Relations);

    Scenario = "REMOVE of the PDO reported missing";
    CHECK(Remove(A), "PDO kept");
    CHECK(!Listed(A) && PDO(A)->Deleted && Fdo.NumPDOs == 5 && PDO(A)->Cleanups == 1, "deleted %d, %u PDOs",
          PDO(A)->Deleted, Fdo.NumPDOs);
    CHECK(!Remove(A) && Deletions == 1, "second REMOVE deleted it again");

    Scenario = "REMOVE of a PDO still present";
    CHECK(!Remove(B), "present PDO deleted");
    CHECK(Listed(B) && !PDO(B)->Deleted, "present PDO unlinked");

    Scenario = "a PDO never reported goes missing";
    PDO(C)->Ready = TRUE;
    PDO(C)->ReadyQueries = 0;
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
    CHECK(PDO(C)->ReadyQueries == 0 && PDO(G)->ReadyQueries == 1, "controllers queried: missing PDO %d, waiting PDO %d", PDO(C)->ReadyQueries,
          PDO(G)->ReadyQueries);
    CHECK(!Listed(C) && PDO(C)->Deleted && Fdo.NumPDOs == 6, "never reported PDO kept");
    Release(Relations);
    PDO(G)->Ready = TRUE;
    Relations = Query(NULL, &Status);
    CHECK(Reports(Relations, G), "PDO with its controllers ready not reported");
    Release(Relations);

    Scenario = "a PDO under a PCI root goes missing";
    GoMissing(D);
    UnderlyingPdo.Invalidations = 0;
    Bus_InvalidateUnreportedRelations(&Fdo);
    CHECK(PDO(Root)->Invalidations == 1 && UnderlyingPdo.Invalidations == 0, "PCI root %d, root %d",
          PDO(Root)->Invalidations, UnderlyingPdo.Invalidations);
    Relations = Query(NULL, &Status);
    CHECK(!D->ReportedMissing, "reported missing by the root's enumeration");
    Release(Relations);
    Relations = Query(Root->Common.Self, &Status);
    CHECK(Status == STATUS_SUCCESS && Relations != NULL && Relations->Count == 1 && Reports(Relations, E), "status 0x%x", Status);
    CHECK(D->ReportedMissing, "not marked reported missing");
    Release(Relations);
    PDO(Root)->Invalidations = 0;
    Bus_InvalidateUnreportedRelations(&Fdo);
    CHECK(PDO(Root)->Invalidations == 0, "PCI root invalidated again once up to date");
    CHECK(Remove(D) && PDO(D)->Deleted, "PDO kept");

    Scenario = "the last PCI root child goes missing";
    GoMissing(E);
    Relations = Query(Root->Common.Self, &Status);
    CHECK(Status == STATUS_SUCCESS && Relations == NULL && E->ReportedMissing, "status 0x%x", Status);
    CHECK(Remove(E), "PDO kept");
    ExpectNoReferences();
    CHECK(HostPoolAllocations == HostPoolFrees, "%u allocations left", HostPoolAllocations - HostPoolFrees);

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
    CHECK(!Listed(H) && PDO(H)->Deleted, "PDO no enumeration delivered kept: it waits for a REMOVE that never comes");
    Release(Relations);

    Scenario = "a PCI root child goes missing before the root is enumerated";
    J = NewPdo(TRUE, Root->Common.Self);
    Relations = Query(NULL, &Status);
    CHECK(Status == STATUS_SUCCESS && !Reports(Relations, J), "PCI root child in the root's relations");
    Release(Relations);
    GoMissing(J);
    Relations = Query(Root->Common.Self, &Status);
    CHECK(Status == STATUS_SUCCESS && !Reports(Relations, J), "status 0x%x", Status);
    CHECK(!Listed(J) && PDO(J)->Deleted, "PDO the PCI root never reported kept");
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
    CHECK(!Listed(K) && PDO(K)->Deleted, "child of a deleted PCI root kept");
    CHECK(!Listed(L) && PDO(L)->Deleted, "never reported child of a deleted PCI root kept");
    Bus_InvalidateUnreportedRelations(&Fdo);
    ExpectNoReferences();
    CHECK(HostPoolAllocations == HostPoolFrees, "%u allocations left", HostPoolAllocations - HostPoolFrees);

    Scenario = "a new PDO is initialized before it is listed";
    HOST_CHECK(PdoCount < MAX_PDOS);
    NewObject = &Pdos[PdoCount].Object;
    NewData = &Pdos[PdoCount++].Data;
    NewObject->DeviceExtension = NewData;
    NewObject->Flags = DO_DEVICE_INITIALIZING;
    NewData->AcpiHandle = &Nodes[0];
    WatchedPdo = NewObject;
    Bus_InitializePdo(NewObject, &Fdo);
    WatchedPdo = NULL;
    CHECK(Listed(NewData) && !(NewObject->Flags & DO_DEVICE_INITIALIZING), "PDO not initialized");
    CHECK(ListedInitializing == 0, "PDO listed, and visible to an enumeration, while still initializing");

    return HOST_CHECK_DONE();
}
