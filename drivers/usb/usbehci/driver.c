/*
 * PROJECT:     LiberNT driver for USB 2.0 host controllers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registration with the port driver
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "ehci.h"

USBPORT_REGISTRATION_PACKET EhciPacket =
{
    .MiniPortVersion = USB_MINIPORT_VERSION_EHCI,
    .MiniPortFlags = USB_MINIPORT_FLAGS_INTERRUPT | USB_MINIPORT_FLAGS_MEMORY_IO | USB_MINIPORT_FLAGS_USB2 | USB_MINIPORT_FLAGS_POLLING |
                     USB_MINIPORT_FLAGS_WAKE_SUPPORT | USB_MINIPORT_FLAGS_DUMP_POLLING | USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE,
    .MiniPortBusBandwidth = TOTAL_USB20_BUS_BANDWIDTH,
    .MiniPortExtensionSize = sizeof(EHCI_HOST),
    .MiniPortEndpointSize = sizeof(EHCI_PIPE),
    .MiniPortTransferSize = sizeof(EHCI_JOB),
    .MiniPortResourcesSize = sizeof(EHCI_MEMORY),

    .StartController = EhciStartController,
    .StopController = EhciStopController,
    .SuspendController = EhciSuspendController,
    .ResumeController = EhciResumeController,
    .ResetController = EhciResetController,
    .CheckController = EhciCheckController,

    .InterruptService = EhciInterruptService,
    .InterruptDpc = EhciInterruptDpc,
    .EnableInterrupts = EhciEnableInterrupts,
    .DisableInterrupts = EhciDisableInterrupts,
    .FlushInterrupts = EhciFlushInterrupts,
    .InterruptNextSOF = EhciInterruptNextSOF,
    .PollController = EhciPollController,
    .Get32BitFrameNumber = EhciGetFrameNumber,

    .QueryEndpointRequirements = EhciQueryEndpointRequirements,
    .OpenEndpoint = EhciOpenEndpoint,
    .ReopenEndpoint = EhciReopenEndpoint,
    .RebalanceEndpoint = EhciRebalanceEndpoint,
    .CloseEndpoint = EhciCloseEndpoint,
    .GetEndpointState = EhciGetEndpointState,
    .SetEndpointState = EhciSetEndpointState,
    .GetEndpointStatus = EhciGetEndpointStatus,
    .SetEndpointStatus = EhciSetEndpointStatus,
    .SetEndpointDataToggle = EhciSetEndpointDataToggle,

    /* TODO: isochronous transfers */
    .SubmitTransfer = EhciSubmitTransfer,
    .AbortTransfer = EhciAbortTransfer,
    .PollEndpoint = EhciPollEndpoint,

    .RH_GetRootHubData = EhciGetRootHubData,
    .RH_GetStatus = EhciGetStatus,
    .RH_GetHubStatus = EhciGetHubStatus,
    .RH_GetPortStatus = EhciGetPortStatus,
    .RH_SetFeaturePortReset = EhciResetPort,
    .RH_SetFeaturePortPower = EhciPowerPort,
    .RH_SetFeaturePortEnable = EhciEnablePort,
    .RH_SetFeaturePortSuspend = EhciSuspendPort,
    .RH_ClearFeaturePortEnable = EhciDisablePort,
    .RH_ClearFeaturePortPower = EhciUnpowerPort,
    .RH_ClearFeaturePortSuspend = EhciResumePort,
    .RH_ClearFeaturePortEnableChange = EhciClearEnableChange,
    .RH_ClearFeaturePortConnectChange = EhciClearConnectChange,
    .RH_ClearFeaturePortResetChange = EhciClearResetChange,
    .RH_ClearFeaturePortSuspendChange = EhciClearSuspendChange,
    .RH_ClearFeaturePortOvercurrentChange = EhciClearOvercurrentChange,
    .RH_EnableIrq = EhciEnableHubInterrupt,
    .RH_DisableIrq = EhciDisableHubInterrupt,
    .RH_ChirpRootPort = EhciChirpPort,
    .TakePortControl = EhciTakePortControl,
    .QueryCompanionPortInfo = EhciQueryCompanionPortInfo,
    .QueryPortAttributes = EhciQueryPortAttributes
};

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    if (USBPORT_GetHciMn() != USBPORT_HCI_MN)
        return STATUS_REVISION_MISMATCH;
    return USBPORT_RegisterUSBPortDriver(DriverObject, USB20_MINIPORT_INTERFACE_VERSION, &EhciPacket);
}
