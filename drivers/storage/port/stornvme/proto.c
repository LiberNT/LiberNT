/*
 * PROJECT:     LiberNT Storport NVMe miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IOCTL_STORAGE_PROTOCOL_COMMAND passthrough (admin commands)
 * COPYRIGHT:   Copyright 2026 LiberNT Project
 */

#include "stornvme.h"

#include <ntddstor.h>

static
BOOLEAN
NvmeBuildPrpFromSgl(_In_ PNVME_DEVICE_EXTENSION Device,
                    _In_ PNVME_SRB_EXTENSION SrbExtension,
                    _In_ PSTOR_SCATTER_GATHER_LIST Sgl,
                    _In_ ULONGLONG Skip,
                    _In_ ULONG Length,
                    _Inout_ PNVME_COMMAND Command)
{
    PULONGLONG PrpList = SrbExtension->Dma.PrpList;
    ULONG PrpCount = 0;
    ULONG TotalLength = 0;
    ULONG SglIndex;

    RtlZeroMemory(PrpList, sizeof(SrbExtension->Dma.PrpList));
    if (Length == 0)
        return TRUE;

    for (SglIndex = 0; SglIndex < Sgl->NumberOfElements && TotalLength < Length; SglIndex++)
    {
        ULONGLONG Address = (ULONGLONG)Sgl->List[SglIndex].PhysicalAddress.QuadPart;
        ULONGLONG Remaining = Sgl->List[SglIndex].Length;

        if (Skip >= Remaining)
        {
            Skip -= Remaining;
            continue;
        }
        Address += Skip;
        Remaining -= Skip;
        Skip = 0;

        while (Remaining != 0 && TotalLength < Length)
        {
            ULONG Chunk = PAGE_SIZE - (ULONG)(Address & (PAGE_SIZE - 1));

            if (Chunk > Remaining)
                Chunk = (ULONG)Remaining;
            if (Chunk > Length - TotalLength)
                Chunk = Length - TotalLength;
            if ((PrpCount == 0 && (Address & 0x3) != 0) ||
                (PrpCount != 0 && (Address & (PAGE_SIZE - 1)) != 0))
            {
                return FALSE;
            }
            if (PrpCount == 0)
            {
                Command->PRP1 = Address;
            }
            else
            {
                if (PrpCount - 1 >= NVME_MAX_PRP_ENTRIES)
                    return FALSE;
                PrpList[PrpCount - 1] = Address;
            }
            PrpCount++;
            TotalLength += Chunk;
            Address += Chunk;
            Remaining -= Chunk;
        }
    }
    if (TotalLength != Length)
        return FALSE;
    if (PrpCount == 2)
        Command->PRP2 = PrpList[0];
    else if (PrpCount > 2)
        Command->PRP2 = NvmeSrbExtensionPhysical(Device, SrbExtension);
    return TRUE;
}

static
VOID
NvmeRejectProtocolCommand(_In_ PNVME_DEVICE_EXTENSION Device,
                          _In_ PSCSI_REQUEST_BLOCK Srb,
                          _In_ ULONG ReturnStatus)
{
    PSTORAGE_PROTOCOL_COMMAND ProtocolCommand = (PSTORAGE_PROTOCOL_COMMAND)Srb->DataBuffer;

    if (ProtocolCommand != NULL &&
        Srb->DataTransferLength >= FIELD_OFFSET(STORAGE_PROTOCOL_COMMAND, Command))
    {
        ProtocolCommand->ReturnStatus = ReturnStatus;
        ProtocolCommand->ErrorCode = 0;
        ProtocolCommand->FixedProtocolReturnData = 0;
        ProtocolCommand->FixedProtocolReturnData2 = 0;
        NvmeCompleteSrb(Device, Srb, SRB_STATUS_SUCCESS);
        return;
    }
    NvmeCompleteSrb(Device, Srb, SRB_STATUS_INVALID_REQUEST);
}

VOID
NvmeHandleProtocolCommand(_In_ PNVME_DEVICE_EXTENSION Device,
                          _In_ PSCSI_REQUEST_BLOCK Srb)
{
    PNVME_SRB_EXTENSION SrbExtension = (PNVME_SRB_EXTENSION)Srb->SrbExtension;
    PSTORAGE_PROTOCOL_COMMAND ProtocolCommand = (PSTORAGE_PROTOCOL_COMMAND)Srb->DataBuffer;
    PSTOR_SCATTER_GATHER_LIST Sgl;
    NVME_COMMAND Command;
    ULONGLONG DataOffset = 0;
    ULONG DataLength = 0;
    ULONG HeaderLength;
    NVME_LOCK Lock;
    ULONG Slot;

    HeaderLength = FIELD_OFFSET(STORAGE_PROTOCOL_COMMAND, Command) +
                   STORAGE_PROTOCOL_COMMAND_LENGTH_NVME;
    if (ProtocolCommand == NULL || Srb->DataTransferLength < HeaderLength)
    {
        NvmeCompleteSrb(Device, Srb, SRB_STATUS_INVALID_REQUEST);
        return;
    }

    if (SrbExtension == NULL || !Device->AdminReady)
    {
        NvmeCompleteSrb(Device, Srb, SRB_STATUS_NO_DEVICE);
        return;
    }

    if (ProtocolCommand->ProtocolType != ProtocolTypeNvme ||
        ProtocolCommand->CommandLength != STORAGE_PROTOCOL_COMMAND_LENGTH_NVME ||
        ProtocolCommand->CommandSpecific != STORAGE_PROTOCOL_SPECIFIC_NVME_ADMIN_COMMAND)
    {
        DPRINT("stornvme: protocol command rejected (type %lu specific %lu cmdlen %lu)\n",
               ProtocolCommand->ProtocolType,
               ProtocolCommand->CommandSpecific,
               ProtocolCommand->CommandLength);
        NvmeRejectProtocolCommand(Device, Srb, STORAGE_PROTOCOL_STATUS_INVALID_REQUEST);
        return;
    }

    if (ProtocolCommand->DataFromDeviceTransferLength != 0 &&
        ProtocolCommand->DataToDeviceTransferLength != 0)
    {
        NvmeRejectProtocolCommand(Device, Srb, STORAGE_PROTOCOL_STATUS_INVALID_REQUEST);
        return;
    }
    if (ProtocolCommand->DataFromDeviceTransferLength != 0)
    {
        DataOffset = ProtocolCommand->DataFromDeviceBufferOffset;
        DataLength = ProtocolCommand->DataFromDeviceTransferLength;
    }
    else
    {
        DataOffset = ProtocolCommand->DataToDeviceBufferOffset;
        DataLength = ProtocolCommand->DataToDeviceTransferLength;
    }
    if (DataLength != 0 &&
        (DataOffset >= Srb->DataTransferLength ||
         DataLength > Srb->DataTransferLength - DataOffset))
    {
        NvmeRejectProtocolCommand(Device, Srb, STORAGE_PROTOCOL_STATUS_INVALID_REQUEST);
        return;
    }

    RtlCopyMemory(&Command, ProtocolCommand->Command, sizeof(Command));
    Command.CDW0 &= 0xFF;
    Command.MPTR = 0;
    Command.PRP1 = 0;
    Command.PRP2 = 0;

    if (DataLength != 0)
    {
        Sgl = StorPortGetScatterGatherList(Device, Srb);
        if (Sgl == NULL)
        {
            NvmeRejectProtocolCommand(Device, Srb, STORAGE_PROTOCOL_STATUS_INSUFFICIENT_RESOURCES);
            return;
        }
        if (!NvmeBuildPrpFromSgl(Device, SrbExtension, Sgl, DataOffset, DataLength, &Command))
        {
            DPRINT1("stornvme: protocol command data mapping failed (offset %I64u length %lu)\n",
                    DataOffset, DataLength);
            NvmeRejectProtocolCommand(Device, Srb, STORAGE_PROTOCOL_STATUS_INVALID_REQUEST);
            return;
        }
    }

    NvmeAcquireLock(Device, 0, &Lock);
    Slot = NvmeAdminSubmitLocked(Device, &Command, NVME_SLOT_SRB_PROTOCOL, Srb);
    NvmeReleaseLock(Device, &Lock);
    if (Slot == MAXULONG)
        NvmeCompleteSrb(Device, Srb, SRB_STATUS_BUSY);
}

VOID
NvmeCompleteProtocolSrb(_In_ PNVME_DEVICE_EXTENSION Device,
                        _In_ PSCSI_REQUEST_BLOCK Srb,
                        _In_ ULONG Dw0,
                        _In_ USHORT NvmeStatus)
{
    PSTORAGE_PROTOCOL_COMMAND ProtocolCommand = (PSTORAGE_PROTOCOL_COMMAND)Srb->DataBuffer;

    if (ProtocolCommand != NULL &&
        Srb->DataTransferLength >= FIELD_OFFSET(STORAGE_PROTOCOL_COMMAND, Command))
    {
        ProtocolCommand->FixedProtocolReturnData = Dw0;
        ProtocolCommand->FixedProtocolReturnData2 = 0;
        if (NvmeStatus == 0)
        {
            ProtocolCommand->ReturnStatus = STORAGE_PROTOCOL_STATUS_SUCCESS;
            ProtocolCommand->ErrorCode = 0;
        }
        else
        {
            ProtocolCommand->ReturnStatus = STORAGE_PROTOCOL_STATUS_ERROR;
            ProtocolCommand->ErrorCode = NvmeStatus;
        }
    }
    NvmeCompleteSrb(Device, Srb, SRB_STATUS_SUCCESS);
}
