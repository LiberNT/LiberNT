/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the answers of a file system to the section synchronization callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

NTSTATUS NTAPI IoCreateDriver(_In_opt_ PUNICODE_STRING DriverName, _In_ PDRIVER_INITIALIZE InitializationFunction);
VOID NTAPI IoDeleteDriver(_In_ PDRIVER_OBJECT DriverObject);

typedef struct _TEST_FCB
{
    FSRTL_ADVANCED_FCB_HEADER Header;
    SECTION_OBJECT_POINTERS SectionObjectPointers;
    FAST_MUTEX HeaderMutex;
    ERESOURCE Resource;
} TEST_FCB, *PTEST_FCB;

static PDRIVER_OBJECT TestDriver;
static NTSTATUS AcquireAnswer;
static PERESOURCE Resource;
static ULONG AcquireCalls;
static BOOLEAN ApcsDisabledInside;

static
NTSTATUS
NTAPI
PreAcquire(
    _In_ PFS_FILTER_CALLBACK_DATA Data,
    _Out_ PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(CompletionContext);
    AcquireCalls++;
    ok_eq_uint(Data->Operation, FS_FILTER_ACQUIRE_FOR_SECTION_SYNCHRONIZATION);
    ok_eq_uint(Data->Parameters.AcquireForSectionSynchronization.SyncType, SyncTypeOther);
    ApcsDisabledInside = KeAreApcsDisabled();
    ok_bool_true(ExAcquireResourceExclusiveLite(Resource, TRUE), "ExAcquireResourceExclusiveLite");
    return AcquireAnswer;
}

static
VOID
TestAnswer(
    _In_ PFILE_OBJECT FileObject,
    _In_ BOOLEAN Registered,
    _In_ NTSTATUS Answer)
{
    ULONG Held;

    trace("%s, answer 0x%lx\n", Registered ? "acquire callback" : "no callback", Answer);
    AcquireAnswer = Answer;
    AcquireCalls = 0;
    ok_bool_false(KeAreApcsDisabled(), "APCs disabled before");

    FsRtlAcquireFileExclusive(FileObject);
    ok_eq_uint(AcquireCalls, Registered ? 1 : 0);
    if (Registered)
        ok_bool_true(ApcsDisabledInside, "APCs disabled inside the callback");
    ok_bool_true(KeAreApcsDisabled(), "APCs disabled while the file is locked");
    ok_bool_true(ExIsResourceAcquiredExclusiveLite(Resource), "The file is locked");
    ok_eq_uint(ExIsResourceAcquiredSharedLite(Resource), 1);

    FsRtlReleaseFile(FileObject);
    Held = ExIsResourceAcquiredSharedLite(Resource);
    ok_eq_uint(Held, 0);
    ok_bool_false(KeAreApcsDisabled(), "APCs disabled after");

    while (Held-- != 0)
    {
        KeEnterCriticalRegion();
        ExReleaseResourceLite(Resource);
        KeLeaveCriticalRegion();
    }
}

static
VOID
NTAPI
TestThread(
    _In_ PVOID Context)
{
    PDRIVER_OBJECT Driver = Context;
    FS_FILTER_CALLBACKS Callbacks;
    PFILE_OBJECT FileObject;
    PTEST_FCB Fcb;
    NTSTATUS Status;

    Fcb = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Fcb), 'lSsF');
    if (skip(Fcb != NULL, "Out of memory\n"))
        return;
    RtlZeroMemory(Fcb, sizeof(*Fcb));
    ExInitializeFastMutex(&Fcb->HeaderMutex);
    FsRtlSetupAdvancedHeader(&Fcb->Header, &Fcb->HeaderMutex);
    ExInitializeResourceLite(&Fcb->Resource);
    Fcb->Header.Resource = &Fcb->Resource;
    Resource = &Fcb->Resource;

    FileObject = IoCreateStreamFileObject(NULL, Driver->DeviceObject);
    if (!skip(FileObject != NULL, "IoCreateStreamFileObject failed\n"))
    {
        FileObject->FsContext = Fcb;
        FileObject->SectionObjectPointer = &Fcb->SectionObjectPointers;

        TestAnswer(FileObject, FALSE, STATUS_SUCCESS);

        RtlZeroMemory(&Callbacks, sizeof(Callbacks));
        Callbacks.SizeOfFsFilterCallbacks = sizeof(Callbacks);
        Callbacks.PreAcquireForSectionSynchronization = PreAcquire;
        Status = FsRtlRegisterFileSystemFilterCallbacks(Driver, &Callbacks);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            TestAnswer(FileObject, TRUE, STATUS_SUCCESS);
            TestAnswer(FileObject, TRUE, STATUS_FSFILTER_OP_COMPLETED_SUCCESSFULLY);
            TestAnswer(FileObject, TRUE, STATUS_FILE_LOCKED_WITH_ONLY_READERS);
            TestAnswer(FileObject, TRUE, STATUS_FILE_LOCKED_WITH_WRITERS);
        }

        FileObject->FsContext = NULL;
        FileObject->SectionObjectPointer = NULL;
        ObDereferenceObject(FileObject);
    }

    ExDeleteResourceLite(&Fcb->Resource);
    ExFreePoolWithTag(Fcb, 'lSsF');
}

static DRIVER_DISPATCH CompleteIrp;
static
NTSTATUS
NTAPI
CompleteIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static DRIVER_INITIALIZE InitializeTestDriver;
static
NTSTATUS
NTAPI
InitializeTestDriver(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(RegistryPath);
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = CompleteIrp;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = CompleteIrp;
    Status = IoCreateDevice(DriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    TestDriver = DriverObject;
    return STATUS_SUCCESS;
}

START_TEST(FsRtlSectionLock)
{
    NTSTATUS Status;

    Status = IoCreateDriver(NULL, InitializeTestDriver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    KmtFinishThread(KmtStartThread(TestThread, TestDriver), NULL);
    IoDeleteDevice(TestDriver->DeviceObject);
    IoDeleteDriver(TestDriver);
}
