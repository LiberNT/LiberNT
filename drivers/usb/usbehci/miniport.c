/*
 * PROJECT:     LiberNT USB EHCI Miniport Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Registration with the port driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbehci.h"

USBPORT_REGISTRATION_PACKET EHCI_Port;

/* TODO: the test packets of the diagnostic requests */
static
MPSTATUS
NTAPI
EHCI_SendOnePacket(
    _In_ PVOID MiniportExtension,
    _In_ PVOID Parameters,
    _In_ PVOID Data,
    _Inout_ PULONG DataLength,
    _In_ PVOID BufferVA,
    _In_ PVOID BufferPA,
    _In_ ULONG BufferLength,
    _Out_ USBD_STATUS *Status)
{
    UNREFERENCED_PARAMETER(MiniportExtension);
    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(DataLength);
    UNREFERENCED_PARAMETER(BufferVA);
    UNREFERENCED_PARAMETER(BufferPA);
    UNREFERENCED_PARAMETER(BufferLength);
    UNREFERENCED_PARAMETER(Status);

    return MP_STATUS_NOT_SUPPORTED;
}

static
MPSTATUS
NTAPI
EHCI_PassThru(
    _In_ PVOID MiniportExtension,
    _In_ PVOID FunctionGuid,
    _In_ ULONG ParameterLength,
    _Inout_ PVOID Parameters)
{
    UNREFERENCED_PARAMETER(MiniportExtension);
    UNREFERENCED_PARAMETER(FunctionGuid);
    UNREFERENCED_PARAMETER(ParameterLength);
    UNREFERENCED_PARAMETER(Parameters);

    return MP_STATUS_NOT_SUPPORTED;
}

static
VOID
NTAPI
EHCI_Unload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    if (USBPORT_GetHciMn() != USBPORT_HCI_MN)
        return STATUS_INSUFFICIENT_RESOURCES;

    EHCI_Port.MiniPortVersion = USB_MINIPORT_VERSION_EHCI;
    EHCI_Port.MiniPortFlags = USB_MINIPORT_FLAGS_INTERRUPT |
                              USB_MINIPORT_FLAGS_MEMORY_IO |
                              USB_MINIPORT_FLAGS_USB2 |
                              USB_MINIPORT_FLAGS_POLLING |
                              USB_MINIPORT_FLAGS_WAKE_SUPPORT |
                              USB_MINIPORT_FLAGS_DUMP_POLLING |
                              USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE;
    EHCI_Port.MiniPortBusBandwidth = TOTAL_USB20_BUS_BANDWIDTH;
    EHCI_Port.MiniPortExtensionSize = sizeof(EHCI_EXTENSION);
    EHCI_Port.MiniPortEndpointSize = sizeof(EHCI_ENDPOINT);
    EHCI_Port.MiniPortTransferSize = sizeof(EHCI_TRANSFER);
    EHCI_Port.MiniPortResourcesSize = sizeof(EHCI_HC_RESOURCES);

    EHCI_Port.StartController = EHCI_StartController;
    EHCI_Port.StopController = EHCI_StopController;
    EHCI_Port.ResetController = EHCI_ResetController;
    EHCI_Port.SuspendController = EHCI_SuspendController;
    EHCI_Port.ResumeController = EHCI_ResumeController;
    EHCI_Port.CheckController = EHCI_CheckController;
    EHCI_Port.PollController = EHCI_PollController;

    EHCI_Port.InterruptService = EHCI_InterruptService;
    EHCI_Port.InterruptDpc = EHCI_InterruptDpc;
    EHCI_Port.InterruptNextSOF = EHCI_InterruptNextSOF;
    EHCI_Port.EnableInterrupts = EHCI_EnableInterrupts;
    EHCI_Port.DisableInterrupts = EHCI_DisableInterrupts;
    EHCI_Port.FlushInterrupts = EHCI_FlushInterrupts;
    EHCI_Port.Get32BitFrameNumber = EHCI_Get32BitFrameNumber;

    /* TODO: SubmitIsoTransfer, no isochronous endpoint can be opened */
    EHCI_Port.QueryEndpointRequirements = EHCI_QueryEndpointRequirements;
    EHCI_Port.OpenEndpoint = EHCI_OpenEndpoint;
    EHCI_Port.ReopenEndpoint = EHCI_ReopenEndpoint;
    EHCI_Port.RebalanceEndpoint = EHCI_RebalanceEndpoint;
    EHCI_Port.CloseEndpoint = EHCI_CloseEndpoint;
    EHCI_Port.GetEndpointState = EHCI_GetEndpointState;
    EHCI_Port.SetEndpointState = EHCI_SetEndpointState;
    EHCI_Port.GetEndpointStatus = EHCI_GetEndpointStatus;
    EHCI_Port.SetEndpointStatus = EHCI_SetEndpointStatus;
    EHCI_Port.SetEndpointDataToggle = EHCI_SetEndpointDataToggle;
    EHCI_Port.SubmitTransfer = EHCI_SubmitTransfer;
    EHCI_Port.AbortTransfer = EHCI_AbortTransfer;
    EHCI_Port.PollEndpoint = EHCI_PollEndpoint;

    EHCI_Port.QueryCompanionPortInfo = EHCI_QueryCompanionPortInfo;
    EHCI_Port.QueryPortAttributes = EHCI_QueryPortAttributes;
    EHCI_Port.TakePortControl = EHCI_TakePortControl;
    EHCI_Port.StartSendOnePacket = EHCI_SendOnePacket;
    EHCI_Port.EndSendOnePacket = EHCI_SendOnePacket;
    EHCI_Port.PassThru = EHCI_PassThru;

    EHCI_RegisterRootHub(&EHCI_Port);

    DriverObject->DriverUnload = EHCI_Unload;

    return USBPORT_RegisterUSBPortDriver(DriverObject, USB20_MINIPORT_INTERFACE_VERSION, &EHCI_Port);
}
