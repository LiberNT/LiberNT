/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A chunked SD transfer over a null-VA master MDL must not perform null-base pointer arithmetic
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Upper storage drivers hand down MDLs whose virtual address is NULL when the
 * MDL was built over locked pages without a buffer VA. A transfer larger than
 * SFFDISK_MAX_TRANSFER_SIZE is split into windows, and each window offset is
 * added to that base. Adding a nonzero offset to a null pointer is undefined
 * behavior (ISO C 6.5.6) and the kernel UBSan instrumentation reports it as a
 * pointer-overflow at readwrite.c. The arithmetic has to be done on the
 * address value, and the resulting partial MDL must cover the same pages.
 * Built with -fsanitize=undefined: the run aborts on the unfixed arithmetic.
 */

#include "drivers/storage/class/sffdisk/readwrite.c"
#include <hostrt.h>

static PVOID PartialVa;
static ULONG PartialLength;
static ULONG BuildCalls;
static NTSTATUS SubmitStatus = STATUS_SUCCESS;
static ULONG SubmitCalls;

NTSTATUS SdBusSubmitRequest(PVOID InterfaceContext, PSDBUS_REQUEST_PACKET Packet)
{
    (void)InterfaceContext;
    (void)Packet;
    SubmitCalls++;
    return SubmitStatus;
}

VOID NTAPI IoBuildPartialMdl(PMDL SourceMdl, PMDL TargetMdl, PVOID VirtualAddress, ULONG Length)
{
    (void)SourceMdl;
    (void)TargetMdl;
    PartialVa = VirtualAddress;
    PartialLength = Length;
    BuildCalls++;
}

int main(void)
{
    static SFFDISK_DEVICE_EXTENSION Extension;
    static UCHAR Pages[8 * 1024];
    PMDL Master;
    NTSTATUS Status;

    Extension.HighCapacity = TRUE;
    Extension.BytesPerSector = 512;

    /* A master MDL over locked pages: no virtual address, as upper drivers build them */
    Master = IoAllocateMdl(NULL, sizeof(Pages), FALSE, FALSE, NULL);
    HOST_CHECK(Master != NULL);
    HOST_CHECK(MmGetMdlVirtualAddress(Master) == NULL);

    /* The second window of a transfer larger than SFFDISK_MAX_TRANSFER_SIZE */
    Status = SffdiskTransferWindow(&Extension,
                                   Master,
                                   MmGetMdlVirtualAddress(Master),
                                   sizeof(Pages),
                                   0x1000,
                                   0x1000,
                                   8,
                                   8,
                                   FALSE);

    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(SubmitCalls == 1);
    HOST_CHECK(BuildCalls == 1);
    HOST_CHECK(PartialLength == 0x1000);
    /* The partial window starts at the offset within the original VA range */
    HOST_CHECK(PartialVa == (PVOID)(ULONG_PTR)0x1000);

    IoFreeMdl(Master);
    return HOST_CHECK_DONE();
}
