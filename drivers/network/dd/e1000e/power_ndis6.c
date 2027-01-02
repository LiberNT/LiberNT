/*
 * PROJECT:     LiberNT Intel PRO/1000 Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     NDIS 6.x Power management
 * COPYRIGHT:       2026 Ahmed ARIF (arif.ing@outlook.com)
 *
 * This file implements power management:
 *   - E1000SetPower - Handle power state transitions
 *   - E1000ConfigureWakeOnLan - Setup Wake-on-LAN
 */

#include "e1000.h"

/* ============================================================================
 * E1000SetPower - Handle power state transition
 *
 * Transitions the adapter to the specified power state.
 * ============================================================================ */

NDIS_STATUS
E1000SetPower(
    _In_ PE1000_ADAPTER Adapter,
    _In_ NDIS_DEVICE_POWER_STATE PowerState
    )
{
    NDIS_STATUS Status = NDIS_STATUS_SUCCESS;

    DPRINT1("E1000: SetPower - Transitioning from D%d to D%d\n",
             Adapter->NdisPowerState - NdisDeviceStateD0,
             PowerState - NdisDeviceStateD0);

    if (PowerState == Adapter->NdisPowerState)
    {
        /* Already in requested state */
        return NDIS_STATUS_SUCCESS;
    }

    switch (PowerState)
    {
        case NdisDeviceStateD0:
            /* Wake up - restore full operation */
            Status = E1000PowerUp(Adapter);
            break;

        case NdisDeviceStateD1:
        case NdisDeviceStateD2:
        case NdisDeviceStateD3:
            Status = E1000PowerDown(Adapter, PowerState);
            if (Adapter->WakeOnMagicPacket || Adapter->WakeOnLinkChange)
                E1000ConfigureWakeOnLan(Adapter);
            break;

        default:
            Status = NDIS_STATUS_INVALID_PARAMETER;
            break;
    }

    if (Status == NDIS_STATUS_SUCCESS)
    {
        Adapter->NdisPowerState = PowerState;
        Adapter->CurrentPowerState = (E1000_POWER_STATE)(PowerState - NdisDeviceStateD0);
    }

    return Status;
}


/* ============================================================================
 * E1000PowerUp - Restore adapter to D0 state
 * ============================================================================ */

NDIS_STATUS
E1000PowerUp(
    _In_ PE1000_ADAPTER Adapter
    )
{
    NDIS_STATUS Status;

    DPRINT("E1000: PowerUp - Restoring to D0\n");

    /* Reset and reinitialize hardware */
    Status = E1000ResetHardware(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        DPRINT1("E1000: PowerUp failed - Hardware reset error 0x%08x\n", Status);
        return Status;
    }

    E1000_WRITE_REG(Adapter, E1000_REG_WUC, 0);
    E1000_WRITE_REG(Adapter, E1000_REG_WUFC, 0);
    E1000_WRITE_REG(Adapter, E1000_REG_WUS, 0xFFFFFFFF);

    E1000RestoreInterruptConfiguration(Adapter);

    if (!Adapter->IsIgc)
        E1000RestartQueues(Adapter);

    /* Restore link */
    Status = E1000SetupLink(Adapter);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        DPRINT1("E1000: PowerUp warning - Link setup returned 0x%08x\n", Status);
        /* Non-fatal - link may come up later */
    }

    /* Restore packet filter */
    E1000SetPacketFilter(Adapter, Adapter->PacketFilter);

    /* Restore multicast list */
    E1000SetMulticastList(Adapter, Adapter->MulticastList[0], Adapter->MulticastCount);

    /* Re-enable interrupts */
    E1000EnableInterrupts(Adapter);

    /* Mark as started */
    InterlockedOr(&Adapter->Flags, E1000_FLAG_ADAPTER_STARTED);

    DPRINT1("E1000: PowerUp complete\n");

    return NDIS_STATUS_SUCCESS;
}


/* ============================================================================
 * E1000PowerDown - Transition adapter to low power state
 * ============================================================================ */

NDIS_STATUS
E1000PowerDown(
    _In_ PE1000_ADAPTER Adapter,
    _In_ NDIS_DEVICE_POWER_STATE PowerState
    )
{
    DPRINT("E1000: PowerDown - Entering D%d\n", PowerState - NdisDeviceStateD0);

    /* Mark as not started */
    InterlockedAnd(&Adapter->Flags, ~E1000_FLAG_ADAPTER_STARTED);

    /* Disable interrupts */
    E1000DisableInterrupts(Adapter);

    if (Adapter->IoBase != NULL)
    {
        /* Stop transmit and receive */
        E1000_WRITE_REG(Adapter, E1000_REG_TCTL, 0);
        E1000_WRITE_REG(Adapter, E1000_REG_RCTL, 0);

        /* For D3, we might need to set device to lowest power */
        if (PowerState == NdisDeviceStateD3 && !Adapter->WakeOnMagicPacket && !Adapter->WakeOnLinkChange)
        {
            ULONG CtrlValue;

            /* Disable receiver and transmitter */
            CtrlValue = E1000_READ_REG(Adapter, E1000_REG_CTRL);
            CtrlValue &= ~(E1000_CTRL_SLU);  /* Clear Set Link Up */
            E1000_WRITE_REG(Adapter, E1000_REG_CTRL, CtrlValue);
        }
    }

    DPRINT1("E1000: PowerDown complete\n");

    return NDIS_STATUS_SUCCESS;
}


/* ============================================================================
 * E1000ConfigureWakeOnLan - Setup Wake-on-LAN
 *
 * Configures the hardware for wake-on-LAN capability.
 * ============================================================================ */

VOID
E1000ConfigureWakeOnLan(
    _In_ PE1000_ADAPTER Adapter
    )
{
    ULONG Filters = 0;

    if (Adapter->IoBase == NULL)
    {
        return;
    }

    DPRINT("E1000: Configuring Wake-on-LAN - Magic=%d, Link=%d\n",
             Adapter->WakeOnMagicPacket, Adapter->WakeOnLinkChange);

    if (Adapter->WakeOnMagicPacket)
        Filters |= E1000_WUFC_MAG;
    if (Adapter->WakeOnLinkChange)
        Filters |= E1000_WUFC_LNKC;
    ASSERT(Filters != 0);

    /* For magic packet wake, ensure MAC address is in RAL/RAH */
    /* (Should already be programmed, but ensure it's valid) */
    if (Adapter->WakeOnMagicPacket)
    {
        ULONG RalValue, RahValue;

        RalValue = ((ULONG)Adapter->CurrentMacAddress[0]) |
                   ((ULONG)Adapter->CurrentMacAddress[1] << 8) |
                   ((ULONG)Adapter->CurrentMacAddress[2] << 16) |
                   ((ULONG)Adapter->CurrentMacAddress[3] << 24);

        RahValue = ((ULONG)Adapter->CurrentMacAddress[4]) |
                   ((ULONG)Adapter->CurrentMacAddress[5] << 8) |
                   E1000_RAH_AV;  /* Address Valid */

        E1000_WRITE_REG(Adapter, E1000_REG_RAL0, RalValue);
        E1000_WRITE_REG(Adapter, E1000_REG_RAH0, RahValue);
    }

    E1000_WRITE_REG(Adapter, E1000_REG_WUS, 0xFFFFFFFF);
    E1000_WRITE_REG(Adapter, E1000_REG_WUFC, Filters);
    E1000_WRITE_REG(Adapter, E1000_REG_WUC, E1000_WUC_PME_EN);

    /* The filters work on what the receiver accepts, so it stays on, without a buffer to write to */
    if (Adapter->IsIgc)
        E1000_WRITE_REG(Adapter, E1000_REG_IGC_RXDCTL,
                        E1000_READ_REG(Adapter, E1000_REG_IGC_RXDCTL) & ~E1000_IGC_DCTL_ENABLE);
    else
        E1000_WRITE_REG(Adapter, E1000_REG_RDT, E1000_READ_REG(Adapter, E1000_REG_RDH));
    E1000_WRITE_REG(Adapter, E1000_REG_RCTL, E1000_RCTL_EN | E1000_RCTL_BAM);

    DPRINT1("E1000: Wake-on-LAN configured - WUFC=0x%08x\n", Filters);
}

static BOOLEAN
E1000ReadConfig(
    _In_ PE1000_ADAPTER Adapter,
    _In_ ULONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length
    )
{
    ASSERT(Offset + Length <= 256);
    return Adapter->BusInterface.GetBusData(Adapter->BusInterface.Context, PCI_WHICHSPACE_CONFIG, Buffer, Offset, Length) == Length;
}

/* Whether the device can signal a wake from D3, by its PCI power management capability */
BOOLEAN
E1000WakesFromD3(
    _In_ PE1000_ADAPTER Adapter
    )
{
    PCI_CAPABILITIES_HEADER Header;
    USHORT Status;
    PCI_PMC Pmc;
    UCHAR Offset;
    ULONG Count;

    C_ASSERT(sizeof(PCI_PMC) == sizeof(USHORT));

    /* TODO: PCH adapters wake through the PHY, which is not programmed for it */
    if (Adapter->IsPchLan || !Adapter->BusInterfaceValid || Adapter->BusInterface.GetBusData == NULL)
        return FALSE;

    if (!E1000ReadConfig(Adapter, FIELD_OFFSET(PCI_COMMON_CONFIG, Status), &Status, sizeof(Status)) ||
        !(Status & PCI_STATUS_CAPABILITIES_LIST) ||
        !E1000ReadConfig(Adapter, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr), &Offset, sizeof(Offset)))
    {
        return FALSE;
    }

    for (Count = 0; Count < (256 - PCI_COMMON_HDR_LENGTH) / sizeof(ULONG); Count++)
    {
        Offset &= ~3;
        if (Offset < PCI_COMMON_HDR_LENGTH || !E1000ReadConfig(Adapter, Offset, &Header, sizeof(Header)))
            return FALSE;
        if (Header.CapabilityID == PCI_CAPABILITY_ID_POWER_MANAGEMENT)
        {
            return E1000ReadConfig(Adapter, Offset + FIELD_OFFSET(PCI_PM_CAPABILITY, PMC), &Pmc, sizeof(Pmc)) &&
                   (Pmc.Support.PMED3Hot || Pmc.Support.PMED3Cold);
        }
        Offset = Header.Next;
    }
    return FALSE;
}
