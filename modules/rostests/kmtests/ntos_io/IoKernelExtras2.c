/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Symbolic link support, kernel handle conversion, priority callbacks, completion removal, end of file locks, per-file reserve, dependencies and cache, power and hardware error queries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef struct { ULONG Flags; UNICODE_STRING DeviceName; } TEST_SYMLINK_PARAMETERS;
typedef struct { BOOLEAN LocalToLocal, LocalToRemote, RemoteToLocal, RemoteToRemote; } TEST_SYMLINK_SUPPORT;
typedef struct { PVOID KeyContext; PVOID ApcContext; IO_STATUS_BLOCK IoStatusBlock; } TEST_COMPLETION;
typedef struct { PETHREAD LockOwner; LIST_ENTRY EofListHead; PFSRTL_ADVANCED_FCB_HEADER Header; LONG OwnerPriority; BOOLEAN Boosted; BOOLEAN Unused; USHORT OwnerCount; } TEST_EOF_LOCK;

typedef NTSTATUS (NTAPI *PSYMLINK_SUPPORT)(TEST_SYMLINK_SUPPORT *, ULONG);
typedef NTSTATUS (NTAPI *PSYMLINK2)(PUNICODE_STRING, TEST_SYMLINK_PARAMETERS *);
typedef NTSTATUS (NTAPI *PCONVERT_HANDLE)(HANDLE, KPROCESSOR_MODE, ACCESS_MASK, BOOLEAN, HANDLE *);
typedef BOOLEAN (NTAPI *PQUEUE_TO_NODE)(PIO_WORKITEM, PIO_WORKITEM_ROUTINE_EX, WORK_QUEUE_TYPE, PVOID, ULONG);
typedef NTSTATUS (NTAPI *PREGISTER_PRIORITY)(PDRIVER_OBJECT, PVOID);
typedef VOID (NTAPI *PUNREGISTER_PRIORITY)(PDRIVER_OBJECT);
typedef NTSTATUS (NTAPI *PBOOST_IO)(PETHREAD, ULONG, BOOLEAN, ULONG);
typedef NTSTATUS (NTAPI *PREMOVE_COMPLETION)(PVOID, TEST_COMPLETION *, PVOID *, ULONG, PULONG, KPROCESSOR_MODE, PLARGE_INTEGER, BOOLEAN);
typedef NTSTATUS (NTAPI *PLOCALLY_MAPPED)(ULONG, PBOOLEAN);
typedef VOID (NTAPI *PEOF_INIT)(TEST_EOF_LOCK *, PFSRTL_ADVANCED_FCB_HEADER);
typedef VOID (NTAPI *PEOF_LOCK)(TEST_EOF_LOCK *, PLONG);
typedef BOOLEAN (NTAPI *PEOF_TRY)(TEST_EOF_LOCK *, PLONG);
typedef NTSTATUS (NTAPI *PEOF_GET)(TEST_EOF_LOCK *, PLONG, LONGLONG, LONGLONG, BOOLEAN, PBOOLEAN);
typedef NTSTATUS (NTAPI *PINSERT_RESERVE)(PVOID *, PFSRTL_PER_FILE_CONTEXT, BOOLEAN);
typedef PFSRTL_PER_FILE_CONTEXT (NTAPI *PREMOVE_RESERVE)(PVOID *, PVOID, PVOID);
typedef NTSTATUS (NTAPI *PDISALLOW_LEGACY)(PDEVICE_OBJECT);
typedef NTSTATUS (NTAPI *PGET_NAME)(PFILE_OBJECT, ULONG, PUNICODE_STRING, PVOID *);
typedef NTSTATUS (NTAPI *PSET_DEPENDENCY)(PDEVICE_OBJECT, PDEVICE_OBJECT, ULONG);
typedef NTSTATUS (NTAPI *PRESERVE_DEPENDENCY)(PDEVICE_OBJECT, PCUNICODE_STRING, ULONG);
typedef NTSTATUS (NTAPI *PTEST_DEPENDENCY)(PDEVICE_OBJECT, PDEVICE_OBJECT, PULONG, PULONG);
typedef NTSTATUS (NTAPI *PDUPLICATE_DEPENDENCY)(PDEVICE_OBJECT, PDEVICE_OBJECT);
typedef NTSTATUS (NTAPI *PDRIPS_FLAGS)(PDEVICE_OBJECT, ULONG);
typedef ULONG (NTAPI *PDIRTY_COUNT)(PSECTION_OBJECT_POINTERS);
typedef BOOLEAN (NTAPI *PDIRTY_LOGGED)(PDEVICE_OBJECT, PULONG);
typedef BOOLEAN (NTAPI *PENERGY)(VOID);
typedef PVOID (NTAPI *PWHEA_SOURCE)(ULONG);
typedef NTSTATUS (NTAPI *PFX_RELATION)(PVOID, PDEVICE_OBJECT, LPCGUID, ULONG);
typedef NTSTATUS (NTAPI *PFX_REMOVE)(PVOID, PDEVICE_OBJECT, LPCGUID);
typedef NTSTATUS (NTAPI *PFX_PRIMARY)(PDEVICE_OBJECT, PVOID, PVOID *);
typedef NTSTATUS (NTAPI *PFX_DSTATE)(PDEVICE_OBJECT, PVOID *);
typedef NTSTATUS (NTAPI *PBOOT_REGISTER)(PVOID, PVOID *);
typedef NTSTATUS (NTAPI *PKD_TRANSITION)(ULONG, BOOLEAN);
typedef struct { ULONG Version; ULONG Flags; HANDLE Partition; ULONG_PTR Unknown10; ULONG64 Granularity; ULONG Node; ULONG64 RangeCount; PVOID Ranges; } TEST_MEMORY_RANGES;
typedef NTSTATUS (NTAPI *PMEMORY_RANGES)(TEST_MEMORY_RANGES *);
typedef struct { PVOID Other[3]; PVOID GetName; PVOID ReleaseName; PVOID More[11]; } TEST_FLTMGR_CALLS;
typedef PVOID (NTAPI *PREGISTER_FLTMGR)(PVOID);
typedef VOID (NTAPI *PRELEASE_NAME)(PVOID);
typedef VOID (NTAPI *PMAPPED_PAGES)(PSECTION_OBJECT_POINTERS, PULONG64, PULONG64);
typedef VOID (NTAPI *PUNMAP_OFFSET)(PFILE_OBJECT, PLARGE_INTEGER, ULONG, ULONG);
typedef VOID (NTAPI *PLOGGED_THRESHOLD)(PVOID, ULONG);
typedef VOID (NTAPI *PKD_LOCK)(PKIRQL);
typedef VOID (NTAPI *PKD_UNLOCK)(KIRQL);

NTSYSAPI NTSTATUS NTAPI ZwCreateIoCompletion(_Out_ PHANDLE IoCompletionHandle, _In_ ACCESS_MASK DesiredAccess, _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes, _In_ ULONG NumberOfConcurrentThreads);
NTSYSAPI NTSTATUS NTAPI ZwSetIoCompletion(_In_ HANDLE IoCompletionHandle, _In_opt_ PVOID KeyContext, _In_opt_ PVOID ApcContext, _In_ NTSTATUS IoStatus, _In_ ULONG_PTR IoStatusInformation);

static PFILE_OBJECT NameFile;
static ULONG NameOptions;
static PVOID ReleasedName;

static
NTSTATUS
NTAPI
TestGetName(
    _In_ PFILE_OBJECT File,
    _In_ ULONG Options,
    _Out_ PUNICODE_STRING FileName,
    _Out_ PVOID *FileNameInformation)
{
    NameFile = File;
    NameOptions = Options;
    RtlInitUnicodeString(FileName, L"KmtName");
    *FileNameInformation = (PVOID)0x5150;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
TestReleaseName(
    _In_ PVOID FileNameInformation)
{
    ReleasedName = FileNameInformation;
}

static KEVENT WorkDone;
static PVOID WorkContext;
static volatile LONG PriorityCalls;

static
PVOID
Routine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    return MmGetSystemRoutineAddress(&String);
}

static
VOID
NTAPI
WorkRoutine(
    _In_ PVOID IoObject,
    _In_opt_ PVOID Context,
    _In_ PIO_WORKITEM IoWorkItem)
{
    UNREFERENCED_PARAMETER(IoObject);
    UNREFERENCED_PARAMETER(IoWorkItem);

    WorkContext = Context;
    KeSetEvent(&WorkDone, IO_NO_INCREMENT, FALSE);
}

static
VOID
NTAPI
PriorityCallback(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PETHREAD Thread,
    _In_ ULONG TargetPriority)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(TargetPriority);

    InterlockedIncrement(&PriorityCalls);
}

static
VOID
TestSymbolicLinks(VOID)
{
    PSYMLINK_SUPPORT pSupport = Routine(L"IoGetSymlinkSupportInformation");
    PSYMLINK2 pCreate2 = Routine(L"IoCreateSymbolicLink2");
    PLOCALLY_MAPPED pLocallyMapped = Routine(L"ObIsDosDeviceLocallyMapped");
    UNICODE_STRING LinkName = RTL_CONSTANT_STRING(L"\\DosDevices\\KmtSymbolicLink2");
    TEST_SYMLINK_PARAMETERS Parameters;
    TEST_SYMLINK_SUPPORT Support;
    BOOLEAN Mapped;

    if (pSupport)
    {
        RtlFillMemory(&Support, sizeof(Support), 0xA5);
        ok_eq_hex(pSupport(&Support, 3), STATUS_INVALID_PARAMETER);
        ok_eq_uint(Support.LocalToLocal, 0xA5);
        ok_eq_hex(pSupport(&Support, sizeof(Support)), STATUS_SUCCESS);
        ok_eq_uint(Support.LocalToLocal, TRUE);
        ok_eq_uint(Support.LocalToRemote, TRUE);
        ok_eq_uint(Support.RemoteToLocal, FALSE);
        ok_eq_uint(Support.RemoteToRemote, FALSE);
    }
    else
    {
        skip(FALSE, "IoGetSymlinkSupportInformation missing\n");
    }

    if (pCreate2)
    {
        RtlZeroMemory(&Parameters, sizeof(Parameters));
        RtlInitUnicodeString(&Parameters.DeviceName, L"\\Device\\Null");

        Parameters.Flags = 2;
        ok_eq_hex(pCreate2(&LinkName, &Parameters), STATUS_INVALID_PARAMETER);

        Parameters.Flags = 0;
        ok_eq_hex(pCreate2(&LinkName, &Parameters), STATUS_SUCCESS);
        ok_eq_hex(pCreate2(&LinkName, &Parameters), STATUS_OBJECT_NAME_COLLISION);
        ok_eq_hex(IoDeleteSymbolicLink(&LinkName), STATUS_SUCCESS);
    }
    else
    {
        skip(FALSE, "IoCreateSymbolicLink2 missing\n");
    }

    if (pLocallyMapped)
    {
        Mapped = 2;
        ok_eq_hex(pLocallyMapped(0, &Mapped), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pLocallyMapped(27, &Mapped), STATUS_INVALID_PARAMETER);
        ok_eq_uint(Mapped, 2);
        ok_eq_hex(pLocallyMapped(26, &Mapped), STATUS_SUCCESS);
        ok_eq_uint(Mapped, FALSE);
        ok_eq_hex(pLocallyMapped(1, &Mapped), STATUS_SUCCESS);
        ok_eq_uint(Mapped, FALSE);
    }
    else
    {
        skip(FALSE, "ObIsDosDeviceLocallyMapped missing\n");
    }
}

static
VOID
TestHandlesAndWork(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PCONVERT_HANDLE pConvert = Routine(L"IoConvertFileHandleToKernelHandle");
    PQUEUE_TO_NODE pQueueToNode = Routine(L"IoQueueWorkItemToNode");
    PREGISTER_PRIORITY pRegister = Routine(L"IoRegisterPriorityCallback");
    PUNREGISTER_PRIORITY pUnregister = Routine(L"IoUnregisterPriorityCallback");
    PBOOST_IO pBoost = Routine(L"IoBoostThreadIo");
    UNICODE_STRING NullName = RTL_CONSTANT_STRING(L"\\Device\\Null");
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE File, Kernel;
    PIO_WORKITEM WorkItem;
    NTSTATUS Status;

    if (pConvert)
    {
        Kernel = (HANDLE)1;
        ok_eq_hex(pConvert(NULL, KernelMode, FILE_READ_DATA, FALSE, &Kernel), STATUS_SUCCESS);
        ok_eq_pointer(Kernel, NULL);

        InitializeObjectAttributes(&ObjectAttributes, &NullName, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &ObjectAttributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Kernel = (HANDLE)1;
            ok_eq_hex(pConvert(File, KernelMode, FILE_WRITE_DATA, FALSE, &Kernel), STATUS_ACCESS_DENIED);
            ok_eq_pointer(Kernel, NULL);

            Kernel = NULL;
            Status = pConvert(File, KernelMode, FILE_READ_DATA, FALSE, &Kernel);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                ok(Kernel != NULL && Kernel != File, "kernel handle %p for %p\n", Kernel, File);
                ok_eq_bool(ObIsKernelHandle(Kernel), TRUE);
                ZwClose(Kernel);
            }

            Kernel = (HANDLE)1;
            Status = pConvert(File, KernelMode, FILE_WRITE_DATA, TRUE, &Kernel);
            ok_eq_hex(Status, STATUS_ACCESS_DENIED);
            ok_eq_pointer(Kernel, NULL);

            Kernel = NULL;
            Status = ZwDuplicateObject(ZwCurrentProcess(), File, ZwCurrentProcess(), &Kernel, FILE_READ_DATA | FILE_WRITE_DATA, 0, 0);
            ok_eq_hex(Status, STATUS_ACCESS_DENIED);
            if (NT_SUCCESS(Status) && Kernel != NULL) ObCloseHandle(Kernel, KernelMode);

            Kernel = NULL;
            Status = ZwDuplicateObject(ZwCurrentProcess(), File, ZwCurrentProcess(), &Kernel, FILE_READ_DATA, OBJ_KERNEL_HANDLE, 0);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status) && Kernel != NULL) ObCloseHandle(Kernel, KernelMode);

            ZwClose(File);
        }

        ok_eq_hex(pConvert((HANDLE)(ULONG_PTR)0x7FFFFFF0, KernelMode, FILE_READ_DATA, FALSE, &Kernel), STATUS_INVALID_HANDLE);
    }
    else
    {
        skip(FALSE, "IoConvertFileHandleToKernelHandle missing\n");
    }

    if (pQueueToNode)
    {
        WorkItem = IoAllocateWorkItem(DeviceObject);
        ok(WorkItem != NULL, "no work item\n");
        if (WorkItem != NULL)
        {
            KeInitializeEvent(&WorkDone, NotificationEvent, FALSE);
            WorkContext = NULL;
            ok_eq_bool(pQueueToNode(WorkItem, WorkRoutine, DelayedWorkQueue, &WorkDone, 0), TRUE);
            KeWaitForSingleObject(&WorkDone, Executive, KernelMode, FALSE, NULL);
            ok_eq_pointer(WorkContext, &WorkDone);
            IoFreeWorkItem(WorkItem);
        }
    }
    else
    {
        skip(FALSE, "IoQueueWorkItemToNode missing\n");
    }

    if (pRegister && pUnregister && pBoost)
    {
        PDRIVER_OBJECT Driver = DeviceObject->DriverObject;
        ULONG Flags = Driver->Flags;

        ok_eq_hex(pBoost(PsGetCurrentThread(), IoPriorityHigh, FALSE, 1), STATUS_INVALID_PARAMETER);

        ok_eq_hex(pRegister(Driver, PriorityCallback), STATUS_SUCCESS);
        ok_eq_hex(Driver->Flags, Flags | 0x200);
        ok_eq_hex(pRegister(Driver, PriorityCallback), STATUS_ALREADY_REGISTERED);

        PriorityCalls = 0;
        ok_eq_hex(pBoost(PsGetCurrentThread(), IoPriorityHigh, FALSE, 0), STATUS_SUCCESS);
        ok_eq_long(PriorityCalls, 0L);
        ok_eq_hex(pBoost(PsGetCurrentThread(), IoPriorityHigh, TRUE, 0), STATUS_SUCCESS);

        pUnregister(Driver);
        ok_eq_hex(Driver->Flags, Flags);
        pUnregister(Driver);
        ok_eq_hex(Driver->Flags, Flags);
    }
    else
    {
        skip(FALSE, "priority callback routines missing\n");
    }
}

static
VOID
TestCompletionRemoval(VOID)
{
    PREMOVE_COMPLETION pRemove = Routine(L"IoRemoveIoCompletion");
    TEST_COMPLETION Entries[4];
    PVOID Scratch[4];
    LARGE_INTEGER Timeout;
    HANDLE Port = NULL;
    PVOID Queue = NULL;
    ULONG Removed;
    NTSTATUS Status;

    if (!pRemove)
    {
        skip(FALSE, "IoRemoveIoCompletion missing\n");
        return;
    }

    Status = ZwCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = ObReferenceObjectByHandle(Port, IO_COMPLETION_ALL_ACCESS, NULL, KernelMode, &Queue, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Timeout.QuadPart = 0;
        Removed = 0xA5;
        Status = pRemove(Queue, Entries, Scratch, 4, &Removed, KernelMode, &Timeout, FALSE);
        ok_eq_hex(Status, STATUS_TIMEOUT);
        ok_eq_ulong(Removed, 0UL);

        ok_eq_hex(ZwSetIoCompletion(Port, (PVOID)0x11, (PVOID)0x22, STATUS_PENDING, 0x33), STATUS_SUCCESS);
        ok_eq_hex(ZwSetIoCompletion(Port, (PVOID)0x44, (PVOID)0x55, STATUS_SUCCESS, 0x66), STATUS_SUCCESS);

        RtlZeroMemory(Entries, sizeof(Entries));
        Removed = 0;
        Status = pRemove(Queue, Entries, Scratch, 4, &Removed, KernelMode, &Timeout, FALSE);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_ulong(Removed, 2UL);
        ok_eq_pointer(Entries[0].KeyContext, (PVOID)0x11);
        ok_eq_pointer(Entries[0].ApcContext, (PVOID)0x22);
        ok_eq_hex(Entries[0].IoStatusBlock.Status, STATUS_PENDING);
        ok_eq_ulongptr(Entries[0].IoStatusBlock.Information, (ULONG_PTR)0x33);
        ok_eq_pointer(Entries[1].KeyContext, (PVOID)0x44);
        ok_eq_ulongptr(Entries[1].IoStatusBlock.Information, (ULONG_PTR)0x66);

        ObDereferenceObject(Queue);
    }

    ZwClose(Port);
}

static
VOID
TestEofLock(VOID)
{
    PEOF_INIT pInit = Routine(L"FsRtlInitializeEofLock");
    PEOF_LOCK pAcquire = Routine(L"FsRtlAcquireEofLock");
    PEOF_LOCK pRelease = Routine(L"FsRtlReleaseEofLock");
    PEOF_LOCK pAcquireMutex = Routine(L"FsRtlAcquireHeaderMutex");
    PEOF_LOCK pReleaseMutex = Routine(L"FsRtlReleaseHeaderMutex");
    PEOF_TRY pTryMutex = Routine(L"FsRtlTryToAcquireHeaderMutex");
    PEOF_GET pGet = Routine(L"FsRtlGetIoAtEof");
    FSRTL_ADVANCED_FCB_HEADER Header;
    FAST_MUTEX Mutex;
    TEST_EOF_LOCK Lock;
    BOOLEAN Doing;
    LONG Sequence = 0;

    if (!pInit || !pAcquire || !pRelease || !pAcquireMutex || !pReleaseMutex || !pTryMutex || !pGet)
    {
        skip(FALSE, "end of file lock routines missing\n");
        return;
    }

    RtlZeroMemory(&Header, sizeof(Header));
    ExInitializeFastMutex(&Mutex);
    FsRtlSetupAdvancedHeader(&Header, &Mutex);

    RtlFillMemory(&Lock, sizeof(Lock), 0xA5);
    pInit(&Lock, &Header);
    ok_eq_pointer(Lock.LockOwner, NULL);
    ok_eq_pointer(Lock.EofListHead.Flink, &Lock.EofListHead);
    ok_eq_pointer(Lock.Header, &Header);
    ok_eq_uint(Lock.OwnerCount, 0);

    pAcquireMutex(&Lock, &Sequence);
    ok_eq_long(Sequence, 1L);
    ok_eq_pointer(Mutex.Owner, KeGetCurrentThread());
    pReleaseMutex(&Lock, &Sequence);
    ok_eq_long(Sequence, 2L);
    ok_eq_bool(pTryMutex(&Lock, &Sequence), TRUE);
    ok_eq_long(Sequence, 3L);
    pReleaseMutex(&Lock, NULL);
    ok_eq_long(Sequence, 3L);

    pAcquire(&Lock, &Sequence);
    ok_eq_pointer(Lock.LockOwner, PsGetCurrentThread());
    ok_eq_uint(Lock.OwnerCount, 1);
    ok_eq_long(Mutex.Count, 1L);
    ok_eq_long(Sequence, 5L);

    pAcquireMutex(&Lock, NULL);
    Doing = 2;
    ok_eq_hex(pGet(&Lock, NULL, 0x1000, 0x100, FALSE, &Doing), STATUS_SUCCESS);
    ok_eq_uint(Doing, TRUE);
    ok_eq_uint(Lock.OwnerCount, 2);
    pReleaseMutex(&Lock, NULL);

    pRelease(&Lock, NULL);
    ok_eq_uint(Lock.OwnerCount, 1);
    ok_eq_pointer(Lock.LockOwner, PsGetCurrentThread());
    pRelease(&Lock, NULL);
    ok_eq_uint(Lock.OwnerCount, 0);
    ok_eq_pointer(Lock.LockOwner, NULL);

    pAcquireMutex(&Lock, NULL);
    Doing = 2;
    ok_eq_hex(pGet(&Lock, NULL, 0, 0x100, FALSE, &Doing), STATUS_SUCCESS);
    ok_eq_uint(Doing, TRUE);
    ok_eq_pointer(Lock.LockOwner, PsGetCurrentThread());
    pReleaseMutex(&Lock, NULL);
    pRelease(&Lock, NULL);
    ok_eq_pointer(Lock.LockOwner, NULL);

    pAcquireMutex(&Lock, NULL);
    Lock.LockOwner = (PETHREAD)PsInitialSystemProcess;
    Doing = 2;
    ok_eq_hex(pGet(&Lock, NULL, 0, 0x100, FALSE, &Doing), STATUS_FILE_LOCK_CONFLICT);
    ok_eq_uint(Doing, 2);
    Lock.LockOwner = NULL;
    pReleaseMutex(&Lock, NULL);
}

static
VOID
TestPerFileReserve(VOID)
{
    PINSERT_RESERVE pInsert = Routine(L"FsRtlInsertPerFileContextWithReserve");
    PREMOVE_RESERVE pRemove = Routine(L"FsRtlRemovePerFileContextWithReserve");
    FSRTL_PER_FILE_CONTEXT Reserved, Listed;
    PVOID Contexts = NULL;

    if (!pInsert || !pRemove)
    {
        skip(FALSE, "per-file context reserve routines missing\n");
        return;
    }

    RtlZeroMemory(&Reserved, sizeof(Reserved));
    RtlZeroMemory(&Listed, sizeof(Listed));
    Reserved.OwnerId = (PVOID)0x100;
    Reserved.InstanceId = (PVOID)0x1;
    Listed.OwnerId = (PVOID)0x200;
    Listed.InstanceId = (PVOID)0x2;

    ok_eq_hex(pInsert(NULL, &Reserved, TRUE), STATUS_INVALID_DEVICE_REQUEST);

    ok_eq_hex(pInsert(&Contexts, &Reserved, TRUE), STATUS_SUCCESS);
    ok(Contexts != NULL, "no context block was made\n");
    ok_eq_hex(pInsert(&Contexts, &Listed, FALSE), STATUS_SUCCESS);

    ok_eq_pointer(FsRtlLookupPerFileContext(&Contexts, (PVOID)0x100, (PVOID)0x1), &Reserved);
    ok_eq_pointer(FsRtlLookupPerFileContext(&Contexts, (PVOID)0x200, (PVOID)0x2), &Listed);
    ok_eq_pointer(FsRtlLookupPerFileContext(&Contexts, (PVOID)0x300, NULL), NULL);

    ok_eq_pointer(pRemove(&Contexts, (PVOID)0x100, (PVOID)0x1), &Reserved);
    ok_eq_pointer(FsRtlLookupPerFileContext(&Contexts, (PVOID)0x100, (PVOID)0x1), NULL);
    ok_eq_pointer(pRemove(&Contexts, (PVOID)0x100, (PVOID)0x1), NULL);
    ok_eq_pointer(pRemove(&Contexts, (PVOID)0x200, (PVOID)0x2), &Listed);

    FsRtlTeardownPerFileContexts(&Contexts);
    ok_eq_pointer(Contexts, NULL);
}

static
VOID
TestDevices(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PDISALLOW_LEGACY pDisallow = Routine(L"FsRtlDisallowLegacyFilterOnDevice");
    PSET_DEPENDENCY pSet = Routine(L"IoSetDependency");
    PRESERVE_DEPENDENCY pReserve = Routine(L"IoReserveDependency");
    PTEST_DEPENDENCY pTest = Routine(L"IoTestDependency");
    PDUPLICATE_DEPENDENCY pDuplicate = Routine(L"IoDuplicateDependency");
    PDRIPS_FLAGS pSetDrips = Routine(L"PoDirectedDripsSetDeviceFlags");
    PDRIPS_FLAGS pClearDrips = Routine(L"PoDirectedDripsClearDeviceFlags");
    PFX_RELATION pAddRelation = Routine(L"PoFxAddDeviceRelation");
    PFX_REMOVE pRemoveRelation = Routine(L"PoFxRemoveDeviceRelation");
    PFX_PRIMARY pPrimary = Routine(L"PoFxRegisterPrimaryDevice");
    PFX_DSTATE pDState = Routine(L"PoFxEnableDStateReporting");
    UNICODE_STRING Id = RTL_CONSTANT_STRING(L"KmtProvider");
    UNICODE_STRING Empty = RTL_CONSTANT_STRING(L"");
    PDEVICE_OBJECT Other = NULL;
    static const GUID Guid = {0x11111111, 0x2222, 0x3333, {0x44, 0x44, 0x55, 0x55, 0x66, 0x66, 0x77, 0x77}};
    ULONG Path, Types;
    PVOID Handle;
    NTSTATUS Status;

    if (pDisallow)
        ok_eq_hex(pDisallow(DeviceObject), STATUS_INVALID_PARAMETER);
    else
        skip(FALSE, "FsRtlDisallowLegacyFilterOnDevice missing\n");

    Status = IoCreateDevice(DeviceObject->DriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Other);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    if (pSet && pReserve && pTest && pDuplicate)
    {
        ok_eq_hex(pSet(NULL, Other, 1), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pSet(DeviceObject, NULL, 1), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pSet(DeviceObject, Other, 0), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pSet(DeviceObject, Other, 4), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pSet(DeviceObject, DeviceObject, 1), STATUS_UNSUCCESSFUL);

        ok_eq_hex(pReserve(NULL, &Id, 1), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pReserve(DeviceObject, NULL, 1), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pReserve(DeviceObject, &Empty, 1), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pReserve(DeviceObject, &Id, 0), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pReserve(DeviceObject, &Id, 8), STATUS_INVALID_PARAMETER);

        Path = Types = 0xA5;
        ok_eq_hex(pTest(NULL, Other, &Path, &Types), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pTest(DeviceObject, NULL, &Path, &Types), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pTest(DeviceObject, DeviceObject, &Path, &Types), STATUS_INVALID_PARAMETER);
        ok_eq_ulong(Path, 0xA5UL);
        ok_eq_hex(pTest(DeviceObject, Other, &Path, &Types), STATUS_SUCCESS);
        ok_eq_ulong(Path, 0UL);
        ok_eq_ulong(Types, 0UL);

        ok_eq_hex(pDuplicate(NULL, Other), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pDuplicate(DeviceObject, NULL), STATUS_INVALID_PARAMETER);
    }
    else
    {
        skip(FALSE, "dependency routines missing\n");
    }

    if (pSetDrips && pClearDrips)
    {
        ok_eq_hex(pSetDrips(NULL, 1), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pClearDrips(NULL, 1), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pSetDrips(Other, 1), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pClearDrips(Other, 1), STATUS_INVALID_PARAMETER);
    }
    else
    {
        skip(FALSE, "directed runtime idle flag routines missing\n");
    }

    if (pAddRelation && pRemoveRelation)
    {
        ok_eq_hex(pAddRelation(NULL, Other, &Guid, 2), STATUS_INVALID_PARAMETER_1);
        ok_eq_hex(pAddRelation((PVOID)&Guid, NULL, &Guid, 2), STATUS_INVALID_PARAMETER_2);
        ok_eq_hex(pRemoveRelation(NULL, Other, &Guid), STATUS_INVALID_PARAMETER_1);
        ok_eq_hex(pRemoveRelation((PVOID)&Guid, NULL, &Guid), STATUS_INVALID_PARAMETER_2);
    }
    else
    {
        skip(FALSE, "device relation routines missing\n");
    }

    if (pPrimary)
    {
        ULONG Version = 2;

        Handle = (PVOID)1;
        ok_eq_hex(pPrimary(NULL, &Version, &Handle), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pPrimary(Other, NULL, &Handle), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pPrimary(Other, &Version, &Handle), STATUS_INVALID_PARAMETER);
    }
    else
    {
        skip(FALSE, "PoFxRegisterPrimaryDevice missing\n");
    }

    if (pDState)
    {
        ok_eq_hex(pDState(NULL, &Handle), STATUS_INVALID_PARAMETER);
        ok_eq_hex(pDState(Other, NULL), STATUS_INVALID_PARAMETER);
    }
    else
    {
        skip(FALSE, "PoFxEnableDStateReporting missing\n");
    }

    IoDeleteDevice(Other);
}

static
VOID
TestQueries(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PDIRTY_COUNT pDirtyCount = Routine(L"CcGetCachedDirtyPageCountForFile");
    PDIRTY_LOGGED pDirtyLogged = Routine(L"CcIsThereDirtyLoggedPages");
    PGET_NAME pGetName = Routine(L"FsRtlGetFileNameInformation");
    PENERGY pEnergy = Routine(L"PoEnergyEstimationEnabled");
    PWHEA_SOURCE pWheaSource = Routine(L"WheaGetErrorSource");
    PBOOT_REGISTER pBootRegister = Routine(L"ExRegisterBootDevice");
    PKD_TRANSITION pKdTransition = Routine(L"KdPowerTransitionEx");
    PKD_LOCK pKdLock = Routine(L"KdAcquireDebuggerLock");
    PKD_UNLOCK pKdUnlock = Routine(L"KdReleaseDebuggerLock");
    SECTION_OBJECT_POINTERS Pointers;
    ULONG Pages;
    KIRQL Irql;

    if (pDirtyCount)
    {
        RtlZeroMemory(&Pointers, sizeof(Pointers));
        ok_eq_hex(pDirtyCount(NULL), 0xFFFFFFFFUL);
        ok_eq_hex(pDirtyCount(&Pointers), 0xFFFFFFFFUL);
    }
    else
    {
        skip(FALSE, "CcGetCachedDirtyPageCountForFile missing\n");
    }

    if (pDirtyLogged)
    {
        Pages = 0xA5;
        ok_eq_bool(pDirtyLogged(DeviceObject, &Pages), FALSE);
        ok_eq_ulong(Pages, 0xA5UL);
        ok_eq_bool(pDirtyLogged(DeviceObject, NULL), FALSE);
    }
    else
    {
        skip(FALSE, "CcIsThereDirtyLoggedPages missing\n");
    }

    if (pGetName)
        trace("FsRtlGetFileNameInformation is exported\n");
    else
        skip(FALSE, "FsRtlGetFileNameInformation missing\n");

    if (pEnergy)
        trace("energy estimation enabled: %u\n", pEnergy());
    else
        skip(FALSE, "PoEnergyEstimationEnabled missing\n");

    if (pWheaSource)
        ok_eq_pointer(pWheaSource(0x7FFFFF00), NULL);
    else
        skip(FALSE, "WheaGetErrorSource missing\n");

    if (pBootRegister)
    {
        struct { ULONG Version; ULONG Flags; PVOID DriverObject; PVOID DeviceObject; PVOID IsReady; PVOID Context; } Registration;
        PVOID Handle = (PVOID)1;

        RtlZeroMemory(&Registration, sizeof(Registration));
        Registration.Version = 2;
        Registration.DriverObject = DeviceObject->DriverObject;
        Registration.IsReady = (PVOID)TestQueries;
        ok_eq_hex(pBootRegister(&Registration, &Handle), STATUS_INVALID_PARAMETER);
        Registration.Version = 1;
        Registration.Flags = 1;
        ok_eq_hex(pBootRegister(&Registration, &Handle), STATUS_INVALID_PARAMETER);
        Registration.Flags = 0;
        Registration.IsReady = NULL;
        ok_eq_hex(pBootRegister(&Registration, &Handle), STATUS_INVALID_PARAMETER);
        Registration.IsReady = (PVOID)TestQueries;
        Registration.DriverObject = NULL;
        ok_eq_hex(pBootRegister(&Registration, &Handle), STATUS_INVALID_PARAMETER);
        ok_eq_pointer(Handle, (PVOID)1);
    }
    else
    {
        skip(FALSE, "ExRegisterBootDevice missing\n");
    }

    if (pKdTransition)
        trace("debugger power transition to 9: 0x%lx, to D0: 0x%lx\n", pKdTransition(9, TRUE), pKdTransition(1, TRUE));
    else
        skip(FALSE, "KdPowerTransitionEx missing\n");

    if (pKdLock && pKdUnlock)
    {
        Irql = 0xA5;
        pKdLock(&Irql);
        ok_eq_uint(KeGetCurrentIrql(), DISPATCH_LEVEL);
        ok_eq_uint(Irql, PASSIVE_LEVEL);
        pKdUnlock(Irql);
        ok_eq_uint(KeGetCurrentIrql(), PASSIVE_LEVEL);
    }
    else
    {
        skip(FALSE, "debugger lock routines missing\n");
    }
}

static
VOID
TestMemoryAndNames(VOID)
{
    PMEMORY_RANGES pMemoryRanges = Routine(L"MmQueryMemoryRanges");
    PREGISTER_FLTMGR pRegister = Routine(L"FsRtlRegisterFltMgrCalls");
    PGET_NAME pGetName = Routine(L"FsRtlGetFileNameInformation");
    PRELEASE_NAME pReleaseName = Routine(L"FsRtlReleaseFileNameInformation");
    TEST_MEMORY_RANGES Request;
    NTSTATUS Status;

    if (pMemoryRanges)
    {
        RtlZeroMemory(&Request, sizeof(Request));
        Request.Version = 1;
        Request.Flags = 0xF;
        Request.Partition = (HANDLE)(LONG_PTR)-2;
        Request.Granularity = 0x40000000;
        Request.Node = 0x80000000;
        Status = pMemoryRanges(&Request);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_ulong((ULONG)Request.RangeCount, 0UL);
        ok_eq_pointer(Request.Ranges, NULL);
        if (NT_SUCCESS(Status) && Request.Ranges != NULL)
            ExFreePoolWithTag(Request.Ranges, 0);

        Request.RangeCount = 0;
        Request.Ranges = NULL;
        Request.Version = 2;
        ok_eq_hex(pMemoryRanges(&Request), STATUS_INVALID_PARAMETER);
        Request.Version = 1;
        Request.Flags = 0xE;
        ok_eq_hex(pMemoryRanges(&Request), STATUS_INVALID_PARAMETER);
        Request.Flags = 0x4F;
        ok_eq_hex(pMemoryRanges(&Request), STATUS_INVALID_PARAMETER);
        Request.Flags = 0xF;
        Request.Granularity = 0x200000;
        ok_eq_hex(pMemoryRanges(&Request), STATUS_INVALID_PARAMETER);
        Request.Granularity = 0x40000000;
        Request.Node = 0x7F;
        ok_eq_hex(pMemoryRanges(&Request), STATUS_INVALID_PARAMETER);
        Request.Node = 0x80000000;
        Request.RangeCount = 1;
        ok_eq_hex(pMemoryRanges(&Request), STATUS_INVALID_PARAMETER);
    }
    else
    {
        skip(FALSE, "MmQueryMemoryRanges missing\n");
    }

    if (pRegister && pGetName && pReleaseName)
    {
        TEST_FLTMGR_CALLS Calls;
        TEST_FLTMGR_CALLS *Previous;
        UNICODE_STRING Name;
        PVOID Information = NULL;

        /* The table in place is put back at once and its other entries are kept, so nothing else misses them */
        RtlZeroMemory(&Calls, sizeof(Calls));
        Previous = pRegister(&Calls);
        ok_eq_pointer(pRegister(Previous), &Calls);
        if (Previous != NULL)
            RtlCopyMemory(&Calls, Previous, sizeof(Calls));
        Calls.GetName = (PVOID)TestGetName;
        Calls.ReleaseName = (PVOID)TestReleaseName;

        ok_eq_pointer(pRegister(&Calls), Previous);

        RtlInitUnicodeString(&Name, NULL);
        Status = pGetName((PFILE_OBJECT)0x1234, 0x101, &Name, &Information);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_pointer(NameFile, (PVOID)0x1234);
        ok_eq_ulong(NameOptions, 0x101UL);
        ok_eq_pointer(Information, (PVOID)0x5150);
        ok_eq_uint(Name.Length, 14);
        pReleaseName(Information);
        ok_eq_pointer(ReleasedName, (PVOID)0x5150);

        ok_eq_pointer(pRegister(Previous), &Calls);

        if (Previous == NULL)
            ok_eq_hex(pGetName((PFILE_OBJECT)0x1234, 0x101, &Name, &Information), STATUS_NOT_SUPPORTED);
    }
    else
    {
        skip(FALSE, "filter manager name routines missing\n");
    }
}

static
VOID
TestCachedFile(VOID)
{
    PDIRTY_COUNT pDirtyCount = Routine(L"CcGetCachedDirtyPageCountForFile");
    PMAPPED_PAGES pMappedPages = Routine(L"CcGetNumberOfMappedPages");
    PUNMAP_OFFSET pUnmap = Routine(L"CcUnmapFileOffsetFromSystemCache");
    PLOGGED_THRESHOLD pThreshold = Routine(L"CcSetLoggedDataThreshold");
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\ntdll.dll");
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT FileObject = NULL;
    LARGE_INTEGER Offset;
    ULONG64 Mapped, Active;
    UCHAR Buffer[512];
    HANDLE File;
    NTSTATUS Status;

    if (!pDirtyCount || !pMappedPages || !pUnmap || !pThreshold)
    {
        skip(FALSE, "cache routines missing\n");
        return;
    }

    InitializeObjectAttributes(&ObjectAttributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Offset.QuadPart = 0;
    Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer), &Offset, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = ObReferenceObjectByHandle(File, FILE_READ_DATA, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(FileObject->SectionObjectPointer != NULL, "the file has no section object pointers\n");
        if (FileObject->SectionObjectPointer != NULL && FileObject->SectionObjectPointer->SharedCacheMap != NULL)
        {
            ok_eq_ulong(pDirtyCount(FileObject->SectionObjectPointer), 0UL);

            ULONG64 Before;

            Mapped = Active = 0xA5;
            pMappedPages(FileObject->SectionObjectPointer, &Mapped, &Active);
            ok(Mapped != 0 && (Mapped % 64) == 0, "%I64u pages are mapped\n", Mapped);
            ok_eq_ulong((ULONG)Active, 0UL);
            Before = Mapped;

            Offset.QuadPart = 0;
            pUnmap(FileObject, &Offset, 0x40000, 0);
            pMappedPages(FileObject->SectionObjectPointer, &Mapped, &Active);
            ok(Mapped == Before - 64, "%I64u pages mapped after unmapping one view of %I64u\n", Mapped, Before);

            Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer), &Offset, NULL);
            ok_eq_hex(Status, STATUS_SUCCESS);
            ok_eq_hex(*(PUSHORT)Buffer, 0x5A4D);
        }
        else
        {
            skip(FALSE, "the file is not cached\n");
        }

        ObDereferenceObject(FileObject);
    }

    pThreshold((PVOID)(ULONG_PTR)0x12345678, 16);

    {
        typedef NTSTATUS (NTAPI *PGET_EXTENTS)(PFILE_OBJECT, ULONG, LONGLONG, LONGLONG, PVOID);
        PGET_EXTENTS pGetExtents = Routine(L"FsRtlGetFileExtents");
        struct { ULONG Count; ULONG Pad; ULONG64 Extents[8]; } Answer;

        if (pGetExtents && NT_SUCCESS(ObReferenceObjectByHandle(File, FILE_READ_DATA, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL)))
        {
            RtlZeroMemory(&Answer, sizeof(Answer));
            Answer.Count = 4;
            Status = pGetExtents(FileObject, 0, 0, 0x1000, &Answer);
            ok(!NT_SUCCESS(Status), "a file not on direct access storage answered 0x%lx\n", Status);
            trace("extents of a cached file: 0x%lx\n", Status);
            ObDereferenceObject(FileObject);
        }
    }

    ZwClose(File);
}

START_TEST(IoKernelExtras2)
{
    PDEVICE_OBJECT DeviceObject = KmtDriverObject->DeviceObject;

    TestSymbolicLinks();
    TestHandlesAndWork(DeviceObject);
    TestCompletionRemoval();
    TestEofLock();
    TestPerFileReserve();
    TestDevices(DeviceObject);
    TestQueries(DeviceObject);
    TestMemoryAndNames();
    TestCachedFile();
}
