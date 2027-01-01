/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The files of a transaction get their owner whoever the thread acts for, those of a caller only as it may name it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/security.c"
#include "drivers/filesystems/ntfs_new/txf.c"
#include <hostrt.h>

#define SOURCE ((HANDLE)(ULONG_PTR)0x10)
#define TARGET ((HANDLE)(ULONG_PTR)0x20)

static SID System = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_LOCAL_SYSTEM_RID}};
static SID Admins = {SID_REVISION, 1, {SECURITY_NT_AUTHORITY}, {SECURITY_BUILTIN_DOMAIN_RID}};
static SE_EXPORTS Exports;
PSE_EXPORTS SeExports = &Exports;
PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;
static struct _OBJECT_TYPE *FileType;
POBJECT_TYPE *IoFileObjectType = &FileType;

static VolumeContextBlock Vol;
static FileContextBlock File;
static FILE_OBJECT Object;
static DEVICE_OBJECT Device;
static ULONG64 Given[32], Written[32];
static ULONG Handles, Writes, Changes, Resources, Sets;
static LONG References;
static ULONG_PTR CreateResult;
static BOOLEAN IsReadOnly;
static UCHAR Header[0x100];

/* The kernel lets a driver name no other owner than its thread could, unless it is told not to look */
NTSTATUS NTAPI SeSetSecurityDescriptorInfoEx(PVOID Unused, PSECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Changed,
                                             PSECURITY_DESCRIPTOR *Descriptor, ULONG Flags, POOL_TYPE Pool,
                                             PGENERIC_MAPPING Mapping)
{
    SECURITY_DESCRIPTOR Absolute = {SECURITY_DESCRIPTOR_REVISION};
    ULONG Length = sizeof(Given);
    BOOLEAN Flag;

    Sets++;
    if ((*Information & OWNER_SECURITY_INFORMATION) && !(Flags & SEF_AVOID_PRIVILEGE_CHECK))
        return STATUS_INVALID_OWNER;
    HOST_CHECK(NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Changed, &Absolute.Owner, &Flag)));
    *Descriptor = ExAllocatePoolWithTag(PagedPool, Length, 'tseT');
    RtlZeroMemory(*Descriptor, Length);
    return RtlAbsoluteToSelfRelativeSD(&Absolute, *Descriptor, &Length);
}

NTSTATUS NTAPI SeSetSecurityDescriptorInfo(PVOID Unused, PSECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Changed,
                                           PSECURITY_DESCRIPTOR *Descriptor, POOL_TYPE Pool, PGENERIC_MAPPING Mapping)
{
    return SeSetSecurityDescriptorInfoEx(Unused, Information, Changed, Descriptor, 0, Pool, Mapping);
}

NTSTATUS NTAPI ZwSetSecurityObject(HANDLE Handle, SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Sd)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    HOST_CHECK(Handle == TARGET);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &Object;
    Stack->Parameters.SetSecurity.SecurityInformation = Information;
    Stack->Parameters.SetSecurity.SecurityDescriptor = Sd;
    Irp->RequestorMode = KernelMode;
    Status = NtfsFsdSetSecurity(&Device, Irp);
    HOST_CHECK(Irp->IoStatus.Status == Status);
    free(Irp);
    return Status;
}

NTSTATUS NTAPI ZwQuerySecurityObject(HANDLE Handle, SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Sd, ULONG Length,
                                     PULONG Needed)
{
    HOST_CHECK(Handle == SOURCE);
    *Needed = RtlLengthSecurityDescriptor(Given);
    if (Length < *Needed)
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Sd, Given, *Needed);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                                         PVOID *Result, POBJECT_HANDLE_INFORMATION Information)
{
    HOST_CHECK(Handle == TARGET && Mode == KernelMode);
    References++;
    *Result = &Object;
    return STATUS_SUCCESS;
}

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Unused) { return --References; }

NTSTATUS NTAPI IoCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io,
                            PLARGE_INTEGER Size, ULONG FileAttributes, ULONG Share, ULONG Disposition, ULONG Options, PVOID Ea,
                            ULONG EaLength, CREATE_FILE_TYPE Type, PVOID Extra, ULONG Flags)
{
    Handles++;
    *Handle = (Access & FILE_READ_DATA) && !(Options & FILE_DIRECTORY_FILE) ? SOURCE : TARGET;
    Io->Information = CreateResult;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    Handles--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Data, ULONG Length,
                                      FILE_INFORMATION_CLASS Class)
{
    HOST_CHECK(Handle == SOURCE);
    RtlZeroMemory(Data, Length);
    Io->Information = (Class == FileStreamInformation) ? 0 : Length;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Io, PVOID Data, ULONG Length,
                                    FILE_INFORMATION_CLASS Class)
{
    HOST_CHECK(Handle == TARGET);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Callback, PVOID Context, PIO_STATUS_BLOCK Io,
                          PVOID Data, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    HOST_CHECK(Handle == SOURCE);
    return STATUS_END_OF_FILE;
}

PGENERIC_MAPPING NTAPI IoGetFileObjectGenericMapping(VOID) { return NULL; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { }
BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return Resources > 1; }
ULONG NTAPI ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return Resources > 1; }

BOOLEAN NTAPI ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    Resources++;
    return TRUE;
}

VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource) { Resources--; }

NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    HOST_CHECK(VolCB == &Vol && FileCB == &File && Resources == 2);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordReadSecurityDescriptor(PNtfsFileRecord Record, PUCHAR Descriptor, PULONG Length)
{
    *Length = sizeof(Given);
    if (Descriptor == NULL)
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Descriptor, Given, sizeof(Given));
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordSetSecurityDescriptor(PNtfsFileRecord Record, const UCHAR *Descriptor, ULONG Length)
{
    HOST_CHECK(Resources == 2 && Length <= sizeof(Written));
    RtlCopyMemory(Written, Descriptor, Length);
    Writes++;
    return STATUS_SUCCESS;
}

PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Record) { return (PFileRecordHeader)Header; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Volume) { return IsReadOnly; }

VOID NtfsUsnPostChange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONG Reason, PNTFS_USN_LINK Link)
{
    HOST_CHECK(FileCB == &File && Reason == USN_REASON_SECURITY_CHANGE && !Resources);
    Changes++;
}

static VOID Begin(PSID Owner)
{
    SECURITY_DESCRIPTOR Absolute = {SECURITY_DESCRIPTOR_REVISION, 0, 0, Owner, Owner};
    ULONG Length = sizeof(Given);

    HOST_CHECK(NT_SUCCESS(RtlAbsoluteToSelfRelativeSD(&Absolute, Given, &Length)));
    RtlZeroMemory(Written, sizeof(Written));
    Writes = Changes = 0;
}

static VOID Check(const char *What, NTSTATUS Status, NTSTATUS Expected, PSID Owner)
{
    const ULONG Count = NT_SUCCESS(Expected);
    BOOLEAN Flag;
    PSID Named = NULL;

    HOST_CHECK_MSG(Status == Expected, "%s: 0x%x", What, (unsigned)Status);
    HOST_CHECK_MSG(Writes == Count && Changes == Count, "%s: %u written, %u reported", What, (unsigned)Writes,
                   (unsigned)Changes);
    if (Writes)
        HOST_CHECK(NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Written, &Named, &Flag)) && RtlEqualSid(Named, Owner));
    HOST_CHECK(!Resources && !References);
}

int main(void)
{
    const ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    SECURITY_DESCRIPTOR Asked = {SECURITY_DESCRIPTOR_REVISION, 0, 0, &Admins, &Admins};
    UNICODE_STRING From = RTL_CONSTANT_STRING(L"\\from"), To = RTL_CONSTANT_STRING(L"\\to");
    HANDLE Handle;
    NTSTATUS Status;

    Exports.SeLocalSystemSid = &System;
    Exports.SeAliasAdminsSid = &Admins;
    Device.DeviceExtension = &Vol;
    Object.DeviceObject = &Device;
    Object.FsContext = &File;
    Vol.DiskVolume = (PVOID)Header;
    File.FileRec = (PVOID)Header;
    RtlInitUnicodeString(&Vol.TxfDeviceName, L"\\Device\\Volume1");

    /* What a transaction writes to is a copy, owned by whoever owns the file */
    Begin(&Admins);
    Check("copy", NtfsTxfCopyData(&Vol, &From, &To, 0, FALSE), STATUS_SUCCESS, &Admins);
    IsReadOnly = TRUE;
    Begin(&Admins);
    Check("copy, volume closed to writes", NtfsTxfCopyData(&Vol, &From, &To, 0, FALSE), STATUS_MEDIA_WRITE_PROTECTED, NULL);
    IsReadOnly = FALSE;
    HOST_CHECK(!Handles);

    /* The folder of the copies belongs to the system, also when the thread that recovers it belongs to a user */
    CreateResult = FILE_OPENED;
    Begin(&Admins);
    Status = NtfsTxfOpenStaging(&Vol, FALSE, &Handle);
    Check("staging folder", Status, STATUS_SUCCESS, &System);
    HOST_CHECK(Handle == (NT_SUCCESS(Status) ? TARGET : NULL) && Handles == (NT_SUCCESS(Status) ? 1 : 0));

    /* A new one was made with its descriptor */
    CreateResult = FILE_CREATED;
    Handles = 0;
    Begin(&Admins);
    HOST_CHECK(NtfsTxfOpenStaging(&Vol, TRUE, &Handle) == STATUS_SUCCESS && Handle == TARGET && !Writes);

    /* Whoever asks from outside is still looked at */
    Begin(&Admins);
    Check("request", ZwSetSecurityObject(TARGET, OWNER_SECURITY_INFORMATION, &Asked), STATUS_INVALID_OWNER, NULL);
    Begin(&Admins);
    Check("request, group", ZwSetSecurityObject(TARGET, GROUP_SECURITY_INFORMATION, &Asked), STATUS_SUCCESS, &Admins);

    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
