/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A crash dump context follows its device through a reset and keeps no closed endpoint
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/usb/usbport/ioctl.c"
#include <hostrt.h>

static USBPORT_ENDPOINT OldControl, NewControl, BulkIn, BulkOut, DataOut;
static USBPORT_DEVICE_HANDLE Old, New;
static UCHAR Ram[USBPORT_DUMP_MAX_TRANSFER + 2 * PAGE_SIZE];
static UCHAR Bounce[USBPORT_DUMP_MAX_TRANSFER];
static ULONG Submitted, SubmittedLength;

PVOID NTAPI
MmGetVirtualForPhysical(PHYSICAL_ADDRESS PhysicalAddress)
{
    return (PhysicalAddress.QuadPart < (LONGLONG)sizeof(Ram)) ? Ram + PhysicalAddress.QuadPart : NULL;
}

static MPSTATUS NTAPI
Submit(PVOID MiniPortExtension, PVOID Endpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters, PVOID Transfer, PUSBPORT_SCATTER_GATHER_LIST SgList)
{
    Submitted++;
    SubmittedLength = SgList->SgElement[0].SgTransferLength;
    return MP_STATUS_SUCCESS;
}

static VOID
LargeWrites(VOID)
{
    static UCHAR TransferBuffer[sizeof(USBPORT_TRANSFER) + sizeof(USBPORT_MINIPORT_TRANSFER_HEADER) + 64];
    static USBPORT_MINIPORT_INTERFACE MiniPort;
    static USBPORT_DEVICE_EXTENSION Fdo;
    static USBPORT_DUMP_CONTEXT Context;
    PHYSICAL_ADDRESS Address;
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < sizeof(Ram); i++)
        Ram[i] = (UCHAR)(i * 13 + i / PAGE_SIZE);
    MiniPort.Packet.SubmitTransfer = Submit;
    Fdo.MiniPortInterface = &MiniPort;
    Context.FdoExtension = &Fdo;
    Context.Transfer = (PUSBPORT_TRANSFER)TransferBuffer;
    Context.TransferAllocationSize = sizeof(TransferBuffer);
    Context.BounceBuffer = Bounce;
    Context.BounceLength = USBPORT_DUMP_MAX_TRANSFER;

    BulkOut.EndpointProperties.MaxTransferSize = 0x400000;
    HOST_CHECK_MSG(USBPORT_DumpMaximumTransfer(&Context, &BulkOut) == USBPORT_DUMP_MAX_TRANSFER, "a large endpoint is held to the bounce buffer");
    BulkOut.EndpointProperties.MaxTransferSize = 0x8000;
    HOST_CHECK_MSG(USBPORT_DumpMaximumTransfer(&Context, &BulkOut) == 0x8000, "a small endpoint keeps its own transfer size");

    Address.QuadPart = PAGE_SIZE + 0x200;
    Status = USBPORT_DumpStart(&Context, &BulkOut, NULL, FALSE, NULL, Address, TRUE, USBPORT_DUMP_MAX_TRANSFER);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a %u-byte write: status %#x", USBPORT_DUMP_MAX_TRANSFER, (ULONG)Status);
    HOST_CHECK_MSG(Submitted == 1 && SubmittedLength == USBPORT_DUMP_MAX_TRANSFER, "%u transfers, the last of %u bytes", Submitted, SubmittedLength);
    HOST_CHECK_MSG(!memcmp(Bounce, Ram + Address.QuadPart, USBPORT_DUMP_MAX_TRANSFER), "the transfer does not carry the bytes of every page");
    Status = USBPORT_DumpStart(&Context, &BulkOut, NULL, FALSE, NULL, Address, TRUE, USBPORT_DUMP_MAX_TRANSFER + 512);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER && Submitted == 1, "a write above the bounce buffer: status %#x", (ULONG)Status);
}

static VOID
Open(PUSBPORT_DUMP_CONTEXT Context)
{
    RtlZeroMemory(Context, sizeof(*Context));
    Old.PipeHandle.Endpoint = &OldControl;
    New.PipeHandle.Endpoint = &NewControl;
    Context->DeviceHandle = &Old;
    Context->ControlEndpoint = &OldControl;
    Context->BulkInEndpoint = &BulkIn;
    Context->BulkOutEndpoint = &BulkOut;
    Context->DataOutEndpoint = &DataOut;
}

static BOOLEAN
HasBulk(PUSBPORT_DUMP_CONTEXT Context)
{
    return Context->BulkInEndpoint == &BulkIn && Context->BulkOutEndpoint == &BulkOut && Context->DataOutEndpoint == &DataOut;
}

static BOOLEAN
Empty(PUSBPORT_DUMP_CONTEXT Context)
{
    return Context->ControlEndpoint == NULL && Context->BulkInEndpoint == NULL && Context->BulkOutEndpoint == NULL && Context->DataOutEndpoint == NULL;
}

int
main(void)
{
    static USBPORT_DUMP_CONTEXT Context, Reading;

    HostIrql = DISPATCH_LEVEL;
    Open(&Context);
    USBPORT_DetachDumpEndpoint(&Context, &OldControl);
    HOST_CHECK_MSG(Context.ControlEndpoint == NULL && HasBulk(&Context), "only the closed default pipe leaves the context");
    USBPORT_RetargetDumpContext(&Context, &Old, &New);
    HOST_CHECK_MSG(Context.DeviceHandle == &New && Context.ControlEndpoint == &NewControl, "the context follows the new handle and its default pipe");
    HOST_CHECK_MSG(HasBulk(&Context), "a reset keeps the bulk endpoints");
    USBPORT_RetargetDumpContext(&Context, &Old, NULL);
    HOST_CHECK_MSG(Context.DeviceHandle == &New && Context.ControlEndpoint == &NewControl && HasBulk(&Context), "another device's reset leaves the context alone");

    USBPORT_DetachDumpEndpoint(&Context, &DataOut);
    HOST_CHECK_MSG(Context.DataOutEndpoint == NULL && Context.BulkInEndpoint == &BulkIn && Context.BulkOutEndpoint == &BulkOut, "the closed data pipe leaves the context");
    USBPORT_DetachDumpEndpoint(&Context, &BulkIn);
    USBPORT_DetachDumpEndpoint(&Context, &BulkOut);
    USBPORT_RetargetDumpContext(&Context, &New, NULL);
    HOST_CHECK_MSG(Context.DeviceHandle == NULL && Empty(&Context), "a removed device leaves nothing behind");

    Open(&Context);
    USBPORT_RetargetDumpContext(&Context, &Old, NULL);
    HOST_CHECK_MSG(Context.DeviceHandle == NULL && Empty(&Context), "a device that did not come back leaves nothing behind");

    Open(&Context);
    New.PipeHandle.Endpoint = (PUSBPORT_ENDPOINT)-1;
    USBPORT_RetargetDumpContext(&Context, &Old, &New);
    HOST_CHECK_MSG(Context.ControlEndpoint == NULL, "a closed default pipe is not taken over");
    USBPORT_DetachDumpEndpoint(NULL, &BulkIn);
    USBPORT_RetargetDumpContext(NULL, &Old, &New);

    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK_MSG(USBPORT_DumpPrepare(&Context) == STATUS_DEVICE_NOT_CONNECTED && !Context.DumpMode, "a detached context refuses a dump");
    Open(&Context);
    Context.StatusContext = &Reading;
    Context.DataOutEndpoint = NULL;
    HOST_CHECK_MSG(USBPORT_DumpPrepare(&Context) == STATUS_DEVICE_NOT_CONNECTED && !Context.DumpMode, "a USB Attached SCSI context without its data pipe refuses a dump");
    LargeWrites();
    return HOST_CHECK_DONE();
}
