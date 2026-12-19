/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test driver: secure-open devices, alone and with a device of other security attached
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "IoSecureOpen.h"

static KMT_MESSAGE_HANDLER TestMessageHandler;

static PDEVICE_OBJECT GuardedDevice;
static PDEVICE_OBJECT ReadOnlyBase;
static PDEVICE_OBJECT WritableTop;
static PDEVICE_OBJECT WritableBase;
static PDEVICE_OBJECT ReadOnlyTop;
static BOOLEAN WritableTopAttached;
static BOOLEAN ReadOnlyTopAttached;

static
NTSTATUS
GrantWorld(
    _In_ PDEVICE_OBJECT Device,
    _In_ ACCESS_MASK Access)
{
    SECURITY_DESCRIPTOR Descriptor;
    UCHAR AclBuffer[sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) + SECURITY_MAX_SID_SIZE];
    PACL Acl = (PACL)AclBuffer;
    HANDLE Handle;
    NTSTATUS Status;

    Status = RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    if (!NT_SUCCESS(Status)) return Status;
    Status = RtlCreateAcl(Acl, sizeof(AclBuffer), ACL_REVISION);
    if (!NT_SUCCESS(Status)) return Status;
    Status = RtlAddAccessAllowedAce(Acl, ACL_REVISION, Access, SeExports->SeWorldSid);
    if (!NT_SUCCESS(Status)) return Status;
    Status = RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, Acl, FALSE);
    if (!NT_SUCCESS(Status)) return Status;

    Status = ObOpenObjectByPointer(Device, OBJ_KERNEL_HANDLE, NULL, WRITE_DAC, NULL, KernelMode, &Handle);
    if (!NT_SUCCESS(Status)) return Status;
    Status = ZwSetSecurityObject(Handle, DACL_SECURITY_INFORMATION, &Descriptor);
    ZwClose(Handle);
    return Status;
}

static
NTSTATUS
CreateSecureDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCWSTR Name,
    _In_ ACCESS_MASK WorldAccess,
    _Out_ PDEVICE_OBJECT *Device)
{
    UNICODE_STRING DeviceName;
    NTSTATUS Status;

    RtlInitUnicodeString(&DeviceName, Name);
    Status = IoCreateDevice(DriverObject, 0, &DeviceName, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN,
                            FALSE, Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        *Device = NULL;
        return Status;
    }

    Status = GrantWorld(*Device, WorldAccess);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(*Device);
        *Device = NULL;
    }
    return Status;
}

static
BOOLEAN
AttachOnTop(
    _In_ PDEVICE_OBJECT Top,
    _In_ PDEVICE_OBJECT Base)
{
    PDEVICE_OBJECT Lower;

    ok(Base->Flags & DO_DEVICE_INITIALIZING, "the device created in DriverEntry is already initialized\n");
    Lower = IoAttachDeviceToDeviceStack(Top, Base);
    ok(Lower == NULL, "the device attached to %p while it was initializing\n", Lower);
    if (Lower != NULL)
        return TRUE;

    Base->Flags &= ~DO_DEVICE_INITIALIZING;
    Lower = IoAttachDeviceToDeviceStack(Top, Base);
    ok(Lower == Base, "the device attached to %p instead of %p\n", Lower, Base);
    if (Lower == NULL)
        return FALSE;
    Top->Characteristics |= Base->Characteristics & FILE_DEVICE_SECURE_OPEN;
    Top->Flags &= ~DO_DEVICE_INITIALIZING;
    return TRUE;
}

static
VOID
DeleteDevice(
    _Inout_ PDEVICE_OBJECT *Device)
{
    if (*Device == NULL)
        return;
    IoDeleteDevice(*Device);
    *Device = NULL;
}

typedef struct _DEFAULT_DACL
{
    ULONG Aces;
    ACCESS_MASK System;
    ACCESS_MASK Admins;
    ACCESS_MASK World;
    ACCESS_MASK Restricted;
    ACCESS_MASK Other;
    ULONG Owner;
} DEFAULT_DACL;

#define OWNER_SYSTEM 1
#define OWNER_ADMINS 2
#define OWNER_OTHER  3

static
VOID
ReadDefaultDacl(
    _In_ PDEVICE_OBJECT Device,
    _Out_ DEFAULT_DACL *Result)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    BOOLEAN Allocated = FALSE, Present = FALSE, Defaulted = FALSE;
    PACCESS_ALLOWED_ACE Ace;
    PACL Dacl = NULL;
    PSID Owner = NULL, Sid;
    NTSTATUS Status;
    ULONG Index;

    RtlZeroMemory(Result, sizeof(*Result));
    Status = ObGetObjectSecurity(Device, &Descriptor, &Allocated);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || Descriptor == NULL)
        return;

    if (NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Descriptor, &Owner, &Defaulted)) && Owner != NULL)
    {
        Result->Owner = RtlEqualSid(Owner, SeExports->SeLocalSystemSid) ? OWNER_SYSTEM :
                        RtlEqualSid(Owner, SeExports->SeAliasAdminsSid) ? OWNER_ADMINS : OWNER_OTHER;
    }

    Status = RtlGetDaclSecurityDescriptor(Descriptor, &Present, &Dacl, &Defaulted);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Present && Dacl != NULL)
    {
        Result->Aces = Dacl->AceCount;
        for (Index = 0; Index < Dacl->AceCount; Index++)
        {
            if (!NT_SUCCESS(RtlGetAce(Dacl, Index, (PVOID *)&Ace)))
                break;
            if (Ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE)
            {
                Result->Other |= MAXULONG;
                continue;
            }
            Sid = (PSID)&Ace->SidStart;
            if (RtlEqualSid(Sid, SeExports->SeLocalSystemSid))
                Result->System |= Ace->Mask;
            else if (RtlEqualSid(Sid, SeExports->SeAliasAdminsSid))
                Result->Admins |= Ace->Mask;
            else if (RtlEqualSid(Sid, SeExports->SeWorldSid))
                Result->World |= Ace->Mask;
            else if (RtlEqualSid(Sid, SeExports->SeRestrictedSid))
                Result->Restricted |= Ace->Mask;
            else
                Result->Other |= Ace->Mask;
        }
    }
    ObReleaseObjectSecurity(Descriptor, Allocated);
}

static
VOID
CheckDefaultDacl(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PUNICODE_STRING Name,
    _In_ DEVICE_TYPE Type,
    _In_ ULONG Characteristics)
{
    PDEVICE_OBJECT Device;
    DEFAULT_DACL Dacl;
    NTSTATUS Status;

    Status = IoCreateDevice(DriverObject, 0, Name, Type, Characteristics, FALSE, &Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ReadDefaultDacl(Device, &Dacl);
    ok_eq_ulong(Dacl.Aces, 4UL);
    ok_eq_hex(Dacl.System, FILE_ALL_ACCESS);
    ok_eq_hex(Dacl.Admins, FILE_ALL_ACCESS);
    ok_eq_hex(Dacl.World, FILE_GENERIC_READ | FILE_GENERIC_WRITE | FILE_GENERIC_EXECUTE);
    ok_eq_hex(Dacl.Restricted, FILE_GENERIC_READ | FILE_GENERIC_EXECUTE);
    ok_eq_hex(Dacl.Other, 0UL);
    ok_eq_ulong(Dacl.Owner, (ULONG)OWNER_ADMINS);
    IoDeleteDevice(Device);
}

static
VOID
TestDefaultSecurity(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Kmtest-IoSecureOpen-Default");

    CheckDefaultDacl(DriverObject, &Name, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN);
    CheckDefaultDacl(DriverObject, NULL, FILE_DEVICE_UNKNOWN, FILE_AUTOGENERATED_DEVICE_NAME | FILE_DEVICE_SECURE_OPEN);
    CheckDefaultDacl(DriverObject, NULL, FILE_DEVICE_KS, FILE_AUTOGENERATED_DEVICE_NAME | FILE_DEVICE_SECURE_OPEN);
    CheckDefaultDacl(DriverObject, NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN);
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);

    *DeviceName = L"IoSecureOpen";
    *Flags = TESTENTRY_NO_EXCLUSIVE_DEVICE | TESTENTRY_NO_READONLY_DEVICE;

    TestDefaultSecurity(DriverObject);

    Status = CreateSecureDevice(DriverObject, L"\\Device\\Kmtest-IoSecureOpen-Guarded", FILE_GENERIC_READ, &GuardedDevice);
    if (!NT_SUCCESS(Status)) return Status;

    if (NT_SUCCESS(CreateSecureDevice(DriverObject, L"\\Device\\Kmtest-IoSecureOpen-ReadOnlyBase", FILE_GENERIC_READ, &ReadOnlyBase)) &&
        NT_SUCCESS(CreateSecureDevice(DriverObject, L"\\Device\\Kmtest-IoSecureOpen-WritableTop", FILE_ALL_ACCESS, &WritableTop)))
    {
        WritableTopAttached = AttachOnTop(WritableTop, ReadOnlyBase);
    }

    if (NT_SUCCESS(CreateSecureDevice(DriverObject, L"\\Device\\Kmtest-IoSecureOpen-WritableBase", FILE_ALL_ACCESS, &WritableBase)) &&
        NT_SUCCESS(CreateSecureDevice(DriverObject, L"\\Device\\Kmtest-IoSecureOpen-ReadOnlyTop", FILE_GENERIC_READ, &ReadOnlyTop)))
    {
        ReadOnlyTopAttached = AttachOnTop(ReadOnlyTop, WritableBase);
    }

    KmtRegisterMessageHandler(IOCTL_SECURE_OPEN_TEAR_DOWN, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_opt_ PVOID Buffer,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);

    *OutLength = 0;
    if (ControlCode != IOCTL_SECURE_OPEN_TEAR_DOWN)
        return STATUS_INVALID_DEVICE_REQUEST;

    if (ReadOnlyTopAttached)
        IoDetachDevice(WritableBase);
    ReadOnlyTopAttached = FALSE;
    if (WritableTopAttached)
        IoDetachDevice(ReadOnlyBase);
    WritableTopAttached = FALSE;
    DeleteDevice(&ReadOnlyTop);
    DeleteDevice(&WritableBase);
    DeleteDevice(&WritableTop);
    DeleteDevice(&ReadOnlyBase);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    DeleteDevice(&GuardedDevice);
}
