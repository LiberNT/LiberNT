/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Filter Manager volume information query and set test driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <fltkernel.h>

#define NDEBUG
#include <debug.h>

#include "fltmgr_volinfo.h"

#define TEST_TAG 'iVtF'
#define INFO_SIZE 512

static KMT_MESSAGE_HANDLER TestMessageHandler;

static WCHAR ServicePath[260];
static PDRIVER_OBJECT TestDriverObject;
static PFLT_FILTER Filter;
static LONG AttachedCount;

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

    if (VolumeDeviceType != FILE_DEVICE_DISK_FILE_SYSTEM ||
        (VolumeFilesystemType != FLT_FSTYPE_FAT && VolumeFilesystemType != FLT_FSTYPE_NTFS))
    {
        return STATUS_FLT_DO_NOT_ATTACH;
    }

    InterlockedIncrement(&AttachedCount);
    return STATUS_SUCCESS;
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

static CONST FLT_REGISTRATION Registration =
{
    sizeof(FLT_REGISTRATION),
    FLT_REGISTRATION_VERSION,
    0,
    NULL,
    NULL,
    NULL,
    InstanceSetup,
    InstanceQueryTeardown,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL
};

static
NTSTATUS
WriteInstanceRegistry(VOID)
{
    static WCHAR InstanceName[] = L"FltMgrVolInfo Instance";
    static WCHAR Altitude[] = L"370127";
    WCHAR Path[320];
    ULONG Flags = 0;
    NTSTATUS Status;

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances", ServicePath);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE,
                                   Path,
                                   L"DefaultInstance",
                                   REG_SZ,
                                   InstanceName,
                                   sizeof(InstanceName));
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlStringCbPrintfW(Path, sizeof(Path), L"%ls\\Instances\\%ls", ServicePath, InstanceName);
    Status = RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Path);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Altitude", REG_SZ, Altitude, sizeof(Altitude));
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    return RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Path, L"Flags", REG_DWORD, &Flags, sizeof(Flags));
}

static
NTSTATUS
OpenVolume(
    _In_ PFLT_VOLUME Volume,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Iosb;
    ULONG Needed = 0;
    NTSTATUS Status;

    *Handle = NULL;
    Status = FltGetVolumeName(Volume, NULL, &Needed);
    if (Status != STATUS_BUFFER_TOO_SMALL || Needed == 0 || Needed > MAXUSHORT)
    {
        return NT_SUCCESS(Status) ? STATUS_UNSUCCESSFUL : Status;
    }

    Name.Buffer = ExAllocatePoolWithTag(PagedPool, Needed + sizeof(WCHAR), TEST_TAG);
    if (Name.Buffer == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Name.Length = 0;
    Name.MaximumLength = (USHORT)Needed;

    Status = FltGetVolumeName(Volume, &Name, NULL);
    if (NT_SUCCESS(Status))
    {
        Name.MaximumLength += sizeof(WCHAR);
        RtlAppendUnicodeToString(&Name, L"\\");
        InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = ZwCreateFile(Handle,
                              DesiredAccess | SYNCHRONIZE,
                              &ObjectAttributes,
                              &Iosb,
                              NULL,
                              0,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              FILE_OPEN,
                              FILE_SYNCHRONOUS_IO_NONALERT,
                              NULL,
                              0);
        if (!NT_SUCCESS(Status))
        {
            *Handle = NULL;
        }
    }

    ExFreePoolWithTag(Name.Buffer, TEST_TAG);
    return Status;
}

#define CheckIosb(Status, Iosb) CheckIosb_(__FILE__ ":" KMT_STRINGIZE(__LINE__), Status, Iosb)

static
VOID
CheckIosb_(
    _In_ PCSTR FileAndLine,
    _In_ NTSTATUS Status,
    _In_ PIO_STATUS_BLOCK Iosb)
{
    if (NT_ERROR(Status))
    {
        KmtOk(Iosb->Status == (NTSTATUS)0xDEADBEEF && Iosb->Information == (ULONG_PTR)0xDEADBEEF,
              FileAndLine, "Iosb = %lx/%lx written on failure %lx\n", Iosb->Status, (ULONG)Iosb->Information, Status);
    }
    else
    {
        KmtOk(Iosb->Status == Status, FileAndLine, "Iosb.Status = %lx, returned %lx\n", Iosb->Status, Status);
    }
}

static
VOID
ResetIosb(
    _Out_ PIO_STATUS_BLOCK Iosb)
{
    Iosb->Status = (NTSTATUS)0xDEADBEEF;
    Iosb->Information = (ULONG_PTR)0xDEADBEEF;
}

static
VOID
QueryBoth(
    _In_ PFLT_INSTANCE Instance,
    _In_ HANDLE Volume,
    _In_ FS_INFORMATION_CLASS Class,
    _In_ ULONG Length,
    _Out_writes_bytes_(INFO_SIZE) PUCHAR Flt,
    _Out_writes_bytes_(INFO_SIZE) PUCHAR Ref,
    _Out_ PIO_STATUS_BLOCK FltIosb,
    _Out_ PIO_STATUS_BLOCK RefIosb,
    _Out_ PNTSTATUS FltStatus,
    _Out_ PNTSTATUS RefStatus)
{
    RtlFillMemory(Flt, INFO_SIZE, 0x55);
    RtlFillMemory(Ref, INFO_SIZE, 0x55);
    FltIosb->Status = (NTSTATUS)0xDEADBEEF;
    FltIosb->Information = (ULONG_PTR)0xDEADBEEF;
    RefIosb->Status = (NTSTATUS)0xDEADBEEF;
    RefIosb->Information = (ULONG_PTR)0xDEADBEEF;

    *FltStatus = FltQueryVolumeInformation(Instance, FltIosb, Flt, Length, Class);
    *RefStatus = ZwQueryVolumeInformationFile(Volume, RefIosb, Ref, Length, Class);
}

static
VOID
TestQueryClasses(
    _In_ PFLT_INSTANCE Instance,
    _In_ HANDLE Volume,
    _In_ PUCHAR Flt,
    _In_ PUCHAR Ref,
    _In_ PCSTR Fs)
{
    IO_STATUS_BLOCK FltIosb, RefIosb;
    NTSTATUS FltStatus, RefStatus;
    PFILE_FS_VOLUME_INFORMATION FltVol = (PFILE_FS_VOLUME_INFORMATION)Flt, RefVol = (PFILE_FS_VOLUME_INFORMATION)Ref;
    PFILE_FS_SIZE_INFORMATION FltSize = (PFILE_FS_SIZE_INFORMATION)Flt, RefSize = (PFILE_FS_SIZE_INFORMATION)Ref;
    PFILE_FS_FULL_SIZE_INFORMATION FltFull = (PFILE_FS_FULL_SIZE_INFORMATION)Flt, RefFull = (PFILE_FS_FULL_SIZE_INFORMATION)Ref;
    PFILE_FS_ATTRIBUTE_INFORMATION FltAttr = (PFILE_FS_ATTRIBUTE_INFORMATION)Flt, RefAttr = (PFILE_FS_ATTRIBUTE_INFORMATION)Ref;
    PFILE_FS_DEVICE_INFORMATION FltDev = (PFILE_FS_DEVICE_INFORMATION)Flt, RefDev = (PFILE_FS_DEVICE_INFORMATION)Ref;

    QueryBoth(Instance, Volume, FileFsVolumeInformation, INFO_SIZE, Flt, Ref, &FltIosb, &RefIosb, &FltStatus, &RefStatus);
    trace("%s Volume: %lx/%lx/%lu ref %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information, RefStatus, RefIosb.Status, (ULONG)RefIosb.Information);
    ok_eq_hex(FltStatus, STATUS_SUCCESS);
    CheckIosb(FltStatus, &FltIosb);
    ok_eq_hex(RefStatus, STATUS_SUCCESS);
    if (NT_SUCCESS(FltStatus) && NT_SUCCESS(RefStatus))
    {
        ok_eq_ulongptr(FltIosb.Information, RefIosb.Information);
        ok_eq_ulongptr(FltIosb.Information, (ULONG_PTR)FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel) + RefVol->VolumeLabelLength);
        ok_eq_ulong(FltVol->VolumeSerialNumber, RefVol->VolumeSerialNumber);
        ok_eq_ulong(FltVol->VolumeLabelLength, RefVol->VolumeLabelLength);
        ok(RtlEqualMemory(FltVol->VolumeLabel, RefVol->VolumeLabel, min(RefVol->VolumeLabelLength, INFO_SIZE - FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel))),
           "Volume label differs\n");
        ok_eq_longlong(FltVol->VolumeCreationTime.QuadPart, RefVol->VolumeCreationTime.QuadPart);
    }

    QueryBoth(Instance, Volume, FileFsSizeInformation, INFO_SIZE, Flt, Ref, &FltIosb, &RefIosb, &FltStatus, &RefStatus);
    trace("%s Size: %lx/%lx/%lu ref %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information, RefStatus, RefIosb.Status, (ULONG)RefIosb.Information);
    ok_eq_hex(FltStatus, STATUS_SUCCESS);
    CheckIosb(FltStatus, &FltIosb);
    if (NT_SUCCESS(FltStatus) && NT_SUCCESS(RefStatus))
    {
        ok_eq_ulongptr(FltIosb.Information, (ULONG_PTR)sizeof(FILE_FS_SIZE_INFORMATION));
        ok_eq_longlong(FltSize->TotalAllocationUnits.QuadPart, RefSize->TotalAllocationUnits.QuadPart);
        ok_eq_ulong(FltSize->SectorsPerAllocationUnit, RefSize->SectorsPerAllocationUnit);
        ok_eq_ulong(FltSize->BytesPerSector, RefSize->BytesPerSector);
        ok_eq_ulong(Flt[sizeof(FILE_FS_SIZE_INFORMATION)], 0x55UL);
    }

    QueryBoth(Instance, Volume, FileFsFullSizeInformation, INFO_SIZE, Flt, Ref, &FltIosb, &RefIosb, &FltStatus, &RefStatus);
    trace("%s FullSize: %lx/%lx/%lu ref %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information, RefStatus, RefIosb.Status, (ULONG)RefIosb.Information);
    ok_eq_hex(FltStatus, STATUS_SUCCESS);
    CheckIosb(FltStatus, &FltIosb);
    if (NT_SUCCESS(FltStatus) && NT_SUCCESS(RefStatus))
    {
        ok_eq_ulongptr(FltIosb.Information, (ULONG_PTR)sizeof(FILE_FS_FULL_SIZE_INFORMATION));
        ok_eq_longlong(FltFull->TotalAllocationUnits.QuadPart, RefFull->TotalAllocationUnits.QuadPart);
        ok_eq_ulong(FltFull->SectorsPerAllocationUnit, RefFull->SectorsPerAllocationUnit);
        ok_eq_ulong(FltFull->BytesPerSector, RefFull->BytesPerSector);
    }

    QueryBoth(Instance, Volume, FileFsAttributeInformation, INFO_SIZE, Flt, Ref, &FltIosb, &RefIosb, &FltStatus, &RefStatus);
    trace("%s Attribute: %lx/%lx/%lu ref %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information, RefStatus, RefIosb.Status, (ULONG)RefIosb.Information);
    ok_eq_hex(FltStatus, STATUS_SUCCESS);
    CheckIosb(FltStatus, &FltIosb);
    if (NT_SUCCESS(FltStatus) && NT_SUCCESS(RefStatus))
    {
        ok_eq_ulongptr(FltIosb.Information, RefIosb.Information);
        ok_eq_hex(FltAttr->FileSystemAttributes, RefAttr->FileSystemAttributes);
        ok_eq_long(FltAttr->MaximumComponentNameLength, RefAttr->MaximumComponentNameLength);
        ok_eq_ulong(FltAttr->FileSystemNameLength, RefAttr->FileSystemNameLength);
        ok(RtlEqualMemory(FltAttr->FileSystemName, RefAttr->FileSystemName, min(RefAttr->FileSystemNameLength, 64)),
           "File system name differs\n");
    }

    QueryBoth(Instance, Volume, FileFsDeviceInformation, INFO_SIZE, Flt, Ref, &FltIosb, &RefIosb, &FltStatus, &RefStatus);
    trace("%s Device: %lx/%lx/%lu ref %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information, RefStatus, RefIosb.Status, (ULONG)RefIosb.Information);
    ok_eq_hex(FltStatus, STATUS_SUCCESS);
    CheckIosb(FltStatus, &FltIosb);
    if (NT_SUCCESS(FltStatus) && NT_SUCCESS(RefStatus))
    {
        ok_eq_ulongptr(FltIosb.Information, (ULONG_PTR)sizeof(FILE_FS_DEVICE_INFORMATION));
        ok_eq_ulong(FltDev->DeviceType, RefDev->DeviceType);
        ok_eq_hex(FltDev->Characteristics, RefDev->Characteristics);
    }
}

static
VOID
TestQueryEdges(
    _In_ PFLT_INSTANCE Instance,
    _In_ PUCHAR Flt,
    _In_ BOOLEAN IsFat,
    _In_ PCSTR Fs)
{
    IO_STATUS_BLOCK FltIosb;
    NTSTATUS FltStatus;
    PFILE_FS_ATTRIBUTE_INFORMATION FltAttr = (PFILE_FS_ATTRIBUTE_INFORMATION)Flt;
    ULONG Short = FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName) + sizeof(WCHAR);

    RtlFillMemory(Flt, INFO_SIZE, 0x55);
    ResetIosb(&FltIosb);
    FltStatus = FltQueryVolumeInformation(Instance, &FltIosb, Flt, Short, FileFsAttributeInformation);
    trace("%s AttributeShort: %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information);
    ok_eq_hex(FltStatus, STATUS_BUFFER_OVERFLOW);
    CheckIosb(FltStatus, &FltIosb);
    ok_eq_ulongptr(FltIosb.Information, (ULONG_PTR)Short);
    ok(FltAttr->FileSystemNameLength != 0x55555555, "FileSystemNameLength not written\n");
    ok_eq_ulong(Flt[Short], 0x55UL);

    RtlFillMemory(Flt, INFO_SIZE, 0x55);
    ResetIosb(&FltIosb);
    FltStatus = FltQueryVolumeInformation(Instance, &FltIosb, Flt, sizeof(FILE_FS_SIZE_INFORMATION) - 1, FileFsSizeInformation);
    trace("%s SizeShort: %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information);
    CheckIosb(FltStatus, &FltIosb);
    if (IsFat)
    {
        ok_eq_hex(FltStatus, STATUS_SUCCESS);
        ok_eq_ulongptr(FltIosb.Information, (ULONG_PTR)sizeof(FILE_FS_SIZE_INFORMATION));
    }

    RtlFillMemory(Flt, INFO_SIZE, 0x55);
    ResetIosb(&FltIosb);
    FltStatus = FltQueryVolumeInformation(Instance, &FltIosb, Flt, 0, FileFsSizeInformation);
    trace("%s SizeZero: %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information);
    CheckIosb(FltStatus, &FltIosb);
    if (IsFat)
    {
        ok_eq_hex(FltStatus, STATUS_SUCCESS);
        ok_eq_ulongptr(FltIosb.Information, (ULONG_PTR)sizeof(FILE_FS_SIZE_INFORMATION));
    }

    RtlFillMemory(Flt, INFO_SIZE, 0x55);
    ResetIosb(&FltIosb);
    FltStatus = FltQueryVolumeInformation(Instance, &FltIosb, Flt, INFO_SIZE, FileFsMaximumInformation);
    trace("%s MaxClass: %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information);
    ok_eq_hex(FltStatus, STATUS_INVALID_PARAMETER);
    CheckIosb(FltStatus, &FltIosb);
    ok_eq_ulong(Flt[0], 0x55UL);

    RtlFillMemory(Flt, INFO_SIZE, 0x55);
    ResetIosb(&FltIosb);
    FltStatus = FltQueryVolumeInformation(Instance, &FltIosb, Flt, INFO_SIZE, (FS_INFORMATION_CLASS)0);
    trace("%s ZeroClass: %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information);
    ok_eq_hex(FltStatus, STATUS_INVALID_PARAMETER);
    CheckIosb(FltStatus, &FltIosb);
    ok_eq_ulong(Flt[0], 0x55UL);
}

static
VOID
TestSet(
    _In_ PFLT_INSTANCE Instance,
    _In_ HANDLE Volume,
    _In_ PUCHAR Flt,
    _In_ PUCHAR Ref,
    _In_ BOOLEAN IsFat,
    _In_ PCSTR Fs)
{
    IO_STATUS_BLOCK FltIosb, RefIosb;
    NTSTATUS FltStatus, RefStatus;
    PFILE_FS_VOLUME_INFORMATION RefVol = (PFILE_FS_VOLUME_INFORMATION)Ref, AfterVol = (PFILE_FS_VOLUME_INFORMATION)Flt;
    PFILE_FS_LABEL_INFORMATION Label = (PFILE_FS_LABEL_INFORMATION)Flt;
    ULONG LabelLength, Index;
    UCHAR Saved[INFO_SIZE];

    ResetIosb(&RefIosb);
    RefStatus = ZwQueryVolumeInformationFile(Volume, &RefIosb, Ref, INFO_SIZE, FileFsVolumeInformation);
    ok_eq_hex(RefStatus, STATUS_SUCCESS);
    if (!NT_SUCCESS(RefStatus))
    {
        return;
    }
    LabelLength = min(RefVol->VolumeLabelLength, INFO_SIZE - FIELD_OFFSET(FILE_FS_LABEL_INFORMATION, VolumeLabel));
    RtlCopyMemory(Saved, RefVol->VolumeLabel, LabelLength);

    RtlZeroMemory(Flt, INFO_SIZE);
    Label->VolumeLabelLength = LabelLength;
    RtlCopyMemory(Label->VolumeLabel, Saved, LabelLength);
    ResetIosb(&FltIosb);
    FltStatus = FltSetVolumeInformation(Instance, &FltIosb, Label, FIELD_OFFSET(FILE_FS_LABEL_INFORMATION, VolumeLabel) + LabelLength, FileFsLabelInformation);
    trace("%s SetLabel: %lx/%lx/%lu len %lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information, LabelLength);
    ok_eq_hex(FltStatus, STATUS_SUCCESS);
    CheckIosb(FltStatus, &FltIosb);
    ok_eq_ulongptr(FltIosb.Information, (ULONG_PTR)0);

    RtlFillMemory(Flt, INFO_SIZE, 0x55);
    ResetIosb(&RefIosb);
    RefStatus = ZwQueryVolumeInformationFile(Volume, &RefIosb, Flt, INFO_SIZE, FileFsVolumeInformation);
    ok_eq_hex(RefStatus, STATUS_SUCCESS);
    if (NT_SUCCESS(RefStatus))
    {
        ok_eq_ulong(AfterVol->VolumeLabelLength, LabelLength);
        ok(RtlEqualMemory(AfterVol->VolumeLabel, Saved, LabelLength), "Volume label changed\n");
    }

    RtlZeroMemory(Flt, INFO_SIZE);
    Label->VolumeLabelLength = 40 * sizeof(WCHAR);
    for (Index = 0; Index < 40; Index++)
    {
        Label->VolumeLabel[Index] = (Index == 1) ? L'*' : L'A';
    }
    ResetIosb(&FltIosb);
    FltStatus = FltSetVolumeInformation(Instance, &FltIosb, Label, FIELD_OFFSET(FILE_FS_LABEL_INFORMATION, VolumeLabel) + 40 * sizeof(WCHAR), FileFsLabelInformation);
    trace("%s SetBadLabel: %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information);
    ok(NT_ERROR(FltStatus), "Invalid label accepted: %lx\n", FltStatus);
    CheckIosb(FltStatus, &FltIosb);
    if (IsFat)
    {
        ok_eq_hex(FltStatus, STATUS_INVALID_VOLUME_LABEL);
    }
    if (NT_SUCCESS(FltStatus))
    {
        RtlZeroMemory(Flt, INFO_SIZE);
        Label->VolumeLabelLength = LabelLength;
        RtlCopyMemory(Label->VolumeLabel, Saved, LabelLength);
        FltStatus = FltSetVolumeInformation(Instance, &FltIosb, Label, FIELD_OFFSET(FILE_FS_LABEL_INFORMATION, VolumeLabel) + LabelLength, FileFsLabelInformation);
        ok_eq_hex(FltStatus, STATUS_SUCCESS);
    }

    RtlZeroMemory(Flt, INFO_SIZE);
    ResetIosb(&FltIosb);
    FltStatus = FltSetVolumeInformation(Instance, &FltIosb, Flt, INFO_SIZE, FileFsMaximumInformation);
    trace("%s SetMaxClass: %lx/%lx/%lu\n", Fs, FltStatus, FltIosb.Status, (ULONG)FltIosb.Information);
    ok_eq_hex(FltStatus, STATUS_INVALID_PARAMETER);
    CheckIosb(FltStatus, &FltIosb);
}

static
VOID
TestSweep(
    _In_ PFLT_INSTANCE Instance,
    _In_ PUCHAR Flt,
    _In_ BOOLEAN IsFat,
    _In_ PCSTR Fs)
{
    static CONST BOOLEAN FatQueries[FileFsMaximumInformation + 2] =
    {
        FALSE, TRUE, FALSE, TRUE, TRUE, TRUE, FALSE, TRUE, FALSE, FALSE,
        FALSE, TRUE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE
    };
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;
    ULONG Class;

    for (Class = 0; Class <= FileFsMaximumInformation + 1; Class++)
    {
        RtlFillMemory(Flt, INFO_SIZE, 0x55);
        ResetIosb(&Iosb);
        Status = FltQueryVolumeInformation(Instance, &Iosb, Flt, INFO_SIZE, (FS_INFORMATION_CLASS)Class);
        trace("%s SweepQuery %lu: %lx/%lx/%lu\n", Fs, Class, Status, Iosb.Status, (ULONG)Iosb.Information);
        CheckIosb(Status, &Iosb);
        if (Class == 0 || Class >= FileFsMaximumInformation)
        {
            ok(Status == STATUS_INVALID_PARAMETER, "Query class %lu: %lx\n", Class, Status);
        }
        else if (IsFat)
        {
            ok(Status == (FatQueries[Class] ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER), "Query class %lu: %lx\n", Class, Status);
        }

        if (Class == FileFsLabelInformation || Class == FileFsControlInformation ||
            Class == FileFsObjectIdInformation || Class == FileFsVolumeFlagsInformation)
        {
            continue;
        }

        RtlZeroMemory(Flt, INFO_SIZE);
        ResetIosb(&Iosb);
        Status = FltSetVolumeInformation(Instance, &Iosb, Flt, INFO_SIZE, (FS_INFORMATION_CLASS)Class);
        trace("%s SweepSet %lu: %lx/%lx/%lu\n", Fs, Class, Status, Iosb.Status, (ULONG)Iosb.Information);
        ok(Status == STATUS_INVALID_PARAMETER, "Set class %lu: %lx\n", Class, Status);
        CheckIosb(Status, &Iosb);
    }
}

#define OPEN_FLAGS (FO_VOLUME_OPEN | FO_NO_INTERMEDIATE_BUFFERING | FO_DIRECT_DEVICE_OPEN | FO_SYNCHRONOUS_IO)

static
VOID
TestOpenFlags_(
    _In_ PFLT_VOLUME Volume,
    _In_ PCSTR Fs,
    _In_ PCWSTR Suffix,
    _In_ ACCESS_MASK Access,
    _In_ ULONG Options,
    _In_ ULONG Expected,
    _In_ PCSTR FileAndLine)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Iosb;
    PFILE_OBJECT FileObject;
    HANDLE Handle;
    ULONG Needed = 0;
    NTSTATUS Status;

    Status = FltGetVolumeName(Volume, NULL, &Needed);
    KmtOk(Status == STATUS_BUFFER_TOO_SMALL && Needed != 0, FileAndLine, "%s: volume name size %lx, %lu\n", Fs, Status, Needed);
    if (Needed == 0 || Needed > MAXUSHORT - 16)
        return;
    Name.Buffer = ExAllocatePoolWithTag(PagedPool, Needed + 16, TEST_TAG);
    if (Name.Buffer == NULL)
        return;
    Name.Length = 0;
    Name.MaximumLength = (USHORT)(Needed + 16);
    Status = FltGetVolumeName(Volume, &Name, NULL);
    if (NT_SUCCESS(Status))
        Status = RtlAppendUnicodeToString(&Name, Suffix);
    KmtOk(NT_SUCCESS(Status), FileAndLine, "%s: volume name %lx\n", Fs, Status);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = ZwCreateFile(&Handle, Access, &ObjectAttributes, &Iosb, NULL, 0,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN, Options, NULL, 0);
        KmtOk(Status == STATUS_SUCCESS, FileAndLine, "%s: open %lx\n", Fs, Status);
        if (NT_SUCCESS(Status))
        {
            Status = ObReferenceObjectByHandle(Handle, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
            KmtOk(Status == STATUS_SUCCESS, FileAndLine, "%s: reference %lx\n", Fs, Status);
            if (NT_SUCCESS(Status))
            {
                KmtOk((FileObject->Flags & OPEN_FLAGS) == Expected, FileAndLine, "%s: file object flags %lx, expected %lx of %lx\n",
                      Fs, FileObject->Flags, Expected, OPEN_FLAGS);
                ObDereferenceObject(FileObject);
            }
            ZwClose(Handle);
        }
    }
    ExFreePoolWithTag(Name.Buffer, TEST_TAG);
}
#define TestOpenFlags(Volume, Fs, Suffix, Access, Options, Expected) \
    TestOpenFlags_(Volume, Fs, Suffix, Access, Options, Expected, __FILE__ ":" KMT_STRINGIZE(__LINE__))

static
VOID
TestVolumeOpenFlags(
    _In_ PFLT_VOLUME Volume,
    _In_ PCSTR Fs)
{
    TestOpenFlags(Volume, Fs, L"", FILE_READ_DATA | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT,
                  FO_VOLUME_OPEN | FO_NO_INTERMEDIATE_BUFFERING | FO_SYNCHRONOUS_IO);
    TestOpenFlags(Volume, Fs, L"", FILE_READ_DATA | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NO_INTERMEDIATE_BUFFERING,
                  FO_VOLUME_OPEN | FO_NO_INTERMEDIATE_BUFFERING | FO_SYNCHRONOUS_IO);
    TestOpenFlags(Volume, Fs, L"", FILE_READ_DATA, 0, FO_VOLUME_OPEN | FO_NO_INTERMEDIATE_BUFFERING);
    TestOpenFlags(Volume, Fs, L"", FILE_READ_ATTRIBUTES | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT,
                  FO_DIRECT_DEVICE_OPEN | FO_SYNCHRONOUS_IO);
    TestOpenFlags(Volume, Fs, L"", FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT,
                  FO_VOLUME_OPEN | FO_NO_INTERMEDIATE_BUFFERING | FO_SYNCHRONOUS_IO);
    TestOpenFlags(Volume, Fs, L"\\", FILE_READ_DATA | SYNCHRONIZE, FILE_SYNCHRONOUS_IO_NONALERT, FO_SYNCHRONOUS_IO);
}

static
VOID
TestOpenVolume(
    _In_ PFLT_INSTANCE Instance,
    _In_ PCSTR Fs)
{
    struct
    {
        FILE_FS_ATTRIBUTE_INFORMATION Info;
        WCHAR Name[16];
    } Attributes;
    PUBLIC_OBJECT_BASIC_INFORMATION Basic;
    FILE_FS_DEVICE_INFORMATION Device;
    IO_STATUS_BLOCK Iosb;
    PFILE_OBJECT FileObject = NULL;
    PFILE_OBJECT Referenced;
    ANSI_STRING FsAnsi;
    UNICODE_STRING FsName, Name;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    Status = FltOpenVolume(Instance, &Handle, &FileObject);
    ok(Status == STATUS_SUCCESS, "%s: FltOpenVolume returned %lx\n", Fs, Status);
    if (!NT_SUCCESS(Status))
    {
        return;
    }
    ok(ObIsKernelHandle(Handle), "%s: handle %p is not a kernel handle\n", Fs, Handle);
    ok(FileObject != NULL, "%s: no file object\n", Fs);

    Status = ObReferenceObjectByHandle(Handle, 0, *IoFileObjectType, KernelMode, (PVOID *)&Referenced, NULL);
    ok(Status == STATUS_SUCCESS, "%s: handle reference returned %lx\n", Fs, Status);
    if (NT_SUCCESS(Status))
    {
        ok(Referenced == FileObject, "%s: handle names %p, not %p\n", Fs, Referenced, FileObject);
        ObDereferenceObject(Referenced);
    }

    Status = ZwQueryObject(Handle, ObjectBasicInformation, &Basic, sizeof(Basic), NULL);
    ok(Status == STATUS_SUCCESS, "%s: ZwQueryObject returned %lx\n", Fs, Status);
    if (NT_SUCCESS(Status))
    {
        ok(Basic.GrantedAccess == (SYNCHRONIZE | FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES),
           "%s: granted access %lx\n", Fs, Basic.GrantedAccess);
    }

    if (FileObject != NULL)
    {
        ok((FileObject->Flags & OPEN_FLAGS) == (FO_VOLUME_OPEN | FO_NO_INTERMEDIATE_BUFFERING | FO_SYNCHRONOUS_IO),
           "%s: file object flags %lx\n", Fs, FileObject->Flags);
        ok(FileObject->FileName.Length == 0, "%s: file name length %u\n", Fs, FileObject->FileName.Length);
        ok(FileObject->Vpb != NULL && FileObject->Vpb->DeviceObject != NULL, "%s: no mounted VPB\n", Fs);
    }

    Status = ZwQueryVolumeInformationFile(Handle, &Iosb, &Attributes, sizeof(Attributes), FileFsAttributeInformation);
    ok(Status == STATUS_SUCCESS, "%s: FileFsAttributeInformation returned %lx\n", Fs, Status);
    if (NT_SUCCESS(Status))
    {
        RtlInitAnsiString(&FsAnsi, Fs);
        Status = RtlAnsiStringToUnicodeString(&FsName, &FsAnsi, TRUE);
        if (NT_SUCCESS(Status))
        {
            Name.Buffer = Attributes.Info.FileSystemName;
            Name.Length = Name.MaximumLength = (USHORT)min(Attributes.Info.FileSystemNameLength, sizeof(Attributes.Name) + sizeof(WCHAR));
            ok(RtlPrefixUnicodeString(&FsName, &Name, FALSE), "%s: file system %wZ\n", Fs, &Name);
            RtlFreeUnicodeString(&FsName);
        }
    }

    if (FileObject != NULL)
    {
        Status = FltQueryVolumeInformationFile(Instance, FileObject, &Device, sizeof(Device), FileFsDeviceInformation, NULL);
        ok(Status == STATUS_SUCCESS, "%s: FltQueryVolumeInformationFile returned %lx\n", Fs, Status);
        if (NT_SUCCESS(Status))
        {
            ok(Device.DeviceType == FILE_DEVICE_DISK, "%s: device type %lx\n", Fs, Device.DeviceType);
        }
        ObDereferenceObject(FileObject);
    }
    FltClose(Handle);

    Handle = NULL;
    Status = FltOpenVolume(Instance, &Handle, NULL);
    ok(Status == STATUS_SUCCESS, "%s: FltOpenVolume without a file object returned %lx\n", Fs, Status);
    ok(Handle != NULL, "%s: no handle\n", Fs);
    if (NT_SUCCESS(Status))
    {
        FltClose(Handle);
    }
}

static
VOID
TestInstance(
    _In_ PFLT_INSTANCE Instance,
    _Inout_ PULONG Fat,
    _Inout_ PULONG Ntfs)
{
    PFLT_VOLUME Volume;
    FLT_FILESYSTEM_TYPE Type;
    HANDLE Handle;
    PUCHAR Flt, Ref;
    PCSTR Fs;
    NTSTATUS Status;

    Status = FltGetVolumeFromInstance(Instance, &Volume);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        return;
    }

    Status = FltGetFileSystemType(Instance, &Type);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && (Type == FLT_FSTYPE_FAT || Type == FLT_FSTYPE_NTFS) &&
        ((Type == FLT_FSTYPE_FAT) ? (*Fat)++ : (*Ntfs)++) == 0)
    {
        Fs = (Type == FLT_FSTYPE_FAT) ? "FAT" : "NTFS";
        Status = OpenVolume(Volume, FILE_READ_ATTRIBUTES, &Handle);
        if (!NT_SUCCESS(Status))
        {
            WCHAR NameBuffer[128];
            UNICODE_STRING Name;
            NTSTATUS NameStatus;

            RtlInitEmptyUnicodeString(&Name, NameBuffer, sizeof(NameBuffer));
            NameStatus = FltGetVolumeName(Volume, &Name, NULL);
            if (!NT_SUCCESS(NameStatus))
                RtlInitUnicodeString(&Name, L"?");
            ok(FALSE, "%s: opening the root of %wZ (name status %lx) returned %lx\n", Fs, &Name, NameStatus, Status);
        }
        Flt = ExAllocatePoolWithTag(NonPagedPool, INFO_SIZE * 2, TEST_TAG);
        ok(Flt != NULL, "Out of memory\n");
        if (NT_SUCCESS(Status) && Flt != NULL)
        {
            Ref = Flt + INFO_SIZE;
            TestQueryClasses(Instance, Handle, Flt, Ref, Fs);
            TestQueryEdges(Instance, Flt, Type == FLT_FSTYPE_FAT, Fs);
            TestSet(Instance, Handle, Flt, Ref, Type == FLT_FSTYPE_FAT, Fs);
            TestSweep(Instance, Flt, Type == FLT_FSTYPE_FAT, Fs);
            TestOpenVolume(Instance, Fs);
            TestVolumeOpenFlags(Volume, Fs);
        }
        if (Flt != NULL)
        {
            ExFreePoolWithTag(Flt, TEST_TAG);
        }
        if (Handle != NULL)
        {
            ZwClose(Handle);
        }
    }

    FltObjectDereference(Volume);
}

static
VOID
TestRun(VOID)
{
    PFLT_INSTANCE Instances[32];
    ULONG Count = 0, Index, Fat = 0, Ntfs = 0;
    NTSTATUS Status;

    Status = WriteInstanceRegistry();
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = FltRegisterFilter(TestDriverObject, &Registration, &Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        Filter = NULL;
        return;
    }

    Status = FltStartFiltering(Filter);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = FltEnumerateInstances(NULL, Filter, Instances, RTL_NUMBER_OF(Instances), &Count);
    ok_eq_hex(Status, STATUS_SUCCESS);
    trace("Attached to %ld volumes, %lu instances\n", AttachedCount, Count);
    ok(Count >= 1, "No instances\n");
    for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
    {
        TestInstance(Instances[Index], &Fat, &Ntfs);
        FltObjectDereference(Instances[Index]);
    }
    trace("Tested %lu FAT and %lu NTFS volumes\n", Fat, Ntfs);
    ok(Fat >= 1, "No FAT volume\n");

    FltUnregisterFilter(Filter);
    Filter = NULL;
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
    {
        return STATUS_NAME_TOO_LONG;
    }
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;

    *DeviceName = L"FltMgrVolInfo";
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

    if (ControlCode != IOCTL_FLTVOLINFO_RUN)
    {
        return STATUS_NOT_SUPPORTED;
    }

    TestRun();
    return STATUS_SUCCESS;
}
