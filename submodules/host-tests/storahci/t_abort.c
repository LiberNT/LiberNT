/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The StorAHCI miniport reports an abort it cannot perform as failed, completes an abort of a finished request, and keeps the active request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/storahci/storahci.c"
#include <hostrt.h>

static AHCI_ADAPTER Adapter;
static SCSI_REQUEST_BLOCK Srb;
static SCSI_REQUEST_BLOCK Original;
static SCSI_REQUEST_BLOCK Replacement;
static UCHAR SenseBuffer[32];
static UCHAR Registers[AHCI_PORT_REGISTERS_OFFSET + AHCI_PORT_REGISTERS_SIZE];
static AHCI_COMMAND_HEADER CommandList[32];
static AHCI_COMMAND_TABLE CommandTable;
static UCHAR ReceivedFis[AHCI_RECEIVED_FIS_SIZE];
static PSCSI_REQUEST_BLOCK Completed[8];
static ULONG CompleteCount;

VOID
StorPortNotification(SCSI_NOTIFICATION_TYPE NotificationType, PVOID HwDeviceExtension, ...)
{
    va_list Args;
    PSCSI_REQUEST_BLOCK CompletedSrb;

    if (NotificationType != RequestComplete)
        return;
    va_start(Args, HwDeviceExtension);
    CompletedSrb = va_arg(Args, PSCSI_REQUEST_BLOCK);
    va_end(Args);
    if (CompleteCount < ARRAYSIZE(Completed))
        Completed[CompleteCount] = CompletedSrb;
    CompleteCount++;
}

PSTOR_SCATTER_GATHER_LIST
NTAPI
StorPortGetScatterGatherList(PVOID HwDeviceExtension, PSCSI_REQUEST_BLOCK Request)
{
    return NULL;
}

ULONG
NTAPI
StorPortReadRegisterUlong(PVOID HwDeviceExtension, PULONG Register)
{
    return *(volatile ULONG *)Register;
}

VOID
NTAPI
StorPortWriteRegisterUlong(PVOID HwDeviceExtension, PULONG Register, ULONG Value)
{
    *(volatile ULONG *)Register = Value;
}

VOID
NTAPI
StorPortStallExecution(_In_ ULONG Delay)
{
    UNREFERENCED_PARAMETER(Delay);
}

static
VOID
Reset(VOID)
{
    PAHCI_PORT Port;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Srb, sizeof(Srb));
    RtlZeroMemory(&Original, sizeof(Original));
    RtlZeroMemory(&Replacement, sizeof(Replacement));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    RtlZeroMemory(Registers, sizeof(Registers));
    RtlZeroMemory(CommandList, sizeof(CommandList));
    RtlZeroMemory(&CommandTable, sizeof(CommandTable));
    RtlZeroMemory(ReceivedFis, sizeof(ReceivedFis));
    RtlZeroMemory(Completed, sizeof(Completed));
    CompleteCount = 0;
    Adapter.Abar = Registers;
    Adapter.PortsImplemented = 1;
    Adapter.Dma64 = TRUE;
    Port = &Adapter.Ports[0];
    Port->Index = 0;
    Port->Registers = Registers + AHCI_PORT_REGISTERS_OFFSET;
    Port->CommandList = CommandList;
    Port->ReceivedFis = ReceivedFis;
    Port->CommandTable = &CommandTable;
    Port->StartState = AhciStartIdle;
    Port->ActiveKind = AhciCommandIdle;
    Port->DeviceType = AhciDeviceAta;
    Port->SectorSize = 512;
    Port->SectorCount = 0x100000;
    Srb.Function = SRB_FUNCTION_ABORT_COMMAND;
    Srb.SenseInfoBuffer = SenseBuffer;
    Srb.SenseInfoBufferLength = sizeof(SenseBuffer);
}

static
VOID
StartRequest(
    _In_ PSCSI_REQUEST_BLOCK Request,
    _In_ ULONG Length)
{
    PAHCI_PORT Port = &Adapter.Ports[0];

    Request->DataTransferLength = Length;
    Port->ActiveKind = AhciCommandSrb;
    Port->ActiveSrb = Request;
    Port->ActiveOperation = AhciOperationData;
    CommandList[0].Flags = 1u << AHCI_HEADER_PRDTL_SHIFT;
    CommandList[0].TransferredBytes = Length;
}

static
ULONG
Ci(VOID)
{
    return *(volatile ULONG *)(Registers + AHCI_PORT_REGISTERS_OFFSET + AHCI_PX_CI);
}

int main(void)
{
    PAHCI_PORT Port;

    /* An abort of an outstanding request fails and leaves that request active */
    Reset();
    Port = &Adapter.Ports[0];
    StartRequest(&Original, 512);
    Srb.NextSrb = &Original;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK_MSG(Srb.SrbStatus == SRB_STATUS_ABORT_FAILED,
                   "an abort the miniport cannot perform returns status %#x", (unsigned)Srb.SrbStatus);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Completed[0] == &Srb);
    HOST_CHECK(Original.SrbStatus == 0);
    HOST_CHECK(Port->ActiveKind == AhciCommandSrb);
    HOST_CHECK(Port->ActiveSrb == &Original);
    HOST_CHECK(Ci() == 0);

    /* The original request completes exactly once after the failed abort */
    AhciCommandDone(&Adapter, Port);
    HOST_CHECK(CompleteCount == 2);
    HOST_CHECK(Completed[1] == &Original);
    HOST_CHECK(Original.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Original.DataTransferLength == 512);
    HOST_CHECK(Port->ActiveKind == AhciCommandIdle);
    HOST_CHECK(Port->ActiveSrb == NULL);

    /* An abort for the same target after it finished succeeds */
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(CompleteCount == 3);
    HOST_CHECK(Completed[2] == &Srb);
    HOST_CHECK(Port->ActiveKind == AhciCommandIdle && Port->ActiveSrb == NULL);
    HOST_CHECK(Original.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Ci() == 0);

    /* An abort for a finished target succeeds when another request took the port */
    Reset();
    Port = &Adapter.Ports[0];
    StartRequest(&Original, 512);
    AhciCommandDone(&Adapter, Port);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Completed[0] == &Original);
    HOST_CHECK(Original.SrbStatus == SRB_STATUS_SUCCESS);
    StartRequest(&Replacement, 1024);
    Srb.NextSrb = &Original;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(CompleteCount == 2);
    HOST_CHECK(Completed[1] == &Srb);
    HOST_CHECK(Port->ActiveKind == AhciCommandSrb && Port->ActiveSrb == &Replacement);
    HOST_CHECK(Replacement.SrbStatus == 0);
    HOST_CHECK(Ci() == 0);
    AhciCommandDone(&Adapter, Port);
    HOST_CHECK(CompleteCount == 3);
    HOST_CHECK(Completed[2] == &Replacement);
    HOST_CHECK(Replacement.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(Replacement.DataTransferLength == 1024);
    HOST_CHECK(Port->ActiveKind == AhciCommandIdle && Port->ActiveSrb == NULL);

    /* An abort without a target reports that nothing was aborted */
    Reset();
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_ABORT_FAILED);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Completed[0] == &Srb);
    HOST_CHECK(Ci() == 0);

    /* PnP and power requests keep their successful no-op */
    Reset();
    Srb.Function = SRB_FUNCTION_PNP;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Completed[0] == &Srb);
    HOST_CHECK(Ci() == 0);

    Reset();
    Srb.Function = SRB_FUNCTION_POWER;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Completed[0] == &Srb);
    HOST_CHECK(Ci() == 0);

    /* An unknown function is still rejected */
    Reset();
    Srb.Function = 0xFF;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_INVALID_REQUEST);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Completed[0] == &Srb);
    HOST_CHECK(Ci() == 0);

    return HOST_CHECK_DONE();
}
