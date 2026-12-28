/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only the second gamepad collection of a marked device becomes its XInput device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/hid/hidclass/pdo.c"
#include <stdio.h>
#include <stdlib.h>

static ULONG Checks, Failures;
#define CHECK(Test) do { ++Checks; if (!(Test)) { ++Failures; printf("FAIL %d: %s\n", __LINE__, #Test); } } while (0)

static PCWSTR ParentId;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) { return calloc(1, Size); }
VOID NTAPI ExFreePoolWithTag(PVOID Block, ULONG Tag) { free(Block); }

NTSTATUS
HidClassFDO_DispatchRequestSynchronous(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    Irp->IoStatus.Information = (ULONG_PTR)wcscpy(calloc(wcslen(ParentId) + 1, sizeof(WCHAR)), ParentId);
    return STATUS_SUCCESS;
}

static VOID
Expect(PCWSTR Parent, HIDP_COLLECTION_DESC *Collections, ULONG Count, ULONG Index, PCWSTR Name, BOOLEAN XInput)
{
    struct
    {
        IRP Irp;
        IO_STACK_LOCATION Stack[2];
    } Request = {0};
    HIDCLASS_PDO_DEVICE_EXTENSION Extension = {0};
    DEVICE_OBJECT Device = {0};

    ParentId = Parent;
    Extension.CollectionNumber = Collections[Index].CollectionNumber;
    Extension.Common.DeviceDescription.CollectionDesc = Collections;
    Extension.Common.DeviceDescription.CollectionDescLength = Count;
    Device.DeviceExtension = &Extension;
    Request.Irp.StackCount = Request.Irp.CurrentLocation = 2;
    Request.Irp.Tail.Overlay.CurrentStackLocation = &Request.Stack[1];

    CHECK(HidClassPDO_HandleQueryDeviceId(&Device, &Request.Irp) == STATUS_SUCCESS);
    CHECK(!wcscmp((PWSTR)Request.Irp.IoStatus.Information, Name));
    CHECK(Extension.IsXInput == XInput);
    free((PVOID)Request.Irp.IoStatus.Information);
}

int
main(void)
{
    HIDP_COLLECTION_DESC Usb[2] =
    {
        { .UsagePage = HID_USAGE_PAGE_GENERIC, .Usage = HID_USAGE_GENERIC_GAMEPAD, .CollectionNumber = 1 },
        { .UsagePage = HID_USAGE_PAGE_GENERIC, .Usage = HID_USAGE_GENERIC_GAMEPAD, .CollectionNumber = 2 }
    };
    HIDP_COLLECTION_DESC Bluetooth[3] =
    {
        { .UsagePage = HID_USAGE_PAGE_GENERIC, .Usage = HID_USAGE_GENERIC_GAMEPAD, .CollectionNumber = 1 },
        { .UsagePage = HID_USAGE_PAGE_GENERIC, .Usage = HID_USAGE_GENERIC_KEYBOARD, .CollectionNumber = 2 },
        { .UsagePage = HID_USAGE_PAGE_CONSUMER, .Usage = HID_USAGE_CONSUMERCTRL, .CollectionNumber = 3 }
    };

    Expect(L"USB\\VID_045E&PID_028E&IG_00", Usb, 2, 0, L"HID\\VID_045E&PID_028E&IG_00&Col01", FALSE);
    Expect(L"USB\\VID_045E&PID_028E&IG_00", Usb, 2, 1, L"HID\\VID_045E&PID_028E&XI_00&Col02", TRUE);
    Expect(L"USB\\VID_045E&PID_028E", Usb, 2, 1, L"HID\\VID_045E&PID_028E&Col02", FALSE);
    Expect(L"BTHENUM\\Pad&IG_00", Bluetooth, 1, 0, L"HID\\Pad&IG_00", FALSE);
    Expect(L"BTHENUM\\Pad&IG_00", Bluetooth, 3, 0, L"HID\\Pad&IG_00&Col01", FALSE);
    Expect(L"BTHENUM\\Pad&IG_00", Bluetooth, 3, 1, L"HID\\Pad&IG_00&Col02", FALSE);
    Expect(L"BTHENUM\\Pad&IG_00", Bluetooth, 3, 2, L"HID\\Pad&IG_00&Col03", FALSE);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
