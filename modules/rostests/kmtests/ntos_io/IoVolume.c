/*
 * PROJECT:     ReactOS kernel-mode tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Kernel-Mode Test Suite Volume Device test
 * COPYRIGHT:   Copyright 2019 Thomas Faber (thomas.faber@reactos.org)
 */

#include <kmt_test.h>
#include <mountmgr.h>

static
void
TestIoVolumeDeviceToDosName(void)
{
    NTSTATUS Status;
    ULONG VolumeNumber;
    WCHAR VolumeDeviceNameBuffer[32];
    UNICODE_STRING VolumeDeviceName;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    UNICODE_STRING DosName;
    UNICODE_STRING DosVolumePrefix = RTL_CONSTANT_STRING(L"\\\\?\\Volume");

    // TODO: Query the partition/volume manager for the list of volumes.
    for (VolumeNumber = 0; VolumeNumber < 32; ++VolumeNumber)
    {
        RtlInitEmptyUnicodeString(&VolumeDeviceName, VolumeDeviceNameBuffer, sizeof(VolumeDeviceNameBuffer));
        Status = RtlStringCbPrintfW(VolumeDeviceName.Buffer,
                                    VolumeDeviceName.MaximumLength,
                                    L"\\Device\\HarddiskVolume%lu",
                                    VolumeNumber);
        if (!NT_SUCCESS(Status))
        {
            trace("RtlStringCbPrintfW(%lu) failed with 0x%lx\n",
                  VolumeNumber, Status);
            break;
        }

        RtlInitUnicodeString(&VolumeDeviceName, VolumeDeviceNameBuffer);
        Status = IoGetDeviceObjectPointer(&VolumeDeviceName,
                                          READ_CONTROL,
                                          &FileObject,
                                          &DeviceObject);
        if (!NT_SUCCESS(Status))
        {
            trace("IoGetDeviceObjectPointer(%wZ) failed with 0x%lx\n",
                  &VolumeDeviceName, Status);
            continue;
        }

        Status = IoVolumeDeviceToDosName(DeviceObject, &DosName);
        ok(Status == STATUS_SUCCESS || Status == STATUS_OBJECT_NAME_NOT_FOUND, "IoVolumeDeviceToDosName returned 0x%lx\n", Status);
        if (!skip(NT_SUCCESS(Status), "No DOS name\n"))
        {
            trace("DOS name for %wZ is %wZ\n", &VolumeDeviceName, &DosName);

            /* The DosName should contain one NUL-terminated string (always there?),
             * plus one final NUL-terminator */
            ok(DosName.MaximumLength == DosName.Length + sizeof(UNICODE_NULL),
               "Unexpected DOS name maximum length %hu, expected %hu\n",
               DosName.MaximumLength, DosName.Length + sizeof(UNICODE_NULL));
            ok(DosName.Length >= sizeof(UNICODE_NULL),
               "DOS name too short (length: %lu)\n",
               DosName.Length / sizeof(WCHAR));
            ok(DosName.Buffer[DosName.Length / sizeof(WCHAR)] == UNICODE_NULL,
               "Missing NUL-terminator (1)\n");
            ok(DosName.Buffer[DosName.MaximumLength / sizeof(WCHAR) - 1] == UNICODE_NULL,
               "Missing NUL-terminator (2)\n");

            /* The DOS name is either a drive letter, or a
             * volume GUID name (if the volume is not mounted) */
            if (DosName.Length == 2 * sizeof(WCHAR))
            {
                ok(DosName.Buffer[0] >= L'A' &&
                   DosName.Buffer[0] <= L'Z' &&
                   DosName.Buffer[1] == L':',
                   "Unexpected drive letter: %wZ\n", &DosName);
            }
            else
            {
                ok(RtlPrefixUnicodeString(&DosVolumePrefix, &DosName, FALSE),
                   "Unexpected volume path: %wZ\n", &DosName);
                ok(MOUNTMGR_IS_DOS_VOLUME_NAME(&DosName),
                   "Invalid DOS volume path returned: %wZ\n", &DosName);
            }
            RtlFreeUnicodeString(&DosName);
        }
        ObDereferenceObject(FileObject);
    }
    ok(VolumeNumber > 1, "No volumes found\n");
}

static
void
CheckDosName(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PCSTR Which,
    _In_ NTSTATUS ExpectedStatus)
{
    UNICODE_STRING DriveLetter = RTL_CONSTANT_STRING(L"C:");
    UNICODE_STRING DosName;
    NTSTATUS Status;

    RtlInitEmptyUnicodeString(&DosName, NULL, 0);
    Status = IoVolumeDeviceToDosName(DeviceObject, &DosName);
    ok(Status == ExpectedStatus, "%s: IoVolumeDeviceToDosName returned 0x%lx\n", Which, Status);
    if (!NT_SUCCESS(Status)) return;

    ok(RtlEqualUnicodeString(&DosName, &DriveLetter, FALSE), "%s: DOS name is '%wZ'\n", Which, &DosName);
    RtlFreeUnicodeString(&DosName);
}

static
void
TestOpenedDevice(
    _In_ PCWSTR Name,
    _In_ ACCESS_MASK Access,
    _In_ BOOLEAN DirectOpen,
    _In_ DEVICE_TYPE TopType,
    _In_ NTSTATUS StorageStatus,
    _In_ NTSTATUS TopStatus)
{
    UNICODE_STRING DeviceName;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    trace("%ls, access 0x%lx\n", Name, Access);
    RtlInitUnicodeString(&DeviceName, Name);
    Status = IoGetDeviceObjectPointer(&DeviceName, Access, &FileObject, &DeviceObject);
    ok(Status == STATUS_SUCCESS, "IoGetDeviceObjectPointer returned 0x%lx\n", Status);
    if (skip(NT_SUCCESS(Status), "%ls does not open\n", Name)) return;

    ok(!!(FileObject->Flags & FO_DIRECT_DEVICE_OPEN) == DirectOpen, "File object flags 0x%lx\n", FileObject->Flags);
    ok(DeviceObject->DeviceType == TopType, "Device type 0x%lx\n", DeviceObject->DeviceType);
    CheckDosName(FileObject->DeviceObject, "Opened device", StorageStatus);
    CheckDosName(DeviceObject, "Related device", TopStatus);

    ObDereferenceObject(FileObject);
}

START_TEST(IoVolume)
{
    TestIoVolumeDeviceToDosName();

    TestOpenedDevice(L"\\DosDevices\\C:", FILE_READ_ATTRIBUTES, TRUE, FILE_DEVICE_DISK, STATUS_SUCCESS, STATUS_SUCCESS);
    TestOpenedDevice(L"\\DosDevices\\C:", READ_CONTROL, TRUE, FILE_DEVICE_DISK, STATUS_SUCCESS, STATUS_SUCCESS);
    TestOpenedDevice(L"\\DosDevices\\C:",
                     FILE_READ_DATA,
                     FALSE,
                     FILE_DEVICE_DISK_FILE_SYSTEM,
                     STATUS_SUCCESS,
                     STATUS_INVALID_PARAMETER);
    TestOpenedDevice(L"\\Device\\Null",
                     FILE_READ_ATTRIBUTES,
                     TRUE,
                     FILE_DEVICE_NULL,
                     STATUS_INVALID_PARAMETER,
                     STATUS_INVALID_PARAMETER);
    TestOpenedDevice(L"\\Device\\NamedPipe",
                     FILE_READ_ATTRIBUTES,
                     TRUE,
                     FILE_DEVICE_NAMED_PIPE,
                     STATUS_INVALID_PARAMETER,
                     STATUS_INVALID_PARAMETER);
}
