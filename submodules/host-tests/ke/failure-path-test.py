# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that failed driver routines give back what they took
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IN
#define OUT
#define OPTIONAL
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_NO_MORE_FILES ((NTSTATUS)0x80000006)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_INFO_CLASS ((NTSTATUS)0xC0000003)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_NO_SUCH_FILE ((NTSTATUS)0xC000000F)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_DOES_NOT_EXIST ((NTSTATUS)0xC00000C0)
#define USBD_STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC0001000)
#define RtlCopyMemory memcpy
#define RtlMoveMemory memmove
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define BooleanFlagOn(a, b) (((a) & (b)) != 0)
#define EXCEPTION_EXECUTE_HANDLER 1
#define _SEH2_TRY if (1)
#define _SEH2_EXCEPT(x) else
#define _SEH2_END
#define _SEH2_GetExceptionCode() STATUS_UNSUCCESSFUL
#define _In_
#define _Inout_
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT, WCHAR, *PWSTR;
typedef unsigned int ULONG, UINT, *PULONG;
typedef int NTSTATUS, LONG, NDIS_STATUS;
typedef uintptr_t ULONG_PTR;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
enum { NonPagedPool, PagedPool };
static void *Live[64];
static int FailAt, Calls, Checks, Failures, FreedTwice;
static void Check(int Good, const char *What)
{
    Checks++;
    if (!Good) { printf("FAIL %s\n", What); Failures++; }
}
static int Done(void)
{
    Check(!FreedTwice, "memory is freed twice");
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
static int Outstanding(void)
{
    int i, n = 0;
    for (i = 0; i < 64; i++) n += Live[i] != NULL;
    return n;
}
static void *ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{
    int i;
    if (++Calls == FailAt) return NULL;
    for (i = 0; Live[i]; i++) assert(i < 63);
    return Live[i] = calloc(1, Size);
}
static void ExFreePoolWithTag(void *p, ULONG Tag)
{
    int i;
    for (i = 0; i < 64; i++)
        if (p && Live[i] == p) { Live[i] = NULL; return; }
    FreedTwice++;
}
#define ExAllocatePool(Pool, Size) ExAllocatePoolWithTag(Pool, Size, 0)
#define ExFreePool(p) ExFreePoolWithTag((p), 0)
'''


def function(source, name, end=None, tail=''):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\s*(/\*.*?\*/\s*)?\{', source, re.S)
    if not match:
        return ''
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w *]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    if end:
        return source[start:source.index(end, match.end())] + tail
    return source[start:source.index('\n}', match.end()) + 2] + '\n\n'


MUP = r'''
#define TAG_MUP 1
#define NODE_STATUS_HEALTHY 1
#define NODE_TYPE_FCB 2
#define NODE_TYPE_CCB 3
#define MAXUSHORT 0xffff
#define OBJ_KERNEL_HANDLE 0
#define OBJ_CASE_INSENSITIVE 0
#define FILE_SIMPLE_RIGHTS_MASK 0
#define FILE_ATTRIBUTE_VALID_FLAGS 0
#define FILE_SHARE_VALID_FLAGS 0
#define FILE_VALID_SET_FLAGS 0
#define FILE_OPEN 1
#define CreateFileTypeNone 0
#define IO_NO_PARAMETER_CHECKING 0
#define InitializeObjectAttributes(...) ((void)0)
#define IoGetCurrentIrpStackLocation(i) ((i)->Stack)
#define IoGetRelatedDeviceObject(f) ((void *)(f))
#define MupDereferenceUncProvider(u) ((u)->NodeReferences--)
#define ExRaiseStatus(s) assert(!"raised")
#define InterlockedIncrement(p) (++*(p))
typedef struct { int Dummy; } OBJECT_ATTRIBUTES, OBJECT_HANDLE_INFORMATION;
typedef struct { NTSTATUS Status; } IO_STATUS_BLOCK;
typedef struct { UNICODE_STRING FileName; void *FsContext, *FsContext2; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { ULONG NodeType, NodeStatus; LONG NodeReferences; ULONG NodeSize; PFILE_OBJECT FileObject; LIST_ENTRY CcbList; } MUP_FCB, *PMUP_FCB;
typedef struct { ULONG NodeType, NodeStatus; LONG NodeReferences; ULONG NodeSize; PMUP_FCB Fcb; LIST_ENTRY CcbListEntry; void *DeviceObject; PFILE_OBJECT FileObject; } MUP_CCB, *PMUP_CCB;
typedef struct { LONG NodeReferences; LIST_ENTRY ProviderListEntry; UNICODE_STRING DeviceName; BOOLEAN MailslotsSupported; ULONG ProviderOrder; } MUP_UNC, *PMUP_UNC;
typedef struct { PFILE_OBJECT FileObject; struct { struct { struct { ULONG DesiredAccess; } *SecurityContext; ULONG FileAttributes, ShareAccess, Options; } Create; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { PIO_STACK_LOCATION Stack; } IRP, *PIRP;
static LIST_ENTRY MupProviderList;
static int MupGlobalLock, Held, Handles, Opens, Objects, RefuseObject;
static FILE_OBJECT Opened;
static void ExAcquireResourceExclusiveLite(int *l, BOOLEAN w) { Held++; }
static void ExReleaseResourceLite(int *l) { Held--; }
static void MupSetFileObject(PFILE_OBJECT f, PMUP_FCB c, void *x) { f->FsContext = c; }
static NTSTATUS CreateFile(HANDLE *h, IO_STATUS_BLOCK *s) { *h = &Opened; s->Status = 0; Handles++; Opens++; return 0; }
#define IoCreateFile(h, a, o, s, ...) CreateFile(h, s)
static void ZwClose(HANDLE h) { assert(h == &Opened); Handles--; }
static NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG a, void *t, int m, void **o, void *i)
{
    if (Opens == RefuseObject) return STATUS_INVALID_HANDLE;
    Objects++; *o = &Opened; return 0;
}
'''

MUP_MAIN = r'''
int main(void)
{
    static WCHAR Name[2];
    int Case;
    for (Case = 0; Case < 4; Case++)
    {
        static const int Fail[] = {0, 3, 5, 0}, Refuse[] = {0, 0, 0, 2}, Kept[] = {2, 1, 1, 1};
        MUP_UNC Providers[2] = {{0}};
        FILE_OBJECT File = {{sizeof(Name), sizeof(Name), Name}};
        struct { ULONG DesiredAccess; } Access = {0};
        IO_STACK_LOCATION Stack = {&File};
        IRP Irp = {&Stack};
        int i;
        memset(Live, 0, sizeof(Live));
        Handles = Opens = Objects = Held = Calls = 0;
        FailAt = Fail[Case]; RefuseObject = Refuse[Case];
        Stack.Parameters.Create.SecurityContext = (void *)&Access;
        InitializeListHead(&MupProviderList);
        for (i = 0; i < 2; i++)
        {
            Providers[i].DeviceName = File.FileName;
            Providers[i].MailslotsSupported = TRUE;
            InsertTailList(&MupProviderList, &Providers[i].ProviderListEntry);
        }
        Check(BroadcastOpen(&Irp) == STATUS_SUCCESS, "one open provider is enough");
        Check(Handles == 0, "a provider handle stays open");
        Check(Objects == Kept[Case], "wrong number of open providers");
        Check(Outstanding() == 1 + Kept[Case], "a context block is leaked");
        Check(Held == 0 && !Providers[0].NodeReferences && !Providers[1].NodeReferences, "a lock or a reference is kept");
    }
    return Done();
}
'''

VFAT = r'''
#define NormalPagePriority 16
#define HighPagePriority 32
#define TAG_SEARCH 1
#define LONGNAME_MAX_LENGTH 8
#define IRPCONTEXT_CANWAIT 1
#define SL_RESTART_SCAN 1
#define SL_RETURN_SINGLE_ENTRY 2
#define SL_INDEX_SPECIFIED 4
#define IoWriteAccess 1
typedef enum { FileDirectoryInformation, FileFullDirectoryInformation, FileBothDirectoryInformation, FileNamesInformation } FILE_INFORMATION_CLASS;
typedef struct { ULONG NextEntryOffset, FileIndex; } FILE_NAMES_INFORMATION, *PFILE_NAMES_INFORMATION, *PFILE_DIRECTORY_INFORMATION, *PFILE_FULL_DIR_INFORMATION, *PFILE_BOTH_DIR_INFORMATION;
typedef struct { void *MdlAddress, *UserBuffer; struct { ULONG Information; } IoStatus; } IRP, *PIRP;
typedef struct { ULONG Flags; struct { struct { ULONG Length; PUNICODE_STRING FileName; FILE_INFORMATION_CLASS FileInformationClass; ULONG FileIndex; } QueryDirectory; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { int DirResource; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
typedef struct { int MainResource; } VFATFCB, *PVFATFCB;
typedef struct { UNICODE_STRING SearchPattern; ULONG Entry; } VFATCCB, *PVFATCCB;
typedef struct { void *FsContext, *FsContext2; } FILE_OBJECT;
typedef struct { PIRP Irp; PIO_STACK_LOCATION Stack; PDEVICE_EXTENSION DeviceExt; FILE_OBJECT *FileObject; ULONG Flags; } VFAT_IRP_CONTEXT, *PVFAT_IRP_CONTEXT;
typedef struct { ULONG DirIndex; PDEVICE_EXTENSION DeviceExt; UNICODE_STRING LongNameU, ShortNameU; } VFAT_DIRENTRY_CONTEXT, *PVFAT_DIRENTRY_CONTEXT;
static void *Mapped;
static int Held, Nulls;
static void *MmGetSystemAddressForMdlSafe(void *m, int p) { return Mapped; }
static BOOLEAN ExAcquireResourceExclusiveLite(int *r, BOOLEAN w) { Held++; return TRUE; }
#define ExAcquireResourceSharedLite ExAcquireResourceExclusiveLite
static void ExReleaseResourceLite(int *r) { Held--; }
static void RtlCopyUnicodeString(PUNICODE_STRING d, PUNICODE_STRING s) { memcpy(d->Buffer, s->Buffer, s->Length); d->Length = s->Length; }
static NTSTATUS VfatLockUserBuffer(PIRP i, ULONG l, int o) { return STATUS_SUCCESS; }
static NTSTATUS FindFile(PDEVICE_EXTENSION e, PVFATFCB f, PUNICODE_STRING n, PVFAT_DIRENTRY_CONTEXT c, BOOLEAN b) { return c->DirIndex ? STATUS_NO_MORE_FILES : STATUS_SUCCESS; }
static NTSTATUS Fill(PFILE_NAMES_INFORMATION b, PULONG w)
{
    if (!b) { Nulls++; return STATUS_BUFFER_OVERFLOW; }
    b->NextEntryOffset = *w = sizeof(*b);
    return STATUS_SUCCESS;
}
#define VfatGetFileDirectoryInformation(c, e, b, l, w, f) Fill(b, w)
#define VfatGetFileFullDirectoryInformation(c, e, b, l, w, f) Fill(b, w)
#define VfatGetFileBothInformation(c, e, b, l, w, f) Fill(b, w)
#define VfatGetFileNamesInformation(c, b, l, w, f) Fill(b, w)
'''

VFAT_MAIN = r'''
int main(void)
{
    FILE_NAMES_INFORMATION Out[2] = {{0}};
    VFATCCB Ccb = {{0}};
    VFATFCB Fcb = {0};
    DEVICE_EXTENSION Extension = {0};
    FILE_OBJECT File = {&Fcb, &Ccb};
    IRP Irp = {Out};
    IO_STACK_LOCATION Stack = {0};
    VFAT_IRP_CONTEXT Context = {&Irp, &Stack, &Extension, &File, IRPCONTEXT_CANWAIT};
    Stack.Parameters.QueryDirectory.Length = sizeof(Out);
    Stack.Parameters.QueryDirectory.FileInformationClass = FileNamesInformation;
    Check(DoQuery(&Context) == STATUS_INSUFFICIENT_RESOURCES, "a list without a mapped buffer must fail");
    Check(Nulls == 0, "the unmapped buffer is written");
    Check(Held == 0, "a lock is kept");
    Mapped = Out;
    Check(DoQuery(&Context) == STATUS_SUCCESS && Irp.IoStatus.Information, "the next list must work");
    return Done();
}
'''

NDIS = r'''
#define NDIS_DbgPrint(a, b) ((void)0)
#define NDIS_STATUS_SUCCESS 0
#define NDIS_STATUS_FAILURE STATUS_UNSUCCESSFUL
#define PLUGPLAY_REGKEY_DRIVER 2
#define KEY_ALL_ACCESS 0
#define InterlockedExchange(p, v) (*(p) = (v))
#define KeInitializeSpinLock(l) ((void)0)
#define ExInitializeRundownProtection(r) ((void)0)
#define IoGetCurrentIrpStackLocation(i) ((i)->Stack)
typedef void *NDIS_HANDLE;
typedef int NDIS_OID;
typedef struct { void *a; } NDIS_CONFIGURATION_PARAMETER, *PNDIS_CONFIGURATION_PARAMETER, PROTOCOL_BINDING, *PPROTOCOL_BINDING;
typedef struct { int Count; struct { struct { ULONG Count; int PartialDescriptors[4]; } PartialResourceList; } List[1]; } CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;
typedef struct { HANDLE RegistryHandle; void *DeviceObject; } NDIS_WRAPPER_CONTEXT;
typedef struct { struct { UNICODE_STRING MiniportName; void *PhysicalDeviceObject, *DeviceObject; PCM_RESOURCE_LIST AllocatedResources, Resources, AllocatedResourcesTranslated; } NdisMiniportBlock; LIST_ENTRY ListEntry, Ndis6LegacyBindingList; int Ndis6LegacyBindingLock, Ndis6LegacyLifecycleRundown, Ndis6LegacyBindingsClosing, IsNdis6; } LOGICAL_ADAPTER, *PLOGICAL_ADAPTER;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { struct { struct { PCM_RESOURCE_LIST AllocatedResources, AllocatedResourcesTranslated; } StartDevice; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { PIO_STACK_LOCATION Stack; } IRP, *PIRP;
static int AdapterListHead, AdapterListLock, Handles, Listed, ConfigurationFails;
#define ExInterlockedInsertTailList(h, e, l) (Listed++)
#define ExInterlockedRemoveEntryList(e, l) (Listed--)
#define MiniInsertAdapter(a) (Listed++)
#define MiniRemoveAdapter(a) (Listed--)
static NTSTATUS IoOpenDeviceRegistryKey(void *d, ULONG t, ULONG a, HANDLE *h) { Handles++; *h = &Handles; return 0; }
static void ZwClose(HANDLE h) { assert(h == &Handles); Handles--; }
static void NdisOpenConfiguration(NDIS_STATUS *s, NDIS_HANDLE *c, NDIS_HANDLE w) { *s = ConfigurationFails ? NDIS_STATUS_FAILURE : 0; }
'''

NDIS_MAIN = r'''
int main(void)
{
    int Case;
    for (Case = 0; Case < 5; Case++)
    {
        CM_RESOURCE_LIST Resources = {1};
        LOGICAL_ADAPTER Adapter = {{{0}}};
        DEVICE_OBJECT Device = {&Adapter};
        IO_STACK_LOCATION Stack = {{{&Resources, &Resources}}};
        IRP Irp = {&Stack};
        NTSTATUS Status;
        memset(Live, 0, sizeof(Live));
        Handles = Listed = Calls = 0;
        FailAt = Case < 4 ? Case : 0;
        ConfigurationFails = Case == 4;
        Status = NdisIPnPStartDevice(&Device, &Irp);
        Check(Case ? !NT_SUCCESS(Status) : Status == 0, "wrong status");
        Check(Handles == 0, "the registry key stays open");
        Check(Listed == (Case == 0), "the adapter list is wrong");
        RemoveResources(&Adapter);
        Check(Outstanding() == 0, "resource lists are leaked");
    }
    return Done();
}
'''

RAMDISK = r'''
#define IO_NO_INCREMENT 0
#define DelayedWorkQueue 1
typedef enum { RamdiskStateUninitialized, RamdiskStateStarted, RamdiskStatePaused, RamdiskStateStopped, RamdiskStateRemoved } RAMDISK_DEVICE_STATE;
typedef struct { int Held; } LOCK;
typedef struct { RAMDISK_DEVICE_STATE State; LOCK RemoveLock; } RAMDISK_BUS_EXTENSION, *PRAMDISK_BUS_EXTENSION;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { struct { NTSTATUS Status; ULONG Information; } IoStatus; struct { struct { void *DriverContext[4]; } Overlay; } Tail; int Pending, Completed; } IRP, *PIRP;
typedef struct { int Dummy; } *PIO_WORKITEM;
static int Queued;
static void RamdiskWorkerThread(PDEVICE_OBJECT d, void *c) { }
static void IoMarkIrpPending(PIRP i) { i->Pending = 1; }
static void IoCompleteRequest(PIRP i, int b) { i->Completed++; }
static PIO_WORKITEM IoAllocateWorkItem(PDEVICE_OBJECT d) { return ExAllocatePoolWithTag(NonPagedPool, 8, 0); }
static void IoQueueWorkItem(PIO_WORKITEM w, void (*r)(PDEVICE_OBJECT, void *), int q, void *c)
{
    Check(((PIRP)c)->Pending, "the request is queued before it is marked pending");
    Queued++;
}
static NTSTATUS IoAcquireRemoveLock(LOCK *l, void *t) { l->Held++; return 0; }
static void IoReleaseRemoveLock(LOCK *l, void *t) { l->Held--; }
'''

RAMDISK_MAIN = r'''
int main(void)
{
    int Case;
    for (Case = 0; Case < 2; Case++)
    {
        RAMDISK_BUS_EXTENSION Extension = {RamdiskStateStarted};
        DEVICE_OBJECT Device = {&Extension};
        IRP Irp = {{0}};
        NTSTATUS Status;
        Queued = Calls = 0;
        FailAt = Case;
        Status = RamdiskScsi(&Device, &Irp);
        Check(Status == (Case ? STATUS_INSUFFICIENT_RESOURCES : STATUS_PENDING), "wrong status");
        Check(Irp.Pending == (Status == STATUS_PENDING), "the pending mark does not match the status");
        Check(Irp.Completed == Case && Queued == !Case, "the request must be queued or completed");
        Check(Extension.RemoveLock.Held == 0, "the remove lock is kept");
    }
    return Done();
}
'''

USBAUDIO = r'''
#define KSFILTER_DESCRIPTOR_VERSION 1
#define KSCREATE_ITEM_FREEONSTOP 8
typedef struct { int Dummy; } KSDATARANGE, *PKSDATARANGE, KSCOMPONENTID, *PKSCOMPONENTID, NODE_CONTEXT, *PNODE_CONTEXT;
typedef struct { struct { const PKSDATARANGE *DataRanges; ULONG DataRangesCount; } PinDescriptor; } KSPIN_DESCRIPTOR_EX, *PKSPIN_DESCRIPTOR_EX;
typedef struct { const void *AutomationTable; } KSNODE_DESCRIPTOR, *PKSNODE_DESCRIPTOR;
typedef struct { const void *Dispatch, *ReferenceGuid; ULONG Version, Flags, PinDescriptorsCount, PinDescriptorSize; const KSPIN_DESCRIPTOR_EX *PinDescriptors; ULONG CategoriesCount; const int *Categories; ULONG NodeDescriptorsCount; const KSNODE_DESCRIPTOR *NodeDescriptors; ULONG ConnectionsCount; const void *Connections; const KSCOMPONENTID *ComponentId; } KSFILTER_DESCRIPTOR, *PKSFILTER_DESCRIPTOR;
typedef struct { PNODE_CONTEXT NodeContext; ULONG NodeContextCount; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
typedef struct { void *Context, *FunctionalDeviceObject; } KSDEVICE, *PKSDEVICE;
static int KSNAME_Filter, USBAudioFilterDispatch, UsbAudioFilterCategories[1];
static WCHAR ReferenceString[1];
static KSDATARANGE BridgePinAudioFormat;
static PKSDATARANGE BridgePinAudioFormats[] = {&BridgePinAudioFormat};
static int FailComponent, Created;
static void *AllocFunction(ULONG n) { return ExAllocatePoolWithTag(NonPagedPool, n, 0); }
static void FreeFunction(void *p) { ExFreePoolWithTag(p, 0); }
static NTSTATUS USBAudioInitComponentId(PKSDEVICE d, PKSCOMPONENTID c) { return FailComponent ? STATUS_UNSUCCESSFUL : 0; }
static NTSTATUS USBAudioPinBuildDescriptors(PKSDEVICE d, PKSPIN_DESCRIPTOR_EX *p, PULONG c, PULONG s)
{
    PKSDATARANGE *r;
    if (!(*p = AllocFunction(3 * sizeof(**p)))) return STATUS_INSUFFICIENT_RESOURCES;
    *c = 3;
    if ((r = AllocFunction(sizeof(*r))))
    {
        (*p)[0].PinDescriptor.DataRanges = r;
        (*p)[0].PinDescriptor.DataRangesCount = (r[0] = AllocFunction(sizeof(**r))) != NULL;
    }
    (*p)[1].PinDescriptor.DataRanges = BridgePinAudioFormats;
    (*p)[1].PinDescriptor.DataRangesCount = 1;
    return 0;
}
static NTSTATUS BuildUSBAudioFilterTopology(PKSDEVICE d, PKSFILTER_DESCRIPTOR f)
{
    PDEVICE_EXTENSION e = d->Context;
    PKSNODE_DESCRIPTOR n;
    f->NodeDescriptors = n = AllocFunction(2 * sizeof(*n));
    if (!n) return STATUS_INSUFFICIENT_RESOURCES;
    if (!(e->NodeContext = AllocFunction(sizeof(NODE_CONTEXT)))) return STATUS_INSUFFICIENT_RESOURCES;
    e->NodeContextCount = 1;
    for (; f->NodeDescriptorsCount < 2; f->NodeDescriptorsCount++) n[f->NodeDescriptorsCount].AutomationTable = AllocFunction(8);
    if (!(f->Connections = AllocFunction(8))) return STATUS_INSUFFICIENT_RESOURCES;
    return 0;
}
static NTSTATUS KsCreateFilterFactory(void *d, PKSFILTER_DESCRIPTOR f, PWSTR r, void *s, ULONG c, void *a, void *b, void *o) { Created++; return 0; }
'''

USBAUDIO_MAIN = r'''
int main(void)
{
    int Case;
    for (Case = 0; Case <= 11; Case++)
    {
        DEVICE_EXTENSION Extension = {0};
        KSDEVICE Device = {&Extension};
        NTSTATUS Status;
        memset(Live, 0, sizeof(Live));
        Created = Calls = 0;
        FailAt = Case < 11 ? Case : 0;
        FailComponent = Case == 11;
        Status = USBAudioCreateFilterContext(&Device);
        Check(NT_SUCCESS(Status) == Created, "wrong status");
        if (!Created)
        {
            Check(Outstanding() == 0, "parts of the filter are leaked");
            Check(!Extension.NodeContext && !Extension.NodeContextCount, "freed node contexts are still in use");
        }
    }
    return Done();
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()


def read(path):
    return (args.root / path).read_text(encoding='utf-8', errors='replace').replace('\r\n', '\n')


def mup():
    source = read('drivers/filesystems/mup/mup.c')
    return MUP + ''.join(function(source, n) for n in ('MupCreateFcb', 'MupCreateCcb', 'MupFreeNode', 'BroadcastOpen')) + MUP_MAIN


def vfatfs():
    return (VFAT + function(read('drivers/filesystems/vfatfs/misc.c'), 'VfatGetUserBuffer') +
            function(read('drivers/filesystems/vfatfs/dir.c'), 'DoQuery') + VFAT_MAIN)


def ndis():
    source = read('drivers/network/ndis/ndis/miniport.c')
    remove = function(source, 'NdisIPnPRemoveDevice')
    remove = remove[remove.index('    if (Adapter->NdisMiniportBlock.Resources)'):remove.index('    if (Adapter->LookaheadCache)')]
    return (NDIS + function(source, 'NdisIPnPStartDevice', '\n  Size = sizeof(ULONG);',
                            '\n  ZwClose(WrapperContext.RegistryHandle);\n  return NdisStatus;\n}\n') +
            'static void RemoveResources(PLOGICAL_ADAPTER Adapter)\n{\n' + remove + '}\n' + NDIS_MAIN)


def ramdisk():
    source = read('drivers/storage/class/ramdisk/ramdisk.c')
    return RAMDISK + function(source, 'SendIrpToThread') + function(source, 'RamdiskScsi') + RAMDISK_MAIN


def usbaudio():
    source = read('drivers/usb/usbaudio/filter.c')
    return (USBAUDIO + function(source, 'UsbAudioFreeFilterDescriptor') +
            function(source, 'USBAudioCreateFilterContext') + USBAUDIO_MAIN)


failed = 0
with tempfile.TemporaryDirectory() as temp:
    for case in (mup, vfatfs, ndis, ramdisk, usbaudio):
        exe = Path(temp) / case.__name__
        subprocess.run([args.cc, '-std=gnu11', '-w', '-Werror=incompatible-pointer-types',
                        '-Werror=implicit-function-declaration', '-fshort-wchar', '-x', 'c', '-', '-o', str(exe)],
                       input=PREFIX + case(), text=True, check=True)
        result = subprocess.run([str(exe)], capture_output=True, text=True)
        failed += result.returncode != 0
        print(f'{case.__name__}: exit {result.returncode}')
        print(''.join(f'  {line}\n' for line in result.stdout.splitlines()), end='')
raise SystemExit(failed != 0)
