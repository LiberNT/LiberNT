/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test link and extended share access, IRP extension state, IRP helpers, work item try-queue and file object extension routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static KEVENT WorkDone;
static LONG WorkRuns;

static
VOID
NTAPI
TestWorkRoutine(
    _In_ PVOID IoObject,
    _In_opt_ PVOID Context,
    _In_ PIO_WORKITEM WorkItem)
{
    UNREFERENCED_PARAMETER(IoObject);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(WorkItem);
    InterlockedIncrement(&WorkRuns);
    KeSetEvent(&WorkDone, IO_NO_INCREMENT, FALSE);
}

static
VOID
TestShareAccess(
    _In_ PFILE_OBJECT First,
    _In_ PFILE_OBJECT Second)
{
    SHARE_ACCESS Share;
    LINK_SHARE_ACCESS Link;
    BOOLEAN NoWrite = FALSE;
    NTSTATUS Status;

    RtlZeroMemory(&Link, sizeof(Link));
    IoSetLinkShareAccess(FILE_READ_DATA | DELETE, FILE_SHARE_READ, First, &Share, &Link, 0);
    ok_eq_ulong(Share.OpenCount, 1UL);
    ok_eq_ulong(Share.Readers, 1UL);
    ok_eq_ulong(Link.OpenCount, 1UL);
    ok_eq_ulong(Link.Deleters, 1UL);
    ok_eq_ulong(Share.Deleters, 1UL);

    Status = IoCheckLinkShareAccess(DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE, Second, &Share, &Link, 0);
    ok_eq_hex(Status, STATUS_SHARING_VIOLATION);
    Status = IoCheckLinkShareAccess(FILE_READ_DATA, FILE_SHARE_READ | FILE_SHARE_DELETE, Second, &Share, &Link,
                                    IO_CHECK_SHARE_ACCESS_UPDATE_SHARE_ACCESS);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Share.OpenCount, 2UL);
    ok_eq_ulong(Link.OpenCount, 2UL);
    Status = IoCheckLinkShareAccess(DELETE, FILE_SHARE_READ, Second, &Share, &Link, IO_CHECK_SHARE_ACCESS_DONT_CHECK_DELETE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    IoRemoveLinkShareAccess(Second, &Share, &Link);
    IoRemoveLinkShareAccessEx(First, &Share, &Link, 0);
    ok_eq_ulong(Share.OpenCount, 0UL);
    ok_eq_ulong(Link.OpenCount, 0UL);

    IoSetShareAccessEx(FILE_READ_DATA, FILE_SHARE_READ, First, &Share, &NoWrite);
    ok_eq_ulong(Share.SharedWrite, 0UL);
    Status = IoCheckShareAccessEx(FILE_WRITE_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, Second, &Share, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SHARING_VIOLATION);
    IoSetShareAccessEx(FILE_READ_DATA, FILE_SHARE_READ, First, &Share, NULL);
    Status = IoCheckShareAccessEx(FILE_WRITE_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, Second, &Share, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SHARING_VIOLATION);
}

static
VOID
TestTrackedOffset(
    _In_ PIO_IRP_EXT_TRACK_OFFSET_HEADER SourceContext,
    _Inout_ PIO_IRP_EXT_TRACK_OFFSET_HEADER TargetContext,
    _In_ LONGLONG RelativeOffset)
{
    UNREFERENCED_PARAMETER(SourceContext);
    UNREFERENCED_PARAMETER(TargetContext);
    UNREFERENCED_PARAMETER(RelativeOffset);
}

static
VOID
TestIrpExtension(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    IO_IRP_EXT_TRACK_OFFSET_HEADER Header;
    PIO_IRP_EXT_TRACK_OFFSET_HEADER Blob = &Header;
    PIO_IRP_EXT_TRACK_OFFSET_HEADER OutBlob = NULL;
    LONGLONG Offset = 0;
    ULONG Zeroing = 0;
    PVOID Attribution = NULL;
    NTSTATUS Status;

    if (!Irp) return;

    ok(!IoIrpHasFsTrackOffsetExtensionType(Irp), "a fresh IRP has a track offset\n");
    ok_eq_hex(IoGetFsZeroingOffset(Irp, &Zeroing), STATUS_NOT_FOUND);
    ok_eq_hex(IoSetFsZeroingOffset(Irp, 512), STATUS_NOT_FOUND);
    ok_eq_hex(IoSetFsZeroingOffsetRequired(Irp), STATUS_SUCCESS);
    ok_eq_hex(IoSetFsZeroingOffset(Irp, 512), STATUS_SUCCESS);
    ok_eq_hex(IoGetFsZeroingOffset(Irp, &Zeroing), STATUS_SUCCESS);
    ok_eq_ulong(Zeroing, 512UL);
    IoFreeIrp(Irp);

    Irp = IoAllocateIrp(1, FALSE);
    if (!Irp) return;
    Header.Validation = ('T' << 8) | 'O';
    Header.Flags = 0x4000;
    Header.TrackedOffsetCallback = TestTrackedOffset;
    ok_eq_hex(IoSetFsTrackOffsetState(Irp, Blob, 4096), STATUS_SUCCESS);
    ok(IoIrpHasFsTrackOffsetExtensionType(Irp), "the track offset was not recorded\n");
    ok_eq_hex(IoGetFsTrackOffsetState(Irp, &OutBlob, &Offset), STATUS_SUCCESS);
    ok(OutBlob == Blob && Offset == 4096, "track offset %p %I64d\n", OutBlob, Offset);
    ok_eq_hex(IoClearFsTrackOffsetState(Irp), STATUS_SUCCESS);
    ok(!IoIrpHasFsTrackOffsetExtensionType(Irp), "the track offset survived clearing\n");
    ok_eq_hex(IoGetFsTrackOffsetState(Irp, &OutBlob, &Offset), STATUS_NOT_FOUND);

    ok_eq_hex(IoGetIoAttributionHandle(Irp, &Attribution), STATUS_NOT_FOUND);
    ok_eq_hex(IoSetIoAttributionIrp(Irp, PsGetCurrentProcess(), IO_SET_IRP_IO_ATTRIBUTION_FROM_PROCESS), STATUS_NOT_FOUND);
    ok_eq_hex(IoGetIoAttributionHandle(Irp, &Attribution), STATUS_NOT_FOUND);

    Status = IoSetIoPriorityHint(Irp, IoPriorityLow);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_int(IoGetIoPriorityHint(Irp), IoPriorityLow);
    ok_eq_hex(IoSetIoPriorityHint(Irp, MaxIoPriorityTypes), STATUS_INVALID_PARAMETER);
    IoFreeIrp(Irp);

    ok_eq_uint(IoSizeOfIrpEx(DeviceObject, 3), IoSizeOfIrp(3));
    ok(IoIsValidIrpStatus(STATUS_SUCCESS), "STATUS_SUCCESS is not valid\n");
    ok(IoIsValidIrpStatus(STATUS_ACCESS_DENIED), "STATUS_ACCESS_DENIED is not valid\n");
    ok(!IoIsValidIrpStatus((NTSTATUS)0xC0FF0001), "a status of facility 0xFFF is valid\n");
}

static
PDEVICE_OBJECT
CreateTestDevice(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\LiberNTIoExtras");
    PDEVICE_OBJECT DeviceObject = NULL;
    NTSTATUS Status;

    Status = IoCreateDevice(KmtDriverObject, 0, &Name, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) ? DeviceObject : NULL;
}

START_TEST(IoExtrasFile)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\ntdll.dll");
    IO_CREATE_STREAM_FILE_OPTIONS Options = { sizeof(Options), 0, NULL };
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT Base = NULL, First = NULL, Second = NULL;
    PIO_FOEXT_SHADOW_FILE Shadow;
    HANDLE File;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &IoStatus, NULL, 0,
                          FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&Base, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(File);
        return;
    }

    Status = IoCreateStreamFileObjectEx2(&Options, Base, NULL, &First, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Options.Flags = IO_CREATE_STREAM_FILE_LITE;
    Status = IoCreateStreamFileObjectEx2(&Options, Base, NULL, &Second, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);

    if (First && Second)
    {
        TestShareAccess(First, Second);

        ok(!IoIsFileObjectIgnoringSharing(First), "a new file object ignores sharing\n");
        ok_eq_hex(IoSetFileObjectIgnoreSharing(First), STATUS_SUCCESS);
        ok(IoIsFileObjectIgnoringSharing(First), "IoSetFileObjectIgnoreSharing did not stick\n");

        ok(IoGetShadowFileInformation(First) == NULL, "a new file object has shadow information\n");
        ok_eq_hex(IoSetShadowFileInformation(First, Second, (PVOID)0x77), STATUS_SUCCESS);
        Shadow = IoGetShadowFileInformation(First);
        ok(Shadow != NULL && Shadow->BackingFileObject == Second && Shadow->BackingFltInstance == (PVOID)0x77, "shadow %p\n", Shadow);

        ok(!IoCheckFileObjectOpenedAsCopySource(First), "a stream file object is a copy source\n");
        ok(!IoCheckFileObjectOpenedAsCopyDestination(First), "a stream file object is a copy destination\n");
    }

    if (Second) ObDereferenceObject(Second);
    if (First) ObDereferenceObject(First);
    ObDereferenceObject(Base);
    ZwClose(File);
}

START_TEST(IoExtrasIrp)
{
    PDEVICE_OBJECT DeviceObject = CreateTestDevice();

    if (!DeviceObject) return;
    TestIrpExtension(DeviceObject);
    IoDeleteDevice(DeviceObject);
}

START_TEST(IoExtrasWork)
{
    PDEVICE_OBJECT DeviceObject = CreateTestDevice();
    PIO_WORKITEM WorkItem;
    LARGE_INTEGER Timeout;

    if (!DeviceObject) return;
    Timeout.QuadPart = -50000000LL;
    WorkItem = IoAllocateWorkItem(DeviceObject);
    if (WorkItem)
    {
        KeInitializeEvent(&WorkDone, NotificationEvent, FALSE);
        WorkRuns = 0;
        ok(IoTryQueueWorkItem(WorkItem, TestWorkRoutine, DelayedWorkQueue, NULL), "the first try failed\n");
        ok_eq_hex(KeWaitForSingleObject(&WorkDone, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
        ok_eq_long(WorkRuns, 1L);
        KeClearEvent(&WorkDone);
        ok(IoTryQueueWorkItem(WorkItem, TestWorkRoutine, DelayedWorkQueue, NULL), "requeueing after completion failed\n");
        ok_eq_hex(KeWaitForSingleObject(&WorkDone, Executive, KernelMode, FALSE, &Timeout), STATUS_SUCCESS);
        ok_eq_long(WorkRuns, 2L);
        IoFreeWorkItem(WorkItem);
    }
    IoDeleteDevice(DeviceObject);
}

START_TEST(IoExtrasKsr)
{
    SIZE_T Size = 1;
    ULONG Buffer;
    NTSTATUS Status;

    Status = IoQueryKsrPersistentMemorySize(KmtDriverObject, NULL, &Size);
    trace("IoQueryKsrPersistentMemorySize: %lx, %Iu\n", Status, Size);
    Status = IoAcquireKsrPersistentMemory(KmtDriverObject, NULL, &Buffer, &Size);
    ok(!NT_SUCCESS(Status), "persistent memory was acquired without being reserved\n");
}

START_TEST(IoExtrasBootDisk)
{
    PBOOTDISK_INFORMATION_LITE Lite = (PBOOTDISK_INFORMATION_LITE)1;
    BOOTDISK_INFORMATION Info;

    ok_eq_hex(IoGetBootDiskInformationLite(&Lite), STATUS_TOO_LATE);
    ok_eq_pointer(Lite, (PBOOTDISK_INFORMATION_LITE)1);
    RtlFillMemory(&Info, sizeof(Info), 0xA5);
    ok_eq_hex(IoGetBootDiskInformation(&Info, sizeof(Info)), STATUS_TOO_LATE);
    ok_eq_ulong(Info.BootDeviceSignature, 0xA5A5A5A5UL);
}
