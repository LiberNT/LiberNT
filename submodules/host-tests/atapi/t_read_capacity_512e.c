/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The physical-sector ratio READ CAPACITY(16) reports for a 512e disk, with and without a block alignment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/atapi/satl.c"
#include <hostrt.h>
#include "addressing_mode.h"

static ATAPORT_DEVICE_EXTENSION Extension;
static UCHAR Local[64];
static UCHAR Data[64];

static VOID
SetIdentify(_In_ USHORT Alignment)
{
    RtlZeroMemory(&Extension, sizeof(Extension));
    Extension.Device.LocalBuffer = Local;
    Extension.IdentifyDeviceData.Capabilities.LbaSupported = 1;
    Extension.IdentifyDeviceData.CommandSetSupport.WordValid83 = 1;
    Extension.IdentifyDeviceData.CommandSetSupport.BigLba = 1;
    Extension.IdentifyDeviceData.Max48BitLBA[0] = 0x00100000;
    Extension.IdentifyDeviceData.Max48BitLBA[1] = 0;

    /* Word 106: 0x6003, 512-byte logical sectors and eight logical sectors per physical sector */
    Extension.IdentifyDeviceData.PhysicalLogicalSectorSize.LogicalSectorsPerPhysicalSector = 3;
    Extension.IdentifyDeviceData.PhysicalLogicalSectorSize.MultipleLogicalSectorsPerPhysicalSector = 1;
    Extension.IdentifyDeviceData.PhysicalLogicalSectorSize.Reserved1 = 1;

    /* Word 209: supported, with the given alignment of the logical sectors within the physical sector */
    Extension.IdentifyDeviceData.BlockAlignment.Word209Supported = 1;
    Extension.IdentifyDeviceData.BlockAlignment.AlignmentOfLogicalWithinPhysical = Alignment;
}

static ATA_COMPLETION_ACTION
CompleteReadCapacity16(_In_ UCHAR AllocationLength, _Out_ PATA_DEVICE_REQUEST Request, _Out_ PSCSI_REQUEST_BLOCK Srb, _Out_ PIRP Irp, _Out_ PMDL Mdl)
{
    RtlZeroMemory(Request, sizeof(*Request));
    RtlZeroMemory(Srb, sizeof(*Srb));
    RtlZeroMemory(Irp, sizeof(*Irp));
    RtlZeroMemory(Mdl, sizeof(*Mdl));
    RtlZeroMemory(Data, sizeof(Data));

    Srb->Cdb[0] = SCSIOP_SERVICE_ACTION_IN16;
    Srb->Cdb[1] = SERVICE_ACTION_READ_CAPACITY16;
    Srb->Cdb[10] = (UCHAR)(AllocationLength >> 24);
    Srb->Cdb[11] = (UCHAR)(AllocationLength >> 16);
    Srb->Cdb[12] = (UCHAR)(AllocationLength >> 8);
    Srb->Cdb[13] = (UCHAR)AllocationLength;
    Srb->CdbLength = 16;
    Srb->DataBuffer = Data;
    Srb->DataTransferLength = AllocationLength;

    Mdl->StartVa = PAGE_ALIGN(Data);
    Mdl->ByteOffset = BYTE_OFFSET(Data);
    Mdl->ByteCount = AllocationLength;
    Mdl->MappedSystemVa = Data;
    Mdl->MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Irp->MdlAddress = Mdl;

    Request->Srb = Srb;
    Request->Irp = Irp;
    Request->Mdl = Mdl;
    Request->DataBuffer = Data;
    Request->DataTransferLength = AllocationLength;
    Request->Device = (PATA_IO_CONTEXT_COMMON)&Extension.Device;

    return AtaReqCompleteReadCapacity(Request);
}

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    SCSI_REQUEST_BLOCK Srb;
    IRP Irp;
    MDL Mdl;
    PREAD_CAPACITY16_DATA Capacity;
    PREAD_CAPACITY_DATA Capacity10;
    ATA_COMPLETION_ACTION Action;

    /* Word 209 = 0x4000: a perfectly aligned 512e disk still reports the ratio */
    SetIdentify(0x4000);
    Action = CompleteReadCapacity16(32, &Request, &Srb, &Irp, &Mdl);
    Capacity = (PREAD_CAPACITY16_DATA)Data;
    HOST_CHECK(Action == COMPLETE_IRP);
    HOST_CHECK_MSG(Capacity->LogicalPerPhysicalExponent == 3,
                   "an aligned 512e disk reports exponent %u, not 3", (unsigned)Capacity->LogicalPerPhysicalExponent);
    HOST_CHECK_MSG(Capacity->LowestAlignedBlock_MSB == 0 && Capacity->LowestAlignedBlock_LSB == 0,
                   "an aligned 512e disk reports lowest aligned block %u",
                   (unsigned)((Capacity->LowestAlignedBlock_MSB << 8) | Capacity->LowestAlignedBlock_LSB));
    HOST_CHECK(RtlUlonglongByteSwap(Capacity->LogicalBlockAddress.QuadPart) == 0xFFFFF);
    HOST_CHECK(RtlUlongByteSwap(Capacity->BytesPerBlock) == 512);

    /* Word 209 = 0x4001: one logical sector of alignment, lowest aligned block 7 */
    SetIdentify(0x4001);
    Action = CompleteReadCapacity16(32, &Request, &Srb, &Irp, &Mdl);
    Capacity = (PREAD_CAPACITY16_DATA)Data;
    HOST_CHECK(Action == COMPLETE_IRP);
    HOST_CHECK_MSG(Capacity->LogicalPerPhysicalExponent == 3,
                   "a 512e disk with alignment reports exponent %u, not 3", (unsigned)Capacity->LogicalPerPhysicalExponent);
    HOST_CHECK_MSG(Capacity->LowestAlignedBlock_MSB == 0 && Capacity->LowestAlignedBlock_LSB == 7,
                   "a 512e disk with alignment 1 reports lowest aligned block %u, not 7",
                   (unsigned)((Capacity->LowestAlignedBlock_MSB << 8) | Capacity->LowestAlignedBlock_LSB));

    /* Word 209 = 0x4009: the alignment wraps inside the physical sector */
    SetIdentify(0x4009);
    Action = CompleteReadCapacity16(32, &Request, &Srb, &Irp, &Mdl);
    Capacity = (PREAD_CAPACITY16_DATA)Data;
    HOST_CHECK(Action == COMPLETE_IRP);
    HOST_CHECK(Capacity->LogicalPerPhysicalExponent == 3);
    HOST_CHECK_MSG(Capacity->LowestAlignedBlock_MSB == 0 && Capacity->LowestAlignedBlock_LSB == 7,
                   "a 512e disk with alignment 9 reports lowest aligned block %u, not 7",
                   (unsigned)((Capacity->LowestAlignedBlock_MSB << 8) | Capacity->LowestAlignedBlock_LSB));

    /* A 512-byte disk without the 512e ratio: exponent 0, aligned block 0 */
    SetIdentify(0x4000);
    Extension.IdentifyDeviceData.PhysicalLogicalSectorSize.MultipleLogicalSectorsPerPhysicalSector = 0;
    Action = CompleteReadCapacity16(32, &Request, &Srb, &Irp, &Mdl);
    Capacity = (PREAD_CAPACITY16_DATA)Data;
    HOST_CHECK(Action == COMPLETE_IRP);
    HOST_CHECK(Capacity->LogicalPerPhysicalExponent == 0);
    HOST_CHECK(Capacity->LowestAlignedBlock_MSB == 0 && Capacity->LowestAlignedBlock_LSB == 0);

    /* READ CAPACITY(10) is unchanged */
    SetIdentify(0x4000);
    RtlZeroMemory(&Request, sizeof(Request));
    RtlZeroMemory(&Srb, sizeof(Srb));
    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(&Mdl, sizeof(Mdl));
    RtlZeroMemory(Data, sizeof(Data));
    Srb.Cdb[0] = SCSIOP_READ_CAPACITY;
    Srb.CdbLength = 10;
    Srb.DataBuffer = Data;
    Srb.DataTransferLength = sizeof(READ_CAPACITY_DATA);
    Mdl.StartVa = PAGE_ALIGN(Data);
    Mdl.ByteOffset = BYTE_OFFSET(Data);
    Mdl.ByteCount = sizeof(READ_CAPACITY_DATA);
    Mdl.MappedSystemVa = Data;
    Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Irp.MdlAddress = &Mdl;
    Request.Srb = &Srb;
    Request.Irp = &Irp;
    Request.Mdl = &Mdl;
    Request.DataBuffer = Data;
    Request.DataTransferLength = sizeof(READ_CAPACITY_DATA);
    Request.Device = (PATA_IO_CONTEXT_COMMON)&Extension.Device;
    Action = AtaReqCompleteReadCapacity(&Request);
    Capacity10 = (PREAD_CAPACITY_DATA)Data;
    HOST_CHECK(Action == COMPLETE_IRP);
    HOST_CHECK(RtlUlongByteSwap(Capacity10->LogicalBlockAddress) == 0xFFFFF);
    HOST_CHECK(RtlUlongByteSwap(Capacity10->BytesPerBlock) == 512);

    return HOST_CHECK_DONE();
}
