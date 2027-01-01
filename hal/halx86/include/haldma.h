/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA adapters and their map registers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define TAG_DMA ' AMD'

#define MAP_BASE_SW_SG 1
#define TRANSFER_BOUNCED MAXULONG

#define SYSTEM_DMA_CHANNELS 8

typedef struct _ROS_MAP_REGISTER_ENTRY
{
    PVOID VirtualAddress;
    PHYSICAL_ADDRESS PhysicalAddress;
    ULONG Counter;
} ROS_MAP_REGISTER_ENTRY, *PROS_MAP_REGISTER_ENTRY;

typedef struct _MAP_REGISTER_POOL
{
    KSPIN_LOCK Lock;
    ULONGLONG HighestAddress;
    LIST_ENTRY WaitingAdapters;
    WORK_QUEUE_ITEM GrowWorkItem;
    BOOLEAN GrowWorkQueued;
    ULONG RegisterCount;
    RTL_BITMAP RegistersInUse;
    PROS_MAP_REGISTER_ENTRY Registers;
} MAP_REGISTER_POOL, *PMAP_REGISTER_POOL;

typedef struct _DUMP_REGISTER_SET
{
    PVOID MapRegisterBase;
    ULONG NumberOfMapRegisters;
    ULONG UseCount;
} DUMP_REGISTER_SET, *PDUMP_REGISTER_SET;

typedef struct _ADAPTER_OBJECT
{
    DMA_ADAPTER DmaHeader;

    ULONGLONG HighestAddress;
    ULONG AddressWidth;
    BOOLEAN MasterDevice;
    BOOLEAN ScatterGather;
    BOOLEAN NeedsMapRegisters;
    BOOLEAN IgnoreCount;

    KSPIN_LOCK ChannelLock;
    LIST_ENTRY ChannelRequests;
    BOOLEAN ChannelBusy;
    PWAIT_CONTEXT_BLOCK CurrentWcb;

    PMAP_REGISTER_POOL Pool;
    LIST_ENTRY PoolEntry;
    BOOLEAN WaitingForRegisters;
    ULONG MapRegistersPerChannel;
    ULONG NumberOfMapRegisters;
    PVOID MapRegisterBase;
    DUMP_REGISTER_SET DumpRegisters[HalDmaCrashDumpRegisterSetMax];

    UCHAR SystemChannel;
    UCHAR SystemMode;
} ADAPTER_OBJECT;

PDMA_ADAPTER
NTAPI
HalpGetDmaAdapter(
    _In_ PVOID Context,
    _In_ PDEVICE_DESCRIPTION DeviceDescription,
    _Out_ PULONG NumberOfMapRegisters);

CODE_SEG("INIT")
PMAP_REGISTER_POOL
HalpCreateMapRegisterPool(
    _In_ ULONGLONG HighestAddress,
    _In_ ULONG MaximumRegisters);

NTSTATUS
HalpRequestChannel(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PWAIT_CONTEXT_BLOCK Request,
    _In_ BOOLEAN MayWait,
    _Out_opt_ PVOID *MapRegisterBase);

BOOLEAN
HalpWithdrawChannelRequest(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PWAIT_CONTEXT_BLOCK Request);

PMDL
HalpFindTransferMdl(
    _In_opt_ PMDL Mdl,
    _Inout_ PULONGLONG Offset);

BOOLEAN
HalpIsSystemDmaPossible(
    _In_ PDEVICE_DESCRIPTION DeviceDescription);

VOID
HalpSetupSystemDma(
    _Inout_ PADAPTER_OBJECT AdapterObject,
    _In_ PDEVICE_DESCRIPTION DeviceDescription);

VOID
HalpStartSystemDma(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ ULONG PhysicalAddress,
    _In_ ULONG Length,
    _In_ BOOLEAN WriteToDevice);

VOID
HalpStopSystemDma(
    _In_ PADAPTER_OBJECT AdapterObject);

CODE_SEG("INIT")
VOID
HalpAddTransferOperations(
    _Inout_ PDMA_OPERATIONS Operations);

CODE_SEG("INIT")
VOID
HalpAddCommonBufferOperations(
    _Inout_ PDMA_OPERATIONS Operations);

CODE_SEG("INIT")
VOID
HalpAddRequestOperations(
    _Inout_ PDMA_OPERATIONS Operations);
