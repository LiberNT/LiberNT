/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test extended MCB, tunnel cache, oplock, push lock, name matching, MUP, query file system and directory change notification runtime routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static
VOID
TestBaseMcb(VOID)
{
    BASE_MCB Mcb;
    LONGLONG Lbn = 0, Sectors = 0;

    ok(FsRtlInitializeBaseMcbEx(&Mcb, PagedPool, 0), "FsRtlInitializeBaseMcbEx failed\n");
    ok_eq_uint(Mcb.Flags, 0);
    ok_eq_hex(FsRtlAddBaseMcbEntryEx(&Mcb, 0, 100, 10), STATUS_SUCCESS);
    ok_eq_hex(FsRtlAddBaseMcbEntryEx(&Mcb, 0, 0, 0), STATUS_INVALID_PARAMETER);
    ok_eq_hex(FsRtlAddBaseMcbEntryEx(&Mcb, 5, 300, 2), STATUS_UNSUCCESSFUL);
    ok_eq_hex(FsRtlAddBaseMcbEntryEx(&Mcb, 10, 110, 5), STATUS_SUCCESS);
    ok(FsRtlLookupBaseMcbEntry(&Mcb, 12, &Lbn, &Sectors, NULL, NULL, NULL), "lookup failed\n");
    ok(Lbn == 112 && Sectors == 3, "Lbn %I64d sectors %I64d\n", Lbn, Sectors);
    ok_eq_ulong(FsRtlNumberOfRunsInBaseMcb(&Mcb), 1UL);
    FsRtlUninitializeBaseMcb(&Mcb);

    ok(FsRtlInitializeBaseMcbEx(&Mcb, NonPagedPoolNx, MCB_FLAG_RAISE_ON_ALLOCATION_FAILURE), "init failed\n");
    ok_eq_uint(Mcb.Flags, MCB_FLAG_RAISE_ON_ALLOCATION_FAILURE);
    FsRtlUninitializeBaseMcb(&Mcb);
}

static
VOID
TestTunnel(VOID)
{
    TUNNEL Cache;
    UNICODE_STRING Short = RTL_CONSTANT_STRING(L"LONGNA~1.TXT");
    UNICODE_STRING Long = RTL_CONSTANT_STRING(L"LongName.txt");
    UNICODE_STRING LowerLong = RTL_CONSTANT_STRING(L"longname.txt");
    WCHAR ShortBuffer[16], LongBuffer[32];
    UNICODE_STRING OutShort, OutLong;
    ULONG Data = 0x1234, OutData = 0, DataLength;

    FsRtlInitializeTunnelCache(&Cache);
    FsRtlAddToTunnelCacheEx(&Cache, 7, &Short, &Long, 0, sizeof(Data), &Data);

    RtlInitEmptyUnicodeString(&OutShort, ShortBuffer, sizeof(ShortBuffer));
    RtlInitEmptyUnicodeString(&OutLong, LongBuffer, sizeof(LongBuffer));
    DataLength = sizeof(OutData);
    if (FsRtlFindInTunnelCacheEx(&Cache, 7, &LowerLong, &OutShort, &OutLong, 0, &DataLength, &OutData))
    {
        ok(RtlEqualUnicodeString(&OutLong, &Long, FALSE), "long name %wZ\n", &OutLong);
        ok_eq_hex(OutData, 0x1234UL);
        ok_eq_ulong(DataLength, (ULONG)sizeof(Data));

        RtlInitEmptyUnicodeString(&OutShort, ShortBuffer, sizeof(ShortBuffer));
        RtlInitEmptyUnicodeString(&OutLong, LongBuffer, sizeof(LongBuffer));
        DataLength = sizeof(OutData);
        ok(!FsRtlFindInTunnelCacheEx(&Cache, 7, &LowerLong, &OutShort, &OutLong, FSRTL_FIND_TC_CASE_SENSITIVE,
                                     &DataLength, &OutData), "a case sensitive lookup matched another case\n");
        RtlInitEmptyUnicodeString(&OutShort, ShortBuffer, sizeof(ShortBuffer));
        RtlInitEmptyUnicodeString(&OutLong, LongBuffer, sizeof(LongBuffer));
        DataLength = sizeof(OutData);
        ok(FsRtlFindInTunnelCacheEx(&Cache, 7, &Long, &OutShort, &OutLong, FSRTL_FIND_TC_CASE_SENSITIVE,
                                    &DataLength, &OutData), "a case sensitive lookup missed the exact name\n");
    }
    else
    {
        skip(FALSE, "tunneling is disabled on this system\n");
    }
    FsRtlDeleteTunnelCache(&Cache);
}

static
VOID
TestNames(VOID)
{
    UNICODE_STRING Expression = RTL_CONSTANT_STRING(L"*.txt");
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"README.TXT");
    UNICODE_STRING Other = RTL_CONSTANT_STRING(L"README.DOC");

    ok(FsRtlIsNameInUnUpcasedExpression(&Expression, &Name, TRUE, NULL), "*.txt does not match README.TXT\n");
    ok(!FsRtlIsNameInUnUpcasedExpression(&Expression, &Other, TRUE, NULL), "*.txt matches README.DOC\n");
    ok(!FsRtlIsNameInUnUpcasedExpression(&Expression, &Name, FALSE, NULL), "a case sensitive match ignored case\n");


    ok(FsRtlIsNonEmptyDirectoryReparsePointAllowed(IO_REPARSE_TAG_CLOUD), "cloud tags are not allowed\n");
    ok(!FsRtlIsNonEmptyDirectoryReparsePointAllowed(IO_REPARSE_TAG_MOUNT_POINT), "mount points are allowed\n");
}

static
VOID
TestMisc(VOID)
{
    PVOID PushLock;
    PNOTIFY_SYNC Sync = NULL;
    LIST_ENTRY List;

    PushLock = FsRtlAllocateAePushLock(NonPagedPoolNx, 'LPeA');
    ok(PushLock != NULL, "no push lock\n");
    if (PushLock)
        FsRtlFreeAePushLock(PushLock);

    ok(!FsRtlIs32BitProcess(PsGetCurrentProcess()), "the system process is 32-bit\n");
    ok(!FsRtlIsMobileOS(), "LiberNT is a mobile OS\n");
    ok_eq_ulong((ULONG)FsRtlIsExtentDangling(0, 16, 0), 16UL);
    ok_eq_ulong((ULONG)FsRtlIsExtentDangling(5, 16, 0), 21UL);
    ok_eq_ulong((ULONG)FsRtlIsExtentDangling(5, 16, 2), 21UL);
    ok(FsRtlQueryMaximumVirtualDiskNestingLevel() >= 1, "no nesting is supported\n");
    ok(!FsRtlCheckFileSystemFilterCallbacksRegistered(KmtDriverObject), "the test driver registered filter callbacks\n");
    FsRtlIncrementCcFastMdlReadWait();

    FsRtlNotifyInitializeSync(&Sync);
    InitializeListHead(&List);
    FsRtlNotifyCleanupAll(Sync, &List);
    ok(IsListEmpty(&List), "the notify list is not empty\n");
    FsRtlNotifyUninitializeSync(&Sync);
}

static NTSTATUS RegionStatus;
static ULONG RegionSecondUsage;
static struct
{
    UCHAR MajorFunction;
    ULONG ControlCode;
    ULONG InputLength;
    ULONG OutputLength;
    LONGLONG FileOffset;
    LONGLONG Length;
    ULONG DesiredUsage;
    PFILE_OBJECT FileObject;
} RegionSeen;

static
NTSTATUS
NTAPI
RegionFsctl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_REGION_INPUT Input = Irp->AssociatedIrp.SystemBuffer;
    PFILE_REGION_OUTPUT Output = Irp->AssociatedIrp.SystemBuffer;
    PFILE_REGION_INFO Region;
    NTSTATUS Status = RegionStatus;

    UNREFERENCED_PARAMETER(DeviceObject);

    RegionSeen.MajorFunction = Stack->MajorFunction;
    RegionSeen.ControlCode = Stack->Parameters.FileSystemControl.FsControlCode;
    RegionSeen.InputLength = Stack->Parameters.FileSystemControl.InputBufferLength;
    RegionSeen.OutputLength = Stack->Parameters.FileSystemControl.OutputBufferLength;
    RegionSeen.FileObject = Stack->FileObject;
    if (Input != NULL)
    {
        RegionSeen.FileOffset = Input->FileOffset;
        RegionSeen.Length = Input->Length;
        RegionSeen.DesiredUsage = Input->DesiredUsage;
    }

    if (Output != NULL && !NT_ERROR(Status))
    {
        RtlZeroMemory(Output, 0x40);
        Output->TotalRegionEntryCount = 2;
        Output->RegionEntryCount = 2;
        Region = Output->Region;
        Region->FileOffset = 0x2000;
        Region->Length = 0x1000;
        Region->Usage = FILE_REGION_USAGE_VALID_CACHED_DATA;
        Region++;
        Region->FileOffset = 0x5000;
        Region->Length = 0x800;
        Region->Usage = RegionSecondUsage;
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_ERROR(Status) ? 0 : 0x40;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
VOID
TestQueryCachedVdl(VOID)
{
    PDRIVER_DISPATCH OldFsctl = KmtDriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL];
    PDEVICE_OBJECT DeviceObject = NULL;
    PFILE_OBJECT FileObject;
    LONGLONG Vdl;
    NTSTATUS Status;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_DISK_FILE_SYSTEM, 0, FALSE, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    FileObject = IoCreateStreamFileObjectLite(NULL, DeviceObject);
    ok(FileObject != NULL, "no stream file object\n");
    if (FileObject == NULL)
    {
        IoDeleteDevice(DeviceObject);
        return;
    }
    KmtDriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL] = RegionFsctl;

    RtlZeroMemory(&RegionSeen, sizeof(RegionSeen));
    RegionStatus = STATUS_SUCCESS;
    RegionSecondUsage = 0;
    Vdl = 0x1234;
    ok_eq_hex(FsRtlQueryCachedVdl(FileObject, &Vdl), STATUS_SUCCESS);
    ok_eq_longlong(Vdl, 0x3000LL);
    ok_eq_uint(RegionSeen.MajorFunction, IRP_MJ_FILE_SYSTEM_CONTROL);
    ok_eq_hex(RegionSeen.ControlCode, FSCTL_QUERY_FILE_REGIONS);
    ok_eq_ulong(RegionSeen.InputLength, (ULONG)sizeof(FILE_REGION_INPUT));
    ok_eq_ulong(RegionSeen.OutputLength, 0x40UL);
    ok_eq_longlong(RegionSeen.FileOffset, 0LL);
    ok_eq_longlong(RegionSeen.Length, MAXLONGLONG);
    ok_eq_ulong(RegionSeen.DesiredUsage, (ULONG)FILE_REGION_USAGE_VALID_CACHED_DATA);
    ok_eq_pointer(RegionSeen.FileObject, FileObject);

    RegionSecondUsage = FILE_REGION_USAGE_VALID_CACHED_DATA;
    Vdl = 0x1234;
    ok_eq_hex(FsRtlQueryCachedVdl(FileObject, &Vdl), STATUS_SUCCESS);
    ok_eq_longlong(Vdl, 0x5800LL);

    RegionStatus = STATUS_BUFFER_OVERFLOW;
    RegionSecondUsage = 0;
    Vdl = 0x1234;
    ok_eq_hex(FsRtlQueryCachedVdl(FileObject, &Vdl), STATUS_BUFFER_OVERFLOW);
    ok_eq_longlong(Vdl, 0x3000LL);

    RegionStatus = STATUS_INVALID_DEVICE_REQUEST;
    Vdl = 0x1234;
    ok_eq_hex(FsRtlQueryCachedVdl(FileObject, &Vdl), STATUS_INVALID_DEVICE_REQUEST);
    ok_eq_longlong(Vdl, 0x1234LL);

    KmtDriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL] = OldFsctl;
    ObDereferenceObject(FileObject);
    IoDeleteDevice(DeviceObject);
}

static
VOID
TestEcpIrp(VOID)
{
    PECP_LIST EcpList = NULL, Other = NULL, Found;
    PIRP Irp;

    Irp = IoAllocateIrp(1, FALSE);
    if (Irp == NULL || !NT_SUCCESS(FsRtlAllocateExtraCreateParameterList(0, &EcpList)) ||
        !NT_SUCCESS(FsRtlAllocateExtraCreateParameterList(0, &Other)))
    {
        skip(0, "no memory\n");
        goto Cleanup;
    }
    IoSetNextIrpStackLocation(Irp);

    Found = (PECP_LIST)1;
    ok_eq_hex(IoGetIrpExtraCreateParameter(Irp, &Found), STATUS_INVALID_PARAMETER);
    ok_eq_pointer(Found, (PECP_LIST)1);
    ok_eq_hex(IoSetIrpExtraCreateParameter(Irp, EcpList), STATUS_INVALID_PARAMETER_1);
    ok_eq_pointer(Irp->UserBuffer, NULL);

    Irp->Flags |= IRP_CREATE_OPERATION;
    ok_eq_hex(IoGetIrpExtraCreateParameter(Irp, &Found), STATUS_SUCCESS);
    ok_eq_pointer(Found, NULL);
    ok_eq_hex(IoSetIrpExtraCreateParameter(Irp, EcpList), STATUS_SUCCESS);
    ok_eq_pointer(Irp->UserBuffer, EcpList);
    ok_eq_hex(IoSetIrpExtraCreateParameter(Irp, Other), STATUS_INVALID_PARAMETER_2);
    ok_eq_hex(FsRtlGetEcpListFromIrp(Irp, &Found), STATUS_SUCCESS);
    ok_eq_pointer(Found, EcpList);
    IoClearIrpExtraCreateParameter(Irp);
    ok_eq_pointer(Irp->UserBuffer, NULL);
    ok_eq_hex(FsRtlSetEcpListIntoIrp(Irp, Other), STATUS_SUCCESS);
    ok_eq_pointer(Irp->UserBuffer, Other);
    IoClearIrpExtraCreateParameter(Irp);

Cleanup:
    if (Other != NULL) FsRtlFreeExtraCreateParameterList(Other);
    if (EcpList != NULL) FsRtlFreeExtraCreateParameterList(EcpList);
    if (Irp != NULL) IoFreeIrp(Irp);
}

#define NOTIFY_TAIL_LENGTH (255 * sizeof(WCHAR))
#define NOTIFY_BUFFER_LENGTH PAGE_SIZE
#define NOTIFY_LONG_PARENT_LENGTH 65500

typedef struct _NOTIFY_RESULT
{
    KEVENT Event;
    NTSTATUS Status;
} NOTIFY_RESULT, *PNOTIFY_RESULT;

static NOTIFY_RESULT NotifyResult;

static IO_COMPLETION_ROUTINE NotifyCompleted;

static
NTSTATUS
NTAPI
NotifyCompleted(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    PNOTIFY_RESULT Result = Context;

    UNREFERENCED_PARAMETER(DeviceObject);

    Result->Status = Irp->IoStatus.Status;
    KeSetEvent(&Result->Event, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
TestNotifyReport(
    _In_ ULONG Report,
    _In_ PSTRING DirectoryName,
    _In_ PCWSTR TargetParent,
    _In_ PSTRING NormalizedParentName)
{
    const USHORT TargetNameOffset = (USHORT)(wcslen(TargetParent) * sizeof(WCHAR));
    PNOTIFY_SYNC Sync = NULL;
    LIST_ENTRY List;
    STRING TargetName;
    PFILE_OBJECT FileObject;
    PWCHAR Target;
    PFILE_NOTIFY_INFORMATION Information;
    PMDL Mdl = NULL;
    PIRP Irp = NULL;
    PIO_STACK_LOCATION Stack;
    LARGE_INTEGER Timeout;
    CHAR Start[17];
    ULONG i;

    FileObject = ExAllocatePoolWithTag(NonPagedPool, sizeof(*FileObject), 'NtmK');
    Target = ExAllocatePoolWithTag(NonPagedPool, TargetNameOffset + NOTIFY_TAIL_LENGTH, 'NtmK');
    Information = ExAllocatePoolWithTag(NonPagedPool, NOTIFY_BUFFER_LENGTH, 'NtmK');
    if (Information != NULL)
        Mdl = IoAllocateMdl(Information, NOTIFY_BUFFER_LENGTH, FALSE, FALSE, NULL);
    Irp = IoAllocateIrp(1, FALSE);
    if (skip(FileObject != NULL && Target != NULL && Mdl != NULL && Irp != NULL, "Out of memory\n"))
        goto Cleanup;

    MmBuildMdlForNonPagedPool(Mdl);
    RtlZeroMemory(Information, NOTIFY_BUFFER_LENGTH);
    RtlZeroMemory(FileObject, sizeof(*FileObject));
    FileObject->Type = IO_TYPE_FILE;
    FileObject->Size = sizeof(*FileObject);
    FileObject->FsContext = FileObject;

    RtlCopyMemory(Target, TargetParent, TargetNameOffset);
    for (i = 0; i < NOTIFY_TAIL_LENGTH / sizeof(WCHAR); i++)
        Target[TargetNameOffset / sizeof(WCHAR) + i] = (WCHAR)(L'a' + i % 26);
    TargetName.Buffer = (PCHAR)Target;
    TargetName.Length = TargetName.MaximumLength = (USHORT)(TargetNameOffset + NOTIFY_TAIL_LENGTH);

    KeInitializeEvent(&NotifyResult.Event, NotificationEvent, FALSE);
    NotifyResult.Status = STATUS_PENDING;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = Information;
    Irp->MdlAddress = Mdl;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_DIRECTORY_CONTROL;
    Stack->MinorFunction = IRP_MN_NOTIFY_CHANGE_DIRECTORY;
    Stack->FileObject = FileObject;
    Stack->Parameters.NotifyDirectory.Length = NOTIFY_BUFFER_LENGTH;
    Stack->Parameters.NotifyDirectory.CompletionFilter = FILE_NOTIFY_CHANGE_FILE_NAME;
    IoSetCompletionRoutine(Irp, NotifyCompleted, &NotifyResult, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Irp);

    FsRtlNotifyInitializeSync(&Sync);
    InitializeListHead(&List);
    FsRtlNotifyFilterChangeDirectory(Sync, &List, FileObject, DirectoryName, FALSE, FALSE,
                                     FILE_NOTIFY_CHANGE_FILE_NAME, Irp, NULL, NULL, NULL);

    KmtStartSeh()
        FsRtlNotifyFilterReportChange(Sync, &List, &TargetName, TargetNameOffset, NULL,
                                      NormalizedParentName, FILE_NOTIFY_CHANGE_FILE_NAME,
                                      FILE_ACTION_ADDED, NULL, NULL);
    KmtEndSeh(STATUS_SUCCESS);

    Timeout.QuadPart = -100LL * 1000 * 10;
    KeWaitForSingleObject(&NotifyResult.Event, Executive, KernelMode, FALSE, &Timeout);
    for (i = 0; i < sizeof(Start) - 1 && i < Information->FileNameLength / sizeof(WCHAR); i++)
        Start[i] = (CHAR)Information->FileName[i];
    Start[i] = ANSI_NULL;
    trace("report %lu: status 0x%lx, FileNameLength %lu, name starts with '%s'\n",
          Report, NotifyResult.Status, Information->FileNameLength, Start);
    ok_eq_hex(NotifyResult.Status, STATUS_SUCCESS);
    ok_eq_ulong(Information->FileNameLength, (ULONG)NOTIFY_TAIL_LENGTH);
    ok(RtlEqualMemory(Information->FileName, &Target[TargetNameOffset / sizeof(WCHAR)], NOTIFY_TAIL_LENGTH),
       "the change is not reported under the name of the new file\n");

    FsRtlNotifyCleanup(Sync, &List, FileObject);
    FsRtlNotifyUninitializeSync(&Sync);

    Timeout.QuadPart = -1000LL * 1000 * 10;
    if (KeWaitForSingleObject(&NotifyResult.Event, Executive, KernelMode, FALSE, &Timeout) != STATUS_SUCCESS)
    {
        trace("the notify request was not completed\n");
        return;
    }

Cleanup:
    if (Irp != NULL)
    {
        Irp->MdlAddress = NULL;
        IoFreeIrp(Irp);
    }
    if (Mdl != NULL) IoFreeMdl(Mdl);
    if (Information != NULL) ExFreePoolWithTag(Information, 'NtmK');
    if (Target != NULL) ExFreePoolWithTag(Target, 'NtmK');
    if (FileObject != NULL) ExFreePoolWithTag(FileObject, 'NtmK');
}

static
VOID
TestNotifyNormalizedParent(VOID)
{
    static WCHAR Parent[] = L"\\d";
    static WCHAR LongParent[] = L"\\LongDirectoryName";
    STRING ParentName;
    STRING LongParentName;
    PWCHAR Name;
    ULONG i;

    ParentName.Buffer = (PCHAR)Parent;
    ParentName.Length = ParentName.MaximumLength = sizeof(Parent) - sizeof(WCHAR);
    TestNotifyReport(1, &ParentName, L"\\d\\", &ParentName);

    LongParentName.Buffer = (PCHAR)LongParent;
    LongParentName.Length = LongParentName.MaximumLength = sizeof(LongParent) - sizeof(WCHAR);
    TestNotifyReport(2, &LongParentName, L"\\LONGDI~1\\", &LongParentName);

    Name = ExAllocatePoolWithTag(NonPagedPool, NOTIFY_LONG_PARENT_LENGTH, 'NtmK');
    if (skip(Name != NULL, "Out of memory\n"))
        return;
    for (i = 0; i < NOTIFY_LONG_PARENT_LENGTH / sizeof(WCHAR); i++)
        Name[i] = (i % 256) ? (WCHAR)(L'A' + (i / 256) % 26) : L'\\';
    LongParentName.Buffer = (PCHAR)Name;
    LongParentName.Length = LongParentName.MaximumLength = NOTIFY_LONG_PARENT_LENGTH;
    TestNotifyReport(3, &LongParentName, L"\\LONGDI~1\\", &LongParentName);
    ExFreePoolWithTag(Name, 'NtmK');
}

START_TEST(FsRtlExtrasMcb)
{
    TestBaseMcb();
}

START_TEST(FsRtlExtrasTunnel)
{
    TestTunnel();
}

START_TEST(FsRtlExtrasNames)
{
    TestNames();
}

START_TEST(FsRtlExtrasMisc)
{
    TestMisc();
}

START_TEST(FsRtlExtrasVdl)
{
    TestQueryCachedVdl();
}

START_TEST(FsRtlExtrasEcpIrp)
{
    TestEcpIrp();
}

START_TEST(FsRtlExtrasNotify)
{
    TestNotifyNormalizedParent();
}

