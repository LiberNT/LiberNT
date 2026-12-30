/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a driver can lock the buffer of a paging read once more
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

NTSTATUS NTAPI IoCreateDriver(_In_opt_ PUNICODE_STRING DriverName, _In_ PDRIVER_INITIALIZE InitializationFunction);
VOID NTAPI IoDeleteDriver(_In_ PDRIVER_OBJECT DriverObject);

#define FILE_PAGES 4
#define FILE_BYTES (FILE_PAGES * PAGE_SIZE)
#define FILE_FILL  0x5A

static UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\KmtPagingRead");
static UNICODE_STRING FileName = RTL_CONSTANT_STRING(L"\\Device\\KmtPagingRead\\File");
static FSRTL_ADVANCED_FCB_HEADER Header;
static SECTION_OBJECT_POINTERS SectionObjectPointers;
static FAST_MUTEX HeaderMutex;
static ERESOURCE Resource;
static PDRIVER_OBJECT TestDriver;
static NTSTATUS AcquireAnswer;
static ULONG PagingReads;

static
NTSTATUS
NTAPI
PreAcquire(
    _In_ PFS_FILTER_CALLBACK_DATA Data,
    _Out_ PVOID *CompletionContext)
{
    UNREFERENCED_PARAMETER(CompletionContext);
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Resource, TRUE);
    KeLeaveCriticalRegion();
    if (Data->Parameters.AcquireForSectionSynchronization.SyncType != SyncTypeCreateSection)
        return STATUS_FSFILTER_OP_COMPLETED_SUCCESSFULLY;
    return AcquireAnswer;
}

static
VOID
LockAgain(
    _In_ PMDL Source,
    _In_ LOCK_OPERATION Operation)
{
    PVOID Buffer = MmGetSystemAddressForMdlSafe(Source, NormalPagePriority | MdlMappingNoExecute);
    ULONG Pages = ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Source), MmGetMdlByteCount(Source));
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL Mdl;

    if (skip(Buffer != NULL, "No system address\n"))
        return;
    Mdl = IoAllocateMdl(Buffer, MmGetMdlByteCount(Source), FALSE, FALSE, NULL);
    if (skip(Mdl != NULL, "IoAllocateMdl failed\n"))
        return;

    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, KernelMode, Operation);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    ok(Status == STATUS_SUCCESS, "operation %d on %p: 0x%lx\n", Operation, Buffer, Status);
    if (NT_SUCCESS(Status))
    {
        ok(RtlEqualMemory(MmGetMdlPfnArray(Mdl), MmGetMdlPfnArray(Source), Pages * sizeof(PFN_NUMBER)),
           "operation %d: other pages were locked\n", Operation);
        MmUnlockPages(Mdl);
    }
    IoFreeMdl(Mdl);
}

static DRIVER_DISPATCH Dispatch;
static
NTSTATUS
NTAPI
Dispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_STANDARD_INFORMATION Standard;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG_PTR Information = 0;
    PVOID Buffer;

    UNREFERENCED_PARAMETER(DeviceObject);
    switch (Stack->MajorFunction)
    {
        case IRP_MJ_CREATE:
            Stack->FileObject->FsContext = &Header;
            Stack->FileObject->SectionObjectPointer = &SectionObjectPointers;
            Information = FILE_OPENED;
            break;

        case IRP_MJ_QUERY_INFORMATION:
            if (Stack->Parameters.QueryFile.FileInformationClass != FileStandardInformation)
            {
                Status = STATUS_NOT_IMPLEMENTED;
                break;
            }
            Standard = Irp->AssociatedIrp.SystemBuffer;
            RtlZeroMemory(Standard, sizeof(*Standard));
            Standard->AllocationSize.QuadPart = FILE_BYTES;
            Standard->EndOfFile.QuadPart = FILE_BYTES;
            Standard->NumberOfLinks = 1;
            Information = sizeof(*Standard);
            break;

        case IRP_MJ_READ:
            ok((Irp->Flags & IRP_PAGING_IO) != 0, "Not a paging read, flags 0x%lx\n", Irp->Flags);
            if (skip(Irp->MdlAddress != NULL, "No MDL\n"))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            PagingReads++;
            LockAgain(Irp->MdlAddress, IoReadAccess);
            LockAgain(Irp->MdlAddress, IoWriteAccess);
            LockAgain(Irp->MdlAddress, IoModifyAccess);
            Buffer = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
            if (Buffer == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            RtlFillMemory(Buffer, Stack->Parameters.Read.Length, FILE_FILL);
            Information = Stack->Parameters.Read.Length;
            break;
    }

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static DRIVER_INITIALIZE InitializeTestDriver;
static
NTSTATUS
NTAPI
InitializeTestDriver(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    FS_FILTER_CALLBACKS Callbacks;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(RegistryPath);
    DriverObject->MajorFunction[IRP_MJ_CREATE] = Dispatch;
    DriverObject->MajorFunction[IRP_MJ_READ] = Dispatch;
    DriverObject->MajorFunction[IRP_MJ_QUERY_INFORMATION] = Dispatch;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = Dispatch;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = Dispatch;
    Status = IoCreateDevice(DriverObject, 0, &DeviceName, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlZeroMemory(&Callbacks, sizeof(Callbacks));
    Callbacks.SizeOfFsFilterCallbacks = sizeof(Callbacks);
    Callbacks.PreAcquireForSectionSynchronization = PreAcquire;
    Status = FsRtlRegisterFileSystemFilterCallbacks(DriverObject, &Callbacks);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(DeviceObject);
        return Status;
    }
    DeviceObject->Flags |= DO_DIRECT_IO;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    TestDriver = DriverObject;
    return STATUS_SUCCESS;
}

static
VOID
TestView(
    _In_ HANDLE Section)
{
    PUCHAR View = NULL;
    SIZE_T ViewBytes = 0;
    NTSTATUS Status;
    UCHAR Value;
    LONG Page;

    Status = ZwMapViewOfSection(Section, ZwCurrentProcess(), (PVOID *)&View, 0, 0, NULL, &ViewBytes, ViewUnmap, 0, PAGE_READONLY);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    for (Page = FILE_PAGES - 1; Page >= 0; Page--)
    {
        Value = 0;
        Status = STATUS_SUCCESS;
        _SEH2_TRY
        {
            Value = *(volatile UCHAR *)(View + Page * PAGE_SIZE);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        ok(Status == STATUS_SUCCESS && Value == FILE_FILL, "page %ld: 0x%lx, value 0x%x\n", Page, Status, Value);
    }
    ZwUnmapViewOfSection(ZwCurrentProcess(), View);
}

static
VOID
TestFile(
    _In_ NTSTATUS Answer)
{
    OBJECT_ATTRIBUTES Attributes;
    HANDLE File, Section = NULL;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    trace("the file system answers 0x%lx\n", Answer);
    AcquireAnswer = Answer;
    PagingReads = 0;
    InitializeObjectAttributes(&Attributes, &FileName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_READ, FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateSection(&Section, SECTION_MAP_READ, &Attributes, NULL, PAGE_READONLY, SEC_IMAGE, File);
    ok_eq_hex(Status, STATUS_INVALID_IMAGE_NOT_MZ);
    if (NT_SUCCESS(Status))
        ZwClose(Section);
    ok(PagingReads != 0, "The file was not read\n");

    PagingReads = 0;
    Section = NULL;
    Status = ZwCreateSection(&Section, SECTION_MAP_READ, &Attributes, NULL, PAGE_READONLY, SEC_COMMIT, File);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        TestView(Section);
        ZwClose(Section);
    }
    ok(PagingReads != 0, "The file was not read through the view\n");
    ZwClose(File);
    ok_bool_true(MmForceSectionClosed(&SectionObjectPointers, FALSE), "MmForceSectionClosed returned");
}

START_TEST(MmMdlPagingRead)
{
    NTSTATUS Status;

    ExInitializeFastMutex(&HeaderMutex);
    ExInitializeResourceLite(&Resource);
    RtlZeroMemory(&Header, sizeof(Header));
    FsRtlSetupAdvancedHeader(&Header, &HeaderMutex);
    Header.Resource = &Resource;
    Header.PagingIoResource = &Resource;
    Header.AllocationSize.QuadPart = FILE_BYTES;
    Header.FileSize.QuadPart = FILE_BYTES;
    Header.ValidDataLength.QuadPart = FILE_BYTES;

    Status = IoCreateDriver(NULL, InitializeTestDriver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        goto Done;

    TestFile(STATUS_FILE_LOCKED_WITH_ONLY_READERS);
    TestFile(STATUS_FILE_LOCKED_WITH_WRITERS);
    IoDeleteDevice(TestDriver->DeviceObject);
    IoDeleteDriver(TestDriver);

Done:
    ExDeleteResourceLite(&Resource);
}
