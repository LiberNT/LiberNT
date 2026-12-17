/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WPD MTP synchronous URBs cancel and time out instead of hanging PnP start
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/wpdmtp/usb.c"
#include <hostrt.h>
#include <hostwdf.h>

static PDEVICE_OBJECT TestLowerDevice;
static PIRP ActiveIrp;
static ULONG WaitCalls;
static ULONG CancelCalls;
static NTSTATUS CancelCompleteStatus;
static ULONG CompleteOnWaitCall;
static NTSTATUS EarlyCompleteStatus;
static ULONG StopOnWaitCall;
static PWPDMTP_DEVICE ActiveDev;

VOID
WpdMtpProcessEvent(
    _In_ PWPDMTP_DEVICE Dev,
    _In_ const WPDMTP_EVENT *Event)
{
    UNREFERENCED_PARAMETER(Dev);
    UNREFERENCED_PARAMETER(Event);
}

PUSB_INTERFACE_DESCRIPTOR
NTAPI
USBD_ParseConfigurationDescriptorEx(
    _In_ PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor,
    _In_ PVOID StartPosition,
    _In_ LONG InterfaceNumber,
    _In_ LONG AlternateSetting,
    _In_ LONG InterfaceClass,
    _In_ LONG InterfaceSubClass,
    _In_ LONG InterfaceProtocol)
{
    UNREFERENCED_PARAMETER(ConfigurationDescriptor);
    UNREFERENCED_PARAMETER(StartPosition);
    UNREFERENCED_PARAMETER(InterfaceNumber);
    UNREFERENCED_PARAMETER(AlternateSetting);
    UNREFERENCED_PARAMETER(InterfaceClass);
    UNREFERENCED_PARAMETER(InterfaceSubClass);
    UNREFERENCED_PARAMETER(InterfaceProtocol);
    return NULL;
}

PURB
NTAPI
USBD_CreateConfigurationRequestEx(
    _In_ PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor,
    _In_ PUSBD_INTERFACE_LIST_ENTRY InterfaceList)
{
    UNREFERENCED_PARAMETER(ConfigurationDescriptor);
    UNREFERENCED_PARAMETER(InterfaceList);
    return NULL;
}

static VOID
CompleteActiveIrp(
    _In_ NTSTATUS Status)
{
    PIRP Irp = ActiveIrp;
    PIO_STACK_LOCATION Next;

    if (!Irp)
        return;
    ActiveIrp = NULL;
    Irp->IoStatus.Status = Status;
    Next = IoGetNextIrpStackLocation(Irp);
    if (Next->CompletionRoutine)
        Next->CompletionRoutine(TestLowerDevice, Irp, Next->Context);
}

NTSTATUS
NTAPI
IofCallDriver(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    ActiveIrp = Irp;
    if (CompleteOnWaitCall == 0 && EarlyCompleteStatus != STATUS_PENDING)
    {
        CompleteActiveIrp(EarlyCompleteStatus);
        return EarlyCompleteStatus;
    }
    return STATUS_PENDING;
}

BOOLEAN
NTAPI
IoCancelIrp(
    _Inout_ PIRP Irp)
{
    CancelCalls++;
    if (Irp == ActiveIrp)
        CompleteActiveIrp(CancelCompleteStatus);
    return TRUE;
}

NTSTATUS
NTAPI
KeWaitForSingleObject(
    _In_ PVOID Object,
    _In_ KWAIT_REASON WaitReason,
    _In_ KPROCESSOR_MODE WaitMode,
    _In_ BOOLEAN Alertable,
    _In_opt_ PLARGE_INTEGER Timeout)
{
    PKEVENT Event = (PKEVENT)Object;

    UNREFERENCED_PARAMETER(WaitReason);
    UNREFERENCED_PARAMETER(WaitMode);
    UNREFERENCED_PARAMETER(Alertable);

    WaitCalls++;
    if (Event->Header.SignalState != 0)
        return STATUS_SUCCESS;

    if (StopOnWaitCall != 0 && WaitCalls == StopOnWaitCall && ActiveDev != NULL)
        WriteRelease8((volatile CHAR *)&ActiveDev->Stopping, TRUE);

    if (CompleteOnWaitCall != 0 && WaitCalls == CompleteOnWaitCall)
    {
        CompleteActiveIrp(EarlyCompleteStatus);
        return STATUS_SUCCESS;
    }

    if (Timeout != NULL)
    {
        ULONGLONG Delta = (Timeout->QuadPart < 0) ? (ULONGLONG)(-Timeout->QuadPart) : 0;
        HostSetInterruptTime(KeQueryInterruptTime() + Delta);
        return STATUS_TIMEOUT;
    }

    HOST_CHECK_MSG(Event->Header.SignalState != 0, "unbounded wait with unsignalled event");
    return STATUS_SUCCESS;
}

static VOID
ResetHarness(
    _Out_ WPDMTP_DEVICE *Dev,
    _Out_ DEVICE_OBJECT *Lower)
{
    RtlZeroMemory(Dev, sizeof(*Dev));
    RtlZeroMemory(Lower, sizeof(*Lower));
    Lower->StackSize = 2;
    Dev->LowerDeviceObject = Lower;
    Dev->VendorId = 0x05AC;
    Dev->ProductId = 0x12A8;
    TestLowerDevice = Lower;
    ActiveDev = Dev;
    ActiveIrp = NULL;
    WaitCalls = 0;
    CancelCalls = 0;
    CancelCompleteStatus = STATUS_CANCELLED;
    CompleteOnWaitCall = 0;
    EarlyCompleteStatus = STATUS_PENDING;
    StopOnWaitCall = 0;
    HostSetInterruptTime(10000000ULL);
}

int main(void)
{
    WPDMTP_DEVICE Dev;
    DEVICE_OBJECT Lower;
    URB Urb;
    NTSTATUS Status;

    /* 1. Unresponsive device (e.g. locked iPhone NAKing Bulk IN): times out and cancels IRP */
    ResetHarness(&Dev, &Lower);
    RtlZeroMemory(&Urb, sizeof(Urb));
    Urb.UrbHeader.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    Status = WpdMtpSubmitUrb(&Dev, &Urb, 5000);
    HOST_CHECK_MSG(Status == STATUS_IO_TIMEOUT, "expected STATUS_IO_TIMEOUT, got 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(CancelCalls == 1, "expected 1 cancel on timeout, got %u", (unsigned)CancelCalls);
    HOST_CHECK_MSG(WaitCalls <= 7, "expected bounded waits (<=7), got %u", (unsigned)WaitCalls);

    /* 2. Device stopping mid-wait: cancels promptly and returns STATUS_DEVICE_NOT_CONNECTED */
    ResetHarness(&Dev, &Lower);
    StopOnWaitCall = 2;
    Status = WpdMtpSubmitUrb(&Dev, &Urb, 10000);
    HOST_CHECK_MSG(Status == STATUS_DEVICE_NOT_CONNECTED, "expected STATUS_DEVICE_NOT_CONNECTED, got 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(CancelCalls == 1, "expected 1 cancel on stop, got %u", (unsigned)CancelCalls);
    HOST_CHECK_MSG(WaitCalls <= 3, "expected prompt stop (<=3 waits), got %u", (unsigned)WaitCalls);

    /* 3. Device responds before timeout: returns STATUS_SUCCESS without cancelling */
    ResetHarness(&Dev, &Lower);
    CompleteOnWaitCall = 2;
    EarlyCompleteStatus = STATUS_SUCCESS;
    Status = WpdMtpSubmitUrb(&Dev, &Urb, 5000);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "expected STATUS_SUCCESS, got 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(CancelCalls == 0, "expected 0 cancels on normal completion, got %u", (unsigned)CancelCalls);

    /* 4. Race: IRP completes with STATUS_SUCCESS right as timeout cancels it */
    ResetHarness(&Dev, &Lower);
    CancelCompleteStatus = STATUS_SUCCESS;
    Status = WpdMtpSubmitUrb(&Dev, &Urb, 2000);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "expected STATUS_SUCCESS on cancel race, got 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(CancelCalls == 1, "expected 1 cancel attempt, got %u", (unsigned)CancelCalls);

    return HOST_CHECK_DONE();
}
