/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The controller: its state, its configuration space and the support for each chip
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* An AHCI controller has up to 32 ports, an IDE controller two channels or one */
#define MAX_CHANNELS    32

typedef struct _ATA_CONTROLLER ATA_CONTROLLER, *PATA_CONTROLLER;

/* CHIP ROUTINES **************************************************************/

/* STATUS_NO_MATCH from a chip file leaves the controller to the next one */
typedef NTSTATUS
ATA_CONTROLLER_PROBE(
    _Inout_ PATA_CONTROLLER Controller);

typedef VOID
ATA_CONTROLLER_ROUTINE(
    _In_ PATA_CONTROLLER Controller);

_IRQL_requires_max_(APC_LEVEL)
typedef IDE_CHANNEL_STATE
ATA_CHANNEL_STATE_TEST(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG Channel);

/* Sets the timings of a channel for the modes in the list, which it may lower. There is no entry for a missing drive */
typedef VOID
ATA_TIMING_ROUTINE(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG Channel,
    _In_reads_(MAX_IDE_DEVICE) PCHANNEL_DEVICE_CONFIG *Drives);

/* A channel is turned on if the bits of the mask have this value in the configuration register */
typedef struct _ATA_PCI_ENABLE_BITS
{
    UCHAR Offset;
    UCHAR Mask;
    UCHAR OnValue;
} ATA_PCI_ENABLE_BITS;

/* CONTROLLER *****************************************************************/

/* The flags of ATA_CONTROLLER: what the hardware is */
#define CTRL_FLAG_IS_AHCI               0x00000001
#define CTRL_FLAG_NON_PNP               0x00000002  /* An ISA controller that no bus reports */
#define CTRL_FLAG_NATIVE_PCI            0x00000004  /* The registers and the interrupt are the ones of the PCI device */
#define CTRL_FLAG_IS_SIMPLEX            0x00000008  /* The bus master works for one channel at a time */
#define CTRL_FLAG_SATA_HBA_ACPI         0x00000010
/* The flags of ATA_CONTROLLER: what the chip file wants */
#define CTRL_FLAG_MANUAL_RES            0x00000100  /* It assigns the registers of the channels itself */
#define CTRL_FLAG_USE_TEST_FUNCTION     0x00000200  /* It has a routine in place of enable bits */
#define CTRL_FLAG_DMA_INTERRUPT         0x00000400  /* The bus master reports the interrupt of PIO commands too */

/* The flags of an address range */
enum { RANGE_IS_VALID = 1, RANGE_IS_MEMORY = 2, RANGE_IS_MAPPED = 4 };

struct _ATA_CONTROLLER
{
    ULONG Flags;

    /* Set by the chip file */
    ULONG MaxChannels;
    ULONG QueueDepth;
    ULONG AlignmentRequirement;
    PVOID HwExt;
    ATA_CONTROLLER_ROUTINE *Start;
    ATA_CONTROLLER_ROUTINE *Stop;
    ATA_CONTROLLER_ROUTINE *FreeResources;
    PCONTROLLER_ATTACH_CHANNEL AttachChannel;
    union
    {
        const ATA_PCI_ENABLE_BITS *ChannelEnableBits;
        ATA_CHANNEL_STATE_TEST *ChannelEnabledTest;
    };

    /* The channels. Their data is one block, and the bitmap has a bit for each of them */
    PVOID Channels[MAX_CHANNELS];
    PVOID ChanDataBlock;
    ULONG ChannelBitmap;

    /* Guards what the channels share: the timing registers, and the configuration space a miniport driver changes */
    KSPIN_LOCK Lock;

    /* A simplex controller is allocated to one channel at a time */
    PCONTROLLER_OBJECT SimplexObject;

    /* Resources, found again at each start. The base is a physical address until the range is mapped */
    struct
    {
        PVOID IoBase;
        ULONG Length;
        ULONG Flags;                        /* RANGE_IS_ bits */
    } AccessRange[PCI_TYPE0_ADDRESSES];
    CM_PARTIAL_RESOURCE_DESCRIPTOR InterruptDesc;
    PKINTERRUPT InterruptObject;

    /* From the configuration header */
    struct
    {
        USHORT VendorID, DeviceID, SubSystemID;
        USHORT Command;
        UCHAR BaseClass, SubClass, ProgIf;
        UCHAR RevisionID;
    } Pci;

    /* The bus interface, which reaches the configuration space up to DISPATCH_LEVEL */
    PVOID BusInterfaceContext;
    PGET_SET_DEVICE_DATA GetBusData;
    PGET_SET_DEVICE_DATA SetBusData;
    PINTERFACE_DEREFERENCE BusInterfaceDereference;

    /* AHCI only: the registers of the host bus adapter, and what its read-only ones say */
    UCHAR *IoBase;
    ULONG AhciVersion;
    ULONG AhciCapabilities;
    ULONG AhciCapabilitiesEx;
};

/* CHIPS **********************************************************************/

CODE_SEG("PAGE") ATA_CONTROLLER_PROBE AhciGetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE AmdGetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE AtiGetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE CmdGetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE IntelGetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE PcTechGetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE Sil680GetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE SvwPataGetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE SvwSataGetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE ToshibaGetControllerProperties;
CODE_SEG("PAGE") ATA_CONTROLLER_PROBE ViaGetControllerProperties;

#ifdef ATA_DETECT_LEGACY_DEVICES
CODE_SEG("PAGE")
NTSTATUS
PataGetControllerProperties(
    _Inout_ PATA_CONTROLLER Controller,
    _In_ PCM_RESOURCE_LIST Resources);
#endif

/* A chip file calls it once it has set MaxChannels. Each channel gets that many bytes in HwExt */
CODE_SEG("PAGE")
NTSTATUS
PciIdeCreateChannelData(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG ChipDataSize);

/* Modes of any SATA controller, and of the ATI and ServerWorks chips */
ATA_TIMING_ROUTINE SataSetTransferMode;
ATA_TIMING_ROUTINE SvwSetTransferMode;

CODE_SEG("PAGE")
BOOLEAN
SvwHasUdmaCable(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG Channel);

/* CONFIGURATION SPACE AND ADDRESS RANGES *************************************/

/* NULL for a range that the bus has not assigned, or that is shorter than the minimum */
CODE_SEG("PAGE")
PVOID
AtaCtrlPciMapBar(
    _In_ PATA_CONTROLLER Controller,
    _In_range_(<, PCI_TYPE0_ADDRESSES) ULONG Bar,
    _In_ ULONG MinimumLength);

VOID
PciRead(
    _In_ PATA_CONTROLLER Controller,
    _Out_writes_bytes_all_(Length) PVOID Data,
    _In_ ULONG Offset,
    _In_ ULONG Length);

VOID
PciWrite(
    _In_ PATA_CONTROLLER Controller,
    _In_reads_bytes_(Length) PVOID Data,
    _In_ ULONG Offset,
    _In_ ULONG Length);

/* PciRead8, PciWrite8 and so on: one register of the configuration space as a value */
#define PCI_CONFIG_ACCESS(Bits, Type) \
    FORCEINLINE Type PciRead##Bits(_In_ PATA_CONTROLLER Controller, _In_ ULONG Offset) \
    { \
        Type Data; \
        PciRead(Controller, &Data, Offset, Bits / 8); \
        return Data; \
    } \
    FORCEINLINE VOID PciWrite##Bits(_In_ PATA_CONTROLLER Controller, _In_ ULONG Offset, _In_ Type Data) \
    { \
        PciWrite(Controller, &Data, Offset, Bits / 8); \
    }

PCI_CONFIG_ACCESS(8, UCHAR)
PCI_CONFIG_ACCESS(16, USHORT)
PCI_CONFIG_ACCESS(32, ULONG)

/* Calls the routine for every PCI function of the system until it returns TRUE */
_IRQL_requires_max_(APC_LEVEL)
typedef BOOLEAN
(*PATA_PCI_MATCH_FN)(
    _In_ PVOID MatchContext,
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot,
    _In_ PPCI_COMMON_HEADER Header);

BOOLEAN
PciFindDevice(
    _In_ __callback PATA_PCI_MATCH_FN Match,
    _In_ PVOID MatchContext);
