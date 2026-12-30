/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Simple Network Protocol over the network debugger's adapter drivers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <blefi.h>
#include <PciIo.h>
#include <SimpleNetwork.h>
#include <kdnetextensibility.h>
#include <kdnetshareddata.h>
#include <basicnic.h>

#include "uefinetp.h"

#define NICSNP_MAX_ADAPTERS  4
#define NICSNP_WINDOW_SHIFT  24
#define NICSNP_MAC_BYTES     6
#define NICSNP_ETH_HEADER    14
#define NICSNP_ETH_MTU       1500
#define NICSNP_LINK_POLLS    256
#define NICSNP_DONE_BUFFERS  64
#define NICSNP_IF_ETHERNET   1

typedef struct _NIC_SNP
{
    EFI_SIMPLE_NETWORK_PROTOCOL Snp;
    EFI_SIMPLE_NETWORK_MODE Mode;
    EFI_HANDLE Handle;
    EFI_HANDLE Controller;
    EFI_PCI_IO_PROTOCOL* PciIo;
    UINT64 Attributes;
    UINT8 BarIndex[MAXIMUM_DEBUG_BARS];
    VOID* Memory;
    VOID* Mapping;
    UINTN Pages;
    EFI_PHYSICAL_ADDRESS DeviceAddress;
    KDNET_EXTENSIBILITY_EXPORTS Exports;
    DEBUG_DEVICE_DESCRIPTOR Device;
    KDNET_SHARED_DATA Shared;
    UCHAR MacAddress[NICSNP_MAC_BYTES];
    UCHAR LinkState;
    BOOLEAN RxPending;
    ULONG RxHandle;
    PVOID RxPacket;
    ULONG RxLength;
    ULONG DoneCount;
    PVOID Done[NICSNP_DONE_BUFFERS];
} NIC_SNP, *PNIC_SNP;

C_ASSERT(FIELD_OFFSET(NIC_SNP, Snp) == 0);
C_ASSERT((1 + NICSNP_MAX_ADAPTERS * MAXIMUM_DEBUG_BARS) < (1 << (32 - NICSNP_WINDOW_SHIFT)));

static EFI_GUID NicSnpProtocolGuid = EFI_SIMPLE_NETWORK_PROTOCOL_GUID;
static EFI_GUID NicSnpPciIoGuid = EFI_PCI_IO_PROTOCOL_GUID;
static const PBASICNIC_BIND NicSnpDrivers[] = { BasicNicBindRealtek, BasicNicBindIntel };
static KDNET_EXTENSIBILITY_IMPORTS NicSnpImports;
static NTSTATUS NicSnpErrorStatus;
static PWCHAR NicSnpErrorString;
static ULONG NicSnpHardwareId;
static PNIC_SNP NicSnpAdapters[NICSNP_MAX_ADAPTERS];
static ULONG NicSnpCount;

/*
 * The drivers address a register as base plus offset. The base names the adapter and its BAR,
 * because the firmware alone knows how a BAR is reached.
 */
static
PUCHAR
NicSnpWindow(
    _In_ ULONG Adapter,
    _In_ ULONG Bar)
{
    return (PUCHAR)((ULONG_PTR)(1 + Adapter * MAXIMUM_DEBUG_BARS + Bar) << NICSNP_WINDOW_SHIFT);
}

static
PNIC_SNP
NicSnpRegister(
    _In_ PVOID Address,
    _Out_ PUINT8 BarIndex,
    _Out_ PUINT64 Offset)
{
    ULONG Window = (ULONG)((ULONG_PTR)Address >> NICSNP_WINDOW_SHIFT) - 1;
    PNIC_SNP Nic;

    ASSERT(Window / MAXIMUM_DEBUG_BARS < NICSNP_MAX_ADAPTERS);
    Nic = NicSnpAdapters[Window / MAXIMUM_DEBUG_BARS];
    ASSERT(Nic != NULL);
    *BarIndex = Nic->BarIndex[Window % MAXIMUM_DEBUG_BARS];
    *Offset = (ULONG_PTR)Address & ((1UL << NICSNP_WINDOW_SHIFT) - 1);
    return Nic;
}

static
ULONG
NicSnpRead(
    _In_ PVOID Address,
    _In_ BOOLEAN Port,
    _In_ EFI_PCI_IO_PROTOCOL_WIDTH Width)
{
    EFI_PCI_IO_PROTOCOL* PciIo;
    UINT8 Bar;
    UINT64 Offset;
    ULONG Value = 0;

    PciIo = NicSnpRegister(Address, &Bar, &Offset)->PciIo;
    if (EFI_ERROR((Port ? PciIo->Io.Read : PciIo->Mem.Read)(PciIo, Width, Bar, Offset, 1, &Value)))
        return MAXULONG;
    return Value;
}

static
VOID
NicSnpWrite(
    _In_ PVOID Address,
    _In_ BOOLEAN Port,
    _In_ EFI_PCI_IO_PROTOCOL_WIDTH Width,
    _In_ ULONG Value)
{
    EFI_PCI_IO_PROTOCOL* PciIo;
    UINT8 Bar;
    UINT64 Offset;

    PciIo = NicSnpRegister(Address, &Bar, &Offset)->PciIo;
    (Port ? PciIo->Io.Write : PciIo->Mem.Write)(PciIo, Width, Bar, Offset, 1, &Value);
}

#define NICSNP_ACCESSORS(Name, Type, Pointer, Port, Width) \
    static Type NTAPI NicSnpRead##Name(_In_ Pointer Address) \
    { \
        return (Type)NicSnpRead(Address, Port, Width); \
    } \
    static VOID NTAPI NicSnpWrite##Name(_In_ Pointer Address, _In_ Type Value) \
    { \
        NicSnpWrite(Address, Port, Width, Value); \
    }

NICSNP_ACCESSORS(RegisterUChar, UCHAR, PUCHAR, FALSE, EfiPciIoWidthUint8)
NICSNP_ACCESSORS(RegisterUShort, USHORT, PUSHORT, FALSE, EfiPciIoWidthUint16)
NICSNP_ACCESSORS(RegisterULong, ULONG, PULONG, FALSE, EfiPciIoWidthUint32)
NICSNP_ACCESSORS(PortUChar, UCHAR, PUCHAR, TRUE, EfiPciIoWidthUint8)
NICSNP_ACCESSORS(PortUShort, USHORT, PUSHORT, TRUE, EfiPciIoWidthUint16)
NICSNP_ACCESSORS(PortULong, ULONG, PULONG, TRUE, EfiPciIoWidthUint32)

static
ULONG
NicSnpConfiguration(
    _In_ ULONG Adapter,
    _In_ BOOLEAN Write,
    _Inout_updates_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    EFI_PCI_IO_PROTOCOL* PciIo;
    EFI_PCI_IO_PROTOCOL_WIDTH Width = EfiPciIoWidthUint8;
    UINTN Count = Length;
    EFI_STATUS Status;

    ASSERT(Adapter < NICSNP_MAX_ADAPTERS);
    ASSERT(NicSnpAdapters[Adapter] != NULL);
    PciIo = NicSnpAdapters[Adapter]->PciIo;
    if (Length == sizeof(UINT16) && !(Offset & 1))
    {
        Width = EfiPciIoWidthUint16;
        Count = 1;
    }
    else if (!((Length | Offset) & 3))
    {
        Width = EfiPciIoWidthUint32;
        Count = Length / sizeof(UINT32);
    }

    Status = (Write ? PciIo->Pci.Write : PciIo->Pci.Read)(PciIo, Width, Offset, Count, Buffer);
    return EFI_ERROR(Status) ? 0 : Length;
}

static
ULONG
NTAPI
NicSnpGetPciData(
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(SlotNumber);

    return NicSnpConfiguration(BusNumber, FALSE, Buffer, Offset, Length);
}

static
ULONG
NTAPI
NicSnpSetPciData(
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_reads_bytes_(Length) PVOID Buffer,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(SlotNumber);

    return NicSnpConfiguration(BusNumber, TRUE, Buffer, Offset, Length);
}

static
PHYSICAL_ADDRESS
NTAPI
NicSnpGetPhysicalAddress(
    _In_ PVOID Address)
{
    PHYSICAL_ADDRESS Physical;
    ULONG_PTR Offset;
    ULONG i;

    Physical.QuadPart = 0;
    for (i = 0; i < NICSNP_MAX_ADAPTERS; i++)
    {
        if (!NicSnpAdapters[i])
            continue;

        Offset = (ULONG_PTR)Address - (ULONG_PTR)NicSnpAdapters[i]->Memory;
        if (Offset < NicSnpAdapters[i]->Pages * EFI_PAGE_SIZE)
        {
            Physical.QuadPart = NicSnpAdapters[i]->DeviceAddress + Offset;
            break;
        }
    }

    ASSERT(i < NICSNP_MAX_ADAPTERS);
    return Physical;
}

static
VOID
NTAPI
NicSnpStall(
    ULONG Microseconds)
{
    GlobalSystemTable->BootServices->Stall(Microseconds);
}

/* TODO: a running counter; without one the 8255x driver never restarts a receiver that locked up */
static
ULONG64
NTAPI
NicSnpReadCycleCounter(
    _Out_opt_ ULONG64* Frequency)
{
    if (Frequency)
        *Frequency = 1;
    return 0;
}

static
BOOLEAN
NicSnpFetch(
    _Inout_ PNIC_SNP Nic)
{
    if (!Nic->RxPending)
    {
        Nic->RxPending = NT_SUCCESS(Nic->Exports.KdGetRxPacket(Nic->Memory, &Nic->RxHandle, &Nic->RxPacket,
                                                               &Nic->RxLength));
    }
    return Nic->RxPending;
}

static
VOID
NicSnpPollLink(
    _Inout_ PNIC_SNP Nic)
{
    ULONG i;

    /* The drivers look at the link once in many empty receive polls. */
    for (i = 0; i < NICSNP_LINK_POLLS && !Nic->LinkState && !NicSnpFetch(Nic); i++)
        ;
    Nic->Mode.MediaPresent = Nic->LinkState != 0;
}

static
EFI_STATUS
EFIAPI
NicSnpStart(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This)
{
    if (This->Mode->State != EfiSimpleNetworkStopped)
        return EFI_ALREADY_STARTED;

    This->Mode->State = EfiSimpleNetworkStarted;
    return EFI_SUCCESS;
}

static
EFI_STATUS
EFIAPI
NicSnpStop(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This)
{
    if (This->Mode->State != EfiSimpleNetworkStarted)
        return EFI_NOT_STARTED;

    This->Mode->State = EfiSimpleNetworkStopped;
    return EFI_SUCCESS;
}

static
EFI_STATUS
EFIAPI
NicSnpInitialize(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    IN UINTN ExtraRxBufferSize OPTIONAL,
    IN UINTN ExtraTxBufferSize OPTIONAL)
{
    PNIC_SNP Nic = CONTAINING_RECORD(This, NIC_SNP, Snp);

    if (This->Mode->State != EfiSimpleNetworkStarted)
        return EFI_NOT_STARTED;

    RtlZeroMemory(Nic->Memory, Nic->Pages * EFI_PAGE_SIZE);
    RtlZeroMemory(&Nic->Shared, sizeof(Nic->Shared));
    RtlZeroMemory(Nic->MacAddress, sizeof(Nic->MacAddress));
    Nic->LinkState = 0;
    Nic->RxPending = FALSE;
    Nic->DoneCount = 0;
    Nic->Shared.Hardware = Nic->Memory;
    Nic->Shared.Device = &Nic->Device;
    Nic->Shared.TargetMacAddress = Nic->MacAddress;
    Nic->Shared.LinkState = &Nic->LinkState;
    if (!NT_SUCCESS(Nic->Exports.KdInitializeController(&Nic->Shared)))
        return EFI_DEVICE_ERROR;

    RtlCopyMemory(This->Mode->CurrentAddress.Addr, Nic->MacAddress, NICSNP_MAC_BYTES);
    RtlCopyMemory(This->Mode->PermanentAddress.Addr, Nic->MacAddress, NICSNP_MAC_BYTES);
    This->Mode->MediaPresent = Nic->LinkState != 0;
    This->Mode->State = EfiSimpleNetworkInitialized;
    return EFI_SUCCESS;
}

static
EFI_STATUS
EFIAPI
NicSnpShutdown(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This)
{
    PNIC_SNP Nic = CONTAINING_RECORD(This, NIC_SNP, Snp);

    if (This->Mode->State != EfiSimpleNetworkInitialized)
        return EFI_NOT_STARTED;

    Nic->Exports.KdShutdownController(Nic->Memory);
    Nic->RxPending = FALSE;
    Nic->DoneCount = 0;
    This->Mode->MediaPresent = FALSE;
    This->Mode->State = EfiSimpleNetworkStarted;
    return EFI_SUCCESS;
}

static
EFI_STATUS
EFIAPI
NicSnpReset(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    IN BOOLEAN ExtendedVerification)
{
    EFI_STATUS Status;

    Status = NicSnpShutdown(This);
    return EFI_ERROR(Status) ? Status : NicSnpInitialize(This, 0, 0);
}

static
EFI_STATUS
EFIAPI
NicSnpReceiveFilters(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    IN UINT32 Enable,
    IN UINT32 Disable,
    IN BOOLEAN ResetMCastFilter,
    IN UINTN MCastFilterCnt OPTIONAL,
    IN EFI_MAC_ADDRESS* MCastFilter OPTIONAL)
{
    if (This->Mode->State != EfiSimpleNetworkInitialized)
        return EFI_NOT_STARTED;
    if ((Enable & ~This->Mode->ReceiveFilterMask) || MCastFilterCnt)
        return EFI_INVALID_PARAMETER;

    This->Mode->ReceiveFilterSetting = (This->Mode->ReceiveFilterSetting | Enable) & ~Disable;
    return EFI_SUCCESS;
}

static
EFI_STATUS
EFIAPI
NicSnpStationAddress(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    IN BOOLEAN Reset,
    IN EFI_MAC_ADDRESS* New OPTIONAL)
{
    return EFI_UNSUPPORTED;
}

static
EFI_STATUS
EFIAPI
NicSnpStatistics(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    IN BOOLEAN Reset,
    IN OUT UINTN* StatisticsSize OPTIONAL,
    OUT EFI_NETWORK_STATISTICS* StatisticsTable OPTIONAL)
{
    return EFI_UNSUPPORTED;
}

static
EFI_STATUS
EFIAPI
NicSnpMCastIpToMac(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    IN BOOLEAN IPv6,
    IN EFI_IP_ADDRESS* IP,
    OUT EFI_MAC_ADDRESS* MAC)
{
    return EFI_UNSUPPORTED;
}

static
EFI_STATUS
EFIAPI
NicSnpNvData(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    IN BOOLEAN ReadWrite,
    IN UINTN Offset,
    IN UINTN BufferSize,
    IN OUT VOID* Buffer)
{
    return EFI_UNSUPPORTED;
}

static
EFI_STATUS
EFIAPI
NicSnpGetStatus(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    OUT UINT32* InterruptStatus OPTIONAL,
    OUT VOID** TxBuf OPTIONAL)
{
    PNIC_SNP Nic = CONTAINING_RECORD(This, NIC_SNP, Snp);

    if (This->Mode->State != EfiSimpleNetworkInitialized)
        return EFI_NOT_STARTED;

    NicSnpPollLink(Nic);
    if (InterruptStatus)
        *InterruptStatus = 0;
    if (TxBuf)
        *TxBuf = Nic->DoneCount ? Nic->Done[--Nic->DoneCount] : NULL;
    return EFI_SUCCESS;
}

static
EFI_STATUS
EFIAPI
NicSnpTransmit(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    IN UINTN HeaderSize,
    IN UINTN BufferSize,
    IN VOID* Buffer,
    IN EFI_MAC_ADDRESS* SrcAddr OPTIONAL,
    IN EFI_MAC_ADDRESS* DestAddr OPTIONAL,
    IN UINT16* Protocol OPTIONAL)
{
    PNIC_SNP Nic = CONTAINING_RECORD(This, NIC_SNP, Snp);
    PUCHAR Header = Buffer;
    ULONG Handle;

    if (This->Mode->State != EfiSimpleNetworkInitialized)
        return EFI_NOT_STARTED;
    if (!Buffer || (HeaderSize && (HeaderSize != NICSNP_ETH_HEADER || !DestAddr || !Protocol)))
        return EFI_INVALID_PARAMETER;
    if (BufferSize < NICSNP_ETH_HEADER)
        return EFI_BUFFER_TOO_SMALL;
    if (BufferSize > NICSNP_ETH_HEADER + NICSNP_ETH_MTU)
        return EFI_INVALID_PARAMETER;

    if (Nic->DoneCount == NICSNP_DONE_BUFFERS || !NT_SUCCESS(Nic->Exports.KdGetTxPacket(Nic->Memory, &Handle)))
        return EFI_NOT_READY;

    if (HeaderSize)
    {
        RtlCopyMemory(Header, DestAddr->Addr, NICSNP_MAC_BYTES);
        RtlCopyMemory(Header + NICSNP_MAC_BYTES, SrcAddr ? SrcAddr->Addr : This->Mode->CurrentAddress.Addr,
                      NICSNP_MAC_BYTES);
        Header[12] = (UCHAR)(*Protocol >> 8);
        Header[13] = (UCHAR)*Protocol;
    }

    RtlCopyMemory(Nic->Exports.KdGetPacketAddress(Nic->Memory, Handle), Buffer, BufferSize);
    if (!NT_SUCCESS(Nic->Exports.KdSendTxPacket(Nic->Memory, Handle | TRANSMIT_ASYNC, (ULONG)BufferSize)))
        return EFI_DEVICE_ERROR;

    Nic->Done[Nic->DoneCount++] = Buffer;
    return EFI_SUCCESS;
}

static
EFI_STATUS
EFIAPI
NicSnpReceive(
    IN EFI_SIMPLE_NETWORK_PROTOCOL* This,
    OUT UINTN* HeaderSize OPTIONAL,
    IN OUT UINTN* BufferSize,
    OUT VOID* Buffer,
    OUT EFI_MAC_ADDRESS* SrcAddr OPTIONAL,
    OUT EFI_MAC_ADDRESS* DestAddr OPTIONAL,
    OUT UINT16* Protocol OPTIONAL)
{
    PNIC_SNP Nic = CONTAINING_RECORD(This, NIC_SNP, Snp);
    PUCHAR Packet;

    if (This->Mode->State != EfiSimpleNetworkInitialized)
        return EFI_NOT_STARTED;
    if (!BufferSize || !Buffer)
        return EFI_INVALID_PARAMETER;

    if (!NicSnpFetch(Nic))
        return EFI_NOT_READY;

    if (*BufferSize < Nic->RxLength)
    {
        *BufferSize = Nic->RxLength;
        return EFI_BUFFER_TOO_SMALL;
    }

    Packet = Nic->RxPacket;
    ASSERT(Nic->RxLength >= NICSNP_ETH_HEADER);
    RtlCopyMemory(Buffer, Packet, Nic->RxLength);
    *BufferSize = Nic->RxLength;
    if (HeaderSize)
        *HeaderSize = NICSNP_ETH_HEADER;
    if (DestAddr)
        RtlCopyMemory(DestAddr->Addr, Packet, NICSNP_MAC_BYTES);
    if (SrcAddr)
        RtlCopyMemory(SrcAddr->Addr, Packet + NICSNP_MAC_BYTES, NICSNP_MAC_BYTES);
    if (Protocol)
        *Protocol = (UINT16)((Packet[12] << 8) | Packet[13]);

    Nic->Exports.KdReleaseRxPacket(Nic->Memory, Nic->RxHandle);
    Nic->RxPending = FALSE;
    return EFI_SUCCESS;
}

static
VOID
NicSnpDescribe(
    _Inout_ PNIC_SNP Nic,
    _In_ ULONG Adapter,
    _In_ const PCI_COMMON_HEADER* Config)
{
    ULONG Bar, Value;
    UINT8 BarIndex = 0;

    Nic->Device.Bus = Adapter;
    Nic->Device.VendorID = Config->VendorID;
    Nic->Device.DeviceID = Config->DeviceID;
    Nic->Device.BaseClass = Config->BaseClass;
    Nic->Device.SubClass = Config->SubClass;
    Nic->Device.ProgIf = Config->ProgIf;
    Nic->Device.NameSpace = KdNameSpacePCI;
    Nic->Device.Memory.Cached = TRUE;

    /* The firmware counts a 64-bit BAR once. */
    for (Bar = 0; Bar < MAXIMUM_DEBUG_BARS; Bar++, BarIndex++)
    {
        Value = Config->u.type0.BaseAddresses[Bar];
        if (!Value)
            continue;

        Nic->BarIndex[Bar] = BarIndex;
        Nic->Device.BaseAddress[Bar].Type = (Value & PCI_ADDRESS_IO_SPACE) ? CmResourceTypePort : CmResourceTypeMemory;
        Nic->Device.BaseAddress[Bar].Valid = TRUE;
        Nic->Device.BaseAddress[Bar].TranslatedAddress = NicSnpWindow(Adapter, Bar);
        if (!(Value & PCI_ADDRESS_IO_SPACE) && (Value & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT)
            Bar++;
    }
}

static
VOID
NicSnpBuildImports(VOID)
{
    RtlZeroMemory(&NicSnpImports, sizeof(NicSnpImports));
    NicSnpImports.FunctionCount = KDNET_EXT_IMPORTS;
    NicSnpImports.GetPciDataByOffset = NicSnpGetPciData;
    NicSnpImports.SetPciDataByOffset = NicSnpSetPciData;
    NicSnpImports.GetPhysicalAddress = NicSnpGetPhysicalAddress;
    NicSnpImports.StallExecutionProcessor = NicSnpStall;
    NicSnpImports.ReadRegisterUChar = NicSnpReadRegisterUChar;
    NicSnpImports.ReadRegisterUShort = NicSnpReadRegisterUShort;
    NicSnpImports.ReadRegisterULong = NicSnpReadRegisterULong;
    NicSnpImports.WriteRegisterUChar = NicSnpWriteRegisterUChar;
    NicSnpImports.WriteRegisterUShort = NicSnpWriteRegisterUShort;
    NicSnpImports.WriteRegisterULong = NicSnpWriteRegisterULong;
    NicSnpImports.ReadPortUChar = NicSnpReadPortUChar;
    NicSnpImports.ReadPortUShort = NicSnpReadPortUShort;
    NicSnpImports.ReadPortULong = NicSnpReadPortULong;
    NicSnpImports.WritePortUChar = NicSnpWritePortUChar;
    NicSnpImports.WritePortUShort = NicSnpWritePortUShort;
    NicSnpImports.WritePortULong = NicSnpWritePortULong;
    NicSnpImports.ReadCycleCounter = NicSnpReadCycleCounter;
    NicSnpImports.ExecutionEnvironment = KD_ENV_BOOT;
    NicSnpImports.KdNetErrorStatus = &NicSnpErrorStatus;
    NicSnpImports.KdNetErrorString = &NicSnpErrorString;
    NicSnpImports.KdNetHardwareID = &NicSnpHardwareId;
}

static
BOOLEAN
NicSnpBindDriver(
    _Inout_ PNIC_SNP Nic)
{
    static CHAR Options[] = "LOCAL_BROADCAST=1";
    ULONG i;

    Nic->Exports.FunctionCount = KDNET_EXT_EXPORTS;
    NicSnpImports.Exports = &Nic->Exports;
    for (i = 0; i < RTL_NUMBER_OF(NicSnpDrivers); i++)
    {
        if (NT_SUCCESS(BasicNicInitializeLibrary(&NicSnpImports, Options, &Nic->Device, NicSnpDrivers[i])))
            return Nic->Device.Memory.Length != 0;
    }

    return FALSE;
}

static
BOOLEAN
NicSnpAllocate(
    _Inout_ PNIC_SNP Nic)
{
    EFI_PCI_IO_PROTOCOL* PciIo = Nic->PciIo;
    UINTN Bytes;

    Nic->Pages = EFI_SIZE_TO_PAGES(Nic->Device.Memory.Length);
    Bytes = Nic->Pages * EFI_PAGE_SIZE;
    if (EFI_ERROR(PciIo->AllocateBuffer(PciIo, AllocateAnyPages, EfiBootServicesData, Nic->Pages, &Nic->Memory, 0)))
    {
        Nic->Memory = NULL;
        return FALSE;
    }

    if (EFI_ERROR(PciIo->Map(PciIo, EfiPciIoOperationBusMasterCommonBuffer, Nic->Memory, &Bytes,
                             &Nic->DeviceAddress, &Nic->Mapping)))
    {
        Nic->Mapping = NULL;
        return FALSE;
    }

    if (Bytes < Nic->Pages * EFI_PAGE_SIZE || Nic->DeviceAddress + Bytes - 1 > MAXULONG)
        return FALSE;

    Nic->Device.Memory.VirtualAddress = Nic->Memory;
    Nic->Device.Memory.Start.QuadPart = Nic->DeviceAddress;
    return TRUE;
}

static
VOID
NicSnpRelease(
    _In_ ULONG Adapter)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    PNIC_SNP Nic = NicSnpAdapters[Adapter];

    if (Nic->Mode.State == EfiSimpleNetworkInitialized)
        NicSnpShutdown(&Nic->Snp);
    if (Nic->Handle)
        BootServices->UninstallProtocolInterface(Nic->Handle, &NicSnpProtocolGuid, &Nic->Snp);
    if (Nic->Mapping)
        Nic->PciIo->Unmap(Nic->PciIo, Nic->Mapping);
    if (Nic->Memory)
        Nic->PciIo->FreeBuffer(Nic->PciIo, Nic->Pages, Nic->Memory);
    Nic->PciIo->Attributes(Nic->PciIo, EfiPciIoAttributeOperationSet, Nic->Attributes, NULL);
    BootServices->CloseProtocol(Nic->Controller, &NicSnpPciIoGuid, GlobalImageHandle, Nic->Controller);
    BootServices->FreePool(Nic);
    NicSnpAdapters[Adapter] = NULL;
}

static
BOOLEAN
NicSnpAttachDevice(
    _In_ EFI_HANDLE Controller,
    _In_ ULONG Adapter)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_PCI_IO_PROTOCOL* PciIo;
    PCI_COMMON_HEADER Config;
    UINT64 Supported, Attributes;
    PNIC_SNP Nic;

    /* An adapter that a firmware driver owns fails to open. */
    if (EFI_ERROR(BootServices->OpenProtocol(Controller, &NicSnpPciIoGuid, (VOID**)&PciIo, GlobalImageHandle,
                                             Controller, EFI_OPEN_PROTOCOL_BY_DRIVER)))
    {
        return FALSE;
    }

    if (EFI_ERROR(PciIo->Pci.Read(PciIo, EfiPciIoWidthUint32, 0, PCI_COMMON_HDR_LENGTH / sizeof(UINT32), &Config)) ||
        Config.BaseClass != PCI_CLASS_NETWORK_CTLR ||
        EFI_ERROR(PciIo->Attributes(PciIo, EfiPciIoAttributeOperationGet, 0, &Attributes)) ||
        EFI_ERROR(PciIo->Attributes(PciIo, EfiPciIoAttributeOperationSupported, 0, &Supported)) ||
        EFI_ERROR(BootServices->AllocatePool(EfiBootServicesData, sizeof(*Nic), (VOID**)&Nic)))
    {
        BootServices->CloseProtocol(Controller, &NicSnpPciIoGuid, GlobalImageHandle, Controller);
        return FALSE;
    }

    RtlZeroMemory(Nic, sizeof(*Nic));
    Nic->Controller = Controller;
    Nic->PciIo = PciIo;
    Nic->Attributes = Attributes;
    Nic->Mode.State = EfiSimpleNetworkStopped;
    NicSnpAdapters[Adapter] = Nic;
    NicSnpDescribe(Nic, Adapter, &Config);
    if (EFI_ERROR(PciIo->Attributes(PciIo, EfiPciIoAttributeOperationEnable, Supported & EFI_PCI_DEVICE_ENABLE, NULL)) ||
        !NicSnpBindDriver(Nic) ||
        !NicSnpAllocate(Nic))
    {
        NicSnpRelease(Adapter);
        return FALSE;
    }

    Nic->Snp.Revision = EFI_SIMPLE_NETWORK_PROTOCOL_REVISION;
    Nic->Snp.Start = NicSnpStart;
    Nic->Snp.Stop = NicSnpStop;
    Nic->Snp.Initialize = NicSnpInitialize;
    Nic->Snp.Reset = NicSnpReset;
    Nic->Snp.Shutdown = NicSnpShutdown;
    Nic->Snp.ReceiveFilters = NicSnpReceiveFilters;
    Nic->Snp.StationAddress = NicSnpStationAddress;
    Nic->Snp.Statistics = NicSnpStatistics;
    Nic->Snp.MCastIpToMac = NicSnpMCastIpToMac;
    Nic->Snp.NvData = NicSnpNvData;
    Nic->Snp.GetStatus = NicSnpGetStatus;
    Nic->Snp.Transmit = NicSnpTransmit;
    Nic->Snp.Receive = NicSnpReceive;
    Nic->Snp.Mode = &Nic->Mode;
    Nic->Mode.HwAddressSize = NICSNP_MAC_BYTES;
    Nic->Mode.MediaHeaderSize = NICSNP_ETH_HEADER;
    Nic->Mode.MaxPacketSize = NICSNP_ETH_MTU;
    Nic->Mode.ReceiveFilterMask = EFI_SIMPLE_NETWORK_RECEIVE_UNICAST | EFI_SIMPLE_NETWORK_RECEIVE_BROADCAST;
    RtlFillMemory(Nic->Mode.BroadcastAddress.Addr, NICSNP_MAC_BYTES, 0xFF);
    Nic->Mode.IfType = NICSNP_IF_ETHERNET;
    Nic->Mode.MultipleTxSupported = TRUE;
    Nic->Mode.MediaPresentSupported = TRUE;
    if (EFI_ERROR(BootServices->InstallProtocolInterface(&Nic->Handle, &NicSnpProtocolGuid, EFI_NATIVE_INTERFACE,
                                                         &Nic->Snp)))
    {
        Nic->Handle = NULL;
        NicSnpRelease(Adapter);
        return FALSE;
    }

    FwPrint(L"Network adapter %04X:%04X uses the driver of the boot loader.\r\n", Config.VendorID, Config.DeviceID);
    return TRUE;
}

/* Serves the adapters no firmware driver owns until NicSnpDetach; nothing may keep them past that. */
BOOLEAN
NicSnpAttach(VOID)
{
    EFI_BOOT_SERVICES* BootServices = GlobalSystemTable->BootServices;
    EFI_HANDLE* Handles;
    UINTN Count, i;

    ASSERT(NicSnpCount == 0);
    if (EFI_ERROR(BootServices->LocateHandleBuffer(ByProtocol, &NicSnpPciIoGuid, NULL, &Count, &Handles)))
        return FALSE;

    NicSnpBuildImports();
    for (i = 0; i < Count && NicSnpCount < NICSNP_MAX_ADAPTERS; i++)
    {
        if (NicSnpAttachDevice(Handles[i], NicSnpCount))
            NicSnpCount++;
    }

    BootServices->FreePool(Handles);
    return NicSnpCount != 0;
}

VOID
NicSnpDetach(VOID)
{
    while (NicSnpCount)
        NicSnpRelease(--NicSnpCount);
}
