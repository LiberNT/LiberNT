/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A crash dump never writes more at once than the disk's Block Limits page allows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/storage/class/classpnp/class.c"
#include <hostrt.h>

static ULONG
Limit(ULONG PortLimit, ULONG BytesPerSector, NTSTATUS Status, ULONG Blocks)
{
    CLASS_VPD_B0_DATA BlockLimits;

    RtlZeroMemory(&BlockLimits, sizeof(BlockLimits));
    BlockLimits.CommandStatus = Status;
    BlockLimits.MaximumTransferLength = Blocks;
    return ClasspDumpTransferLimit(PortLimit, BytesPerSector, &BlockLimits);
}

int
main(void)
{
    HOST_CHECK_MSG(Limit(0x80000, 512, STATUS_SUCCESS, 256) == 0x20000, "a 256-block disk limit did not hold a 512 KB port to 128 KB");
    HOST_CHECK_MSG(Limit(0x80000, 4096, STATUS_SUCCESS, 32) == 0x20000, "the disk limit is not counted in its own sectors");
    HOST_CHECK_MSG(Limit(0x80000, 512, STATUS_SUCCESS, 0xFFFF) == 0x80000, "a disk limit above the port's raised the port's");
    HOST_CHECK_MSG(Limit(0x80000, 512, STATUS_SUCCESS, 0) == 0x80000, "a disk that reports no limit changed the port's");
    HOST_CHECK_MSG(Limit(0x80000, 512, STATUS_INVALID_DEVICE_REQUEST, 8) == 0x80000, "a disk without a Block Limits page changed the port's");
    HOST_CHECK_MSG(Limit(0x80000, 512, (NTSTATUS)-1, 8) == 0x80000, "a Block Limits page that was never read changed the port's");
    HOST_CHECK_MSG(Limit(0x80000, 4096, STATUS_SUCCESS, 0xFFFFFFFF) == 0x80000, "a disk limit above 4 GB wrapped around");
    return HOST_CHECK_DONE();
}
