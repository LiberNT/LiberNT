/*
 * PROJECT:     LiberNT Intel Network Kernel Debugger Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Polled Intel 8254x, 82574, I218 and I225 Ethernet controller driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "kd8086.h"
#include "basicnic.h"

#define E1K_DEVICE_82574L 0x10D3

static const USHORT E1kDeviceIds[] =
{
    0x1000, 0x1001, 0x1004, 0x1008, 0x1009, 0x100A, 0x100C, 0x100D,
    0x100E, 0x100F, 0x1010, 0x1011, 0x1012, 0x1013, 0x1014, 0x1015,
    0x1016, 0x1017, 0x1018, 0x1019, 0x101A, 0x101D, 0x101E, 0x1026,
    0x1027, 0x1028, 0x1075, 0x1076, 0x1077, 0x1078, 0x1079, 0x107A,
    0x107B, 0x107C, 0x108A, 0x1099, 0x10B5
};

static const USHORT E1kIgbDeviceIds[] =
{
    0x10A7, 0x10A9, 0x10D6,
    0x10C9, 0x10E6, 0x10E7, 0x10E8, 0x150A, 0x150D, 0x1518, 0x1526,
    0x150E, 0x150F, 0x1510, 0x1511, 0x1516, 0x1527,
    0x1521, 0x1522, 0x1523, 0x1524,
    0x1533, 0x1536, 0x1537, 0x1538, 0x1539, 0x157B, 0x157C
};

static const USHORT E1kIgcDeviceIds[] =
{
    0x0D9F, 0x125B, 0x125C, 0x125D, 0x125E, 0x15F2, 0x15F3, 0x15F7,
    0x15F8, 0x3100, 0x3101, 0x3102, 0x5502, 0x5503
};

static const struct
{
    USHORT DeviceId;
    E1K_PCH_GENERATION Generation;
} E1kPchDevices[] =
{
    { 0x15A0, E1kPchLpt },
    { 0x15F9, E1kPchTgp },
    { 0x1A1C, E1kPchTgp },
};

static
ULONG
E1kRead(
    _In_ PE1K_ADAPTER Adapter,
    _In_ ULONG Register)
{
    return KdNetExtensibilityImports->ReadRegisterULong((PULONG)(Adapter->Registers + Register));
}

static
VOID
E1kWrite(
    _In_ PE1K_ADAPTER Adapter,
    _In_ ULONG Register,
    _In_ ULONG Value)
{
    KdNetExtensibilityImports->WriteRegisterULong((PULONG)(Adapter->Registers + Register), Value);
}

static
VOID
E1kStall(
    _In_ ULONG Microseconds)
{
    KdNetExtensibilityImports->StallExecutionProcessor(Microseconds);
}

static
ULONG64
E1kPhysical(
    _In_ PVOID Address)
{
    return (ULONG64)KdNetExtensibilityImports->GetPhysicalAddress(Address).QuadPart;
}

static
ULONG
E1kAlignedAdapterSize(VOID)
{
    return (sizeof(E1K_ADAPTER) + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}

static
ULONG
E1kRingSize(VOID)
{
    ULONG Size = E1K_RX_COUNT * sizeof(E1K_RX_DESCRIPTOR) + E1K_TX_COUNT * sizeof(E1K_TX_DESCRIPTOR);

    return (Size + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}

E1K_CLASS
E1kClassifyDevice(
    _In_ PDEBUG_DEVICE_DESCRIPTOR Device)
{
    ULONG i;

    if (Device->VendorID != 0x8086)
        return E1kClassNone;

    if (Device->DeviceID == E1K_DEVICE_82574L)
        return E1kClass82574;

    for (i = 0; i < RTL_NUMBER_OF(E1kDeviceIds); i++)
    {
        if (E1kDeviceIds[i] == Device->DeviceID)
            return E1kClass8254x;
    }

    for (i = 0; i < RTL_NUMBER_OF(E1kIgbDeviceIds); i++)
    {
        if (E1kIgbDeviceIds[i] == Device->DeviceID)
            return E1kClassIgb;
    }

    for (i = 0; i < RTL_NUMBER_OF(E1kPchDevices); i++)
    {
        if (E1kPchDevices[i].DeviceId == Device->DeviceID)
            return E1kClassPch;
    }

    for (i = 0; i < RTL_NUMBER_OF(E1kIgcDeviceIds); i++)
    {
        if (E1kIgcDeviceIds[i] == Device->DeviceID)
            return E1kClassIgc;
    }

    return E1kClassNone;
}

static
BOOLEAN
E1kAdvancedQueues(
    _In_ PE1K_ADAPTER Adapter)
{
    return Adapter->Class == E1kClassIgb || Adapter->Class == E1kClassIgc;
}

static
VOID
E1kMaskInterrupts(
    _In_ PE1K_ADAPTER Adapter)
{
    E1kWrite(Adapter, Adapter->Class == E1kClassIgc ? IGC_REG_IMC : E1K_REG_IMC, 0xFFFFFFFF);
}

static
VOID
E1kClearInterrupts(
    _In_ PE1K_ADAPTER Adapter)
{
    E1kRead(Adapter, Adapter->Class == E1kClassIgc ? IGC_REG_ICR : E1K_REG_ICR);
}

static
E1K_PCH_GENERATION
E1kPchGeneration(
    _In_ USHORT DeviceId)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(E1kPchDevices); i++)
    {
        if (E1kPchDevices[i].DeviceId == DeviceId)
            return E1kPchDevices[i].Generation;
    }

    return E1kPchLpt;
}

static
VOID
E1kArmReceive(
    _In_ PE1K_ADAPTER Adapter,
    _In_ ULONG Index)
{
    volatile E1K_RX_ADVANCED_DESCRIPTOR *Advanced = (PVOID)&Adapter->RxRing[Index];

    if (E1kAdvancedQueues(Adapter))
    {
        Advanced->StatusError = 0;
        Advanced->Length = 0;
        Advanced->Vlan = 0;
        Advanced->Address = E1kPhysical(Adapter->RxBuffers + Index * E1K_BUFFER_SIZE);
    }
    else
    {
        Adapter->RxRing[Index].Status = 0;
    }

    KeMemoryBarrier();
}

static
BOOLEAN
E1kReceiveDone(
    _In_ PE1K_ADAPTER Adapter,
    _In_ ULONG Index,
    _Out_ PULONG Length,
    _Out_ PBOOLEAN Valid)
{
    volatile E1K_RX_ADVANCED_DESCRIPTOR *Advanced = (PVOID)&Adapter->RxRing[Index];
    volatile E1K_RX_DESCRIPTOR *Descriptor = &Adapter->RxRing[Index];
    ULONG Status;

    if (E1kAdvancedQueues(Adapter))
    {
        Status = Advanced->StatusError;
        if (!(Status & E1K_RXD_STATUS_DD))
            return FALSE;

        *Length = Advanced->Length;
        *Valid = (Status & E1K_RXD_STATUS_EOP) && !(Status & E1K_RXD_ADVANCED_ERROR);
        return TRUE;
    }

    Status = Descriptor->Status;
    if (!(Status & E1K_RXD_STATUS_DD))
        return FALSE;

    *Length = Descriptor->Length;
    *Valid = (Status & E1K_RXD_STATUS_EOP) && !Descriptor->Errors;
    return TRUE;
}

static
BOOLEAN
E1kPhyAccessAt(
    _In_ PE1K_ADAPTER Adapter,
    _In_ ULONG PhyAddress,
    _In_ ULONG Command,
    _Out_ PUSHORT Value)
{
    ULONG Data, i;

    E1kWrite(Adapter, E1K_REG_MDIC, Command | PhyAddress);
    for (i = 0; i < 200; i++)
    {
        E1kStall(50);
        Data = E1kRead(Adapter, E1K_REG_MDIC);
        if (Data & E1K_MDIC_READY)
        {
            *Value = (USHORT)Data;
            return !(Data & E1K_MDIC_ERROR);
        }
    }

    return FALSE;
}

static
BOOLEAN
E1kPhyAccess(
    _In_ PE1K_ADAPTER Adapter,
    _In_ ULONG Command,
    _Out_ PUSHORT Value)
{
    return E1kPhyAccessAt(Adapter, E1K_MDIC_ADDRESS, Command, Value);
}

static
VOID
E1kRestartNegotiation(
    _In_ PE1K_ADAPTER Adapter)
{
    USHORT Control, Ignored;

    if (!E1kPhyAccess(Adapter, E1K_MDIC_READ | (E1K_PHY_CONTROL << E1K_MDIC_REGISTER), &Control))
        return;

    Control |= E1K_PHY_CONTROL_AUTONEG | E1K_PHY_CONTROL_RESTART;
    E1kPhyAccess(Adapter, E1K_MDIC_WRITE | (E1K_PHY_CONTROL << E1K_MDIC_REGISTER) | Control, &Ignored);
}

static
BOOLEAN
E1kPchResetBlocked(
    _In_ PE1K_ADAPTER Adapter)
{
    ULONG i;

    for (i = 0; i < 30; i++)
    {
        if (E1kRead(Adapter, E1K_REG_FWSM) & E1K_FWSM_RSPCIPHY)
            return FALSE;

        E1kStall(10000);
    }

    return TRUE;
}

static
BOOLEAN
E1kPchAcquire(
    _In_ PE1K_ADAPTER Adapter)
{
    ULONG Value = 0, i;

    for (i = 0; i < 100; i++)
    {
        Value = E1kRead(Adapter, E1K_REG_EXTCNF_CTRL);
        if (!(Value & E1K_EXTCNF_CTRL_SWFLAG))
            break;

        E1kStall(1000);
    }

    if (i == 100)
        return FALSE;

    E1kWrite(Adapter, E1K_REG_EXTCNF_CTRL, Value | E1K_EXTCNF_CTRL_SWFLAG);
    for (i = 0; i < 1000; i++)
    {
        if (E1kRead(Adapter, E1K_REG_EXTCNF_CTRL) & E1K_EXTCNF_CTRL_SWFLAG)
            return TRUE;

        E1kStall(1000);
    }

    E1kWrite(Adapter, E1K_REG_EXTCNF_CTRL, Value & ~E1K_EXTCNF_CTRL_SWFLAG);
    return FALSE;
}

static
VOID
E1kPchRelease(
    _In_ PE1K_ADAPTER Adapter)
{
    ULONG Value = E1kRead(Adapter, E1K_REG_EXTCNF_CTRL);

    if (Value & E1K_EXTCNF_CTRL_SWFLAG)
        E1kWrite(Adapter, E1K_REG_EXTCNF_CTRL, Value & ~E1K_EXTCNF_CTRL_SWFLAG);
}

static
BOOLEAN
E1kPchPhyAccess(
    _In_ PE1K_ADAPTER Adapter,
    _In_ ULONG Page,
    _In_ ULONG Register,
    _In_ ULONG Command,
    _Out_ PUSHORT Value)
{
    ULONG Select = Page == E1K_PCH_PHY_PORT_PAGE ? 0 : Page << E1K_PCH_PHY_PAGE_SHIFT;

    if (!E1kPhyAccess(Adapter, E1K_MDIC_WRITE | (E1K_PCH_PHY_PAGE_SELECT << E1K_MDIC_REGISTER) | Select, Value))
        return FALSE;

    return E1kPhyAccess(Adapter, Command | (Register << E1K_MDIC_REGISTER), Value);
}

static
VOID
E1kPchWaitConfigDone(
    _In_ PE1K_ADAPTER Adapter)
{
    ULONG Status = 0, i;

    E1kStall(10000);
    for (i = 0; i < 1500; i++)
    {
        Status = E1kRead(Adapter, E1K_REG_STATUS);
        if (Status & E1K_STATUS_LAN_INIT_DONE)
            break;

        E1kStall(100);
    }

    E1kWrite(Adapter, E1K_REG_STATUS, Status & ~E1K_STATUS_LAN_INIT_DONE);
    Status = E1kRead(Adapter, E1K_REG_STATUS);
    if (Status & E1K_STATUS_PHYRA)
        E1kWrite(Adapter, E1K_REG_STATUS, Status & ~E1K_STATUS_PHYRA);
}

static
VOID
E1kPchConfigurePhy(
    _In_ PE1K_ADAPTER Adapter)
{
    ULONG PhyControl;
    USHORT Value, Ignored;

    E1kStall(10000);
    if (!E1kPchAcquire(Adapter))
        return;

    if (E1kPchPhyAccess(Adapter, E1K_PCH_PHY_PORT_GEN_CFG_PAGE, E1K_PCH_PHY_PORT_GEN_CFG, E1K_MDIC_READ, &Value))
    {
        E1kPchPhyAccess(Adapter, E1K_PCH_PHY_PORT_GEN_CFG_PAGE, E1K_PCH_PHY_PORT_GEN_CFG,
                        E1K_MDIC_WRITE | (Value & ~E1K_PCH_PHY_PORT_GEN_CFG_HOST_WU), &Ignored);
    }

    if ((E1kRead(Adapter, E1K_REG_FEXTNVM) & E1K_FEXTNVM_SW_CONFIG) &&
        E1kPchPhyAccess(Adapter, E1K_PCH_PHY_PORT_PAGE, E1K_PCH_PHY_OEM_BITS, E1K_MDIC_READ, &Value))
    {
        PhyControl = E1kRead(Adapter, E1K_REG_PHY_CTRL);
        Value &= ~(E1K_PCH_PHY_OEM_BITS_GBE_DIS | E1K_PCH_PHY_OEM_BITS_LPLU);
        if (PhyControl & E1K_PHY_CTRL_GBE_DISABLE)
            Value |= E1K_PCH_PHY_OEM_BITS_GBE_DIS;
        if (PhyControl & E1K_PHY_CTRL_D0A_LPLU)
            Value |= E1K_PCH_PHY_OEM_BITS_LPLU;

        E1kPchPhyAccess(Adapter, E1K_PCH_PHY_PORT_PAGE, E1K_PCH_PHY_OEM_BITS,
                        E1K_MDIC_WRITE | Value | E1K_PCH_PHY_OEM_BITS_RESTART_AN, &Ignored);
    }

    E1kPchRelease(Adapter);
}

static
VOID
E1kPchSetForceSmbus(
    _In_ PE1K_ADAPTER Adapter,
    _In_ BOOLEAN Force)
{
    ULONG Value = E1kRead(Adapter, E1K_REG_CTRL_EXT);

    E1kWrite(Adapter, E1K_REG_CTRL_EXT, Force ? Value | E1K_CTRL_EXT_FORCE_SMBUS : Value & ~E1K_CTRL_EXT_FORCE_SMBUS);
}

/* Power-cycles the PHY through the LANPHYPC pin so a PHY left in its low power state answers on MDIO again */
static
VOID
E1kPchToggleLanPhyPc(
    _In_ PE1K_ADAPTER Adapter)
{
    ULONG Value, i;

    Value = E1kRead(Adapter, E1K_REG_FEXTNVM3) & ~E1K_FEXTNVM3_PHY_CFG_COUNTER_MASK;
    E1kWrite(Adapter, E1K_REG_FEXTNVM3, Value | E1K_FEXTNVM3_PHY_CFG_COUNTER_50MSEC);

    Value = (E1kRead(Adapter, E1K_REG_CTRL) | E1K_CTRL_LANPHYPC_OVERRIDE) & ~E1K_CTRL_LANPHYPC_VALUE;
    E1kWrite(Adapter, E1K_REG_CTRL, Value);
    E1kRead(Adapter, E1K_REG_STATUS);
    E1kStall(20);
    E1kWrite(Adapter, E1K_REG_CTRL, Value & ~E1K_CTRL_LANPHYPC_OVERRIDE);
    E1kRead(Adapter, E1K_REG_STATUS);

    for (i = 0; i < 20; i++)
    {
        E1kStall(5000);
        if (E1kRead(Adapter, E1K_REG_CTRL_EXT) & E1K_CTRL_EXT_LPCD)
            break;
    }
    E1kStall(30000);
}

static
BOOLEAN
E1kPchPhyIsAccessible(
    _In_ PE1K_ADAPTER Adapter)
{
    USHORT High, Low, Value, Ignored;
    ULONG Attempt;
    BOOLEAN Found = FALSE;

    for (Attempt = 0; Attempt < 2 && !Found; Attempt++)
    {
        Found = E1kPhyAccessAt(Adapter, E1K_MDIC_ADDRESS_MII, E1K_MDIC_READ | (E1K_MII_PHYSID1 << E1K_MDIC_REGISTER), &High) &&
                High != 0xFFFF &&
                E1kPhyAccessAt(Adapter, E1K_MDIC_ADDRESS_MII, E1K_MDIC_READ | (E1K_MII_PHYSID2 << E1K_MDIC_REGISTER), &Low) &&
                Low != 0xFFFF && (High | Low) != 0;
    }

    if (Found && !(E1kRead(Adapter, E1K_REG_FWSM) & E1K_FWSM_FW_VALID))
    {
        if (E1kPchPhyAccess(Adapter, E1K_PCH_PHY_SMB_CTRL_PAGE, E1K_PCH_PHY_SMB_CTRL, E1K_MDIC_READ, &Value))
        {
            E1kPchPhyAccess(Adapter, E1K_PCH_PHY_SMB_CTRL_PAGE, E1K_PCH_PHY_SMB_CTRL,
                            E1K_MDIC_WRITE | (Value & ~E1K_PCH_PHY_SMB_CTRL_FORCE_SMBUS), &Ignored);
        }
        E1kPchSetForceSmbus(Adapter, FALSE);
    }

    return Found;
}

static
VOID
E1kPchExitUlpWithoutFirmware(
    _In_ PE1K_ADAPTER Adapter)
{
    USHORT Value, Ignored;

    E1kPchToggleLanPhyPc(Adapter);

    if (!E1kPchPhyAccess(Adapter, E1K_PCH_PHY_SMB_CTRL_PAGE, E1K_PCH_PHY_SMB_CTRL, E1K_MDIC_READ, &Value))
    {
        E1kPchSetForceSmbus(Adapter, TRUE);
        E1kStall(50000);
        if (!E1kPchPhyAccess(Adapter, E1K_PCH_PHY_SMB_CTRL_PAGE, E1K_PCH_PHY_SMB_CTRL, E1K_MDIC_READ, &Value))
            return;
    }
    E1kPchPhyAccess(Adapter, E1K_PCH_PHY_SMB_CTRL_PAGE, E1K_PCH_PHY_SMB_CTRL,
                    E1K_MDIC_WRITE | (Value & ~E1K_PCH_PHY_SMB_CTRL_FORCE_SMBUS), &Ignored);
    E1kPchSetForceSmbus(Adapter, FALSE);

    if (!E1kPchPhyAccess(Adapter, E1K_PCH_PHY_PM_CTRL_PAGE, E1K_PCH_PHY_PM_CTRL, E1K_MDIC_READ, &Value))
        return;
    E1kPchPhyAccess(Adapter, E1K_PCH_PHY_PM_CTRL_PAGE, E1K_PCH_PHY_PM_CTRL,
                    E1K_MDIC_WRITE | Value | E1K_PCH_PHY_PM_CTRL_K1_ENABLE, &Ignored);

    if (!E1kPchPhyAccess(Adapter, E1K_PCH_PHY_ULP_CONFIG1_PAGE, E1K_PCH_PHY_ULP_CONFIG1, E1K_MDIC_READ, &Value))
        return;
    Value &= ~(E1K_PCH_PHY_ULP_CONFIG1_IND | E1K_PCH_PHY_ULP_CONFIG1_STICKY_ULP |
               E1K_PCH_PHY_ULP_CONFIG1_RESET_TO_SMBUS | E1K_PCH_PHY_ULP_CONFIG1_WOL_HOST |
               E1K_PCH_PHY_ULP_CONFIG1_INBAND_EXIT | E1K_PCH_PHY_ULP_CONFIG1_EN_ULP_LANPHYPC |
               E1K_PCH_PHY_ULP_CONFIG1_DIS_CLR_STICKY_ON_PERST | E1K_PCH_PHY_ULP_CONFIG1_DISABLE_SMB_PERST);
    E1kPchPhyAccess(Adapter, E1K_PCH_PHY_ULP_CONFIG1_PAGE, E1K_PCH_PHY_ULP_CONFIG1, E1K_MDIC_WRITE | Value, &Ignored);
    E1kPchPhyAccess(Adapter, E1K_PCH_PHY_ULP_CONFIG1_PAGE, E1K_PCH_PHY_ULP_CONFIG1,
                    E1K_MDIC_WRITE | Value | E1K_PCH_PHY_ULP_CONFIG1_START, &Ignored);

    E1kWrite(Adapter, E1K_REG_FEXTNVM7, E1kRead(Adapter, E1K_REG_FEXTNVM7) & ~E1K_FEXTNVM7_DISABLE_SMB_PERST);
}

/* An I219 PHY the firmware left in ultra low power mode does not answer on MDIO and keeps the link down */
static
VOID
E1kPchExitUlp(
    _In_ PE1K_ADAPTER Adapter)
{
    ULONG Value, i;

    if (E1kRead(Adapter, E1K_REG_FWSM) & E1K_FWSM_FW_VALID)
    {
        Value = E1kRead(Adapter, E1K_REG_H2ME);
        E1kWrite(Adapter, E1K_REG_H2ME, (Value & ~E1K_H2ME_ULP) | E1K_H2ME_ENFORCE_SETTINGS);
        for (i = 0; i < 250 && (E1kRead(Adapter, E1K_REG_FWSM) & E1K_FWSM_ULP_CFG_DONE); i++)
            E1kStall(10000);
        E1kWrite(Adapter, E1K_REG_H2ME, E1kRead(Adapter, E1K_REG_H2ME) & ~E1K_H2ME_ENFORCE_SETTINGS);
        return;
    }

    if (!E1kPchAcquire(Adapter))
        return;
    E1kPchExitUlpWithoutFirmware(Adapter);
    E1kPchRelease(Adapter);
}

static
VOID
E1kPchPreparePhy(
    _In_ PE1K_ADAPTER Adapter)
{
    BOOLEAN Blocked, Accessible;
    ULONG Control;

    Blocked = E1kPchResetBlocked(Adapter);
    if (!E1kPchAcquire(Adapter))
        return;

    Accessible = E1kPchPhyIsAccessible(Adapter);
    if (!Accessible)
    {
        E1kPchSetForceSmbus(Adapter, TRUE);
        E1kStall(50000);
        Accessible = E1kPchPhyIsAccessible(Adapter);
    }

    if (!Accessible && !Blocked)
    {
        E1kPchToggleLanPhyPc(Adapter);
        Accessible = E1kPchPhyIsAccessible(Adapter);
        if (!Accessible)
        {
            E1kPchSetForceSmbus(Adapter, FALSE);
            Accessible = E1kPchPhyIsAccessible(Adapter);
        }
    }

    E1kPchRelease(Adapter);

    if (!Accessible || Blocked || !E1kPchAcquire(Adapter))
        return;

    Control = E1kRead(Adapter, E1K_REG_CTRL);
    E1kWrite(Adapter, E1K_REG_CTRL, Control | E1K_CTRL_PHY_RST);
    E1kRead(Adapter, E1K_REG_STATUS);
    E1kStall(100);
    E1kWrite(Adapter, E1K_REG_CTRL, Control);
    E1kRead(Adapter, E1K_REG_STATUS);
    E1kStall(150);
    E1kPchRelease(Adapter);
    E1kPchWaitConfigDone(Adapter);
}

static
BOOLEAN
E1kEnableQueue(
    _In_ PE1K_ADAPTER Adapter,
    _In_ ULONG Base,
    _In_ ULONG Thresholds)
{
    ULONG Control, i;

    Control = E1kRead(Adapter, Base + E1K_QUEUE_DCTL);
    if (Thresholds)
        Control = (Control & ~IGC_DCTL_THRESHOLD_MASK) | Thresholds;
    E1kWrite(Adapter, Base + E1K_QUEUE_DCTL, Control | E1K_DCTL_ENABLE);
    for (i = 0; i < 1000; i++)
    {
        if (E1kRead(Adapter, Base + E1K_QUEUE_DCTL) & E1K_DCTL_ENABLE)
            return TRUE;

        E1kStall(10);
    }

    return FALSE;
}

ULONG
NTAPI
E1kGetHardwareContextSize(
    _In_ PDEBUG_DEVICE_DESCRIPTOR Device)
{
    UNREFERENCED_PARAMETER(Device);

    return E1kAlignedAdapterSize() + E1kRingSize() +
           (E1K_RX_COUNT + E1K_TX_COUNT) * E1K_BUFFER_SIZE;
}

static
BOOLEAN
E1kReadEeprom(
    _In_ PE1K_ADAPTER Adapter,
    _In_ ULONG Word,
    _In_ ULONG AddressShift,
    _In_ ULONG DoneBit,
    _Out_ PUSHORT Value)
{
    ULONG Data, i;

    E1kWrite(Adapter, E1K_REG_EERD, (Word << AddressShift) | E1K_EERD_START);
    for (i = 0; i < 1000; i++)
    {
        E1kStall(10);
        Data = E1kRead(Adapter, E1K_REG_EERD);
        if (Data & DoneBit)
        {
            *Value = (USHORT)(Data >> 16);
            return TRUE;
        }
    }

    return FALSE;
}

static
BOOLEAN
E1kValidAddress(
    _In_reads_(MAC_ADDRESS_SIZE) const UCHAR *Address)
{
    UCHAR Or = 0, And = 0xFF;
    ULONG i;

    for (i = 0; i < MAC_ADDRESS_SIZE; i++)
    {
        Or |= Address[i];
        And &= Address[i];
    }

    return Or != 0 && And != 0xFF && !(Address[0] & 1);
}

static
BOOLEAN
E1kReadAddress(
    _In_ PE1K_ADAPTER Adapter,
    _Out_writes_(MAC_ADDRESS_SIZE) PUCHAR Address)
{
    ULONG Low, High, i;
    USHORT Words[3];

    Low = E1kRead(Adapter, E1K_REG_RAL);
    High = E1kRead(Adapter, E1K_REG_RAH);
    Address[0] = (UCHAR)Low;
    Address[1] = (UCHAR)(Low >> 8);
    Address[2] = (UCHAR)(Low >> 16);
    Address[3] = (UCHAR)(Low >> 24);
    Address[4] = (UCHAR)High;
    Address[5] = (UCHAR)(High >> 8);
    if (E1kValidAddress(Address))
        return TRUE;

    if (Adapter->Class == E1kClassPch || Adapter->Class == E1kClassIgc)
        return FALSE;

    for (i = 0; i < 3; i++)
    {
        if (!E1kReadEeprom(Adapter, i, 8, 0x10, &Words[i]) &&
            !E1kReadEeprom(Adapter, i, 2, 0x02, &Words[i]))
        {
            return FALSE;
        }

        Address[i * 2] = (UCHAR)Words[i];
        Address[i * 2 + 1] = (UCHAR)(Words[i] >> 8);
    }

    return E1kValidAddress(Address);
}

static
VOID
E1kUpdateLink(
    _In_ PE1K_ADAPTER Adapter)
{
    PKDNET_SHARED_DATA KdNet = Adapter->KdNet;
    ULONG Status = E1kRead(Adapter, E1K_REG_STATUS);

    if (!(Status & E1K_STATUS_LU))
    {
        *KdNet->LinkState = 0;
        return;
    }

    if (Adapter->Class == E1kClassIgc && (Status & IGC_STATUS_SPEED_2500))
        KdNet->LinkSpeed = 2500;
    else if ((Status & E1K_STATUS_SPEED) == E1K_STATUS_SPEED_10)
        KdNet->LinkSpeed = 10;
    else if ((Status & E1K_STATUS_SPEED) == E1K_STATUS_SPEED_100)
        KdNet->LinkSpeed = 100;
    else
        KdNet->LinkSpeed = 1000;

    KdNet->LinkDuplex = (Status & E1K_STATUS_FD) ? 1 : 0;
    *KdNet->LinkState = 1;
}

NTSTATUS
NTAPI
E1kInitializeController(
    _In_ PKDNET_SHARED_DATA KdNet)
{
    PDEBUG_DEVICE_DESCRIPTOR Device = KdNet->Device;
    PE1K_ADAPTER Adapter = KdNet->Hardware;
    PUCHAR Registers = NULL, Base = KdNet->Hardware;
    UCHAR Address[MAC_ADDRESS_SIZE];
    ULONG64 Physical;
    ULONG Control, ResetBit, MtaEntries, i;
    USHORT Command;
    BOOLEAN Blocked = TRUE;

    for (i = 0; i < MAXIMUM_DEBUG_BARS; i++)
    {
        if (Device->BaseAddress[i].Valid && Device->BaseAddress[i].Type == CmResourceTypeMemory)
        {
            Registers = Device->BaseAddress[i].TranslatedAddress;
            break;
        }
    }

    if (!Registers)
        return STATUS_NO_SUCH_DEVICE;

    for (i = 0; i < sizeof(*Adapter); i++)
        ((volatile UCHAR *)Adapter)[i] = 0;

    Adapter->Registers = Registers;
    Adapter->Class = E1kClassifyDevice(Device);
    Adapter->RxBase = Adapter->Class == E1kClassIgb ? E1K_REG_RX_IGB : E1K_REG_RX;
    Adapter->TxBase = Adapter->Class == E1kClassIgb ? E1K_REG_TX_IGB : E1K_REG_TX;
    Adapter->KdNet = KdNet;
    Adapter->RxRing = (PVOID)(Base + E1kAlignedAdapterSize());
    Adapter->TxRing = (PVOID)(Adapter->RxRing + E1K_RX_COUNT);
    Adapter->RxBuffers = Base + E1kAlignedAdapterSize() + E1kRingSize();
    Adapter->TxBuffers = Adapter->RxBuffers + E1K_RX_COUNT * E1K_BUFFER_SIZE;

    KdNetExtensibilityImports->GetPciDataByOffset(Device->Bus, Device->Slot, &Command, 4, sizeof(Command));
    Command |= PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER;
    KdNetExtensibilityImports->SetPciDataByOffset(Device->Bus, Device->Slot, &Command, 4, sizeof(Command));

    if (Adapter->Class == E1kClassPch)
    {
        Adapter->PchGeneration = E1kPchGeneration(Device->DeviceID);
        if (Adapter->PchGeneration >= E1kPchTgp)
        {
            E1kWrite(Adapter, E1K_REG_EXTCNF_CTRL, E1kRead(Adapter, E1K_REG_EXTCNF_CTRL) | E1K_EXTCNF_CTRL_GATE_PHY_CFG);
            E1kPchExitUlp(Adapter);
            E1kPchPreparePhy(Adapter);
        }
    }

    if (Adapter->Class == E1kClassPch || Adapter->Class == E1kClassIgc)
    {
        E1kWrite(Adapter, E1K_REG_CTRL, E1kRead(Adapter, E1K_REG_CTRL) | E1K_CTRL_GIO_MASTER_DISABLE);
        for (i = 0; i < 800; i++)
        {
            if (!(E1kRead(Adapter, E1K_REG_STATUS) & E1K_STATUS_GIO_MASTER_ENABLE))
                break;

            E1kStall(100);
        }
    }

    E1kMaskInterrupts(Adapter);
    E1kWrite(Adapter, E1K_REG_RCTL, 0);
    E1kWrite(Adapter, E1K_REG_TCTL, E1K_TCTL_PSP);
    E1kRead(Adapter, E1K_REG_STATUS);
    E1kStall(10000);

    ResetBit = Adapter->Class == E1kClassIgc ? IGC_CTRL_DEV_RST : E1K_CTRL_RST;
    Control = E1kRead(Adapter, E1K_REG_CTRL) | ResetBit;
    if (Adapter->Class == E1kClassPch)
    {
        Blocked = E1kPchResetBlocked(Adapter);
        if (!Blocked)
            Control |= E1K_CTRL_PHY_RST;

        E1kPchAcquire(Adapter);
    }

    E1kWrite(Adapter, E1K_REG_CTRL, Control);
    E1kStall(Adapter->Class == E1kClassPch ? 20000 : 5000);
    for (i = 0; i < 100; i++)
    {
        if (!(E1kRead(Adapter, E1K_REG_CTRL) & ResetBit))
            break;

        E1kStall(1000);
    }

    if (i == 100)
        return STATUS_IO_TIMEOUT;

    if (E1kAdvancedQueues(Adapter))
    {
        for (i = 0; i < 100; i++)
        {
            if (E1kRead(Adapter, E1K_REG_EECD) & E1K_EECD_AUTO_RD)
                break;

            E1kStall(1000);
        }

        E1kWrite(Adapter, E1K_REG_EIMC, 0xFFFFFFFF);
    }

    if (Adapter->Class == E1kClassPch && !Blocked)
    {
        E1kPchWaitConfigDone(Adapter);
        if (!E1kPchResetBlocked(Adapter))
            E1kPchConfigurePhy(Adapter);
    }

    E1kMaskInterrupts(Adapter);
    E1kClearInterrupts(Adapter);

    if (Adapter->Class == E1kClassPch)
        E1kWrite(Adapter, E1K_REG_KABGTXD, E1kRead(Adapter, E1K_REG_KABGTXD) | E1K_KABGTXD_BGSQLBIAS);
    if (Adapter->Class == E1kClassPch && Adapter->PchGeneration >= E1kPchTgp)
        E1kWrite(Adapter, E1K_REG_FFLT_DBG, E1kRead(Adapter, E1K_REG_FFLT_DBG) | E1K_FFLT_DBG_DONT_GATE_WAKE_DMA_CLK);

    /* TODO: bring back a PHY left powered down; the I225-K2 never grants the firmware half of SWSM for a PHY reset */
    Control = E1kRead(Adapter, E1K_REG_CTRL);
    Control &= ~(E1K_CTRL_LRST | E1K_CTRL_PHY_RST | E1K_CTRL_ILOS | E1K_CTRL_VME);
    if (Adapter->Class == E1kClassIgc)
        Control &= ~(E1K_CTRL_FRCSPD | E1K_CTRL_FRCDPX);
    Control |= E1K_CTRL_SLU;
    if (Adapter->Class != E1kClassPch)
        Control |= E1K_CTRL_ASDE;
    E1kWrite(Adapter, E1K_REG_CTRL, Control);
    if (Adapter->Class == E1kClassIgb)
        E1kRestartNegotiation(Adapter);
    if (Adapter->Class == E1kClassIgc)
        E1kWrite(Adapter, IGC_REG_PHPM, E1kRead(Adapter, IGC_REG_PHPM) & ~IGC_PHPM_GO_LINKD);

    if (Adapter->Class != E1kClassPch)
    {
        E1kWrite(Adapter, E1K_REG_FCAL, 0);
        E1kWrite(Adapter, E1K_REG_FCAH, 0);
        E1kWrite(Adapter, E1K_REG_FCT, 0);
    }
    E1kWrite(Adapter, E1K_REG_FCTTV, 0);

    if (!E1kReadAddress(Adapter, Address))
        return STATUS_DEVICE_DATA_ERROR;

    E1kWrite(Adapter, E1K_REG_RAL,
             Address[0] | (Address[1] << 8) | (Address[2] << 16) | ((ULONG)Address[3] << 24));
    E1kWrite(Adapter, E1K_REG_RAH, Address[4] | (Address[5] << 8) | E1K_RAH_AV);
    for (i = 0; i < MAC_ADDRESS_SIZE; i++)
        KdNet->TargetMacAddress[i] = Address[i];

    MtaEntries = Adapter->Class == E1kClassPch ? E1K_PCH_MTA_ENTRIES : E1K_MTA_ENTRIES;
    for (i = 0; i < MtaEntries; i++)
        E1kWrite(Adapter, E1K_REG_MTA + i * sizeof(ULONG), 0);

    for (i = 0; i < E1K_RX_COUNT; i++)
    {
        Adapter->RxRing[i].Address = E1kPhysical(Adapter->RxBuffers + i * E1K_BUFFER_SIZE);
        E1kArmReceive(Adapter, i);
    }

    for (i = 0; i < E1K_TX_COUNT; i++)
    {
        Adapter->TxRing[i].Address = E1kPhysical(Adapter->TxBuffers + i * E1K_BUFFER_SIZE);
        Adapter->TxRing[i].Status = 0;
    }

    KeMemoryBarrier();

    Physical = E1kPhysical((PVOID)Adapter->RxRing);
    E1kWrite(Adapter, Adapter->RxBase + E1K_QUEUE_BAL, (ULONG)Physical);
    E1kWrite(Adapter, Adapter->RxBase + E1K_QUEUE_BAH, (ULONG)(Physical >> 32));
    E1kWrite(Adapter, Adapter->RxBase + E1K_QUEUE_LEN, E1K_RX_COUNT * sizeof(E1K_RX_DESCRIPTOR));
    E1kWrite(Adapter, Adapter->RxBase + E1K_QUEUE_HEAD, 0);
    if (E1kAdvancedQueues(Adapter))
    {
        E1kWrite(Adapter, Adapter->RxBase + E1K_QUEUE_SRRCTL,
                 (E1kRead(Adapter, Adapter->RxBase + E1K_QUEUE_SRRCTL) &
                  ~(E1K_SRRCTL_BSIZEPACKET | E1K_SRRCTL_DESCTYPE)) |
                 E1K_SRRCTL_2K | E1K_SRRCTL_ADVANCED);
        if (!E1kEnableQueue(Adapter, Adapter->RxBase,
                            Adapter->Class == E1kClassIgc ? IGC_RXDCTL_THRESHOLDS : 0))
            return STATUS_IO_TIMEOUT;
    }

    E1kWrite(Adapter, Adapter->RxBase + E1K_QUEUE_TAIL, E1K_RX_COUNT - 1);

    Physical = E1kPhysical((PVOID)Adapter->TxRing);
    E1kWrite(Adapter, Adapter->TxBase + E1K_QUEUE_BAL, (ULONG)Physical);
    E1kWrite(Adapter, Adapter->TxBase + E1K_QUEUE_BAH, (ULONG)(Physical >> 32));
    E1kWrite(Adapter, Adapter->TxBase + E1K_QUEUE_LEN, E1K_TX_COUNT * sizeof(E1K_TX_DESCRIPTOR));
    E1kWrite(Adapter, Adapter->TxBase + E1K_QUEUE_HEAD, 0);
    E1kWrite(Adapter, Adapter->TxBase + E1K_QUEUE_TAIL, 0);

    if (Adapter->Class == E1kClass8254x)
        E1kWrite(Adapter, E1K_REG_TIPG, E1K_TIPG_COPPER);

    if (Adapter->Class == E1kClassIgc && !E1kEnableQueue(Adapter, Adapter->TxBase, IGC_TXDCTL_THRESHOLDS))
        return STATUS_IO_TIMEOUT;

    Control = E1kRead(Adapter, E1K_REG_TCTL) & ~(E1K_TCTL_CT_MASK | E1K_TCTL_COLD_MASK);
    E1kWrite(Adapter, E1K_REG_TCTL, Control | E1K_TCTL_EN | E1K_TCTL_PSP | E1K_TCTL_CT | E1K_TCTL_COLD);
    if (Adapter->Class == E1kClassIgb && !E1kEnableQueue(Adapter, Adapter->TxBase, 0))
        return STATUS_IO_TIMEOUT;

    E1kWrite(Adapter, E1K_REG_RCTL, E1K_RCTL_EN | E1K_RCTL_BAM | E1K_RCTL_SECRC |
             (BasicNicMulticast ? E1K_RCTL_MPE : 0));

    if (Adapter->Class == E1kClassPch || Adapter->Class == E1kClassIgc)
        E1kWrite(Adapter, E1K_REG_CTRL_EXT, E1kRead(Adapter, E1K_REG_CTRL_EXT) | E1K_CTRL_EXT_DRV_LOAD);

    for (i = 0; i < 400; i++)
    {
        E1kUpdateLink(Adapter);
        if (*KdNet->LinkState || KdNetLocalBroadcast)
            break;

        E1kStall(10000);
    }

    return STATUS_SUCCESS;
}

VOID
NTAPI
E1kShutdownController(
    _In_ PVOID Context)
{
    PE1K_ADAPTER Adapter = Context;
    ULONG i;

    for (i = 0; i < 10000; i++)
    {
        if (E1kRead(Adapter, Adapter->TxBase + E1K_QUEUE_HEAD) ==
            E1kRead(Adapter, Adapter->TxBase + E1K_QUEUE_TAIL))
        {
            break;
        }

        E1kStall(10);
    }

    E1kWrite(Adapter, E1K_REG_RCTL, 0);
    E1kWrite(Adapter, E1K_REG_TCTL, E1K_TCTL_PSP);
    E1kMaskInterrupts(Adapter);
    if (Adapter->Class == E1kClassPch || Adapter->Class == E1kClassIgc)
        E1kWrite(Adapter, E1K_REG_CTRL_EXT, E1kRead(Adapter, E1K_REG_CTRL_EXT) & ~E1K_CTRL_EXT_DRV_LOAD);
    *Adapter->KdNet->LinkState = 0;
}

NTSTATUS
NTAPI
E1kGetRxPacket(
    _In_ PVOID Context,
    _Out_ PULONG Handle,
    _Out_ PVOID *Packet,
    _Out_ PULONG Length)
{
    PE1K_ADAPTER Adapter = Context;
    ULONG Index, Count, Size;
    BOOLEAN Valid;

    for (Count = 0; Count < E1K_RX_COUNT; Count++)
    {
        Index = Adapter->RxNext;
        if (!E1kReceiveDone(Adapter, Index, &Size, &Valid))
            break;

        Adapter->RxNext = (Index + 1) % E1K_RX_COUNT;
        if (Valid && Size >= E1K_MIN_FRAME && Size <= E1K_BUFFER_SIZE)
        {
            Adapter->RxLength[Index] = (USHORT)Size;
            *Handle = Index;
            *Packet = Adapter->RxBuffers + Index * E1K_BUFFER_SIZE;
            *Length = Size;
            return STATUS_SUCCESS;
        }

        E1kReleaseRxPacket(Adapter, Index);
    }

    if ((Adapter->LinkPoll++ & 0xFF) == 0)
        E1kUpdateLink(Adapter);

    return STATUS_IO_TIMEOUT;
}

VOID
NTAPI
E1kReleaseRxPacket(
    _In_ PVOID Context,
    _In_ ULONG Handle)
{
    PE1K_ADAPTER Adapter = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS;

    if (Index >= E1K_RX_COUNT)
        return;

    E1kArmReceive(Adapter, Index);
    E1kWrite(Adapter, Adapter->RxBase + E1K_QUEUE_TAIL, Index);
}

NTSTATUS
NTAPI
E1kGetTxPacket(
    _In_ PVOID Context,
    _Out_ PULONG Handle)
{
    PE1K_ADAPTER Adapter = Context;
    ULONG Index = Adapter->TxNext;

    if (Adapter->TxSubmitted[Index])
    {
        if (!(Adapter->TxRing[Index].Status & E1K_TXD_STATUS_DD))
            return STATUS_IO_TIMEOUT;

        Adapter->TxSubmitted[Index] = FALSE;
    }

    Adapter->TxNext = (Index + 1) % E1K_TX_COUNT;
    *Handle = Index | TRANSMIT_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
E1kSendTxPacket(
    _In_ PVOID Context,
    _In_ ULONG Handle,
    _In_ ULONG Length)
{
    PE1K_ADAPTER Adapter = Context;
    volatile E1K_TX_DESCRIPTOR *Descriptor;
    ULONG Index = Handle & ~HANDLE_FLAGS, i;

    if (!(Handle & TRANSMIT_HANDLE) || Index >= E1K_TX_COUNT || Length > E1K_MAX_FRAME)
        return STATUS_INVALID_PARAMETER;

    Descriptor = &Adapter->TxRing[Index];
    if (Adapter->Class == E1kClassIgc)
    {
        volatile E1K_TX_ADVANCED_DESCRIPTOR *Advanced = (PVOID)Descriptor;

        /* The write-back of an advanced descriptor does not keep its buffer address */
        Advanced->Address = E1kPhysical(Adapter->TxBuffers + Index * E1K_BUFFER_SIZE);
        Advanced->OffloadStatus = Length << IGC_ADVTXD_PAYLEN_SHIFT;
        Advanced->CommandTypeLength = Length | IGC_ADVTXD_DTYP_DATA | IGC_ADVTXD_DCMD_EOP |
                                      IGC_ADVTXD_DCMD_IFCS | IGC_ADVTXD_DCMD_RS | IGC_ADVTXD_DCMD_DEXT;
    }
    else
    {
        Descriptor->Length = (USHORT)Length;
        Descriptor->ChecksumOffset = 0;
        Descriptor->ChecksumStart = 0;
        Descriptor->Special = 0;
        Descriptor->Status = 0;
        Descriptor->Command = E1K_TXD_CMD_EOP | E1K_TXD_CMD_IFCS | E1K_TXD_CMD_RS;
    }
    Adapter->TxSubmitted[Index] = TRUE;
    KeMemoryBarrier();
    E1kWrite(Adapter, Adapter->TxBase + E1K_QUEUE_TAIL, (Index + 1) % E1K_TX_COUNT);

    if (Handle & TRANSMIT_ASYNC)
        return STATUS_SUCCESS;

    for (i = 0; i < 10000; i++)
    {
        if (Descriptor->Status & E1K_TXD_STATUS_DD)
            return STATUS_SUCCESS;

        E1kStall(10);
    }

    return STATUS_IO_TIMEOUT;
}

PVOID
NTAPI
E1kGetPacketAddress(
    _In_ PVOID Context,
    _In_ ULONG Handle)
{
    PE1K_ADAPTER Adapter = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS;

    if (Handle & TRANSMIT_HANDLE)
        return Index < E1K_TX_COUNT ? Adapter->TxBuffers + Index * E1K_BUFFER_SIZE : NULL;

    return Index < E1K_RX_COUNT ? Adapter->RxBuffers + Index * E1K_BUFFER_SIZE : NULL;
}

ULONG
NTAPI
E1kGetPacketLength(
    _In_ PVOID Context,
    _In_ ULONG Handle)
{
    PE1K_ADAPTER Adapter = Context;
    ULONG Index = Handle & ~HANDLE_FLAGS;

    if (Handle & TRANSMIT_HANDLE)
        return E1K_MAX_FRAME;

    return Index < E1K_RX_COUNT ? Adapter->RxLength[Index] : 0;
}

BOOLEAN
BasicNicBindIntel(
    _Inout_ PDEBUG_DEVICE_DESCRIPTOR Device,
    _Inout_ PKDNET_EXTENSIBILITY_EXPORTS Exports)
{
    if (E100IsDevice(Device))
    {
        Exports->KdInitializeController = E100InitializeController;
        Exports->KdShutdownController = E100ShutdownController;
        Exports->KdGetRxPacket = E100GetRxPacket;
        Exports->KdReleaseRxPacket = E100ReleaseRxPacket;
        Exports->KdGetTxPacket = E100GetTxPacket;
        Exports->KdSendTxPacket = E100SendTxPacket;
        Exports->KdGetPacketAddress = E100GetPacketAddress;
        Exports->KdGetPacketLength = E100GetPacketLength;
        Exports->KdGetHardwareContextSize = E100GetHardwareContextSize;
        Device->Memory.Length = E100GetHardwareContextSize(Device);
        Device->Memory.MaxEnd.QuadPart = 0xFFFFFFFF;
        return TRUE;
    }

    if (E1kClassifyDevice(Device) == E1kClassNone)
        return FALSE;

    Exports->KdInitializeController = E1kInitializeController;
    Exports->KdShutdownController = E1kShutdownController;
    Exports->KdGetRxPacket = E1kGetRxPacket;
    Exports->KdReleaseRxPacket = E1kReleaseRxPacket;
    Exports->KdGetTxPacket = E1kGetTxPacket;
    Exports->KdSendTxPacket = E1kSendTxPacket;
    Exports->KdGetPacketAddress = E1kGetPacketAddress;
    Exports->KdGetPacketLength = E1kGetPacketLength;
    Exports->KdGetHardwareContextSize = E1kGetHardwareContextSize;
    Device->Memory.Length = E1kGetHardwareContextSize(Device);
    return TRUE;
}
