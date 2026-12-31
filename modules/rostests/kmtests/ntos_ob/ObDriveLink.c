/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive letters that lead straight to their device, and the longest path a link may turn into
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define TAG_DRIVE_LINK 'LDbO'
#define LONGEST_NAME 32766
#define LONGEST_REPARSED 32760

typedef struct
{
    ULONG Flags;
    UNICODE_STRING DeviceName;
} LINK_PARAMETERS;

typedef NTSTATUS (NTAPI *PCREATE_LINK2)(PUNICODE_STRING, LINK_PARAMETERS *);

static PCREATE_LINK2 pIoCreateSymbolicLink2;
static PWCHAR LongName;

static
NTSTATUS
CreateLink(
    _In_ PCWSTR Name,
    _In_ PCWSTR Target,
    _In_ ULONG Flags)
{
    UNICODE_STRING LinkName;
    LINK_PARAMETERS Parameters;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Flags = Flags;
    RtlInitUnicodeString(&Parameters.DeviceName, Target);
    RtlInitUnicodeString(&LinkName, Name);
    return pIoCreateSymbolicLink2(&LinkName, &Parameters);
}

static
NTSTATUS
DeleteLink(
    _In_ PCWSTR Name)
{
    UNICODE_STRING LinkName;

    RtlInitUnicodeString(&LinkName, Name);
    return IoDeleteSymbolicLink(&LinkName);
}

static
NTSTATUS
OpenName(
    _In_ PCWSTR Prefix,
    _In_ ULONG Length)
{
    ULONG Used = (ULONG)wcslen(Prefix);
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Name;
    NTSTATUS Status;
    HANDLE Handle;

    RtlCopyMemory(LongName, Prefix, Used * sizeof(WCHAR));
    for (; Used < Length; Used++) LongName[Used] = L'x';

    Name.Buffer = LongName;
    Name.Length = (USHORT)(Used * sizeof(WCHAR));
    Name.MaximumLength = Name.Length;
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&Handle,
                        SYNCHRONIZE | FILE_READ_ATTRIBUTES,
                        &ObjectAttributes,
                        &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                        FILE_SYNCHRONOUS_IO_NONALERT);
    if (NT_SUCCESS(Status)) ZwClose(Handle);
    return Status;
}

static
LONG_PTR
PointerCount(
    _In_ PVOID Object)
{
    LONG_PTR Count = ObReferenceObject(Object);

    ObDereferenceObject(Object);
    return Count;
}

static
VOID
ExpectPointerCount(
    _In_ PVOID Object,
    _In_ LONG_PTR Expected)
{
    LONG_PTR Count = PointerCount(Object);

    ok(Count == Expected, "%Id references, expected %Id\n", Count, Expected);
}

static
BOOLEAN
FindFreeLetter(
    _Out_ PWCHAR Letter)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    WCHAR Buffer[] = L"\\??\\Z:";
    UNICODE_STRING Name;
    NTSTATUS Status;
    HANDLE Handle;

    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    for (; Buffer[4] > L'D'; Buffer[4]--)
    {
        Status = ZwOpenSymbolicLinkObject(&Handle, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
        if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
        {
            *Letter = Buffer[4];
            return TRUE;
        }

        if (NT_SUCCESS(Status)) ZwClose(Handle);
    }

    return FALSE;
}

/* \Device\Null has as many characters as \GLOBAL??\Q: and opens whatever follows its name */
static
VOID
TestLengths(
    _In_ PCWSTR GlobalLink,
    _In_ PCWSTR Link,
    _In_ PCWSTR Below,
    _In_ PCWSTR BelowGlobal)
{
    ULONG Shorter = (ULONG)(sizeof(L"\\Device\\Null") / sizeof(WCHAR) - 1 - wcslen(Link));

    ok_eq_hex(CreateLink(GlobalLink, L"\\Device\\Null", 0), STATUS_SUCCESS);
    ok_eq_hex(OpenName(Below, LONGEST_REPARSED - Shorter), STATUS_SUCCESS);
    ok_eq_hex(OpenName(Below, LONGEST_REPARSED - Shorter + 1), STATUS_NAME_TOO_LONG);
    ok_eq_hex(OpenName(BelowGlobal, LONGEST_REPARSED), STATUS_SUCCESS);
    ok_eq_hex(OpenName(BelowGlobal, LONGEST_REPARSED + 1), STATUS_NAME_TOO_LONG);
    ok_eq_hex(DeleteLink(GlobalLink), STATUS_SUCCESS);

    ok_eq_hex(CreateLink(GlobalLink, L"\\Device\\Null", 1), STATUS_SUCCESS);
    ok_eq_hex(OpenName(Link, 0), STATUS_SUCCESS);
    ok_eq_hex(OpenName(Below, LONGEST_REPARSED - Shorter), STATUS_SUCCESS);
    ok_eq_hex(OpenName(Below, LONGEST_REPARSED - Shorter + 1), STATUS_SUCCESS);
    ok_eq_hex(OpenName(Below, LONGEST_NAME), STATUS_SUCCESS);
    ok_eq_hex(OpenName(BelowGlobal, LONGEST_REPARSED), STATUS_SUCCESS);
    ok_eq_hex(OpenName(BelowGlobal, LONGEST_REPARSED + 1), STATUS_NAME_TOO_LONG);
    ok_eq_hex(CreateLink(GlobalLink, L"\\Device\\Null", 1), STATUS_OBJECT_NAME_COLLISION);
    ok_eq_hex(OpenName(Below, LONGEST_NAME), STATUS_SUCCESS);
    ok_eq_hex(DeleteLink(GlobalLink), STATUS_SUCCESS);
    ok_eq_hex(OpenName(Below, 0), STATUS_OBJECT_PATH_NOT_FOUND);

    ok_eq_hex(CreateLink(GlobalLink, L"\\Device\\KmtNoSuchDevice", 1), STATUS_SUCCESS);
    ok_eq_hex(OpenName(Link, 0), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_hex(OpenName(Below, 0), STATUS_OBJECT_PATH_NOT_FOUND);
    ok_eq_hex(DeleteLink(GlobalLink), STATUS_SUCCESS);
}

/* Only a drive letter has a place in the device map */
static
VOID
TestOtherName(VOID)
{
    ok_eq_hex(CreateLink(L"\\??\\KmtDrive", L"\\Device\\Null", 1), STATUS_SUCCESS);
    ok_eq_hex(OpenName(L"\\??\\KmtDrive\\", LONGEST_REPARSED), STATUS_SUCCESS);
    ok_eq_hex(OpenName(L"\\??\\KmtDrive\\", LONGEST_REPARSED + 1), STATUS_NAME_TOO_LONG);
    ok_eq_hex(DeleteLink(L"\\??\\KmtDrive"), STATUS_SUCCESS);
}

static
VOID
TestDeviceReferences(
    _In_ PCWSTR GlobalLink,
    _In_ PCWSTR Link,
    _In_ PCWSTR Below)
{
    UNICODE_STRING NullName = RTL_CONSTANT_STRING(L"\\Device\\Null");
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(L"\\Device\\KmtDriveLink");
    UNICODE_STRING RelativeName = RTL_CONSTANT_STRING(L"x");
    PDEVICE_OBJECT NullDevice, DeviceObject;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Root, Handle;
    PFILE_OBJECT FileObject;
    LONG_PTR Before;
    NTSTATUS Status;

    Status = IoGetDeviceObjectPointer(&NullName, FILE_READ_ATTRIBUTES, &FileObject, &NullDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = IoCreateDevice(NullDevice->DriverObject, 0, &DeviceName, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
        ObReferenceObject(DeviceObject);
        Before = PointerCount(DeviceObject);

        ok_eq_hex(CreateLink(GlobalLink, L"\\Device\\KmtDriveLink", 0), STATUS_SUCCESS);
        ExpectPointerCount(DeviceObject, Before);
        ok_eq_hex(DeleteLink(GlobalLink), STATUS_SUCCESS);

        ok_eq_hex(CreateLink(GlobalLink, L"\\Device\\KmtDriveLink", 1), STATUS_SUCCESS);
        ok(PointerCount(DeviceObject) > Before, "The link holds no reference\n");
        ok_eq_hex(OpenName(Below, 0), STATUS_SUCCESS);
        ok_eq_hex(DeleteLink(GlobalLink), STATUS_SUCCESS);
        ExpectPointerCount(DeviceObject, Before);

        ok_eq_hex(CreateLink(GlobalLink, L"\\Device\\KmtDriveLink", 1), STATUS_SUCCESS);
        InitializeObjectAttributes(&ObjectAttributes, &DeviceName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        ok_eq_hex(ZwOpenFile(&Root, SYNCHRONIZE, &ObjectAttributes, &IoStatus, FILE_SHARE_READ, FILE_SYNCHRONOUS_IO_NONALERT), STATUS_SUCCESS);
        IoDeleteDevice(DeviceObject);
        InitializeObjectAttributes(&ObjectAttributes, &RelativeName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Root, NULL);
        ok_eq_hex(ZwOpenFile(&Handle, SYNCHRONIZE, &ObjectAttributes, &IoStatus, FILE_SHARE_READ, FILE_SYNCHRONOUS_IO_NONALERT), STATUS_NO_SUCH_DEVICE);
        ok_eq_hex(OpenName(Below, 0), STATUS_NO_SUCH_DEVICE);
        ZwClose(Root);
        ok_eq_hex(OpenName(Below, 0), STATUS_NO_SUCH_DEVICE);
        ok_eq_hex(OpenName(Link, 0), STATUS_OBJECT_NAME_NOT_FOUND);
        ok_eq_hex(DeleteLink(GlobalLink), STATUS_SUCCESS);
        ExpectPointerCount(DeviceObject, 2);
        ObDereferenceObject(DeviceObject);
    }

    ObDereferenceObject(FileObject);
}

START_TEST(ObDriveLink)
{
    UNICODE_STRING RoutineName = RTL_CONSTANT_STRING(L"IoCreateSymbolicLink2");
    WCHAR BelowGlobal[] = L"\\GLOBAL??\\Q:\\";
    WCHAR Below[] = L"\\??\\Q:\\";
    WCHAR GlobalLink[] = L"\\GLOBAL??\\Q:";
    WCHAR Link[] = L"\\??\\Q:";
    WCHAR Letter;

    pIoCreateSymbolicLink2 = (PCREATE_LINK2)MmGetSystemRoutineAddress(&RoutineName);
    if (skip(pIoCreateSymbolicLink2 != NULL, "IoCreateSymbolicLink2 missing\n")) return;
    if (skip(FindFreeLetter(&Letter), "No free drive letter\n")) return;

    LongName = ExAllocatePoolWithTag(PagedPool, LONGEST_NAME * sizeof(WCHAR), TAG_DRIVE_LINK);
    ok(LongName != NULL, "No memory\n");
    if (LongName == NULL) return;

    Link[4] = Below[4] = GlobalLink[10] = BelowGlobal[10] = Letter;
    TestLengths(GlobalLink, Link, Below, BelowGlobal);
    TestOtherName();
    TestDeviceReferences(GlobalLink, Link, Below);

    ExFreePoolWithTag(LongName, TAG_DRIVE_LINK);
}
