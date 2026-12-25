/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device without a function level reset is reset through its power state when that resets it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/pcip/pcip.c"
#include <hostrt.h>

#define POWER_AT 0x50
#define EXPRESS_AT 0x64

static DEVICE_OBJECT Pdo;
static PCIP_EXTENSION Extension;
static DEVICE_OBJECT ProxyDevice;
static UCHAR Config[256];
static ULONG Resets, Requests, LevelResets;
static DEVICE_POWER_STATE States[8];
static NTSTATUS LevelStatus, SleepStatus, WakeStatus, RequestStatus;
static BOOLEAN StaysAwake, LosesPower;

static ULONG NTAPI ReadConfig(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(DataType == PCI_WHICHSPACE_CONFIG && Offset + Length <= sizeof(Config));
    if (LosesPower && Requests == 1)
        RtlFillMemory(Buffer, Length, 0xFF);
    else
        RtlCopyMemory(Buffer, &Config[Offset], Length);
    return Length;
}

static ULONG NTAPI WriteConfig(PVOID Context, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK_MSG(FALSE, "the proxy wrote %lu bytes at 0x%lx instead of leaving the state to the bus driver", (unsigned long)Length, (unsigned long)Offset);
    return Length;
}

static NTSTATUS NTAPI LevelReset(PVOID Context, DEVICE_RESET_TYPE Type, ULONG Flags, PVOID Parameters)
{
    HOST_CHECK(Context == &Config && Type == FunctionLevelDeviceReset);
    LevelResets++;
    return LevelStatus;
}

/* The bus driver moves the function between D0 and D3hot, and the function resets itself on the way back if it says so */
NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    PPCI_PMCSR Control = (PPCI_PMCSR)&Config[POWER_AT + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR)];
    IO_STATUS_BLOCK IoStatus = { { PowerState.DeviceState == PowerDeviceD0 ? WakeStatus : SleepStatus } };

    HOST_CHECK(DeviceObject == &Pdo && MinorFunction == IRP_MN_SET_POWER && CompletionFunction != NULL);
    if (!NT_SUCCESS(RequestStatus))
        return RequestStatus;
    if (Requests < RTL_NUMBER_OF(States))
        States[Requests] = PowerState.DeviceState;
    Requests++;
    if (NT_SUCCESS(IoStatus.Status) && !StaysAwake)
    {
        if (PowerState.DeviceState == PowerDeviceD0 && Control->PowerState == 3 && !Control->NoSoftReset)
            Resets++;
        Control->PowerState = PowerState.DeviceState - PowerDeviceD0;
    }
    CompletionFunction(DeviceObject, MinorFunction, PowerState, Context, &IoStatus);
    return STATUS_PENDING;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) {}
NTSTATUS NTAPI IoAcquireRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size) { return STATUS_SUCCESS; }
VOID NTAPI IoReleaseRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size) {}

static VOID Prepare(BOOLEAN PowerCapability, BOOLEAN NoSoftReset, BOOLEAN Interface)
{
    PPCI_COMMON_HEADER Header = (PPCI_COMMON_HEADER)Config;
    PPCI_PM_CAPABILITY Power = (PPCI_PM_CAPABILITY)&Config[POWER_AT];

    RtlZeroMemory(Config, sizeof(Config));
    Header->Status = PCI_STATUS_CAPABILITIES_LIST;
    Header->u.type0.CapabilitiesPtr = PowerCapability ? POWER_AT : EXPRESS_AT;
    Power->Header.CapabilityID = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
    Power->Header.Next = EXPRESS_AT;
    Power->PMCSR.ControlStatus.NoSoftReset = NoSoftReset;
    Config[EXPRESS_AT] = PCI_CAPABILITY_ID_PCI_EXPRESS;

    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.PhysicalDeviceObject = &Pdo;
    Extension.Started = TRUE;
    Extension.Bus.Context = &Config;
    Extension.Bus.GetBusData = ReadConfig;
    Extension.Bus.SetBusData = WriteConfig;
    if (Interface)
    {
        Extension.Reset.Context = &Config;
        Extension.Reset.DeviceReset = LevelReset;
    }
    Resets = Requests = LevelResets = 0;
    LevelStatus = STATUS_NOT_SUPPORTED;
    SleepStatus = WakeStatus = RequestStatus = STATUS_SUCCESS;
    StaysAwake = LosesPower = FALSE;
}

/* What the hypervisor does: claim the device, reset it */
static NTSTATUS Reset(VOID)
{
    static IO_STACK_LOCATION Stack[2];
    static HV_PCI_PROXY Claim;
    static IRP Irp;

    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(Stack, sizeof(Stack));
    ProxyDevice.DeviceExtension = &Extension;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[1];
    Irp.RequestorMode = KernelMode;
    Irp.UserBuffer = &Claim;
    Stack[1].Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_HV_PCI_CLAIM;
    Stack[1].Parameters.DeviceIoControl.OutputBufferLength = sizeof(Claim);
    HOST_CHECK(PcipInternalControl(&ProxyDevice, &Irp) == STATUS_SUCCESS);
    if (Claim.Reset.DeviceReset == NULL)
        return STATUS_NOT_SUPPORTED;
    return Claim.Reset.DeviceReset(Claim.Reset.Context, FunctionLevelDeviceReset, 0, NULL);
}

static VOID CheckCycle(NTSTATUS Status, NTSTATUS Expected, ULONG ExpectedResets, const char *Name)
{
    HOST_CHECK_MSG(Status == Expected, "%s: the reset returned 0x%08x, not 0x%08x", Name, Status, Expected);
    HOST_CHECK_MSG(Resets == ExpectedResets, "%s: %lu resets, not %lu", Name, (unsigned long)Resets, (unsigned long)ExpectedResets);
    HOST_CHECK_MSG(Requests == 0 || (Requests == 2 && States[0] == PowerDeviceD3 && States[1] == PowerDeviceD0),
                   "%s: %lu power requests", Name, (unsigned long)Requests);
    HOST_CHECK_MSG(LosesPower || ((PPCI_PM_CAPABILITY)&Config[POWER_AT])->PMCSR.ControlStatus.PowerState == 0 || !NT_SUCCESS(WakeStatus),
                   "%s: the device is left asleep", Name);
}

int main(void)
{
    BOOLEAN Interface;

    for (Interface = FALSE; Interface <= TRUE; Interface++)
    {
        Prepare(TRUE, FALSE, Interface);
        CheckCycle(Reset(), STATUS_SUCCESS, 1, "resets on its way back to D0");

        Prepare(TRUE, TRUE, Interface);
        CheckCycle(Reset(), STATUS_NOT_SUPPORTED, 0, "keeps its state in D3hot");
        HOST_CHECK(Requests == 0);

        Prepare(FALSE, FALSE, Interface);
        CheckCycle(Reset(), STATUS_NOT_SUPPORTED, 0, "has no power states");
        HOST_CHECK(Requests == 0);

        Prepare(TRUE, FALSE, Interface);
        StaysAwake = TRUE;
        CheckCycle(Reset(), STATUS_NOT_SUPPORTED, 0, "is kept awake by the bus driver");

        Prepare(TRUE, FALSE, Interface);
        LosesPower = TRUE;
        CheckCycle(Reset(), STATUS_SUCCESS, 1, "loses its power in D3");

        Prepare(TRUE, FALSE, Interface);
        SleepStatus = STATUS_DEVICE_CONFIGURATION_ERROR;
        CheckCycle(Reset(), STATUS_DEVICE_CONFIGURATION_ERROR, 0, "cannot go to D3");

        Prepare(TRUE, FALSE, Interface);
        WakeStatus = STATUS_DEVICE_CONFIGURATION_ERROR;
        CheckCycle(Reset(), STATUS_DEVICE_CONFIGURATION_ERROR, 0, "does not come back");

        Prepare(TRUE, FALSE, Interface);
        RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
        CheckCycle(Reset(), STATUS_INSUFFICIENT_RESOURCES, 0, "no memory for the request");
    }

    /* With a function level reset the power state is left alone, whatever comes of it */
    Prepare(TRUE, FALSE, TRUE);
    LevelStatus = STATUS_SUCCESS;
    CheckCycle(Reset(), STATUS_SUCCESS, 0, "function level reset");
    HOST_CHECK(LevelResets == 1 && Requests == 0);

    Prepare(TRUE, FALSE, TRUE);
    LevelStatus = STATUS_DEVICE_CONFIGURATION_ERROR;
    CheckCycle(Reset(), STATUS_DEVICE_CONFIGURATION_ERROR, 0, "function level reset that fails");
    HOST_CHECK(LevelResets == 1 && Requests == 0);
    return HOST_CHECK_DONE();
}
