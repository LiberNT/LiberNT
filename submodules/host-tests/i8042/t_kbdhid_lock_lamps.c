/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A started keyboard receives the indicators that are set as an output report
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/hid/kbdhid/kbdhid.c"
#include <hostrt.h>

#define TEST_REPORT_ID 3

static KBDHID_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Keyboard = { .DeviceExtension = &Extension }, Lower = { .StackSize = 1 };
static DRIVER_OBJECT Driver;
static IRP Request;
static int Reports;
static UCHAR Sent[2];

NTSTATUS NTAPI HidP_GetCaps(PHIDP_PREPARSED_DATA PreparsedData, PHIDP_CAPS Capabilities)
{
    (void)PreparsedData;
    memset(Capabilities, 0, sizeof(*Capabilities));
    Capabilities->UsagePage = HID_USAGE_PAGE_GENERIC;
    Capabilities->Usage = HID_USAGE_GENERIC_KEYBOARD;
    Capabilities->InputReportByteLength = 9;
    Capabilities->OutputReportByteLength = sizeof(Sent);
    return HIDP_STATUS_SUCCESS;
}

ULONG NTAPI HidP_MaxUsageListLength(HIDP_REPORT_TYPE ReportType, USAGE UsagePage, PHIDP_PREPARSED_DATA PreparsedData)
{
    (void)ReportType;
    (void)UsagePage;
    (void)PreparsedData;
    return 6;
}

NTSTATUS NTAPI HidP_GetSpecificButtonCaps(HIDP_REPORT_TYPE ReportType, USAGE UsagePage, USHORT LinkCollection, USAGE Usage, PHIDP_BUTTON_CAPS ButtonCaps,
                                          PUSHORT ButtonCapsLength, PHIDP_PREPARSED_DATA PreparsedData)
{
    (void)LinkCollection;
    (void)Usage;
    (void)PreparsedData;
    HOST_CHECK(ReportType == HidP_Output && UsagePage == HID_USAGE_PAGE_LED && *ButtonCapsLength == 1);
    memset(ButtonCaps, 0, sizeof(*ButtonCaps));
    ButtonCaps->ReportID = TEST_REPORT_ID;
    return HIDP_STATUS_SUCCESS;
}

NTSTATUS NTAPI HidP_SetUsages(HIDP_REPORT_TYPE ReportType, USAGE UsagePage, USHORT LinkCollection, PUSAGE UsageList, PULONG UsageLength,
                              PHIDP_PREPARSED_DATA PreparsedData, PCHAR Report, ULONG ReportLength)
{
    (void)LinkCollection;
    (void)PreparsedData;
    HOST_CHECK(ReportType == HidP_Output && UsagePage == HID_USAGE_PAGE_LED && *UsageLength == 1 && ReportLength == sizeof(Sent));
    Report[1] |= 1 << (UsageList[0] - 1);
    return HIDP_STATUS_SUCCESS;
}

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG ExtensionSize, PUNICODE_STRING Name, DEVICE_TYPE Type, ULONG Characteristics, BOOLEAN Exclusive,
                              PDEVICE_OBJECT *DeviceObject)
{
    (void)Name;
    (void)Type;
    (void)Characteristics;
    (void)Exclusive;
    HOST_CHECK(DriverObject == &Driver && ExtensionSize == sizeof(Extension));
    *DeviceObject = &Keyboard;
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT NTAPI IoAttachDeviceToDeviceStack(PDEVICE_OBJECT SourceDevice, PDEVICE_OBJECT TargetDevice)
{
    HOST_CHECK(SourceDevice == &Keyboard && TargetDevice == &Lower);
    return &Lower;
}

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG KeyType, ACCESS_MASK Access, PHANDLE Key)
{
    (void)DeviceObject;
    (void)KeyType;
    (void)Access;
    (void)Key;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT DeviceObject, POWER_STATE_TYPE Type, POWER_STATE State)
{
    (void)DeviceObject;
    (void)Type;
    return State;
}

PIRP NTAPI IoAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota)
{
    (void)ChargeQuota;
    return HostAllocateIrp(StackSize);
}

PIRP IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength, PVOID OutputBuffer,
                                   ULONG OutputBufferLength, BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    (void)InternalDeviceIoControl;
    (void)Event;
    HOST_CHECK(DeviceObject == &Lower);
    if (OutputBuffer)
        memset(OutputBuffer, 0, OutputBufferLength);
    if (IoControlCode == IOCTL_HID_GET_COLLECTION_INFORMATION)
        ((PHID_COLLECTION_INFORMATION)OutputBuffer)->DescriptorSize = 16;
    if (IoControlCode == IOCTL_HID_SET_OUTPUT_REPORT)
    {
        HOST_CHECK(InputBufferLength == sizeof(Sent));
        memcpy(Sent, InputBuffer, sizeof(Sent));
        ++Reports;
    }
    IoStatusBlock->Status = STATUS_SUCCESS;
    return &Request;
}

NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HOST_CHECK(DeviceObject == &Lower);
    return Irp == Extension.Read.Irp ? STATUS_PENDING : STATUS_SUCCESS;
}

static void StartKeyboard(void)
{
    IO_STATUS_BLOCK Completed = { .Status = STATUS_PENDING };
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_START_DEVICE;
    Irp->UserIosb = &Completed;
    HOST_CHECK(KbdHid_Pnp(&Keyboard, Irp) == STATUS_SUCCESS);
    HOST_CHECK(Completed.Status == STATUS_SUCCESS);
    free(Irp);
    HostRunWorkItems();
}

static void SetIndicators(USHORT Flags)
{
    KEYBOARD_INDICATOR_PARAMETERS Indicators = { 0, Flags };
    IO_STATUS_BLOCK Completed = { .Status = STATUS_PENDING };
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_KEYBOARD_SET_INDICATORS;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Indicators);
    Irp->AssociatedIrp.SystemBuffer = &Indicators;
    Irp->UserIosb = &Completed;
    HOST_CHECK(KbdHid_InternalDeviceControl(&Keyboard, Irp) == STATUS_SUCCESS);
    HOST_CHECK(Completed.Status == STATUS_SUCCESS);
    free(Irp);
    HostRunWorkItems();
}

int main(void)
{
    HOST_CHECK(KbdHid_AddDevice(&Driver, &Lower) == STATUS_SUCCESS);
    StartKeyboard();
    HOST_CHECK_MSG(Reports == 1 && Sent[0] == TEST_REPORT_ID && Sent[1] == 0, "the lamps were not set when the keyboard started");
    SetIndicators(KEYBOARD_CAPS_LOCK_ON);
    HOST_CHECK_MSG(Reports == 2 && Sent[1] == 2, "the Caps Lock lamp was not turned on");
    SetIndicators(KEYBOARD_CAPS_LOCK_ON | KEYBOARD_NUM_LOCK_ON);
    HOST_CHECK_MSG(Reports == 3 && Sent[1] == 3, "the Num Lock lamp was not turned on");
    SetIndicators(0);
    HOST_CHECK_MSG(Reports == 4 && Sent[1] == 0, "the lamps were not turned off");
    return HOST_CHECK_DONE();
}
