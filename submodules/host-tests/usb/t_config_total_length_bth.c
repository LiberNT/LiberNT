/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB drivers keep a configuration descriptor only when its total length fits what they read
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#ifdef TEST_USBCCID_POWER
#include <ntddk.h>
#include <hostrt.h>
#include <stdlib.h>

static BOOLEAN Awake, Passed, FailWake, FailFirstWake, FailIssue;
static ULONG Requests, Accesses;

#define CcidPower CcidCardPower
#include "drivers/smartcard/usbccid/ccid.c"
#undef CcidPower
#include "drivers/smartcard/usbccid/usbccid.c"

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Object, const GUID *Guid, PUNICODE_STRING Name, PUNICODE_STRING Link)
{
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Remove(PDEVICE_OBJECT Object, PIRP Irp)
{
    HOST_CHECK(IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_REMOVE_DEVICE);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static PIRP Packet(PDEVICE_OBJECT Object, UCHAR Major)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->DeviceObject = Object;
    Stack->MajorFunction = Major;
    if (Major == IRP_MJ_POWER)
        Stack->MinorFunction = IRP_MN_SET_POWER;
    return Irp;
}

static NTSTATUS NTAPI BusPower(PDEVICE_OBJECT Object, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    KIRQL Old = HostIrql;
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(!(Object->Flags & DO_POWER_PAGABLE) || Old == PASSIVE_LEVEL);
    if (Stack->Parameters.Power.Type == SystemPowerState)
        Passed = TRUE;
    else if (FailWake && Stack->Parameters.Power.State.DeviceState == PowerDeviceD0)
        Status = STATUS_DEVICE_REMOVED;
    else
        Awake = Stack->Parameters.Power.State.DeviceState == PowerDeviceD0;
    Irp->IoStatus.Status = Status;
    HostIrql = DISPATCH_LEVEL;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    HostIrql = Old;
    return Status;
}

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(Type == DevicePowerState && (State.DeviceState != PowerDeviceD0 || Awake));
    HOST_CHECK(State.DeviceState == PowerDeviceD0 || HostIrql == PASSIVE_LEVEL);
    return State;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Object, UCHAR Minor, POWER_STATE State,
                                 PREQUEST_POWER_COMPLETE Done, PVOID Context, PIRP *Out)
{
    PIRP Irp;
    PIO_STACK_LOCATION Stack;
    KIRQL Old = HostIrql;

    Requests++;
    HOST_CHECK(Passed && Minor == IRP_MN_SET_POWER && !Out);
    if (FailIssue || (FailFirstWake && Requests == 1))
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp = Packet(Object, IRP_MJ_POWER);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State = State;
    HostIrql = (Object->Flags & DO_POWER_PAGABLE) ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    CcidPower(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(Irp->CurrentLocation == 3 && ((PIRP)Context)->CurrentLocation == 2);
    HostIrql = Old;
    Done(Object, Minor, State, Context, &Irp->IoStatus);
    free(Irp);
    return STATUS_PENDING;
}

static void SystemSet(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State)
{
    PIRP Irp = Packet(Object, IRP_MJ_POWER);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Requests = 0;
    Passed = FALSE;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    HostIrql = (Object->Flags & DO_POWER_PAGABLE) ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    CcidPower(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    ULONG Expected = State == PowerSystemWorking && (FailFirstWake || FailIssue) ? 2 : 1;
    HOST_CHECK(Passed && Requests == Expected);
    HOST_CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS);
    if (State == PowerSystemSleeping3 && FailIssue)
        HOST_CHECK(Awake); /* The bus never received D3. */
    else
        HOST_CHECK(Awake == (State == PowerSystemWorking && !FailIssue && !FailWake));
    Awake = State == PowerSystemWorking && !FailIssue && !FailWake;
    free(Irp);
}

static ULONG Polls, Resets;
static PIRP Poll;
static PREADER_EXTENSION ResetReader;
static NTSTATUS ResetStatus;
static BOOLEAN StopInReset;

static VOID NTAPI CancelPoll(PDEVICE_OBJECT Object, PIRP Irp)
{
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    HOST_CHECK(Irp == Poll);
    Poll = NULL;
    Irp->IoStatus.Status = STATUS_CANCELLED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static NTSTATUS NTAPI Interrupt(PDEVICE_OBJECT Object, PIRP Irp)
{
    PURB Urb = IoGetCurrentIrpStackLocation(Irp)->Parameters.Others.Argument1;

    HOST_CHECK(Awake && !Poll);
    if (Urb->UrbHeader.Function == URB_FUNCTION_SYNC_RESET_PIPE_AND_CLEAR_STALL)
    {
        HOST_CHECK(HostIrql == PASSIVE_LEVEL && Urb->UrbPipeRequest.PipeHandle == ResetReader->Interrupt);
        Resets++;
        if (StopInReset)
            InterlockedExchange(&ResetReader->InterruptStopping, 1);
        Irp->IoStatus.Status = ResetStatus;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return ResetStatus;
    }
    Polls++;
    Poll = Irp;
    IoMarkIrpPending(Irp);
    IoSetCancelRoutine(Irp, CancelPoll);
    return STATUS_PENDING;
}

NTSTATUS NTAPI SmartcardDeviceControl(PSMARTCARD_EXTENSION Card, PIRP Irp)
{
    HOST_CHECK(Awake && HostIrql == PASSIVE_LEVEL);
    Accesses++;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable)
{
    return STATUS_SUCCESS;
}

static void Cycle(ULONG Flags)
{
    DRIVER_OBJECT Driver = {0}, Bus = {0};
    DEVICE_OBJECT Lower = {0};
    PDEVICE_OBJECT Object;
    PCCID_DEVICE Device;

    Awake = TRUE;
    Accesses = 0;
    Lower.DriverObject = &Bus;
    Lower.StackSize = 1;
    Lower.Flags = Flags;
    Bus.MajorFunction[IRP_MJ_POWER] = BusPower;
    HOST_CHECK(CcidAddDevice(&Driver, &Lower) == STATUS_SUCCESS);
    Object = Driver.DeviceObject;
    if (!Object)
        return;
    HOST_CHECK((Object->Flags & DO_POWER_PAGABLE) == Flags);
    Device = Object->DeviceExtension;
    Device->Started = TRUE;
    PREADER_EXTENSION Reader = &Device->Reader;
    Bus.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = Interrupt;
    Reader->Interrupt = (USBD_PIPE_HANDLE)Reader;
    Reader->InterruptLength = sizeof(Reader->InterruptBuffer);
    KeInitializeEvent(&Reader->InterruptStopped, NotificationEvent, TRUE);
    Polls = 0;
    HOST_CHECK(CcidStartInterrupt(Reader) == STATUS_SUCCESS && Polls == 1 && Poll);
    SystemSet(Object, PowerSystemSleeping3);
    PIRP First = Packet(Object, IRP_MJ_DEVICE_CONTROL);
    PIRP Second = Packet(Object, IRP_MJ_DEVICE_CONTROL);
    HOST_CHECK(!Poll);
    HOST_CHECK(CcidDeviceControl(Object, First) == STATUS_PENDING);
    HOST_CHECK(CcidDeviceControl(Object, Second) == STATUS_PENDING);
    HOST_CHECK(!Accesses && First->CurrentLocation == 2);
    HOST_CHECK(Second->CurrentLocation == 2 && IoCancelIrp(Second));
    HOST_CHECK(Second->IoStatus.Status == STATUS_CANCELLED && Second->CurrentLocation == 3);
    free(Second);
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Poll && Polls == 2 && Accesses == 1);
    HOST_CHECK(First->CurrentLocation == 3 && First->IoStatus.Status == STATUS_SUCCESS);
    free(First);
    SystemSet(Object, PowerSystemSleeping3);
    PIRP Held = Packet(Object, IRP_MJ_DEVICE_CONTROL);
    HOST_CHECK(CcidDeviceControl(Object, Held) == STATUS_PENDING);
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailIssue = FALSE;
    HOST_CHECK(Held->CurrentLocation == 3 && Held->IoStatus.Status == STATUS_DEVICE_NOT_READY);
    FailWake = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailWake = FALSE;
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Poll && Polls == 3);
    free(Held);

    /* Allocation failure must not leave the poll or a command on a sleeping bus. */
    FailIssue = TRUE;
    SystemSet(Object, PowerSystemSleeping3);
    FailIssue = FALSE;
    HOST_CHECK(!Poll);
    First = Packet(Object, IRP_MJ_DEVICE_CONTROL);
    HOST_CHECK(CcidDeviceControl(Object, First) == STATUS_PENDING);
    HOST_CHECK(Accesses == 1 && First->CurrentLocation == 2);
    SystemSet(Object, PowerSystemWorking);
    HOST_CHECK(Poll && Polls == 4 && Accesses == 2);
    HOST_CHECK(First->CurrentLocation == 3 && First->IoStatus.Status == STATUS_SUCCESS);
    free(First);

    SystemSet(Object, PowerSystemSleeping3);
    First = Packet(Object, IRP_MJ_DEVICE_CONTROL);
    HOST_CHECK(CcidDeviceControl(Object, First) == STATUS_PENDING);
    FailFirstWake = TRUE;
    SystemSet(Object, PowerSystemWorking);
    FailFirstWake = FALSE;
    HOST_CHECK(First->CurrentLocation == 3 && First->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Poll && Polls == 5 && Accesses == 3 && !HostQueuedWorkItems());
    free(First);
    First = Packet(Object, IRP_MJ_DEVICE_CONTROL);
    HOST_CHECK(CcidDeviceControl(Object, First) == STATUS_SUCCESS);
    HOST_CHECK(First->CurrentLocation == 3 && First->IoStatus.Status == STATUS_SUCCESS && Accesses == 4);
    free(First);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1);
    PIRP Irp = Packet(Object, IRP_MJ_PNP);
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    Bus.MajorFunction[IRP_MJ_PNP] = Remove;
    HOST_CHECK(CcidPnp(Object, Irp) == STATUS_SUCCESS);
    HOST_CHECK(!Lower.AttachedDevice && !Driver.DeviceObject && Irp->CurrentLocation == 3);
    free(Irp);
    HOST_CHECK(!HostQueuedWorkItems() && HostPoolAllocations == HostPoolFrees);
}

static void FinishPoll(PREADER_EXTENSION Reader, NTSTATUS Status, UCHAR Slot)
{
    PIRP Irp = Poll;

    HOST_CHECK(Irp == Reader->InterruptIrp && IoSetCancelRoutine(Irp, NULL) == CancelPoll);
    Poll = NULL;
    Reader->InterruptBuffer[0] = RDR_TO_PC_NOTIFY_SLOT_CHANGE;
    Reader->InterruptBuffer[1] = Slot;
    Reader->InterruptUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = NT_SUCCESS(Status) ? 2 : 0;
    Irp->IoStatus.Status = Status;
    HostIrql = DISPATCH_LEVEL;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
}

/* A failed transfer halts its pipe: without a reset no card change is reported any more */
static void FailedPoll(void)
{
    DRIVER_OBJECT Driver = {0}, Bus = {0};
    DEVICE_OBJECT Lower = {0};
    PDEVICE_OBJECT Object;
    PCCID_DEVICE Device;
    PREADER_EXTENSION Reader;
    OS_DEP_DATA OsData = {0};
    PIRP Irp;

    Awake = TRUE;
    Lower.DriverObject = &Bus;
    Lower.StackSize = 1;
    Bus.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = Interrupt;
    Bus.MajorFunction[IRP_MJ_PNP] = Remove;
    HOST_CHECK(CcidAddDevice(&Driver, &Lower) == STATUS_SUCCESS);
    Object = Driver.DeviceObject;
    Device = Object->DeviceExtension;
    Device->Smartcard.OsData = &OsData;
    Device->Started = TRUE;
    KeInitializeSpinLock(&OsData.SpinLock);
    Reader = ResetReader = &Device->Reader;
    Reader->Smartcard = &Device->Smartcard;
    Reader->Interrupt = (USBD_PIPE_HANDLE)Reader;
    Reader->InterruptLength = sizeof(Reader->InterruptBuffer);
    KeInitializeEvent(&Reader->InterruptStopped, NotificationEvent, TRUE);
    Polls = Resets = 0;
    HOST_CHECK(CcidStartInterrupt(Reader) == STATUS_SUCCESS && Polls == 1);
    FinishPoll(Reader, STATUS_SUCCESS, 3);
    HOST_CHECK(Polls == 2 && !Resets && Device->Smartcard.ReaderCapabilities.CurrentState == SCARD_SWALLOWED);

    FinishPoll(Reader, STATUS_UNSUCCESSFUL, 0);
    HOST_CHECK_MSG(Resets == 1, "the halted pipe is not reset");
    HOST_CHECK_MSG(Poll && Polls == 3, "the driver does not wait for card changes any more");
    HOST_CHECK(!KeReadStateEvent(&Reader->InterruptStopped));
    if (Poll)
        FinishPoll(Reader, STATUS_SUCCESS, 2);
    HOST_CHECK_MSG(Device->Smartcard.ReaderCapabilities.CurrentState == SCARD_ABSENT, "a removed card is not noticed");

    if (Poll)
    {
        ULONG BeforeStop = Polls;
        ULONG BeforeResume;
        ULONG i;

        StopInReset = TRUE;
        FinishPoll(Reader, STATUS_UNSUCCESSFUL, 0);
        StopInReset = FALSE;
        HOST_CHECK(Resets == 2 && !Poll && KeReadStateEvent(&Reader->InterruptStopped));
        HOST_CHECK_MSG(Polls == BeforeStop, "stop during reset submitted another poll (%lu to %lu)", (unsigned long)BeforeStop, (unsigned long)Polls);
        BeforeResume = Polls;
        CcidResumeReader(Reader);
        HOST_CHECK(Poll != NULL);
        HOST_CHECK(Polls == BeforeResume + 1);
        HOST_CHECK(!KeReadStateEvent(&Reader->InterruptStopped));
        /* The second one also comes while the USB controller sleeps, so the reader has to go on afterwards */
        for (i = 0; i < 2; i++)
        {
            Resets = Polls = 0;
            FinishPoll(Reader, i ? STATUS_NO_SUCH_DEVICE : STATUS_DEVICE_NOT_CONNECTED, 0);
            HOST_CHECK_MSG(!Resets, "a reader that is gone gets a request to reset its pipe");
            HOST_CHECK(!Polls && !Poll && KeReadStateEvent(&Reader->InterruptStopped));
            CcidPauseReader(Reader);
            Polls = 0;
            CcidResumeReader(Reader);
            HOST_CHECK(Polls == 1 && Poll && !KeReadStateEvent(&Reader->InterruptStopped));
        }
        Resets = Polls = 0;
        ResetStatus = STATUS_UNSUCCESSFUL;
        FinishPoll(Reader, STATUS_UNSUCCESSFUL, 0);
        ResetStatus = STATUS_SUCCESS;
        HOST_CHECK(Resets == 1 && !Polls && !Poll && KeReadStateEvent(&Reader->InterruptStopped));
        CcidPauseReader(Reader);
        CcidResumeReader(Reader);
        Resets = 0;
        for (Polls = 0; Poll && Polls < 20;)
            FinishPoll(Reader, STATUS_UNSUCCESSFUL, 0);
        HOST_CHECK_MSG(Resets == 3 && !Poll, "a pipe that fails every time is reset %lu times", (unsigned long)Resets);
        HOST_CHECK(KeReadStateEvent(&Reader->InterruptStopped));
    }
    CcidPauseReader(Reader);
    HOST_CHECK(!Poll);
    Irp = Packet(Object, IRP_MJ_PNP);
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    HOST_CHECK(CcidPnp(Object, Irp) == STATUS_SUCCESS && !Driver.DeviceObject);
    free(Irp);
    HOST_CHECK(!HostQueuedWorkItems() && HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    Cycle(0);
    Cycle(DO_POWER_PAGABLE);
    FailedPoll();
    return HOST_CHECK_DONE();
}

#else

#include "drivers/bluetooth/bthusb/usb.c"
#include <hostrt.h>
#include "usbdescmodel.h"

static ULONG Parsed;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag) { (void)PoolType; (void)Tag; return Allocate((ULONG)NumberOfBytes); }
VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag) { (void)Tag; Release(P); }

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer, ULONG InputBufferLength,
                                         PVOID OutputBuffer, ULONG OutputBufferLength, BOOLEAN InternalDeviceIoControl, PRKEVENT Event,
                                         PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    (void)DeviceObject; (void)InputBuffer; (void)InputBufferLength; (void)OutputBuffer; (void)OutputBufferLength;
    HOST_CHECK(IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB && InternalDeviceIoControl);
    Stack->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

/* The lower driver answers a descriptor request and nothing else */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PURB Urb = IoGetNextIrpStackLocation(Irp)->Parameters.Others.Argument1;
    NTSTATUS Status = STATUS_NOT_SUPPORTED;

    (void)DeviceObject;
    if (Urb->UrbHeader.Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE)
        Status = AnswerUrb(Urb);
    Irp->UserIosb->Status = Status;
    free(Irp);
    return Status;
}

/* Parsing is where the kept descriptor is first read through */
PUSB_INTERFACE_DESCRIPTOR NTAPI USBD_ParseConfigurationDescriptorEx(PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor, PVOID StartPosition,
                                                                   LONG InterfaceNumber, LONG AlternateSetting, LONG InterfaceClass,
                                                                   LONG InterfaceSubClass, LONG InterfaceProtocol)
{
    (void)StartPosition; (void)InterfaceNumber; (void)AlternateSetting; (void)InterfaceClass; (void)InterfaceSubClass; (void)InterfaceProtocol;
    Parsed++;
    HOST_CHECK_MSG(ConfigurationDescriptor->wTotalLength <= Allocated(ConfigurationDescriptor) &&
                   ConfigurationDescriptor->wTotalLength >= sizeof(USB_CONFIGURATION_DESCRIPTOR),
                   "%s: parses a total length of %u in %u bytes", Scenario, ConfigurationDescriptor->wTotalLength, Allocated(ConfigurationDescriptor));
    return NULL;
}

int main(void)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        static BTHUSB_DEVICE Dev;
        static DEVICE_OBJECT Lower;
        NTSTATUS Status;

        RtlZeroMemory(&Dev, sizeof(Dev));
        Dev.LowerDeviceObject = &Lower;
        Start(i);
        Parsed = 0;
        Status = BthUsbConfigure(&Dev);
        if (Cases[i].Good)
            HOST_CHECK_MSG(Parsed != 0, "%s: refused (%#x)", Scenario, (ULONG)Status);
        else
            HOST_CHECK_MSG(Status == STATUS_DEVICE_DATA_ERROR && Dev.ConfigurationDescriptor == NULL, "%s: status %#x", Scenario, (ULONG)Status);
        Release(Dev.ConfigurationDescriptor);
    }
    return HOST_CHECK_DONE();
}

#endif
