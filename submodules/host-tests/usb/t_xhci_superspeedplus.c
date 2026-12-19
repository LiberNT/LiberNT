/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify xHCI SuperSpeedPlus port detection, EP0 MPS enforcement, and root-hub speed reporting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbxhci/usbxhci.c"
#include "drivers/usb/usbxhci/tt.c"
#include <hostrt.h>

static XHCI_EXTENSION Extension;
static XHCI_OPERATIONAL_REGISTERS OpRegs;
static UCHAR InputCtxBuffer[4096];
static UCHAR DeviceCtxBuffer[4096];

static ULONG MakePortSc(ULONG Speed)
{
    return XHCI_PORTSC_CCS | XHCI_PORTSC_PED | XHCI_PORTSC_PP |
           ((Speed << XHCI_PORTSC_SPEED_SHIFT) & XHCI_PORTSC_SPEED_MASK);
}

static VOID CheckPortIsSuperSpeed(ULONG Speed, BOOLEAN Expected)
{
    BOOLEAN Actual;

    OpRegs.PortRegister[1].PortStatusAndControl = MakePortSc(Speed);
    Actual = XHCI_PortIsSuperSpeed(&Extension, 2);
    HOST_CHECK_MSG(Actual == Expected,
                   "XHCI_PortIsSuperSpeed(speed=%u): got %u, expected %u",
                   Speed,
                   Actual ? 1u : 0u,
                   Expected ? 1u : 0u);
}

static VOID CheckDefaultControlContext(ULONG PortSpeed, ULONG ExpectedMps)
{
    XHCI_DEVICE_SLOT Slot;
    USBPORT_ENDPOINT_PROPERTIES Properties;
    PXHCI_SLOT_CONTEXT SlotCtx;
    PXHCI_ENDPOINT_CONTEXT EpCtx;
    ULONG ActualSpeed;
    ULONG ActualMps;

    RtlZeroMemory(&Slot, sizeof(Slot));
    RtlZeroMemory(&Properties, sizeof(Properties));

    Slot.SlotId = 1;
    Slot.InputContext.VirtualAddress = InputCtxBuffer;
    Slot.InputContext.Length = sizeof(InputCtxBuffer);
    Slot.DeviceContext.VirtualAddress = DeviceCtxBuffer;
    Slot.DeviceContext.Length = sizeof(DeviceCtxBuffer);

    Properties.PortNumber = 2;
    Properties.RootPortNumber = 2;
    Properties.RouteString = 0;
    Properties.DeviceSpeed = UsbFullSpeed;
    Properties.MaxPacketSize = 8;

    OpRegs.PortRegister[1].PortStatusAndControl = MakePortSc(PortSpeed);
    XHCI_PrepareDefaultControlContext(&Extension, &Slot, &Properties);

    SlotCtx = XHCI_GetInputSlotContextVa(&Extension, InputCtxBuffer);
    EpCtx = XHCI_GetInputEndpointContextVa(&Extension, InputCtxBuffer, 0);

    ActualSpeed = (SlotCtx->DevInfo & XHCI_SLOT_SPEED_MASK) >> XHCI_SLOT_SPEED_SHIFT;
    ActualMps = (EpCtx->EpInfo2 & XHCI_EPCTX_MAX_PACKET_MASK) >> XHCI_EPCTX_MAX_PACKET_SHIFT;

    HOST_CHECK_MSG(ActualSpeed == PortSpeed,
                   "SlotCtx speed for port speed %u: got %u, expected %u",
                   PortSpeed,
                   ActualSpeed,
                   PortSpeed);
    HOST_CHECK_MSG(ActualMps == ExpectedMps,
                   "EP0 MPS for port speed %u: got %u, expected %u",
                   PortSpeed,
                   ActualMps,
                   ExpectedMps);
}

static VOID CheckRootHubSpeed(ULONG PortSpeed, ULONG ExpectedNegotiated)
{
    USB_PORT_STATUS_AND_CHANGE PortStatus;
    ULONG Actual;

    RtlZeroMemory(&PortStatus, sizeof(PortStatus));
    XHCI_RH_UpdatePortStatusFields(&Extension, 2, MakePortSc(PortSpeed), &PortStatus);

    Actual = PortStatus.PortStatus.Usb30PortStatus.NegotiatedDeviceSpeed;
    HOST_CHECK_MSG(Actual == ExpectedNegotiated,
                   "NegotiatedDeviceSpeed for port speed %u: got %u, expected %u",
                   PortSpeed,
                   Actual,
                   ExpectedNegotiated);
}

int main(void)
{
    static const ULONG ExtendedSpeedIds[] = { 5, 6, 7, 8, 15 };
    ULONG Index;

    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(&OpRegs, sizeof(OpRegs));
    Extension.OperationalRegisters = &OpRegs;
    Extension.NumberOfPorts = 4;
    Extension.ContextSize = 64;
    Extension.PortProtocol[2] = 3;

    CheckPortIsSuperSpeed(0, FALSE);
    CheckPortIsSuperSpeed(XHCI_PORTSC_SPEED_FULL, FALSE);
    CheckPortIsSuperSpeed(XHCI_PORTSC_SPEED_LOW, FALSE);
    CheckPortIsSuperSpeed(XHCI_PORTSC_SPEED_HIGH, FALSE);
    CheckPortIsSuperSpeed(XHCI_PORTSC_SPEED_SUPER, TRUE);
    for (Index = 0; Index < RTL_NUMBER_OF(ExtendedSpeedIds); Index++)
        CheckPortIsSuperSpeed(ExtendedSpeedIds[Index], TRUE);

    CheckDefaultControlContext(XHCI_PORTSC_SPEED_FULL, 8);
    CheckDefaultControlContext(XHCI_PORTSC_SPEED_HIGH, USB_DEFAULT_MAX_PACKET);
    CheckDefaultControlContext(XHCI_PORTSC_SPEED_SUPER, 512);
    for (Index = 0; Index < RTL_NUMBER_OF(ExtendedSpeedIds); Index++)
        CheckDefaultControlContext(ExtendedSpeedIds[Index], 512);

    CheckRootHubSpeed(0, 0);
    CheckRootHubSpeed(XHCI_PORTSC_SPEED_FULL, 1);
    CheckRootHubSpeed(XHCI_PORTSC_SPEED_LOW, 2);
    CheckRootHubSpeed(XHCI_PORTSC_SPEED_HIGH, 3);
    CheckRootHubSpeed(XHCI_PORTSC_SPEED_SUPER, 4);
    for (Index = 0; Index < RTL_NUMBER_OF(ExtendedSpeedIds); Index++)
        CheckRootHubSpeed(ExtendedSpeedIds[Index], 4);

    Extension.PortProtocol[2] = 2;
    CheckPortIsSuperSpeed(ExtendedSpeedIds[0], FALSE);
    CheckDefaultControlContext(ExtendedSpeedIds[0], 8);
    CheckRootHubSpeed(ExtendedSpeedIds[0], 0);

    return HOST_CHECK_DONE();
}
