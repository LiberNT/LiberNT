/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An attached disk is protected as asked, also when its descriptor names an owner the attaching thread may not name
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/vhdmp/vhdmp.h"
#include "drivers/storage/vhdmp/vhdmp.c"
#include <hostrt.h>

#define DISK_NUMBER 7

static SID Other = {SID_REVISION, 1, {SECURITY_WORLD_SID_AUTHORITY}, {SECURITY_WORLD_RID}};
static DEVICE_OBJECT Volume;
static SECURITY_INFORMATION Applied;
static ACCESS_MASK Opened;
static ULONG Handles, Calls;
static ACL Dacl = {ACL_REVISION, 0, sizeof(ACL), 0, 0};

/* The kernel lets a driver name no other owner than its thread could */
static NTSTATUS Apply(SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Sd)
{
    BOOLEAN Present = FALSE, Defaulted;
    PACL Given = NULL;

    Calls++;
    if (Information & OWNER_SECURITY_INFORMATION)
        return STATUS_INVALID_OWNER;
    HOST_CHECK(NT_SUCCESS(RtlGetDaclSecurityDescriptor(Sd, &Present, &Given, &Defaulted)) && Present);
    HOST_CHECK(Given != NULL && Given->AclSize == sizeof(ACL));
    Applied |= Information;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObSetSecurityObjectByPointer(PVOID Object, SECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Sd)
{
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
    HOST_CHECK(Object == &Volume && (Attributes & OBJ_KERNEL_HANDLE) && Mode == KernelMode);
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

static VOID Secure(PSID Owner, BOOLEAN IsWorker)
{
    SECURITY_DESCRIPTOR Absolute = {SECURITY_DESCRIPTOR_REVISION, 0, SE_DACL_PRESENT, Owner, Owner, NULL, &Dacl};
    ULONG64 Buffer[16];
    ULONG Length = sizeof(Buffer);
    static VHDMP_HBA Hba;
    static VHDMP_DISK Disk;
    PVHDMP_VOLUME_WORK Work;

    HOST_CHECK(NT_SUCCESS(RtlAbsoluteToSelfRelativeSD(&Absolute, Buffer, &Length)));
    Applied = Calls = 0;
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
    HOST_CHECK_MSG(Calls == 1 && Applied == DACL_SECURITY_INFORMATION, "%s, %s owner: %u calls, parts 0x%x",
                   IsWorker ? "volume" : "device", Owner ? "foreign" : "no", (unsigned)Calls, (unsigned)Applied);
    HOST_CHECK(!Handles);
}

int main(void)
{
    const ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    ULONG i;

    for (i = 0; i < 4; i++)
        Secure((i & 1) ? &Other : NULL, i >> 1);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return HOST_CHECK_DONE();
}
