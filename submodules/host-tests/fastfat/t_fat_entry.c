/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FAT[1] clean state and write-through status for FAT16 and FAT32
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/fastfat/fatprocs.h"
#include "drivers/filesystems/fastfat/allocsup.c"
#include <hostrt.h>

FAT_DATA FatData;
static VCB Vcb;
static IRP_CONTEXT Context;
static ULONG Entry, Pins, Repins, WriteThroughs;
static NTSTATUS WriteStatus;

VOID FatPrepareWriteVolumeFile(PIRP_CONTEXT IrpContext, PVCB Volume, VBO Offset, ULONG Length,
                               PBCB *Bcb, PVOID *Buffer, BOOLEAN Reversible, BOOLEAN Zero)
{
    HOST_CHECK(Offset == Volume->Bpb.ReservedSectors * 512 + Length);
    HOST_CHECK(Length == Volume->AllocationSupport.FatIndexBitSize / 8);
    HOST_CHECK(!Reversible && !Zero);
    HOST_CHECK(FlagOn(IrpContext->Flags, IRP_CONTEXT_FLAG_DISABLE_DIRTY));
    *Bcb = *Buffer = &Entry;
    DbgDoit(IrpContext->PinCount++)
    Pins++;
}

BOOLEAN FatAddMcbEntry(PVCB Volume, PLARGE_MCB Map, VBO Vbo, LBO Lbo, ULONG Size)
{
    HOST_CHECK(Map == &Volume->DirtyFatMcb && Vbo == Lbo && Size == 512);
    return TRUE;
}

VOID NTAPI CcUnpinData(PVOID Bcb)
{
    HOST_CHECK(Pins > 0);
    Pins--;
}

VOID NTAPI CcRepinBcb(PVOID Bcb)
{
    HOST_CHECK(Pins == 1 && Bcb == &Entry);
    Repins++;
}

VOID NTAPI CcUnpinRepinnedBcb(PVOID Bcb, BOOLEAN WriteThrough, PIO_STATUS_BLOCK Iosb)
{
    HOST_CHECK(Repins == 1 && WriteThrough);
    Repins--;
    WriteThroughs++;
    Iosb->Status = WriteStatus;
    Iosb->Information = 0;
}

NTSTATUS NTAPI FsRtlNormalizeNtstatus(NTSTATUS Status, NTSTATUS Generic)
{
    return Status;
}

static NTSTATUS SetMarker(FAT_ENTRY Marker)
{
    volatile NTSTATUS Status = STATUS_SUCCESS;
    _SEH2_TRY
    {
        FatSetFatEntry(&Context, &Vcb, FAT_DIRTY_BIT_INDEX, Marker);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    HOST_CHECK(Context.PinCount == 0 && Pins == 0 && Repins == 0);
    HOST_CHECK(Context.Flags == 0);
    return Status;
}

static VOID CheckWidth(ULONG Bits, ULONG Start, ULONG DirtyEntry, ULONG CleanEntry)
{
    ULONG Observed;
    Vcb.Bpb.BytesPerSector = 512;
    Vcb.Bpb.ReservedSectors = 4;
    Vcb.AllocationSupport.LogOfBytesPerSector = 9;
    Vcb.AllocationSupport.FatIndexBitSize = Bits;
    WriteThroughs = 0;
    WriteStatus = STATUS_SUCCESS;
    Entry = Start;
    HOST_CHECK(SetMarker((FAT_ENTRY)FAT_DIRTY_VOLUME) == STATUS_SUCCESS);
    Observed = Bits == 16 ? Entry & 0xffff : Entry;
    HOST_CHECK_MSG(Observed == DirtyEntry, "FAT%u dirty 0x%x", Bits, Observed);
    HOST_CHECK(WriteThroughs == 0);
    HOST_CHECK(SetMarker((FAT_ENTRY)FAT_CLEAN_VOLUME) == STATUS_SUCCESS);
    Observed = Bits == 16 ? Entry & 0xffff : Entry;
    HOST_CHECK_MSG(Observed == CleanEntry, "FAT%u clean 0x%x", Bits, Observed);
    HOST_CHECK(WriteThroughs == 1);
    WriteStatus = STATUS_IO_DEVICE_ERROR;
    HOST_CHECK(SetMarker((FAT_ENTRY)FAT_CLEAN_VOLUME) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(WriteThroughs == 2);
}

int main(void)
{
    CheckWidth(16, 0xA5A5FFFF, 0x7fff, 0xffff);
    CheckWidth(16, 0xA5A5BFFF, 0x7fff, 0xffff);
    CheckWidth(32, 0xFFFFFFFF, 0x7fffffff, 0xffffffff);
    CheckWidth(32, 0xBFFFFFFF, 0x7fffffff, 0xffffffff);
    return HOST_CHECK_DONE();
}
