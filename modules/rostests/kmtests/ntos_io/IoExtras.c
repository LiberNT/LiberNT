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

static VOID
TestCopyIntentCallerEcp(_In_ POBJECT_ATTRIBUTES Attributes)
{
    static const GUID CallerType = {0xe23f58a0, 0x8dd8, 0x4add, {0x9a,0xdd,0x6c,0x0d,0x82,0x28,0xca,0x27}};
    EXTENDED_CREATE_DUAL_OPLOCK_KEYS Keys = {0};
    EXTENDED_CREATE_INFORMATION Info = {0};
    IO_DRIVER_CREATE_CONTEXT Context;
    IO_STATUS_BLOCK IoStatus;
    PVOID CallerEcp, Found = NULL;
    NTSTATUS Status;
    HANDLE File;

    IoInitializeDriverCreateContext(&Context);
    Status = FsRtlAllocateExtraCreateParameterList(0, &Context.ExtraCreateParameter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    Status = FsRtlAllocateExtraCreateParameter(&CallerType, sizeof(ULONG), 0, NULL, 'tCmK', &CallerEcp);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = FsRtlInsertExtraCreateParameter(Context.ExtraCreateParameter, CallerEcp);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Keys.TargetOplockKey.Data1 = 0x413ab527;
            Info.DualOplockKeys = &Keys;
            Status = IoCreateFileEx(&File, FILE_READ_DATA | SYNCHRONIZE, Attributes, &IoStatus, NULL,
                                    FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_OPEN,
                                    FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT |
                                    FILE_CONTAINS_EXTENDED_CREATE_INFORMATION, &Info, sizeof(Info),
                                    CreateFileTypeNone, NULL, 0, &Context);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status)) ZwClose(File);
            Status = FsRtlGetNextExtraCreateParameter(Context.ExtraCreateParameter, NULL, NULL, &Found, NULL);
            ok_eq_hex(Status, STATUS_SUCCESS);
            ok_eq_pointer(Found, CallerEcp);
            if (Found == CallerEcp)
            {
                Status = FsRtlGetNextExtraCreateParameter(Context.ExtraCreateParameter, Found, NULL, NULL, NULL);
                ok_eq_hex(Status, STATUS_NOT_FOUND);
            }
        }
        else
        {
            FsRtlFreeExtraCreateParameter(CallerEcp);
        }
    }
    FsRtlFreeExtraCreateParameterList(Context.ExtraCreateParameter);
}

static VOID
TestCopyIntentKeyOpens(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\ntdll.dll");
    OBJECT_ATTRIBUTES Attributes;
    EXTENDED_CREATE_INFORMATION Info = {0};
    EXTENDED_CREATE_DUAL_OPLOCK_KEYS Keys = {0};
    IO_STATUS_BLOCK IoStatus;
    HANDLE File;
    NTSTATUS Status;
    ULONG Flags, Variant;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    TestCopyIntentCallerEcp(&Attributes);
    for (Variant = 0; Variant < 5; ++Variant)
    {
        Info.DualOplockKeys = Variant == 0 ? NULL : &Keys;
        Keys.ParentOplockKey.Data1 = (Variant == 2 || Variant == 4) ? 0x7ac39a11 : 0;
        Keys.TargetOplockKey.Data1 = (Variant == 3 || Variant == 4) ? 0x413ab527 : 0;
        for (Flags = 0; Flags < 4; ++Flags)
        {
            Info.ExtendedCreateFlags = Flags;
            Status = ZwCreateFile(&File, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &IoStatus,
                                  NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                  FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE |
                                  FILE_CONTAINS_EXTENDED_CREATE_INFORMATION, &Info, sizeof(Info));
            ok(Status == STATUS_SUCCESS, "Dual oplock keys variant %lu, flags %lu: status %lx\n",
               Variant, Flags, Status);
            if (NT_SUCCESS(Status))
                ZwClose(File);
        }
    }
}

START_TEST(IoCopyIntent)
{
    static const struct
    {
        ULONG Flags;
        ULONG Length;
        NTSTATUS Status;
        BOOLEAN Source;
        BOOLEAN Destination;
    } Cases[] =
    {
        { 0, sizeof(EXTENDED_CREATE_INFORMATION), STATUS_SUCCESS, FALSE, FALSE },
        { 0, FIELD_OFFSET(EXTENDED_CREATE_INFORMATION, DualOplockKeys) - 1, STATUS_INVALID_PARAMETER, FALSE, FALSE },
        { EX_CREATE_FLAG_FILE_SOURCE_OPEN_FOR_COPY, FIELD_OFFSET(EXTENDED_CREATE_INFORMATION, DualOplockKeys), STATUS_SUCCESS, TRUE, FALSE },
        { EX_CREATE_FLAG_FILE_DEST_OPEN_FOR_COPY, sizeof(EXTENDED_CREATE_INFORMATION) + 1, STATUS_SUCCESS, FALSE, TRUE },
        { EX_CREATE_FLAG_FILE_SOURCE_OPEN_FOR_COPY | EX_CREATE_FLAG_FILE_DEST_OPEN_FOR_COPY, sizeof(EXTENDED_CREATE_INFORMATION), STATUS_SUCCESS, TRUE, FALSE },
        { 0x80000000, sizeof(EXTENDED_CREATE_INFORMATION), STATUS_SUCCESS, FALSE, FALSE }
    };
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\SystemRoot\\Temp\\KmtestIoCopyIntent.tmp");
    static const UCHAR Ea[] = { 0, 0, 0, 0, 0, 4, 2, 0, 'T', 'E', 'S', 'T', 0, 'E', 'A' };
    UCHAR ReturnedEa[64];
    struct { EXTENDED_CREATE_INFORMATION Info; UCHAR Extra; } Extended = {0};
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT Object;
    NTSTATUS Status;
    HANDLE File;
    ULONG Index;

    TestCopyIntentKeyOpens();

    InitializeObjectAttributes(&Attributes, &Path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); ++Index)
    {
        Extended.Info.ExtendedCreateFlags = Cases[Index].Flags;
        Extended.Info.EaBuffer = (PVOID)Ea;
        Extended.Info.EaLength = sizeof(Ea);
        Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE,
                              &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_CREATE,
                              FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE | FILE_SYNCHRONOUS_IO_NONALERT |
                              FILE_CONTAINS_EXTENDED_CREATE_INFORMATION, &Extended, Cases[Index].Length);
        ok_eq_hex(Status, Cases[Index].Status);
        if (!NT_SUCCESS(Status)) continue;

        Status = ZwQueryEaFile(File, &IoStatus, ReturnedEa, sizeof(ReturnedEa), TRUE, NULL, 0, NULL, TRUE);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok_eq_ulongptr(IoStatus.Information, sizeof(Ea));
            ok(IoStatus.Information == sizeof(Ea) && RtlEqualMemory(ReturnedEa, Ea, sizeof(Ea)),
               "File EA differed for copy flags %lx\n", Cases[Index].Flags);
        }

        Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&Object, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok_eq_uint(IoCheckFileObjectOpenedAsCopySource(Object), Cases[Index].Source);
            ok_eq_uint(IoCheckFileObjectOpenedAsCopyDestination(Object), Cases[Index].Destination);
            ObDereferenceObject(Object);
        }
        ZwClose(File);
    }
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

NTKERNELAPI NTSTATUS NTAPI IoSetIoPriorityHintIntoThread(PETHREAD Thread, IO_PRIORITY_HINT PriorityHint);
NTKERNELAPI NTSTATUS NTAPI IoSetIoPriorityHintIntoFileObject(PFILE_OBJECT FileObject, IO_PRIORITY_HINT PriorityHint);

static
VOID
CheckPriority(
    _In_ ULONG Line,
    _In_opt_ PIRP Irp,
    _In_opt_ PFILE_OBJECT FileObject,
    _In_opt_ PETHREAD Thread,
    _In_ IO_PRIORITY_HINT ExpectedIo)
{
    IO_PRIORITY_INFO Info;
    ULONG PagePriority = 0xFF;

    IoInitializePriorityInfo(&Info);
    KmtOk(IoRetrievePriorityInfo(Irp, FileObject, Thread, &Info) == STATUS_SUCCESS, __FILE__,
          "line %lu: IoRetrievePriorityInfo failed\n", Line);
    KmtOk(Info.IoPriority == ExpectedIo, __FILE__, "line %lu: I/O priority %d, expected %d\n", Line, Info.IoPriority,
          ExpectedIo);
    if (Thread != NULL)
    {
        ZwQueryInformationThread(NtCurrentThread(), ThreadPagePriority, &PagePriority, sizeof(PagePriority), NULL);
        {
            THREAD_BASIC_INFORMATION Basic;
            PROCESS_BASIC_INFORMATION Process;

            ZwQueryInformationThread(NtCurrentThread(), ThreadBasicInformation, &Basic, sizeof(Basic), NULL);
            ZwQueryInformationProcess(NtCurrentProcess(), ProcessBasicInformation, &Process, sizeof(Process), NULL);
            KmtOk(Info.ThreadPriority == (ULONG)(Process.BasePriority + Basic.BasePriority), __FILE__,
                  "line %lu: thread priority %lu, process base %ld, thread increment %ld\n", Line, Info.ThreadPriority,
                  (LONG)Process.BasePriority, Basic.BasePriority);
        }
        KmtOk(Info.PagePriority == PagePriority, __FILE__, "line %lu: page priority %lu, expected %lu\n", Line,
              Info.PagePriority, PagePriority);
    }
    else
    {
        KmtOk(Info.ThreadPriority == MAXULONG, __FILE__, "line %lu: thread priority %lu\n", Line, Info.ThreadPriority);
        KmtOk(Info.PagePriority == MAXULONG, __FILE__, "line %lu: page priority %lu\n", Line, Info.PagePriority);
    }
}

START_TEST(IoExtrasPriority)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32\\drivers\\null.sys");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT FileObject;
    PETHREAD Thread = PsGetCurrentThread();
    HANDLE File;
    ULONG Value, Read, Original = IoPriorityNormal;
    NTSTATUS Status;
    PIRP Irp;

    ok_eq_hex(ZwQueryInformationThread(NtCurrentThread(), ThreadIoPriority, &Original, sizeof(Original), NULL),
              STATUS_SUCCESS);
    ok_eq_ulong(Original, (ULONG)IoPriorityNormal);
    Read = 0xFF;
    ok_eq_hex(ZwQueryInformationThread(NtCurrentThread(), ThreadPagePriority, &Read, sizeof(Read), NULL), STATUS_SUCCESS);
    ok_eq_ulong(Read, 5UL);
    Read = 0xFF;
    ok_eq_hex(ZwQueryInformationProcess(NtCurrentProcess(), ProcessIoPriority, &Read, sizeof(Read), NULL), STATUS_SUCCESS);
    ok_eq_ulong(Read, (ULONG)IoPriorityNormal);
    Read = 0xFF;
    ok_eq_hex(ZwQueryInformationProcess(NtCurrentProcess(), ProcessPagePriority, &Read, sizeof(Read), NULL),
              STATUS_SUCCESS);
    ok_eq_ulong(Read, 5UL);
    ok_eq_hex(IoSetIoPriorityHintIntoThread(Thread, MaxIoPriorityTypes), STATUS_INVALID_PARAMETER);
    ok_eq_hex(IoSetIoPriorityHintIntoThread(Thread, (IO_PRIORITY_HINT)0x100), STATUS_INVALID_PARAMETER);
    for (Value = 0; Value < MaxIoPriorityTypes; Value++)
    {
        Read = 0xFF;
        ok_eq_hex(IoSetIoPriorityHintIntoThread(Thread, (IO_PRIORITY_HINT)Value), STATUS_SUCCESS);
        ZwQueryInformationThread(NtCurrentThread(), ThreadIoPriority, &Read, sizeof(Read), NULL);
        ok_eq_ulong(Read, Value);
        CheckPriority(__LINE__, NULL, NULL, Thread, (IO_PRIORITY_HINT)Value);
    }
    IoSetIoPriorityHintIntoThread(Thread, (IO_PRIORITY_HINT)Original);
    CheckPriority(__LINE__, NULL, NULL, NULL, IoPriorityNormal);

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &IoStatus, FILE_SHARE_READ,
                        FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        CheckPriority(__LINE__, NULL, FileObject, NULL, IoPriorityNormal);
        ok_eq_hex(IoSetIoPriorityHintIntoFileObject(FileObject, MaxIoPriorityTypes), STATUS_INVALID_PARAMETER);
        for (Value = 0; Value < MaxIoPriorityTypes; Value++)
        {
            ok_eq_hex(IoSetIoPriorityHintIntoFileObject(FileObject, (IO_PRIORITY_HINT)Value), STATUS_SUCCESS);
            CheckPriority(__LINE__, NULL, FileObject, NULL, (IO_PRIORITY_HINT)Value);
            CheckPriority(__LINE__, NULL, FileObject, Thread, (IO_PRIORITY_HINT)Value);
        }
        IoSetIoPriorityHintIntoThread(Thread, IoPriorityLow);
        CheckPriority(__LINE__, NULL, FileObject, Thread, IoPriorityCritical);
        IoSetIoPriorityHintIntoThread(Thread, (IO_PRIORITY_HINT)Original);

        Irp = IoAllocateIrp(FileObject->DeviceObject->StackSize, FALSE);
        ok(Irp != NULL, "IoAllocateIrp failed\n");
        if (Irp)
        {
            CheckPriority(__LINE__, Irp, NULL, NULL, IoPriorityNormal);
            ok_eq_hex(IoSetIoPriorityHint(Irp, IoPriorityVeryLow), STATUS_SUCCESS);
            CheckPriority(__LINE__, Irp, NULL, NULL, IoPriorityVeryLow);
            CheckPriority(__LINE__, Irp, FileObject, NULL, IoPriorityVeryLow);
            ok_eq_int(IoGetIoPriorityHint(Irp), IoPriorityVeryLow);
            IoFreeIrp(Irp);
        }
        ObDereferenceObject(FileObject);
    }
    ZwClose(File);
}

NTKERNELAPI NTSTATUS NTAPI IoPropagateIrpExtension(PIRP SourceIrp, PIRP TargetIrp, ULONG Flags);
NTKERNELAPI NTSTATUS NTAPI IoPropagateIrpExtensionEx(PIRP SourceIrp, PIRP TargetIrp, LONGLONG Offset, ULONG Flags);

static LONG TrackCalls;
static PVOID TrackSource, TrackTarget;
static LONGLONG TrackOffset;

static
VOID
PropagateTrackedOffset(
    _In_ PIO_IRP_EXT_TRACK_OFFSET_HEADER SourceContext,
    _Inout_ PIO_IRP_EXT_TRACK_OFFSET_HEADER TargetContext,
    _In_ LONGLONG RelativeOffset)
{
    TrackCalls++;
    TrackSource = SourceContext;
    TrackTarget = TargetContext;
    TrackOffset = RelativeOffset;
}

START_TEST(IoExtrasPropagate)
{
    static const GUID Activity = { 0xa1b2c3d4, 0x1111, 0x2222, { 3, 4, 5, 6, 7, 8, 9, 10 } };
    static IO_IRP_EXT_TRACK_OFFSET_HEADER Header;
    PIO_IRP_EXT_TRACK_OFFSET_HEADER Blob;
    PIRP Source, Target, Empty;
    GUID Guid;
    ULONG Offset, Bit, Flags;
    PVOID Handle;
    LONGLONG Tracked;

    Header.Validation = ('T' << 8) | 'O';
    Header.Flags = 0x4000;
    Header.TrackedOffsetCallback = PropagateTrackedOffset;
    Source = IoAllocateIrp(4, FALSE);
    ok(Source != NULL, "IoAllocateIrp failed\n");
    if (!Source)
        return;
    ok_eq_hex(IoSetActivityIdIrp(Source, &Activity), STATUS_SUCCESS);
    ok_eq_hex(IoSetFsTrackOffsetState(Source, &Header, 4096), STATUS_SUCCESS);
    ok_eq_hex(IoSetIoPriorityHint(Source, IoPriorityLow), STATUS_SUCCESS);
    for (Bit = 0; Bit <= 9; Bit++)
    {
        Flags = Bit == 8 ? 0 : Bit == 9 ? MAXULONG : (1UL << Bit);
        Target = IoAllocateIrp(4, FALSE);
        ok(Target != NULL, "IoAllocateIrp failed\n");
        if (!Target)
            break;
        TrackCalls = 0;
        TrackSource = TrackTarget = NULL;
        TrackOffset = -1;
        ok_eq_hex(IoPropagateIrpExtensionEx(Source, Target, 512, Flags), STATUS_SUCCESS);

        RtlZeroMemory(&Guid, sizeof(Guid));
        if (Flags & 2)
        {
            ok_eq_hex(IoGetActivityIdIrp(Target, &Guid), STATUS_SUCCESS);
            ok(IsEqualGUID(&Guid, &Activity), "flags %lx: another activity identifier\n", Flags);
        }
        else
        {
            ok_eq_hex(IoGetActivityIdIrp(Target, &Guid), STATUS_NOT_FOUND);
        }

        Blob = (PVOID)1;
        Tracked = -1;
        if (Flags & 4)
        {
            ok_eq_hex(IoGetFsTrackOffsetState(Target, &Blob, &Tracked), STATUS_SUCCESS);
            ok(Blob == &Header, "flags %lx: track offset header %p\n", Flags, Blob);
            ok_eq_longlong(Tracked, 4608LL);
            ok_eq_long(TrackCalls, 1L);
            ok(TrackSource == &Header && TrackTarget == &Header, "flags %lx: callback %p %p\n", Flags, TrackSource,
               TrackTarget);
            ok_eq_longlong(TrackOffset, 512LL);
        }
        else
        {
            ok_eq_hex(IoGetFsTrackOffsetState(Target, &Blob, &Tracked), STATUS_NOT_FOUND);
            ok_eq_long(TrackCalls, 0L);
        }

        Offset = 0x5555;
        ok_eq_hex(IoGetFsZeroingOffset(Target, &Offset), STATUS_NOT_FOUND);
        ok_eq_ulong(Offset, 0x5555UL);
        ok_eq_int(IoGetIoPriorityHint(Target), IoPriorityNormal);
        Handle = (PVOID)1;
        ok_eq_hex(IoGetIoAttributionHandle(Target, &Handle), STATUS_NOT_FOUND);
        ok(Handle == (PVOID)1, "flags %lx: the attribution output was written: %p\n", Flags, Handle);
        IoFreeIrp(Target);
    }

    Target = IoAllocateIrp(4, FALSE);
    if (Target)
    {
        TrackCalls = 0;
        TrackOffset = -1;
        ok_eq_hex(IoPropagateIrpExtension(Source, Target, MAXULONG), STATUS_SUCCESS);
        ok_eq_long(TrackCalls, 1L);
        ok_eq_longlong(TrackOffset, 0LL);
        IoFreeIrp(Target);
    }

    IoClearFsTrackOffsetState(Source);
    ok_eq_hex(IoSetFsZeroingOffsetRequired(Source), STATUS_SUCCESS);
    ok_eq_hex(IoSetFsZeroingOffset(Source, 0x40), STATUS_SUCCESS);
    Target = IoAllocateIrp(4, FALSE);
    if (Target)
    {
        Offset = 0x5555;
        ok_eq_hex(IoPropagateIrpExtension(Source, Target, MAXULONG), STATUS_SUCCESS);
        ok_eq_hex(IoGetFsZeroingOffset(Target, &Offset), STATUS_NOT_FOUND);
        ok_eq_ulong(Offset, 0x5555UL);
        IoFreeIrp(Target);
    }

    Target = IoAllocateIrp(4, FALSE);
    Empty = IoAllocateIrp(4, FALSE);
    if (Target && Empty)
    {
        ok_eq_hex(IoPropagateIrpExtension(Empty, Target, MAXULONG), STATUS_SUCCESS);
        ok(Target->Tail.Overlay.IrpExtension == NULL, "an extension was created from an empty source\n");
    }
    if (Empty)
        IoFreeIrp(Empty);
    if (Target)
        IoFreeIrp(Target);
    IoFreeIrp(Source);
}

NTKERNELAPI NTSTATUS NTAPI IoAdjustStackSizeForRedirection(PDEVICE_OBJECT SourceDevice, PDEVICE_OBJECT TargetDevice,
                                                           PCHAR SourceDeviceStackSizeIncrement);

START_TEST(IoExtrasRedirection)
{
    PDEVICE_OBJECT Source = NULL, Target = NULL, Top = NULL, Lower = NULL;
    CHAR Increment;
    NTSTATUS Status;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Source);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Target);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Top);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (Source == NULL || Target == NULL || Top == NULL)
        goto Cleanup;

    Source->StackSize = 1;
    Target->StackSize = 3;
    Source->Flags &= ~DO_DEVICE_INITIALIZING;
    Target->Flags &= ~DO_DEVICE_INITIALIZING;
    Top->Flags &= ~DO_DEVICE_INITIALIZING;
    Status = IoAttachDeviceToDeviceStackSafe(Top, Source, &Lower);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Lower == Source, "attached to %p\n", Lower);
    ok_eq_int(Top->StackSize, 2);

    Increment = 0x55;
    ok_eq_hex(IoAdjustStackSizeForRedirection(Source, Target, &Increment), STATUS_SUCCESS);
    ok_eq_int(Increment, 2);
    ok_eq_int(Source->StackSize, 3);
    ok_eq_int(Top->StackSize, 4);
    ok_eq_int(Target->StackSize, 3);

    Increment = 0x55;
    ok_eq_hex(IoAdjustStackSizeForRedirection(Source, Target, &Increment), STATUS_SUCCESS);
    ok_eq_int(Increment, 0);
    ok_eq_int(Source->StackSize, 3);

    Increment = 0x55;
    ok_eq_hex(IoAdjustStackSizeForRedirection(Target, Source, &Increment), STATUS_SUCCESS);
    ok_eq_int(Increment, 0);
    ok_eq_int(Target->StackSize, 3);

    Target->StackSize = 124;
    Increment = 0x55;
    ok_eq_hex(IoAdjustStackSizeForRedirection(Source, Target, &Increment), STATUS_INVALID_PARAMETER);
    ok_eq_int(Increment, 0x55);
    ok_eq_int(Source->StackSize, 3);
    ok_eq_int(Top->StackSize, 4);

    Target->StackSize = 123;
    ok_eq_hex(IoAdjustStackSizeForRedirection(Source, Target, NULL), STATUS_SUCCESS);
    ok_eq_int(Source->StackSize, 123);
    ok_eq_int(Top->StackSize, 124);

Cleanup:
    if (Lower != NULL)
        IoDetachDevice(Lower);
    if (Top != NULL)
        IoDeleteDevice(Top);
    if (Target != NULL)
        IoDeleteDevice(Target);
    if (Source != NULL)
        IoDeleteDevice(Source);
}
