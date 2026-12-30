/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filter Manager name provider test
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <fltkernel.h>

#define NDEBUG
#include <debug.h>

#include "fltmgr_names.h"

static KMT_MESSAGE_HANDLER TestMessageHandler;

static WCHAR ServicePath[260];
static WCHAR VolumeNameBuffer[128];
static PDRIVER_OBJECT TestDriverObject;
static PFLT_FILTER Filter;
static PFILE_OBJECT NameFileObject;
static LONG NameCalls, NameReentered, NameAllReentered;
static NTSTATUS NameLowerStatus;
static KSPIN_LOCK NameActiveLock;
static struct
{
    PKTHREAD Thread;
    PFILE_OBJECT FileObject;
} NameActive[32];

static
BOOLEAN
EnterProvider(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PULONG Slot)
{
    PKTHREAD Thread = KeGetCurrentThread();
    BOOLEAN Reentered = FALSE;
    ULONG Index;
    KIRQL OldIrql;

    *Slot = RTL_NUMBER_OF(NameActive);
    KeAcquireSpinLock(&NameActiveLock, &OldIrql);
    for (Index = 0; Index < RTL_NUMBER_OF(NameActive); Index++)
    {
        if (NameActive[Index].Thread == Thread && NameActive[Index].FileObject == FileObject)
            Reentered = TRUE;
        else if (NameActive[Index].Thread == NULL && *Slot == RTL_NUMBER_OF(NameActive))
            *Slot = Index;
    }
    if (!Reentered && *Slot < RTL_NUMBER_OF(NameActive))
    {
        NameActive[*Slot].Thread = Thread;
        NameActive[*Slot].FileObject = FileObject;
    }
    KeReleaseSpinLock(&NameActiveLock, OldIrql);
    return !Reentered;
}

static
VOID
LeaveProvider(
    _In_ ULONG Slot)
{
    KIRQL OldIrql;

    if (Slot >= RTL_NUMBER_OF(NameActive))
        return;
    KeAcquireSpinLock(&NameActiveLock, &OldIrql);
    NameActive[Slot].Thread = NULL;
    NameActive[Slot].FileObject = NULL;
    KeReleaseSpinLock(&NameActiveLock, OldIrql);
}

static
NTSTATUS
FLTAPI
GenerateFileName(
    _In_ PFLT_INSTANCE Instance,
    _In_ PFILE_OBJECT FileObject,
    _In_opt_ PFLT_CALLBACK_DATA CallbackData,
    _In_ FLT_FILE_NAME_OPTIONS NameOptions,
    _Out_ PBOOLEAN CacheFileNameInformation,
    _Out_ PFLT_NAME_CONTROL FileName)
{
    PFLT_FILE_NAME_INFORMATION Lower = NULL;
    BOOLEAN Test = (FileObject == NameFileObject);
    FLT_FILE_NAME_OPTIONS Options;
    NTSTATUS Status;
    ULONG Slot;

    *CacheFileNameInformation = FALSE;
    if (Test)
        InterlockedIncrement(&NameCalls);
    if (!EnterProvider(FileObject, &Slot))
    {
        InterlockedIncrement(&NameAllReentered);
        if (Test)
            InterlockedIncrement(&NameReentered);
        return STATUS_FLT_INVALID_NAME_REQUEST;
    }

    Options = (NameOptions & (FLT_VALID_FILE_NAME_FORMATS | FLT_VALID_FILE_NAME_QUERY_METHODS)) |
              FLT_FILE_NAME_DO_NOT_CACHE;
    if (CallbackData != NULL)
        Status = FltGetFileNameInformation(CallbackData, Options, &Lower);
    else
        Status = FltGetFileNameInformationUnsafe(FileObject, Instance, Options, &Lower);
    if (Test)
        NameLowerStatus = Status;
    if (NT_SUCCESS(Status))
    {
        Status = FltCheckAndGrowNameControl(FileName, Lower->Name.Length);
        if (NT_SUCCESS(Status))
            RtlCopyUnicodeString(&FileName->Name, &Lower->Name);
        FltReleaseFileNameInformation(Lower);
    }

    LeaveProvider(Slot);
    return Status;
}

static
NTSTATUS
FLTAPI
NormalizeNameComponent(
    _In_ PFLT_INSTANCE Instance,
    _In_ PCUNICODE_STRING ParentDirectory,
    _In_ USHORT VolumeNameLength,
    _In_ PCUNICODE_STRING Component,
    _Out_writes_bytes_(ExpandComponentNameLength) PFILE_NAMES_INFORMATION ExpandComponentName,
    _In_ ULONG ExpandComponentNameLength,
    _In_ FLT_NORMALIZE_NAME_FLAGS Flags,
    _Inout_ PVOID *NormalizationContext)
{
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(ParentDirectory);
    UNREFERENCED_PARAMETER(VolumeNameLength);
    UNREFERENCED_PARAMETER(Component);
    UNREFERENCED_PARAMETER(ExpandComponentName);
    UNREFERENCED_PARAMETER(ExpandComponentNameLength);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(NormalizationContext);

    return STATUS_NOT_SUPPORTED;
}

static
NTSTATUS
FLTAPI
InstanceSetup(
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_ FLT_INSTANCE_SETUP_FLAGS Flags,
    _In_ DEVICE_TYPE VolumeDeviceType,
    _In_ FLT_FILESYSTEM_TYPE VolumeFilesystemType)
{
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(VolumeFilesystemType);

    return VolumeDeviceType == FILE_DEVICE_DISK_FILE_SYSTEM ? STATUS_SUCCESS : STATUS_FLT_DO_NOT_ATTACH;
}

static
NTSTATUS
FLTAPI
InstanceQueryTeardown(
    _In_ PCFLT_RELATED_OBJECTS FltObjects,
    _In_ FLT_INSTANCE_QUERY_TEARDOWN_FLAGS Flags)
{
    UNREFERENCED_PARAMETER(FltObjects);
    UNREFERENCED_PARAMETER(Flags);

    return STATUS_SUCCESS;
}

static CONST FLT_OPERATION_REGISTRATION Operations[] =
{
    { IRP_MJ_OPERATION_END }
};

static CONST FLT_REGISTRATION Registration =
{
    sizeof(FLT_REGISTRATION),
    FLT_REGISTRATION_VERSION,
    0,
    NULL,
    Operations,
    NULL,
    InstanceSetup,
    InstanceQueryTeardown,
    NULL,
    NULL,
    GenerateFileName,
    NormalizeNameComponent,
    NULL,
    NULL
};

static
NTSTATUS
WriteInstanceRegistry(VOID)
{
    static WCHAR InstanceName[] = L"FltMgrNames Instance";
    static WCHAR Altitude[] = L"370143";
    static WCHAR LowerName[] = L"FltMgrNames Lower";
    static WCHAR LowerAltitude[] = L"370141";
    WCHAR Path[320];
    ULONG Flags = 0, LowerFlags = 1;
    NTSTATUS Status;

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances", ServicePath);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"DefaultInstance", REG_SZ, InstanceName,
                                   sizeof(InstanceName));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances\\%ls", ServicePath, InstanceName);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Altitude", REG_SZ, Altitude, sizeof(Altitude));
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Flags", REG_DWORD, &Flags, sizeof(Flags));
    if (!NT_SUCCESS(Status))
        return Status;

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances\\%ls", ServicePath, LowerName);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Altitude", REG_SZ, LowerAltitude,
                                   sizeof(LowerAltitude));
    if (!NT_SUCCESS(Status))
        return Status;
    return RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Flags", REG_DWORD, &LowerFlags, sizeof(LowerFlags));
}

static
PFLT_INSTANCE
FindOwnInstance(
    _In_ PFILE_OBJECT FileObject)
{
    UNICODE_STRING InstanceName = RTL_CONSTANT_STRING(L"FltMgrNames Instance");
    PFLT_VOLUME Volume = NULL;
    PFLT_INSTANCE Instance = NULL;
    NTSTATUS Status;

    Status = FltGetVolumeFromFileObject(Filter, FileObject, &Volume);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return NULL;
    Status = FltGetVolumeInstanceFromName(Filter, Volume, &InstanceName, &Instance);
    ok_eq_hex(Status, STATUS_SUCCESS);
    FltObjectDereference(Volume);
    return NT_SUCCESS(Status) ? Instance : NULL;
}

static
VOID
TestNestedNameQuery(
    _In_ PFLT_INSTANCE Own,
    _In_ PFILE_OBJECT FileObject)
{
    UNICODE_STRING InstanceName = RTL_CONSTANT_STRING(L"FltMgrNames Lower");
    PFLT_FILE_NAME_INFORMATION Expected = NULL, Info = NULL;
    PFLT_CALLBACK_DATA Data = NULL;
    PFLT_INSTANCE Lower = NULL;
    PFLT_VOLUME Volume = NULL;
    NTSTATUS Status;

    Status = FltGetFileNameInformationUnsafe(FileObject, Own, FLT_FILE_NAME_OPENED | FLT_FILE_NAME_QUERY_DEFAULT,
                                             &Expected);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = FltGetVolumeFromInstance(Own, &Volume);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        FltReleaseFileNameInformation(Expected);
        return;
    }

    Status = FltAttachVolume(Filter, Volume, &InstanceName, &Lower);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = FltAllocateCallbackData(Own, FileObject, &Data);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            ok_eq_pointer(Data->Iopb->TargetInstance, NULL);
            ok_eq_pointer(Data->Iopb->TargetFileObject, NULL);
            Data->Iopb->TargetInstance = Own;
            Data->Iopb->TargetFileObject = FileObject;
            Data->Iopb->MajorFunction = IRP_MJ_QUERY_INFORMATION;

            NameCalls = NameReentered = 0;
            NameLowerStatus = STATUS_PENDING;
            NameFileObject = FileObject;
            Status = FltGetFileNameInformation(Data, FLT_FILE_NAME_OPENED | FLT_FILE_NAME_QUERY_DEFAULT, &Info);
            NameFileObject = NULL;
            ok_eq_hex(Status, STATUS_SUCCESS);
            ok_eq_long(NameCalls, 1L);
            ok_eq_long(NameReentered, 0L);
            ok_eq_hex(NameLowerStatus, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                ok(RtlEqualUnicodeString(&Info->Name, &Expected->Name, TRUE), "%wZ != %wZ\n", &Info->Name,
                   &Expected->Name);
                FltReleaseFileNameInformation(Info);
            }
            FltFreeCallbackData(Data);
        }
        FltObjectDereference(Lower);
        Status = FltDetachVolume(Filter, Volume, &InstanceName);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    FltObjectDereference(Volume);
    FltReleaseFileNameInformation(Expected);
}

static
VOID
TestQueryObject(
    _In_ PFLT_VOLUME Volume,
    _In_ PCWSTR DirectoryName,
    _In_ PCWSTR TailName)
{
    static const FLT_FILE_NAME_OPTIONS Options[] =
    {
        FLT_FILE_NAME_OPENED | FLT_FILE_NAME_QUERY_DEFAULT,
        FLT_FILE_NAME_NORMALIZED | FLT_FILE_NAME_QUERY_DEFAULT,
        FLT_FILE_NAME_OPENED | FLT_FILE_NAME_QUERY_FILESYSTEM_ONLY,
        FLT_FILE_NAME_NORMALIZED | FLT_FILE_NAME_QUERY_FILESYSTEM_ONLY,
    };
    PFLT_FILE_NAME_INFORMATION Info;
    UNICODE_STRING Directory, Tail, VolumeName, End;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT FileObject;
    PFLT_VOLUME OwnVolume = Volume;
    PFLT_INSTANCE Top;
    HANDLE File;
    NTSTATUS Status;
    ULONG Index;

    RtlInitUnicodeString(&Directory, DirectoryName);
    RtlInitUnicodeString(&Tail, TailName);
    InitializeObjectAttributes(&Attributes, &Directory, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, FILE_READ_ATTRIBUTES, &Attributes, &IoStatus, NULL, 0,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN, 0, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(File);
        return;
    }

    if (Volume == NULL)
    {
        Status = FltGetVolumeFromFileObject(Filter, FileObject, &OwnVolume);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    if (NT_SUCCESS(Status))
    {
        Status = FltGetTopInstance(OwnVolume, &Top);
        trace("%S: top instance 0x%lx\n", DirectoryName, Status);
        if (NT_SUCCESS(Status))
            FltObjectDereference(Top);

        RtlInitEmptyUnicodeString(&VolumeName, VolumeNameBuffer, sizeof(VolumeNameBuffer));
        Status = FltGetVolumeName(OwnVolume, &VolumeName, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);

        for (Index = 0; Index < RTL_NUMBER_OF(Options); Index++)
        {
            Info = NULL;
            Status = FltGetFileNameInformationUnsafe(FileObject, NULL, Options[Index], &Info);
            ok(Status == STATUS_SUCCESS, "Options 0x%lx: status 0x%lx\n", Options[Index], Status);
            if (!NT_SUCCESS(Status))
                continue;

            ok_eq_hex(Info->Format, Options[Index] & FLT_VALID_FILE_NAME_FORMATS);
            ok(RtlPrefixUnicodeString(&VolumeName, &Info->Name, TRUE), "%wZ is not on %wZ\n", &Info->Name, &VolumeName);
            ok(RtlEqualUnicodeString(&VolumeName, &Info->Volume, TRUE), "%wZ != %wZ\n", &Info->Volume, &VolumeName);
            ok(Info->Name.Length >= VolumeName.Length + Tail.Length, "Name is %wZ\n", &Info->Name);
            if (Info->Name.Length >= VolumeName.Length + Tail.Length)
            {
                End.Length = End.MaximumLength = Tail.Length;
                End.Buffer = Info->Name.Buffer + (Info->Name.Length - Tail.Length) / sizeof(WCHAR);
                ok(RtlEqualUnicodeString(&End, &Tail, TRUE), "Name is %wZ\n", &Info->Name);
            }
            FltReleaseFileNameInformation(Info);
        }
        if (Volume == NULL)
            FltObjectDereference(OwnVolume);
    }

    ObDereferenceObject(FileObject);
    ZwClose(File);
}

static
VOID
TestQueryWithoutInstance(VOID)
{
    static WCHAR RootBuffer[130];
    UCHAR Buffer[sizeof(FLT_VOLUME_PROPERTIES) + 512];
    PFLT_VOLUME_PROPERTIES Properties = (PFLT_VOLUME_PROPERTIES)Buffer;
    PFLT_VOLUME Volumes[16];
    UNICODE_STRING Root;
    ULONG Count = 0, Index, Returned;
    NTSTATUS Status;

    TestQueryObject(NULL, L"\\SystemRoot\\System32\\drivers", L"\\System32\\drivers");

    Status = FltEnumerateVolumes(Filter, Volumes, RTL_NUMBER_OF(Volumes), &Count);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    for (Index = 0; Index < Count; Index++)
    {
        RtlInitEmptyUnicodeString(&Root, RootBuffer, sizeof(RootBuffer) - 2 * sizeof(WCHAR));
        Status = FltGetVolumeProperties(Volumes[Index], Properties, sizeof(Buffer), &Returned);
        if (NT_SUCCESS(Status) && Properties->DeviceType == FILE_DEVICE_DISK_FILE_SYSTEM &&
            Properties->FileSystemDriverName.Length != 0 &&
            NT_SUCCESS(FltGetVolumeName(Volumes[Index], &Root, NULL)))
        {
            trace("%wZ: %wZ\n", &Root, &Properties->FileSystemDriverName);
            Root.Buffer[Root.Length / sizeof(WCHAR)] = L'\\';
            Root.Buffer[Root.Length / sizeof(WCHAR) + 1] = UNICODE_NULL;
            TestQueryObject(Volumes[Index], RootBuffer, L"\\");
        }
        FltObjectDereference(Volumes[Index]);
    }
}

static
VOID
TestRun(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\SystemRoot\\FltMgrNames.tmp");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT FileObject;
    PFLT_INSTANCE Own;
    HANDLE File;
    NTSTATUS Status;

    KeInitializeSpinLock(&NameActiveLock);
    NameAllReentered = 0;

    Status = WriteInstanceRegistry();
    ok_eq_hex(Status, STATUS_SUCCESS);

    Filter = NULL;
    Status = FltRegisterFilter(TestDriverObject, &Registration, &Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        Filter = NULL;
        return;
    }
    TestQueryWithoutInstance();

    Status = FltStartFiltering(Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);

    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&File, GENERIC_READ | GENERIC_WRITE | DELETE | SYNCHRONIZE, &Attributes, &IoStatus, NULL,
                          FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Own = FindOwnInstance(FileObject);
            if (Own != NULL)
            {
                TestNestedNameQuery(Own, FileObject);
                FltObjectDereference(Own);
            }
            ObDereferenceObject(FileObject);
        }
        ZwClose(File);
    }

    FltUnregisterFilter(Filter);
    Filter = NULL;
    ok_eq_long(NameAllReentered, 0L);
}

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);

    TestDriverObject = DriverObject;
    if (RegistryPath->Length >= sizeof(ServicePath))
        return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;

    *DeviceName = L"FltMgrNames";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    if (Filter != NULL)
    {
        FltUnregisterFilter(Filter);
        Filter = NULL;
    }
}

static
NTSTATUS
TestMessageHandler(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG ControlCode,
    IN PVOID Buffer OPTIONAL,
    IN SIZE_T InLength,
    IN OUT PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    if (ControlCode != IOCTL_FLTNAMES_RUN)
        return STATUS_NOT_SUPPORTED;

    TestRun();
    return STATUS_SUCCESS;
}
