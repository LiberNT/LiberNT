/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The channels: the data of an IDE channel and of an AHCI port, and the routines that run them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "ahci.h"

/* COMMON PART ****************************************************************/

/* The flags of a channel. How its registers are reached: */
#define CHANNEL_FLAG_IO32                       0x00000001  /* The data register takes 32-bit accesses */
#define CHANNEL_FLAG_MRES_TF                    0x00000002  /* The task file is in memory, not at I/O ports */
#define CHANNEL_FLAG_MRES_CTRL                  0x00000004  /* So is the control register */
#define CHANNEL_FLAG_MRES_DMA                   0x00000008  /* So is the bus master */
/* What the controller cannot do: */
#define CHANNEL_FLAG_NO_SLAVE                   0x00000010
#define CHANNEL_FLAG_NO_ATAPI_DMA               0x00000020
#define CHANNEL_FLAG_PIO_VIA_DMA                0x00000040  /* It has no other way than DMA, for PIO commands too */
#define CHANNEL_FLAG_DMA_BEFORE_CMD             0x00000080  /* The bus master has to run before the command is sent */
#define CHANNEL_FLAG_PIO_FOR_LBA48_XFER         0x00000100  /* TODO: no chip file sets it yet */
/* What it can do: */
#define CHANNEL_FLAG_64_BIT_DMA                 0x00001000
#define CHANNEL_FLAG_HAS_NCQ                    0x00002000
#define CHANNEL_FLAG_HAS_FBS                    0x00004000  /* FIS-based switching */
#define CHANNEL_FLAG_IS_EXTERNAL                0x00008000  /* The drives can be removed */
/* What was found at the start: */
#define CHANNEL_FLAG_DRIVE0_DMA_CAPABLE         0x00010000  /* The firmware has set up DMA for the drive */
#define CHANNEL_FLAG_DRIVE1_DMA_CAPABLE         0x00020000
#define CHANNEL_FLAG_HAS_ACPI_GTM               0x00040000
#define CHANNEL_FLAG_PRIMARY_ADDRESS_CLAIMED    0x00080000
#define CHANNEL_FLAG_SECONDARY_ADDRESS_CLAIMED  0x00100000
/* What is behind the port now: */
#define CHANNEL_FLAG_IS_PMP                     0x01000000  /* A port multiplier */
#define CHANNEL_FLAG_FBS_ENABLED                0x02000000

/* The drive of a channel, or behind a port multiplier, that a request is for */
#define DEV_NUMBER(IoContext)       ((IoContext)->TransportFlags & DEVICE_NUMBER_MASK)

/* The routines get the data of their channel */
typedef NTSTATUS
ATA_CHANNEL_ALLOCATE(
    _In_ PVOID Context);

typedef VOID
ATA_CHANNEL_FREE(
    _In_ PVOID Context);

/* Called with the interrupt lock held, or before the interrupt is connected */
typedef VOID
ATA_CHANNEL_INTERRUPTS(
    _In_ PVOID Context,
    _In_ BOOLEAN On);

typedef struct _CHANNEL_DATA_COMMON
{
    PATA_CONTROLLER Controller;
    ULONG Channel;
    ULONG ChanInfo;

    /* The channel device */
    PDEVICE_OBJECT DeviceObject;

    /* What the controller allows, and what is left of it since the last start of the channel. No length means any */
    ULONG TransferModeSupported;
    ULONG MaximumTransferLength;
    ULONG StartedModes;
    ULONG StartedLength;

    /* Different for IDE and AHCI, or for a chip */
    ATA_CHANNEL_ALLOCATE *AllocateMemory;
    ATA_CHANNEL_FREE *FreeMemory;
    ATA_CHANNEL_INTERRUPTS *EnableInterrupts;
    ATA_TIMING_ROUTINE *SetTransferMode;
    CHANNEL_PREPARE_PRD_TABLE *PreparePrdTable;
    CHANNEL_PREPARE_IO *PrepareIo;
    CHANNEL_START_IO *StartIo;

    /* An AHCI port has the interrupt of its controller, not one of these */
    CM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt;
    PKINTERRUPT InterruptObject;

    PDMA_ADAPTER DmaAdapter;
    ULONG MaximumPhysicalPages;

    /* The commands that run. Queued ones are in both bitmaps */
    ULONG ActiveSlotsBitmap;
    ULONG ActiveQueuedSlotsBitmap;

    /* Set by the port driver, which owns the requests */
    PATA_DEVICE_REQUEST *Slots;
    PPORT_NOTIFICATION PortNotification;
    PVOID PortContext;
} CHANNEL_DATA_COMMON, *PCHANNEL_DATA_COMMON;

/* Turns the interrupts of a channel on or off while its interrupt is connected */
DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaChanEnableInterruptsSync(
    _In_ PVOID Context,
    _In_ BOOLEAN On);

/* Waits for one period of the port timer. The IRQL has to be below DISPATCH_LEVEL */
VOID
AtaSleep(VOID);

/* IDE CHANNEL ****************************************************************/

typedef struct _CHANNEL_DATA_PATA CHANNEL_DATA_PATA, *PCHANNEL_DATA_PATA;

/* TRUE if the channel has raised the interrupt */
typedef BOOLEAN
(*PCHANNEL_CHECK_INTERRUPT)(
    _In_ PCHANNEL_DATA_PATA ChanData);

typedef UCHAR
IDE_READ_STATUS(
    _In_ PCHANNEL_DATA_PATA ChanData);

typedef VOID
IDE_TASK_FILE_ACCESS(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _Inout_ PATA_DEVICE_REQUEST Request);

/* FALSE if there is no such register or no answer */
typedef BOOLEAN
SATA_READ_REGISTER(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_ SATA_SCR_REGISTER Register,
    _In_ ULONG Port,
    _Out_ PULONG Value);

typedef BOOLEAN
SATA_WRITE_REGISTER(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_ SATA_SCR_REGISTER Register,
    _In_ ULONG Port,
    _In_ ULONG Value);

typedef struct _CHANNEL_DATA_PATA
{
    /* First, because the common routines only know this part */
    CHANNEL_DATA_COMMON;

    /* Registers. The status and interrupt registers of a chip can work in a way of its own */
    IDE_REGISTERS Regs;
    IDE_READ_STATUS *ReadStatus;
    PCHANNEL_CHECK_INTERRUPT CheckInterrupt;
    IDE_TASK_FILE_ACCESS *LoadTaskFile;
    IDE_TASK_FILE_ACCESS *SaveTaskFile;
    SATA_READ_REGISTER *ScrRead;
    SATA_WRITE_REGISTER *ScrWrite;

    /* The table of the bus master, which takes a 32-bit address */
    struct _PCIIDE_PRD_TABLE_ENTRY *PrdTable;
    ULONG PrdTablePhysicalAddress;

    /* The command that runs: its CMD_FLAG_ bits and what is left of its data */
    ULONG CommandFlags;
    PUCHAR DataBuffer;
    ULONG BytesToTransfer;
    ULONG DrqByteCount;

    /* A command that is polled has the interrupts of the channel turned off */
    KDPC PollingTimerDpc;
    BOOLEAN IsPollingActive;

    /* The answer of _GTM. The first one has the timings of the firmware, a later one the ones that _STM has set */
    IDE_ACPI_TIMING_MODE_BLOCK FirmwareTimings;

    /* For the chip file */
    ULONG HwFlags;
    ULONG_PTR HwExt[ANYSIZE_ARRAY];
} CHANNEL_DATA_PATA, *PCHANNEL_DATA_PATA;

/* A register that is read or written once, or the data register for a whole block. In memory if InMemory is not 0 */
UCHAR AtaReadPortUchar(_In_ PUCHAR Port, _In_ ULONG InMemory);
VOID AtaWritePortUchar(_In_ PUCHAR Port, _In_ UCHAR Value, _In_ ULONG InMemory);
VOID AtaWritePortUlong(_In_ PULONG Port, _In_ ULONG Value, _In_ ULONG InMemory);

typedef VOID ATA_BLOCK_ACCESS_16(_In_ PUSHORT Port, _In_ PUSHORT Buffer, _In_ ULONG Count, _In_ ULONG InMemory);
typedef VOID ATA_BLOCK_ACCESS_32(_In_ PULONG Port, _In_ PULONG Buffer, _In_ ULONG Count, _In_ ULONG InMemory);

ATA_BLOCK_ACCESS_16 AtaReadBlock16;
ATA_BLOCK_ACCESS_16 AtaWriteBlock16;
ATA_BLOCK_ACCESS_32 AtaReadBlock32;
ATA_BLOCK_ACCESS_32 AtaWriteBlock32;

#include "pata.h"

/* The registers of a task file are Stride bytes apart */
CODE_SEG("PAGE")
VOID
PciIdeInitTaskFileIoResources(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_ ULONG_PTR TaskFile,
    _In_ ULONG_PTR Control,
    _In_ ULONG Stride);

/* Finds the registers in the address ranges of the controller, or in the resources of an ISA disk controller */
CODE_SEG("PAGE")
NTSTATUS
PciIdeParseResources(
    _In_ PCHANNEL_DATA_PATA ChanData,
    _In_opt_ PCM_RESOURCE_LIST Resources);

/* Clock counts for the PIO and DMA modes of the drives. SHARED_ bits: timings that both drives have in common */
VOID
AtaSelectTimings(
    _In_reads_(MAX_IDE_DEVICE) PCHANNEL_DEVICE_CONFIG *Drives,
    _Out_writes_all_(MAX_IDE_DEVICE) PATA_TIMING Clocks,
    _In_range_(>, 0) ULONG ClockPeriodPs,
    _In_ ULONG SharedTimings);

VOID
ViaClampTimings(
    _Inout_ PATA_TIMING Clocks);

/* Drives */
ULONG PataChannelGetMaximumDeviceCount(_In_ PVOID Context);
CHANNEL_RESET_CHANNEL PataResetChannel;
CHANNEL_ENUMERATE_CHANNEL PataEnumerateChannel;
CHANNEL_IDENTIFY_DEVICE PataIdentifyDevice;

/* Requests, in the order they are called */
CHANNEL_ALLOCATE_SLOT PataAllocateSlot;
CHANNEL_PREPARE_PRD_TABLE PciIdePreparePrdTable;
CHANNEL_PREPARE_IO PataPrepareIo;
CHANNEL_START_IO PataStartIo;
IDE_TASK_FILE_ACCESS PataLoadTaskFile;
KSERVICE_ROUTINE PataChannelIsr;
KSERVICE_ROUTINE PciIdeChannelIsr;
BOOLEAN PciIdeCheckInterrupt(_In_ PCHANNEL_DATA_PATA ChanData);
KDEFERRED_ROUTINE PataPollingTimerDpc;
IDE_READ_STATUS PataReadStatus;
VOID PciIdeDmaStop(_In_ PCHANNEL_DATA_PATA ChanData);
IDE_TASK_FILE_ACCESS PataSaveTaskFile;

/* The same for a crash dump, without interrupts */
CHANNEL_DUMP_PREPARE PataDumpPrepare;
CHANNEL_DUMP_WRITE PataDumpWrite;
CHANNEL_DUMP_FLUSH PataDumpFlush;

/* AHCI PORT ******************************************************************/

typedef struct _CHANNEL_DATA_AHCI
{
    /* First, because the common routines only know this part */
    CHANNEL_DATA_COMMON;

    /* The registers of the port, and what the adapter reads and writes in memory */
    PVOID IoBase;
    PAHCI_COMMAND_LIST CommandList;
    PAHCI_COMMAND_TABLE CommandTable[AHCI_MAX_COMMAND_SLOTS];
    PAHCI_RECEIVED_FIS ReceivedFis;

    /* The common buffers behind them */
    struct
    {
        /* Where the adapter finds the command list and the received FIS area */
        ULONG64 CommandListPhys;
        ULONG64 ReceivedFisPhys;

        /* One buffer has both of them, unless FIS-based switching needs a larger area */
        PVOID CommandListOriginal;
        PHYSICAL_ADDRESS CommandListPhysOriginal;
        ULONG CommandListSize;
        PVOID ReceivedFisOriginal;
        PHYSICAL_ADDRESS ReceivedFisPhysOriginal;

        /* A buffer with several command tables is in the entry of the first one */
        ULONG CommandTableSize[AHCI_MAX_COMMAND_SLOTS];
        PVOID CommandTableOriginal[AHCI_MAX_COMMAND_SLOTS];
        PHYSICAL_ADDRESS CommandTablePhysOriginal[AHCI_MAX_COMMAND_SLOTS];
    } Mem;

    /* Port multiplier */
    ULONG TotalPortCount;
    UCHAR LastFbsDeviceNumber;

    /* Looks for commands whose interrupt did not arrive. Stopped before the port is */
    KTIMER PollingTimer;
    KDPC PollingTimerDpc;
    BOOLEAN IsPollingStopped;
} CHANNEL_DATA_AHCI, *PCHANNEL_DATA_AHCI;

typedef VOID
AHCI_PORT_ROUTINE(
    _In_ PCHANNEL_DATA_AHCI ChanData);

/* Drives */
ULONG AtaAhciChannelGetMaximumDeviceCount(_In_ PVOID Context);
CHANNEL_RESET_CHANNEL AtaAhciResetChannel;
CHANNEL_ENUMERATE_CHANNEL AtaAhciEnumerateChannel;
CHANNEL_IDENTIFY_DEVICE AtaAhciIdentifyDevice;

/* FALSE if the port cannot run slower */
BOOLEAN AtaAhciDowngradeInterfaceSpeed(_In_ PCHANNEL_DATA_AHCI ChanData);

/* Requests, in the order they are called */
CHANNEL_ALLOCATE_SLOT AtaAhciAllocateSlot;
CHANNEL_PREPARE_PRD_TABLE AtaAhciPreparePrdTable;
CHANNEL_PREPARE_IO AtaAhciPrepareIo;
CHANNEL_START_IO AtaAhciStartIo;
KSERVICE_ROUTINE AtaAhciHbaIsr;
KDEFERRED_ROUTINE AtaAhciPollingTimerDpc;

/* Copies the registers that the drive has sent. For a command that failed the caller has the status and the error */
VOID
AtaAhciSaveTaskFile(
    _In_ PCHANNEL_DATA_AHCI ChanData,
    _Inout_ PATA_DEVICE_REQUEST Request,
    _In_ BOOLEAN IsFailed);

/* Interrupts */
ATA_CHANNEL_INTERRUPTS AtaAhciEnableInterrupts;
AHCI_PORT_ROUTINE AtaAhciHandleFatalError;
VOID AtaAhciHandlePortStateChange(_In_ PCHANNEL_DATA_AHCI ChanData, _In_ ULONG Interrupts);

/* Stop */
AHCI_PORT_ROUTINE AtaAhciStopDma;
DECLSPEC_NOINLINE_FROM_PAGED AHCI_PORT_ROUTINE AtaAhciStopPollingTimer;
