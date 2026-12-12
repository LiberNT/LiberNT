# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that storage touched while a spin lock is held is allocated from nonpaged pool
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path

from ke_residency_fixture import function, run, statement, structure

DEVICE = r'''
typedef struct DRIVER { struct DEVICE *DeviceObject; } *PDRIVER_OBJECT;
typedef struct DEVICE {
    struct DEVICE *AttachedDevice, *NextDevice;
    PDRIVER_OBJECT DriverObject;
    void *Node;
    int DeviceType, References;
} DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { ULONG Count; PDEVICE_OBJECT Objects[1]; } DEVICE_RELATIONS, *PDEVICE_RELATIONS;
static KSPIN_LOCK IopDeviceTreeLock;
#define ObReferenceObject(x) (((PDEVICE_OBJECT)(x))->References++)
#define ObDereferenceObject(x) (((PDEVICE_OBJECT)(x))->References--)
'''

DXGK = DEVICE + r'''
#define TAG_DXGK_RESOURCES 1
#define TAG_DXGK_DISPLAY 2
#define TAG_DXGK_VIDPN 3
#define DXGKP_MAX_PATHS 4
#define DXGKP_EDID_MAX_EXTENSIONS 2
#define DXGKRNL_TRACE(...) ((void)0)
#define DXGKRNL_WARN(...) ((void)0)
#define DXGKRNL_ERR(...) ((void)0)
#define D3DDDI_ID_UNINITIALIZED 0xffffffffu
#define D3DKMDT_VOT_INTERNAL 0x80000000u
#define DXGKP_MONITOR_STATE_ACTIVE 1
#define DXGKP_MONITOR_STATE_ATTACHED 2
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() (SpinLockDepth ? DISPATCH_LEVEL : 0)
#define _Outptr_result_maybenull_
#define _Outptr_result_buffer_maybenull_(x)
typedef enum { HpdAwarenessPolled = 3, HpdAwarenessInterruptible } DXGK_CHILD_DEVICE_HPD_AWARENESS;
typedef enum { TypeUninitialized, TypeVideoOutput } DXGK_CHILD_DEVICE_TYPE;
typedef ULONG D3DDDI_VIDEO_PRESENT_SOURCE_ID, D3DDDI_VIDEO_PRESENT_TARGET_ID;
typedef struct {
    ULONG NumSources, NumTargets, NumPaths;
    struct { ULONG VidPnSourceId, VidPnTargetId; } Paths[DXGKP_MAX_PATHS];
} DXGKP_VIDPN, *PDXGKP_VIDPN;
typedef void *D3DKMDT_HVIDPN;
typedef struct { ULONG ChildUid; DXGK_CHILD_DEVICE_HPD_AWARENESS HpdAwareness; } DXGKP_POLL_CHILD_SNAPSHOT, *PDXGKP_POLL_CHILD_SNAPSHOT;
typedef struct { ULONG flag; PDEVICE_OBJECT pdo; ULONG HwID; BOOLEAN Internal; } VIDEO_MONITOR_DEVICE, *PVIDEO_MONITOR_DEVICE;
typedef struct {
    LIST_ENTRY ListEntry;
    BOOLEAN Present, Connected, EdidValid, Joined, Reported, ReconnectPending;
    LONG64 EnumerationEpoch;
    ULONG64 StateGeneration, ConnectSequence, ReportedConnectSequence;
    PDEVICE_OBJECT DeviceObject;
    struct {
        ULONG ChildUid;
        DXGK_CHILD_DEVICE_TYPE ChildDeviceType;
        struct {
            DXGK_CHILD_DEVICE_HPD_AWARENESS HpdAwareness;
            struct { struct { ULONG InterfaceTechnology; } VideoOutput; } Type;
        } ChildCapabilities;
    } Descriptor;
    UCHAR Edid[128], EdidExtensions[DXGKP_EDID_MAX_EXTENSIONS][128], EdidExtensionCount;
} DXGK_CHILD_PDO_EXTENSION, *PDXGK_CHILD_PDO_EXTENSION;
typedef struct {
    KSPIN_LOCK ChildListLock;
    LIST_ENTRY ChildListHead;
    LONG64 ChildEnumerationEpoch, HotPlugGeneration;
    LONG ChildRelationsEnumerated, PostDisplayTakeOverDeferred;
    PDEVICE_OBJECT PhysicalDeviceObject;
    KMUTEX VidPnMutex;
    BOOLEAN VidPnCommitted, HeadlessDesktop;
    ULONG CommittedWidth, CommittedHeight;
    PDXGKP_VIDPN VidPn;
} DXGKRNL_ADAPTER, *PDXGKRNL_ADAPTER;
static DXGKP_VIDPN VidPnObject = {1, 2, 2, {{0, 7}, {0, 8}}};
static DXGKRNL_ADAPTER Adapter = {.ChildEnumerationEpoch = 1, .HotPlugGeneration = 5, .ChildRelationsEnumerated = 1,
                                  .VidPnCommitted = TRUE, .VidPn = &VidPnObject};
static DEVICE_OBJECT Monitors[2];
static DXGK_CHILD_PDO_EXTENSION Children[2];
static void SetupChildren(void)
{
    InitializeListHead(&Adapter.ChildListHead);
    for (ULONG i = 0; i < 2; i++)
    {
        Children[i].Present = Children[i].Connected = Children[i].EdidValid = TRUE;
        Children[i].EnumerationEpoch = 1;
        Children[i].ConnectSequence = i + 1;
        Children[i].DeviceObject = &Monitors[i];
        Children[i].Descriptor.ChildUid = 7 + i;
        Children[i].Descriptor.ChildDeviceType = TypeVideoOutput;
        Children[i].Descriptor.ChildCapabilities.HpdAwareness = HpdAwarenessPolled;
        memset(Children[i].Edid, 0x40 + i, sizeof(Children[i].Edid));
        InsertTailList(&Adapter.ChildListHead, &Children[i].ListEntry);
    }
}
static NTSTATUS DxgkHotPlugWorkCoreValidateEnumerationLocked(LONG64 *Epoch, LONG *Enumerated, LONG64 Expected)
{
    return *Epoch != Expected ? STATUS_RETRY : *Enumerated ? STATUS_SUCCESS : STATUS_DEVICE_NOT_READY;
}
static BOOLEAN DxgkPnpHasConnectedMonitor(PDXGKRNL_ADAPTER Adapter) { return TRUE; }
static void IoInvalidateDeviceState(PDEVICE_OBJECT Device) { }
static BOOLEAN DxgkVidPnReference(D3DKMDT_HVIDPN VidPn) { return TRUE; }
static void DxgkVidPnDestroy(D3DKMDT_HVIDPN VidPn) { }
'''


def pnp_driver_list(read):
    source = read('ntos/io/pnpmgr/pnpstate.c')
    return DEVICE + '#define TAG_IO_DEVNODE 1\n' + structure(source, '_PI_DRIVER_LIST') + \
        function(source, 'PiDriverListAppend') + function(source, 'PiStackHoldsListedDriver') + r'''
int main(void)
{
    struct DRIVER Listed[5], Other;
    DEVICE_OBJECT Top = {.DriverObject = &Other}, Pdo = {.AttachedDevice = &Top};
    PI_DRIVER_LIST List = {0};

    Setup();
    for (ULONG i = 0; i < 5; i++)
        assert(PiDriverListAppend(&List, &Listed[i]) == STATUS_SUCCESS);
    assert(List.Count == 5);
    assert(!PiStackHoldsListedDriver(&Pdo, &List));
    Top.DriverObject = &Listed[4];
    assert(PiStackHoldsListedDriver(&Pdo, &List));
    return 0;
}
'''


def pnp_related_device(read):
    source = read('ntos/io/pnpmgr/pnpcontrol.c')
    return DEVICE + r'''
#define PNP_GET_PARENT_DEVICE 1
#define PNP_GET_CHILD_DEVICE 2
#define PNP_GET_SIBLING_DEVICE 3
typedef struct NODE { struct NODE *Parent, *Child, *Sibling; UNICODE_STRING InstancePath; PDEVICE_OBJECT PhysicalDeviceObject; } *PDEVICE_NODE;
typedef struct {
    UNICODE_STRING TargetDeviceInstance;
    ULONG Relation;
    PWCHAR RelatedDeviceInstance;
    ULONG RelatedDeviceInstanceLength;
} *PPLUGPLAY_CONTROL_RELATED_DEVICE_DATA;
static DEVICE_OBJECT Device;
static PUNICODE_STRING Returned;
#define IopGetDeviceNode(d) ((PDEVICE_NODE)(d)->Node)
static NTSTATUS PiReferenceDeviceByInstance(PUNICODE_STRING Name, KPROCESSOR_MODE Mode, PDEVICE_OBJECT *Object)
{
    *Object = &Device;
    ObReferenceObject(&Device);
    return STATUS_SUCCESS;
}
static NTSTATUS PiReturnString(PUNICODE_STRING Path, PWCHAR Buffer, PULONG Length, KPROCESSOR_MODE Mode)
{
    Returned = Path;
    return STATUS_SUCCESS;
}
''' + function(source, 'PiControlGetRelatedDevice') + r'''
int main(void)
{
    DEVICE_OBJECT Related[3] = {{0}};
    struct NODE Nodes[4], Unnamed;
    PPLUGPLAY_CONTROL_RELATED_DEVICE_DATA Data;

    Setup();
    memset(Nodes, 0, sizeof(Nodes));
    memset(&Unnamed, 0, sizeof(Unnamed));
    for (ULONG i = 0; i < 3; i++)
    {
        Related[i].Node = &Nodes[i + 1];
        Nodes[i + 1].PhysicalDeviceObject = &Related[i];
        Nodes[i + 1].InstancePath.Length = 2;
    }
    Device.Node = &Nodes[0];
    Nodes[0].Parent = &Nodes[1];
    Nodes[0].Child = &Unnamed;
    Unnamed.Sibling = &Nodes[2];
    Nodes[0].Sibling = &Nodes[3];
    Data = ExAllocatePoolZero(PagedPool, sizeof(*Data), 1);
    assert(PiControlGetRelatedDevice(Data, UserMode) == STATUS_INVALID_PARAMETER);
    for (ULONG Relation = PNP_GET_PARENT_DEVICE; Relation <= PNP_GET_SIBLING_DEVICE; Relation++)
    {
        Data->Relation = Relation;
        assert(PiControlGetRelatedDevice(Data, UserMode) == STATUS_SUCCESS);
        assert(Returned == &Nodes[Relation].InstancePath);
    }
    assert(!Device.References && !Related[0].References && !Related[1].References && !Related[2].References);
    return 0;
}
'''


MOUNTMGR = r'''
#define AllocatePool(Size) ExAllocatePoolWithTag(PagedPool, Size, 1)
#define FreePool(P) ExFreePoolWithTag(P, 1)
typedef void (*PWORKER_THREAD_ROUTINE)(void *);
typedef struct { LIST_ENTRY List; PWORKER_THREAD_ROUTINE WorkerRoutine; PVOID Parameter; } WORK_QUEUE_ITEM;
typedef int IO_WORKITEM, *PIO_WORKITEM;
enum { DelayedWorkQueue, IO_NO_INCREMENT = 0 };
typedef struct { BOOLEAN Removable; } DEVICE_INFORMATION, *PDEVICE_INFORMATION;
typedef struct {
    KSPIN_LOCK WorkerLock;
    LIST_ENTRY OnlineNotificationListHead, WorkerQueueListHead;
    ULONG OnlineNotificationCount, OnlineNotificationWorkerActive;
    LONG WorkerReferences, WorkerThreadStatus;
    int WorkerSemaphore;
    BOOLEAN AutomaticDriveLetter, NoAutoMount;
    PVOID DeviceObject;
} DEVICE_EXTENSION, *PDEVICE_EXTENSION;
static ULONG Queued;
'''


def mountmgr_online(read):
    source = read('drivers/storage/mountmgr/notify.c')
    return MOUNTMGR + structure(read('drivers/storage/mountmgr/mntmgr.h'), '_ONLINE_NOTIFICATION_WORK_ITEM') + r'''
static void SendOnlineNotificationWorker(void *Parameter) { }
#define ExInitializeWorkItem(i, r, p) ((i)->WorkerRoutine = (r), (i)->Parameter = (p), (i)->List.Flink = NULL)
static void ExQueueWorkItem(WORK_QUEUE_ITEM *Item, int Queue) { assert(Item->List.Flink == NULL); Queued++; }
''' + function(source, 'PostOnlineNotification') + r'''
int main(void)
{
    DEVICE_EXTENSION Extension = {0};
    UNICODE_STRING Name = {8, 10, L"\\??\\"};

    Setup();
    InitializeListHead(&Extension.OnlineNotificationListHead);
    for (ULONG i = 0; i < 3; i++)
        PostOnlineNotification(&Extension, &Name);
    assert(Extension.OnlineNotificationCount == 3 && Queued == 1);
    assert(Extension.OnlineNotificationListHead.Flink->Flink == Extension.OnlineNotificationListHead.Blink);
    return 0;
}
'''


def mountmgr_reconcile(read):
    source = read('drivers/storage/mountmgr/database.c')
    header = read('drivers/storage/mountmgr/mntmgr.h')
    return MOUNTMGR + structure(header, '_RECONCILE_WORK_ITEM_CONTEXT').replace('RECONCILE_WORK_ITEM_CONTEXT, *', 'CONTEXT_FIELDS, *') + r'''
#define RECONCILE_WORK_ITEM_CONTEXT struct { PDEVICE_EXTENSION DeviceExtension; PDEVICE_INFORMATION DeviceInformation; }
''' + structure(header, '_RECONCILE_WORK_ITEM\n') + r'''
static IO_WORKITEM Item;
static PIO_WORKITEM IoAllocateWorkItem(PVOID Device) { return &Item; }
static void WorkerThread(void *Parameter) { }
static void ReconcileThisDatabaseWithMasterWorker(void *Parameter) { }
static void IoQueueWorkItem(PIO_WORKITEM WorkItem, void *Routine, int Queue, void *Context) { Queued++; }
static void KeReleaseSemaphore(int *Semaphore, int Increment, int Count, int Wait) { *Semaphore += Count; }
static void OnlineMountedVolumes(PDEVICE_EXTENSION Extension, PDEVICE_INFORMATION Information) { }
''' + function(source, 'QueueWorkItem') + function(source, 'ReconcileThisDatabaseWithMaster') + r'''
int main(void)
{
    DEVICE_EXTENSION Extension = {.WorkerReferences = -1, .WorkerThreadStatus = 1};
    DEVICE_INFORMATION Fixed = {FALSE}, Removable = {TRUE};

    Setup();
    InitializeListHead(&Extension.WorkerQueueListHead);
    ReconcileThisDatabaseWithMaster(&Extension, &Removable);
    assert(IsListEmpty(&Extension.WorkerQueueListHead) && !Outstanding);
    for (ULONG i = 0; i < 3; i++)
        ReconcileThisDatabaseWithMaster(&Extension, &Fixed);
    assert(Queued == 1 && Extension.WorkerSemaphore == 3 && Outstanding == 3);
    return 0;
}
'''


def touchpad_parent_id(read):
    source = read('drivers/hid/tpadhid/tpadhid.c')
    return DEVICE + r'''
#define TPADHID_TAG 1
#define TPADHID_MODE_UNKNOWN 0xff
#define TPADHID_MODE_MOUSE 0
#define TPADHID_MODE_TOUCHPAD 3
#define DEVPROP_TYPE_STRING 18
#define LOCALE_NEUTRAL 0
typedef ULONG DEVPROPTYPE;
static int DEVPKEY_Device_Parent;
enum { TpadRoleNone, TpadRoleTouchpad, TpadRoleConfiguration };
typedef struct EXTENSION {
    LIST_ENTRY ListEntry;
    int Role;
    BOOLEAN Started, InputModeValid, SelectiveReportingValid;
    UCHAR InputMode;
    PWSTR ParentId;
    struct EXTENSION *KeySink;
} TPADHID_DEVICE_EXTENSION, *PTPADHID_DEVICE_EXTENSION;
static LIST_ENTRY TpadDeviceList;
static KMUTEX TpadListLock;
static KSPIN_LOCK TpadKeyLock;
static NTSTATUS TpadWriteInputMode(PTPADHID_DEVICE_EXTENSION Extension, UCHAR Mode) { return STATUS_SUCCESS; }
static NTSTATUS TpadWriteSelectiveReporting(PTPADHID_DEVICE_EXTENSION Extension) { return STATUS_SUCCESS; }
static int _wcsicmp(const WCHAR *Left, const WCHAR *Right)
{
    while (*Left && *Left == *Right) Left++, Right++;
    return *Left - *Right;
}
static NTSTATUS IoGetDevicePropertyData(PDEVICE_OBJECT Device, const int *Key, ULONG Locale, ULONG Flags, ULONG Size, PVOID Data, PULONG Required, DEVPROPTYPE *Type)
{
    static const WCHAR Parent[] = L"HID\\1";

    assert(!SpinLockDepth);
    *Required = sizeof(Parent);
    *Type = DEVPROP_TYPE_STRING;
    if (Size < sizeof(Parent)) return STATUS_BUFFER_TOO_SMALL;
    memcpy(Data, Parent, sizeof(Parent));
    return STATUS_SUCCESS;
}
''' + function(source, 'TpadQueryParentId') + function(source, 'TpadUpdateSiblings') + r'''
int main(void)
{
    TPADHID_DEVICE_EXTENSION Touchpad = {.Role = TpadRoleTouchpad, .Started = TRUE};
    TPADHID_DEVICE_EXTENSION Configuration = {.Role = TpadRoleConfiguration, .Started = TRUE, .InputModeValid = TRUE};

    Setup();
    InitializeListHead(&TpadDeviceList);
    assert(TpadQueryParentId(NULL, &Touchpad.ParentId) == STATUS_SUCCESS);
    assert(TpadQueryParentId(NULL, &Configuration.ParentId) == STATUS_SUCCESS);
    InsertTailList(&TpadDeviceList, &Touchpad.ListEntry);
    InsertTailList(&TpadDeviceList, &Configuration.ListEntry);
    TpadUpdateSiblings(Touchpad.ParentId, TRUE);
    assert(Touchpad.KeySink == &Configuration && Configuration.InputMode == TPADHID_MODE_TOUCHPAD);
    Touchpad.Started = FALSE;
    TpadUpdateSiblings(Touchpad.ParentId, TRUE);
    assert(Touchpad.KeySink == NULL && Configuration.InputMode == TPADHID_MODE_MOUSE);
    return 0;
}
'''


def fltmgr_volumes(read):
    return DEVICE + '#define FLT_TAG_GENERAL 1\n' + function(read('ntos/io/iomgr/devobj.c'), 'IoEnumerateDeviceObjectList') + r'''
static ULONG Attached;
static NTSTATUS IoGetDiskDeviceObject(PDEVICE_OBJECT Device, PDEVICE_OBJECT *Storage)
{
    *Storage = Device;
    ObReferenceObject(Device);
    return STATUS_SUCCESS;
}
static void FltpAttachToVolumeDevice(PDEVICE_OBJECT Device, PDEVICE_OBJECT Storage, PVOID Vpb, BOOLEAN New) { Attached++; }
''' + function(read('drivers/filters/fltmgr/volume.c'), 'FltpEnumerateFileSystemVolumes') + r'''
int main(void)
{
    struct DRIVER Driver;
    DEVICE_OBJECT Volumes[2] = {{.DeviceType = 8}, {.DeviceType = 8}};
    DEVICE_OBJECT Control = {.DeviceType = 8, .DriverObject = &Driver, .NextDevice = &Volumes[0]};

    Setup();
    Volumes[0].NextDevice = &Volumes[1];
    Driver.DeviceObject = &Control;
    FltpEnumerateFileSystemVolumes(&Control);
    assert(Attached == 2 && !Outstanding);
    assert(!Control.References && !Volumes[0].References && !Volumes[1].References);
    return 0;
}
'''


def sdbus_relations(read):
    return DEVICE + r'''
#define TAG_SDBUS 1
#define IO_NO_INCREMENT 0
typedef struct { struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; } IRP, *PIRP;
typedef struct { struct { PDEVICE_OBJECT Self; } Common; LIST_ENTRY ListEntry; BOOLEAN Present, IsInternalSdioHost; } PDO_EXTENSION, *PPDO_EXTENSION;
typedef struct { KSPIN_LOCK Lock; LIST_ENTRY ChildPdoList; ULONG ChildPdoCount; } FDO_EXTENSION, *PFDO_EXTENSION;
static void SdBusCompleteFdoIrp(PFDO_EXTENSION Extension, PIRP Irp, int Boost) { }
''' + function(read('drivers/bus/sd/fdo.c'), 'SdBusFdoQueryBusRelations') + r'''
int main(void)
{
    DEVICE_OBJECT Cards[2] = {{0}};
    PDO_EXTENSION Pdos[2] = {{.Common = {&Cards[0]}, .Present = TRUE}, {.Common = {&Cards[1]}, .Present = TRUE}};
    FDO_EXTENSION Fdo = {.ChildPdoCount = 2};
    PDEVICE_RELATIONS Relations;
    IRP Irp;

    Setup();
    InitializeListHead(&Fdo.ChildPdoList);
    InsertTailList(&Fdo.ChildPdoList, &Pdos[0].ListEntry);
    InsertTailList(&Fdo.ChildPdoList, &Pdos[1].ListEntry);
    assert(SdBusFdoQueryBusRelations(&Fdo, &Irp) == STATUS_SUCCESS);
    Relations = (PDEVICE_RELATIONS)Irp.IoStatus.Information;
    assert(Relations->Count == 2 && Relations->Objects[0] == &Cards[0] && Relations->Objects[1] == &Cards[1]);
    assert(Cards[0].References == 1 && Cards[1].References == 1);
    return 0;
}
'''


def storport_relations(read):
    return DEVICE + r'''
#define TAG_DEVICE_RELATION 1
typedef struct { PDEVICE_OBJECT Device; LIST_ENTRY PdoListEntry; } PDO_DEVICE_EXTENSION, *PPDO_DEVICE_EXTENSION;
typedef struct { BOOLEAN BusScanned, BusRescanPending; KSPIN_LOCK PdoListLock; LIST_ENTRY PdoListHead; ULONG PdoCount; } FDO_DEVICE_EXTENSION, *PFDO_DEVICE_EXTENSION;
static NTSTATUS PortFdoScanBus(PFDO_DEVICE_EXTENSION Extension) { return STATUS_SUCCESS; }
''' + function(read('drivers/storage/port/storport/fdo.c'), 'PortFdoQueryBusRelations') + r'''
int main(void)
{
    DEVICE_OBJECT Units[2] = {{0}};
    PDO_DEVICE_EXTENSION Pdos[2] = {{&Units[0]}, {&Units[1]}};
    FDO_DEVICE_EXTENSION Fdo = {.PdoCount = 2};
    PDEVICE_RELATIONS Relations;
    ULONG_PTR Information;

    Setup();
    InitializeListHead(&Fdo.PdoListHead);
    InsertTailList(&Fdo.PdoListHead, &Pdos[0].PdoListEntry);
    InsertTailList(&Fdo.PdoListHead, &Pdos[1].PdoListEntry);
    assert(PortFdoQueryBusRelations(&Fdo, &Information) == STATUS_SUCCESS);
    Relations = (PDEVICE_RELATIONS)Information;
    assert(Relations->Count == 2 && Relations->Objects[0] == &Units[0] && Relations->Objects[1] == &Units[1]);
    assert(Units[0].References == 1 && Units[1].References == 1);
    return 0;
}
'''


def dxgkrnl_poll(read):
    source = read('drivers/directx/dxgkrnl/pnp.c')
    return DXGK + function(source, 'DxgkpChildEligibleForPoll') + function(source, 'DxgkpSnapshotChildrenForPoll') + r'''
int main(void)
{
    PDXGKP_POLL_CHILD_SNAPSHOT Snapshot;
    ULONG Count;

    Setup();
    SetupChildren();
    assert(DxgkpSnapshotChildrenForPoll(&Adapter, FALSE, &Snapshot, &Count) == STATUS_SUCCESS);
    assert(Count == 2 && Snapshot[0].ChildUid == 7 && Snapshot[1].ChildUid == 8);
    return 0;
}
'''


def dxgkrnl_relations(read):
    source = read('drivers/directx/dxgkrnl/pnp.c')
    tail = statement(source, 'DxgkpQueryBusRelations', r'    \{\n        ULONG Count = 0;\n        ULONG Idx = 0;.*\Z')
    return DXGK + function(source, 'DxgkpChildReportable') + function(source, 'DxgkpChildWithheld') + r'''
static NTSTATUS BuildRelations(PDXGKRNL_ADAPTER Adapter, LONG64 ExpectedEpoch, PDEVICE_RELATIONS *Relations)
{
    NTSTATUS Status;
    KIRQL OldIrql;

''' + tail + r'''
int main(void)
{
    PDEVICE_RELATIONS Relations;

    Setup();
    SetupChildren();
    assert(BuildRelations(&Adapter, 1, &Relations) == STATUS_SUCCESS);
    assert(Relations->Count == 2 && Relations->Objects[0] == &Monitors[0] && Relations->Objects[1] == &Monitors[1]);
    assert(Monitors[0].References == 1 && Monitors[1].References == 1);
    assert(Children[0].Reported && Children[1].Reported);
    return 0;
}
'''


def dxgkrnl_monitors(read):
    return DXGK + function(read('drivers/directx/dxgkrnl/display.c'), 'DxgkpEnumMonitorPdos') + r'''
int main(void)
{
    PVIDEO_MONITOR_DEVICE Array;

    Setup();
    SetupChildren();
    assert(DxgkpEnumMonitorPdos(&Adapter, D3DDDI_ID_UNINITIALIZED, &Array) == STATUS_SUCCESS);
    assert(Array[0].pdo == &Monitors[0] && Array[1].pdo == &Monitors[1] && Array[2].pdo == NULL);
    assert(Array[0].HwID == 7 && Array[1].HwID == 8);
    return 0;
}
'''


def dxgkrnl_hotplug(read):
    source = read('drivers/directx/dxgkrnl/vidpn.c')
    allocation = statement(source, 'DxgkpVidPnRebuildForHotPlugGeneration', r'Snapshot = ExAllocatePool\w*\([^;]*;')
    return DXGK + structure(source, '_DXGKP_HOTPLUG_EXTRA_TARGET') + \
        structure(source, '_DXGKP_HOTPLUG_MONITOR_SNAPSHOT') + r'''
static BOOLEAN DxgkpVidPnDrivesTarget(PDXGKP_VIDPN VidPn, ULONG Uid) { return Uid == 7; }
static ULONG DxgkVidPnTargetIndexFromId(PDXGKP_VIDPN VidPn, ULONG Uid) { return Uid - 7; }
static BOOLEAN DxgkHotPlugWorkCorePrefersOutput(BOOLEAN Driven, BOOLEAN Edid, ULONG64 Sequence, BOOLEAN CurrentDriven, BOOLEAN CurrentEdid, ULONG64 CurrentSequence)
{
    return Driven && !CurrentDriven;
}
''' + function(source, 'DxgkpSnapshotHotPlugMonitor') + function(source, 'DxgkpHotPlugSnapshotCurrentLocked') + r'''
int main(void)
{
    PDXGKP_HOTPLUG_MONITOR_SNAPSHOT Snapshot;
    PDXGK_CHILD_PDO_EXTENSION Match;
    KIRQL OldIrql;

    Setup();
    SetupChildren();
    ''' + allocation + r'''
    assert(DxgkpSnapshotHotPlugMonitor(&Adapter, &VidPnObject, 5, Snapshot) == STATUS_SUCCESS);
    assert(Snapshot->Connected && Snapshot->ChildUid == 7 && Snapshot->Edid[0] == 0x40);
    assert(Snapshot->ExtraCount == 1 && Snapshot->Extra[0].ChildUid == 8);
    KeAcquireSpinLock(&Adapter.ChildListLock, &OldIrql);
    assert(DxgkpHotPlugSnapshotCurrentLocked(&Adapter, Snapshot, 5, &Match) && Match == &Children[0]);
    KeReleaseSpinLock(&Adapter.ChildListLock, OldIrql);
    return 0;
}
'''


def dxgkrnl_mode_change(read):
    publish = statement(read('drivers/directx/dxgkrnl/vidpn.c'), 'DxgkVidPnSetVideoMode',
                        r'    if \(NT_SUCCESS\(Status\)\)\n    \{\n(?:(?!\n    \}\n).)*Adapter->VidPn = \(HANDLE\)Candidate;.*?\n    \}\n')
    return DXGK + r'''
typedef struct { LONG64 HotPlugGeneration; } DXGKP_DISPLAY_MODE_CACHE, *PDXGKP_DISPLAY_MODE_CACHE;
typedef struct { ULONG CommittedWidth, CommittedHeight; } DXGKP_DISPLAY_COMMIT_RESULT;
static void DxgkVidPnPublishVsyncTargetMap(PDXGKRNL_ADAPTER Adapter, D3DKMDT_HVIDPN VidPn) { }
static NTSTATUS Publish(PDXGKRNL_ADAPTER Adapter, PDXGKP_DISPLAY_MODE_CACHE Cache, PDXGKP_VIDPN Current, PDXGKP_VIDPN Candidate)
{
    DXGKP_DISPLAY_COMMIT_RESULT Result = {1280, 800};
    NTSTATUS Status = STATUS_SUCCESS;
    PDXGKP_VIDPN Detached;
    KIRQL OldIrql;

''' + publish + r'''
    return Status;
}
int main(void)
{
    DXGKP_VIDPN Candidate = VidPnObject;
    PDXGKP_DISPLAY_MODE_CACHE Cache;

    Setup();
    Cache = ExAllocatePoolZero(PagedPool, sizeof(*Cache), TAG_DXGK_VIDPN);
    Cache->HotPlugGeneration = 4;
    assert(Publish(&Adapter, Cache, &VidPnObject, &Candidate) == STATUS_RETRY && Adapter.VidPn == &VidPnObject);
    Cache->HotPlugGeneration = 5;
    assert(Publish(&Adapter, Cache, &VidPnObject, &Candidate) == STATUS_SUCCESS && Adapter.VidPn == &Candidate);
    assert(Adapter.CommittedWidth == 1280 && Adapter.CommittedHeight == 800);
    return 0;
}
'''


CASES = {
    'pnp_driver_list': pnp_driver_list,
    'pnp_related_device': pnp_related_device,
    'mountmgr_online': mountmgr_online,
    'mountmgr_reconcile': mountmgr_reconcile,
    'touchpad_parent_id': touchpad_parent_id,
    'fltmgr_volumes': fltmgr_volumes,
    'sdbus_relations': sdbus_relations,
    'storport_relations': storport_relations,
    'dxgkrnl_poll': dxgkrnl_poll,
    'dxgkrnl_relations': dxgkrnl_relations,
    'dxgkrnl_monitors': dxgkrnl_monitors,
    'dxgkrnl_hotplug': dxgkrnl_hotplug,
    'dxgkrnl_mode_change': dxgkrnl_mode_change,
}

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
parser.add_argument('--case', choices=CASES, required=True)
args = parser.parse_args()
raise SystemExit(run(args.cc, CASES[args.case](lambda path: (args.root / path).read_text(encoding='utf-8', errors='replace'))))
