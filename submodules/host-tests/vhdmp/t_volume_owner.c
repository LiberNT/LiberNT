/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An attached disk gets the rights and the label of its descriptor, whoever that names as owner, or is not attached
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/vhdmp/vhdmp.h"
#include "drivers/storage/vhdmp/vhdmp.c"
#include <hostrt.h>

#define DISK_NUMBER 7
#define PARTS (DACL_SECURITY_INFORMATION | LABEL_SECURITY_INFORMATION)

static SID Other = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};
static SE_EXPORTS Exports = {.SeAliasAdminsSid = &Other, .SeLocalSystemSid = &Other, .SeWorldSid = &Other, .SeRestrictedSid = &Other, .SeInteractiveSid = &Other};
PSE_EXPORTS SeExports = &Exports;
static POBJECT_TYPE Type;
POBJECT_TYPE *PsThreadType = &Type, *IoFileObjectType = &Type;
static DEVICE_OBJECT Volume;
static PDEVICE_OBJECT Target = &Volume;
static SECURITY_INFORMATION Applied;
static ACCESS_MASK Opened, Policy;
static ULONG Handles, Calls, Aces;
static BOOLEAN HasDacl;
static NTSTATUS Answer, FileAnswer;
static ACL Dacl = {ACL_REVISION, 0, sizeof(ACL), 0, 0};
static union { ACL Acl; struct { ACL Header; SYSTEM_MANDATORY_LABEL_ACE Ace; }; UCHAR Size[64]; } Label;

/* The kernel lets a driver name no other owner than its thread could */
static NTSTATUS Apply(SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Sd)
{
    BOOLEAN Present = FALSE, Defaulted;
    PSYSTEM_MANDATORY_LABEL_ACE Ace;
    PACL Given = NULL;

    Calls++;
    if (Information & OWNER_SECURITY_INFORMATION)
        return STATUS_INVALID_OWNER;
    HOST_CHECK(NT_SUCCESS(RtlGetDaclSecurityDescriptor(Sd, &Present, &Given, &Defaulted)));
    HasDacl = Present && Given != NULL;
    Aces = HasDacl ? Given->AceCount : 0;
    HOST_CHECK(NT_SUCCESS(RtlGetSaclSecurityDescriptor(Sd, &Present, &Given, &Defaulted)));
    Policy = (Present && Given && NT_SUCCESS(RtlGetAce(Given, 0, (PVOID *)&Ace))) ? Ace->Mask : 0;
    if (NT_SUCCESS(Answer)) Applied |= Information;
    return Answer;
}

NTSTATUS NTAPI ObSetSecurityObjectByPointer(PVOID Object, SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Sd)
{
    HOST_CHECK(Object == Target);
    return Apply(Information, Sd);
}

NTSTATUS NTAPI ZwSetSecurityObject(HANDLE Handle, SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Sd)
{
    HOST_CHECK(Handle == &Volume);
    HOST_CHECK(!(Information & DACL_SECURITY_INFORMATION) || (Opened & WRITE_DAC));
    return Apply(Information, Sd);
}

NTSTATUS NTAPI ObOpenObjectByPointer(PVOID Object, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Access,
                                     POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PHANDLE Handle)
{
    HOST_CHECK(Object && (Attributes & OBJ_KERNEL_HANDLE) && Mode == KernelMode);
    Opened = Access;
    Handles++;
    *Handle = &Volume;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io,
                          ULONG Share, ULONG Options)
{
    return ObOpenObjectByPointer(&Volume, Attributes->Attributes, NULL, Access, NULL, KernelMode, Handle);
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    Handles--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING Name, ACCESS_MASK Access, PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    static FILE_OBJECT Object;

    Object.DeviceObject = &Volume;
    *File = &Object;
    *Device = &Volume;
    return STATUS_SUCCESS;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID In, ULONG InLength, PVOID Out,
                                         ULONG OutLength, BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK Io)
{
    PVOLUME_DISK_EXTENTS Extents = Out;

    HOST_CHECK(Code == IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS && OutLength >= sizeof(*Extents));
    Extents->NumberOfDiskExtents = 1;
    Extents->Extents[0].DiskNumber = DISK_NUMBER;
    return HostAllocateIrp(2);
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    free(Irp);
    return STATUS_SUCCESS;
}

VOID NTAPI CHECK_PAGED_CODE_RTL(char *File, int Line) { }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return 1; }
VOID NTAPI IoFreeWorkItem(PIO_WORKITEM Item) { }

/* The image file gives everyone something */
NTSTATUS NTAPI ZwQuerySecurityObject(HANDLE Handle, SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Sd, ULONG Length, PULONG Needed)
{
    struct { ACL Acl; ULONG Aces[16]; } File;
    SECURITY_DESCRIPTOR Absolute;

    HOST_CHECK(Information == DACL_SECURITY_INFORMATION);
    if (!NT_SUCCESS(FileAnswer)) return FileAnswer;
    RtlCreateSecurityDescriptor(&Absolute, SECURITY_DESCRIPTOR_REVISION);
    RtlCreateAcl(&File.Acl, sizeof(File), ACL_REVISION);
    RtlAddAccessAllowedAce(&File.Acl, ACL_REVISION, FILE_GENERIC_READ, &Other);
    RtlAddAccessAllowedAce(&File.Acl, ACL_REVISION, FILE_GENERIC_WRITE, &Other);
    RtlSetDaclSecurityDescriptor(&Absolute, TRUE, &File.Acl, FALSE);
    *Needed = Length;
    return RtlAbsoluteToSelfRelativeSD(&Absolute, Sd, Needed);
}

static struct { DEVICE_OBJECT Device; VHDMP_DISK Disk; } Surface;
static ULONG Devices, Threads;
static BOOLEAN NoThreads;

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT Driver, ULONG ExtensionSize, PUNICODE_STRING Name, DEVICE_TYPE Type,
                              ULONG Characteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *Device)
{
    HOST_CHECK(ExtensionSize == sizeof(Surface.Disk) && !Devices);
    RtlZeroMemory(&Surface, sizeof(Surface));
    Surface.Device.DeviceExtension = &Surface.Disk;
    Surface.Device.Flags = DO_DEVICE_INITIALIZING;
    *Device = &Surface.Device;
    Devices++;
    return STATUS_SUCCESS;
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT Device) { Devices--; }
NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING Link, PUNICODE_STRING Name) { return STATUS_SUCCESS; }
NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING Link) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ExUuidCreate(UUID *Uuid) { return STATUS_SUCCESS; }
BOOLEAN VhdmpImageChainComplete(PVHDMP_IMAGE Image) { return TRUE; }
VOID VhdmpImageReference(PVHDMP_IMAGE Image) { Image->RefCount++; }
VOID VhdmpImageRelease(PVHDMP_IMAGE Image) { Image->RefCount--; }

NTSTATUS NTAPI RtlStringFromGUID(REFGUID Guid, PUNICODE_STRING Text)
{
    RtlZeroMemory(Text, sizeof(*Text));
    return STATUS_SUCCESS;
}

VOID NTAPI RtlFreeUnicodeString(PUNICODE_STRING Text) { }

NTSTATUS NTAPI PsCreateSystemThread(PHANDLE Handle, ULONG Access, POBJECT_ATTRIBUTES Attributes, HANDLE Process,
                                    PCLIENT_ID ClientId, PKSTART_ROUTINE Routine, PVOID Context)
{
    if (NoThreads) return STATUS_NO_MEMORY;
    Threads++;
    return ObOpenObjectByPointer(&Volume, OBJ_KERNEL_HANDLE, NULL, 0, NULL, KernelMode, Handle);
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode,
                                         PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    *Object = &Volume;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    return STATUS_SUCCESS;
}

/* What a descriptor holds */
#define RIGHTS 1
#define LABEL 2

static ULONG Describe(PSID Owner, ULONG Holds, PVOID Buffer, ULONG Length)
{
    SECURITY_DESCRIPTOR Absolute = {SECURITY_DESCRIPTOR_REVISION, 0, 0, Owner, Owner, NULL, NULL};

    RtlCreateAcl(&Label.Acl, sizeof(Label), ACL_REVISION);
    Label.Ace.Header.AceType = SYSTEM_MANDATORY_LABEL_ACE_TYPE;
    Label.Ace.Header.AceSize = FIELD_OFFSET(SYSTEM_MANDATORY_LABEL_ACE, SidStart) + sizeof(Other);
    Label.Ace.Mask = SYSTEM_MANDATORY_LABEL_NO_READ_UP;
    RtlCopyMemory(&Label.Ace.SidStart, &Other, sizeof(Other));
    Label.Acl.AceCount = 1;
    if (Holds & RIGHTS) RtlSetDaclSecurityDescriptor(&Absolute, TRUE, &Dacl, FALSE);
    if (Holds & LABEL) RtlSetSaclSecurityDescriptor(&Absolute, TRUE, &Label.Acl, FALSE);
    HOST_CHECK(NT_SUCCESS(RtlAbsoluteToSelfRelativeSD(&Absolute, Buffer, &Length)));
    return Length;
}

static VOID IsProtected(const char *What, PSID Owner, ULONG Holds)
{
    HOST_CHECK_MSG(Calls == 1 && Applied == PARTS, "%s, %s owner, holds %u: %u calls, parts 0x%x", What,
                   Owner ? "foreign" : "no", (unsigned)Holds, (unsigned)Calls, (unsigned)Applied);
    HOST_CHECK_MSG(HasDacl == (Holds & RIGHTS) && Policy == ((Holds & LABEL) ? SYSTEM_MANDATORY_LABEL_NO_READ_UP : 0),
                   "%s, holds %u: rights %u, label 0x%x", What, (unsigned)Holds, HasDacl, (unsigned)Policy);
    HOST_CHECK(!Handles);
}

static VOID Secure(PSID Owner, ULONG Holds, BOOLEAN IsWorker)
{
    ULONG64 Buffer[32];
    static VHDMP_HBA Hba;
    static VHDMP_DISK Disk;
    PVHDMP_VOLUME_WORK Work;

    Describe(Owner, Holds, Buffer, sizeof(Buffer));
    Applied = Calls = Policy = HasDacl = 0;
    if (!IsWorker)
    {
        HOST_CHECK(VhdmpSecureDevice(&Volume, Buffer) == STATUS_SUCCESS);
    }
    else
    {
        RtlZeroMemory(&Hba, sizeof(Hba));
        RtlZeroMemory(&Disk, sizeof(Disk));
        ExInitializeFastMutex(&Hba.Lock);
        InitializeListHead(&Hba.Disks);
        InsertTailList(&Hba.Disks, &Disk.Link);
        Disk.Present = Disk.IsDisk = TRUE;
        Disk.DeviceNumber = DISK_NUMBER;
        Disk.VolumeSd = Buffer;
        Work = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Work), TAG_VHDMP);
        RtlZeroMemory(Work, sizeof(*Work));
        Work->Hba = &Hba;
        VhdmpVolumeWorker(NULL, Work);
    }
    IsProtected(IsWorker ? "volume" : "device", Owner, Holds);
}

/* A disk without a device node has nobody but the attach to protect it, and a disc is protected before it is seen */
static VOID Attach(ULONG DeviceId, ULONG Flags, PSID Owner, ULONG Holds, NTSTATUS Status)
{
    const BOOLEAN NonPnp = (Flags & VHDMP_ATTACH_NON_PNP) != 0, IsPlain = (Flags & VHDMP_ATTACH_NO_SECURITY_DESCRIPTOR) || FileAnswer;
    struct { VHDMP_ATTACH_INPUT Input; ULONG64 Sd[32]; } Request = {{Flags | VHDMP_ATTACH_READ_ONLY}};
    static DEVICE_OBJECT Fdo;
    static FILE_OBJECT File;
    static VHDMP_HBA Hba;
    VHDMP_IMAGE Image = {0};
    VHDMP_HANDLE Handle = {0};
    NTSTATUS Result;

    RtlZeroMemory(&Hba, sizeof(Hba));
    ExInitializeFastMutex(&Hba.Lock);
    InitializeListHead(&Hba.Disks);
    Hba.Common.Self = &Fdo;
    Image.DeviceId = Handle.DeviceId = DeviceId;
    Image.RefCount = 1;
    Image.FileObject = &File;
    Image.VirtualSize = 1 << 20;
    Image.LogicalSectorSize = 512;
    Handle.Opened = TRUE;
    Handle.Image = &Image;
    Handle.AccessMask = VHDMP_ACCESS_ATTACH_RO;
    if (Holds)
    {
        Request.Input.SecurityDescriptorOffset = FIELD_OFFSET(__typeof__(Request), Sd);
        Request.Input.SecurityDescriptorLength = Describe(Owner, Holds, Request.Sd, sizeof(Request.Sd));
    }

    Applied = Calls = Policy = HasDacl = Aces = 0;
    Answer = Status;
    NoThreads = !NonPnp;
    Target = &Surface.Device;
    Result = VhdmpAttach(&Hba, &Handle, &Request.Input);
    Target = &Volume;
    Answer = STATUS_SUCCESS;

    if (IsPlain)
        HOST_CHECK_MSG(!Calls, "%u calls for a disk that has no descriptor", (unsigned)Calls);
    else if (NT_SUCCESS(Status))
        IsProtected(NonPnp ? "surface" : "disc", Owner, Holds ? Holds : RIGHTS);
    if (!Holds && !IsPlain) HOST_CHECK_MSG(Aces == 2, "%u entries, not those of the file", (unsigned)Aces);
    if (NT_SUCCESS(Status)) Status = NoThreads ? STATUS_NO_MEMORY : STATUS_SUCCESS;
    HOST_CHECK_MSG(Result == Status, "attach, flags 0x%x, holds %u: 0x%x, not 0x%x", (unsigned)Flags, (unsigned)Holds,
                   (unsigned)Result, (unsigned)Status);
    HOST_CHECK(Devices == NT_SUCCESS(Result) && (Handle.Disk != NULL) == NT_SUCCESS(Result) && !Handles);
    if (NT_SUCCESS(Result))
    {
        Surface.Disk.Present = FALSE;
        VhdmpReleaseBacking(&Surface.Disk);
        VhdmpDeleteDisk(&Surface.Disk);
    }
    HOST_CHECK(!Devices && Image.RefCount == 1);
}

/* An open is checked against what the device carries, the descriptor that was asked for may have no owner */
static ULONG64 Carried[8];
static ULONG Held, Checks;
static BOOLEAN IsAllowed;

NTSTATUS NTAPI ObGetObjectSecurity(PVOID Object, PSECURITY_DESCRIPTOR *Sd, PBOOLEAN Allocated)
{
    HOST_CHECK(Object == &Surface.Device);
    *Sd = Carried;
    *Allocated = TRUE;
    Held++;
    return Answer;
}

VOID NTAPI ObReleaseObjectSecurity(PSECURITY_DESCRIPTOR Sd, BOOLEAN Allocated)
{
    HOST_CHECK(Sd == Carried && Allocated);
    Held--;
}

VOID NTAPI SeLockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }
VOID NTAPI SeUnlockSubjectContext(PSECURITY_SUBJECT_CONTEXT Subject) { }

BOOLEAN NTAPI SeAccessCheck(PSECURITY_DESCRIPTOR Sd, PSECURITY_SUBJECT_CONTEXT Subject, BOOLEAN Locked, ACCESS_MASK Desired,
                            ACCESS_MASK Previous, PPRIVILEGE_SET *Privileges, PGENERIC_MAPPING Mapping, KPROCESSOR_MODE Mode,
                            PACCESS_MASK Granted, PNTSTATUS Status)
{
    HOST_CHECK(Sd == Carried && Held == 1 && Locked && Desired == FILE_READ_DATA && Mode == UserMode);
    Checks++;
    *Status = IsAllowed ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
    return IsAllowed;
}

PGENERIC_MAPPING NTAPI IoGetFileObjectGenericMapping(VOID) { return NULL; }

static VOID Open(BOOLEAN IsDisk, KPROCESSOR_MODE Mode, NTSTATUS Security, BOOLEAN Allowed)
{
    const BOOLEAN IsChecked = !IsDisk && Mode == UserMode;
    ACCESS_STATE State = {0};
    IO_SECURITY_CONTEXT Context = {NULL, &State, FILE_READ_DATA, 0};
    struct { IRP Irp; IO_STACK_LOCATION Stack; } Request = {0};
    ULONG64 Asked[32];
    NTSTATUS Status;

    Describe(NULL, RIGHTS, Asked, sizeof(Asked));
    RtlZeroMemory(&Surface, sizeof(Surface));
    Surface.Disk.Common.Self = &Surface.Device;
    Surface.Disk.IsDisk = IsDisk;
    Surface.Disk.VolumeSd = Asked;
    Request.Irp.RequestorMode = Mode;
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack;
    Request.Stack.Parameters.Create.SecurityContext = &Context;
    Checks = Held = 0;
    IsAllowed = Allowed;
    Answer = Security;
    Status = VhdmpCheckCreate(&Surface.Disk, &Request.Irp);
    Answer = STATUS_SUCCESS;
    HOST_CHECK(Checks == (IsChecked && NT_SUCCESS(Security)));
    HOST_CHECK(Status == (!IsChecked ? STATUS_SUCCESS : !NT_SUCCESS(Security) ? Security : Allowed ? STATUS_SUCCESS : STATUS_ACCESS_DENIED));
    HOST_CHECK(Held == (IsChecked && !NT_SUCCESS(Security)));
}

int main(void)
{
    const ULONG64 Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG i, Holds;

    for (Holds = RIGHTS; Holds <= (RIGHTS | LABEL); Holds++)
    {
        for (i = 0; i < 4; i++)
        {
            PSID Owner = (i & 1) ? &Other : NULL;

            Secure(Owner, Holds, i >> 1);
            Attach(VHDMP_DEVICE_VHD, VHDMP_ATTACH_NON_PNP, Owner, Holds, (i & 2) ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS);
            Attach(VHDMP_DEVICE_ISO, 0, Owner, Holds, (i & 2) ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS);
        }
    }
    Attach(VHDMP_DEVICE_VHD, VHDMP_ATTACH_NON_PNP, NULL, 0, STATUS_SUCCESS);
    Attach(VHDMP_DEVICE_ISO, VHDMP_ATTACH_NON_PNP, NULL, 0, STATUS_SUCCESS);
    Attach(VHDMP_DEVICE_ISO, 0, NULL, 0, STATUS_SUCCESS);
    Attach(VHDMP_DEVICE_VHD, VHDMP_ATTACH_NON_PNP | VHDMP_ATTACH_NO_SECURITY_DESCRIPTOR, NULL, 0, STATUS_SUCCESS);
    Attach(VHDMP_DEVICE_ISO, VHDMP_ATTACH_NON_PNP | VHDMP_ATTACH_NO_SECURITY_DESCRIPTOR, NULL, 0, STATUS_SUCCESS);
    FileAnswer = STATUS_ACCESS_DENIED;
    Attach(VHDMP_DEVICE_VHD, VHDMP_ATTACH_NON_PNP, NULL, 0, STATUS_SUCCESS);
    for (i = 0; i < 8; i++)
        Open(i & 1, (i & 2) ? KernelMode : UserMode, STATUS_SUCCESS, i >> 2);
    Open(FALSE, UserMode, STATUS_INSUFFICIENT_RESOURCES, TRUE);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
