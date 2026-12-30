/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The StorAHCI miniport reports a unit reset that did not run as an error and keeps a busy port's request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/storahci/storahci.c"
#include <hostrt.h>

static AHCI_ADAPTER Adapter;
static SCSI_REQUEST_BLOCK Srb;
static SCSI_REQUEST_BLOCK Active;
static UCHAR SenseBuffer[32];
static UCHAR Registers[AHCI_PORT_REGISTERS_OFFSET + AHCI_PORT_REGISTERS_SIZE];
static AHCI_COMMAND_HEADER CommandList[32];
static AHCI_COMMAND_TABLE CommandTable;
static UCHAR ReceivedFis[AHCI_RECEIVED_FIS_SIZE];
static UCHAR *PortRegs;
static ULONG CompleteCount;
static ULONG SerrWrites;
static ULONG IsWrites;
static ULONG CmdWrites;

VOID
StorPortNotification(SCSI_NOTIFICATION_TYPE NotificationType, PVOID HwDeviceExtension, ...)
{
    if (NotificationType == RequestComplete)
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
    ULONG Offset = (ULONG)((UCHAR *)Register - PortRegs);

    *(volatile ULONG *)Register = Value;
    if (Offset == AHCI_PX_SERR)
        SerrWrites++;
    else if (Offset == AHCI_PX_IS)
        IsWrites++;
    else if (Offset == AHCI_PX_CMD)
        CmdWrites++;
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
    RtlZeroMemory(&Active, sizeof(Active));
    RtlZeroMemory(SenseBuffer, sizeof(SenseBuffer));
    RtlZeroMemory(Registers, sizeof(Registers));
    RtlZeroMemory(CommandList, sizeof(CommandList));
    RtlZeroMemory(&CommandTable, sizeof(CommandTable));
    RtlZeroMemory(ReceivedFis, sizeof(ReceivedFis));
    CompleteCount = 0;
    SerrWrites = 0;
    IsWrites = 0;
    CmdWrites = 0;
    Adapter.Abar = Registers;
    Adapter.PortsImplemented = 1;
    Adapter.Dma64 = TRUE;
    Port = &Adapter.Ports[0];
    Port->Index = 0;
    Port->Registers = Registers + AHCI_PORT_REGISTERS_OFFSET;
    PortRegs = Port->Registers;
    Port->CommandList = CommandList;
    Port->ReceivedFis = ReceivedFis;
    Port->CommandTable = &CommandTable;
    Port->StartState = AhciStartIdle;
    Port->ActiveKind = AhciCommandIdle;
    Port->DeviceType = AhciDeviceAta;
    Port->SectorSize = 512;
    Port->SectorCount = 0x100000;
    *(volatile ULONG *)(PortRegs + AHCI_PX_CMD) = AHCI_PX_CMD_FRE;
    Srb.Function = SRB_FUNCTION_RESET_DEVICE;
    Srb.SenseInfoBuffer = SenseBuffer;
    Srb.SenseInfoBufferLength = sizeof(SenseBuffer);
}

int main(void)
{
    PAHCI_PORT Port;

    /* A busy port cannot run the unit reset and must not report success */
    Reset();
    Port = &Adapter.Ports[0];
    Port->ActiveKind = AhciCommandSrb;
    Port->ActiveSrb = &Active;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK_MSG(Srb.SrbStatus == SRB_STATUS_ERROR,
                   "a reset on a busy port returns status %#x", (unsigned)Srb.SrbStatus);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Port->ActiveSrb == &Active);
    HOST_CHECK(Port->ActiveKind == AhciCommandSrb);
    HOST_CHECK(Port->DeviceType == AhciDeviceAta);
    HOST_CHECK(SerrWrites == 0 && IsWrites == 0 && CmdWrites == 0);

    /* The reset logical unit request behaves the same on a busy port */
    Reset();
    Port = &Adapter.Ports[0];
    Port->ActiveKind = AhciCommandSrb;
    Port->ActiveSrb = &Active;
    Srb.Function = SRB_FUNCTION_RESET_LOGICAL_UNIT;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_ERROR);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(Port->ActiveSrb == &Active);
    HOST_CHECK(SerrWrites == 0 && CmdWrites == 0);

    /* A port still starting cannot run the reset either */
    Reset();
    Port = &Adapter.Ports[0];
    Port->StartState = AhciStartWaitLink;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_ERROR);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(SerrWrites == 0 && CmdWrites == 0);

    /* A port with no device has nothing to reset */
    Reset();
    Port = &Adapter.Ports[0];
    Port->DeviceType = AhciDeviceNone;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_ERROR);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(SerrWrites == 0 && CmdWrites == 0);

    /* An invalid or unimplemented path is rejected */
    Reset();
    Srb.PathId = 1;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_INVALID_PATH_ID);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(SerrWrites == 0 && CmdWrites == 0);

    Reset();
    Adapter.PortsImplemented = 0;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_INVALID_PATH_ID);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(SerrWrites == 0 && CmdWrites == 0);

    /* An idle port recovers the device and reports success */
    Reset();
    Port = &Adapter.Ports[0];
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_SUCCESS);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(SerrWrites == 1 && IsWrites == 1 && CmdWrites == 1);
    HOST_CHECK(Port->DeviceType == AhciDeviceAta);
    HOST_CHECK(Port->ActiveKind == AhciCommandIdle);

    /* A recovery that fails reports an error and drops the device */
    Reset();
    Port = &Adapter.Ports[0];
    *(volatile ULONG *)(PortRegs + AHCI_PX_TFD) = AHCI_PX_TFD_BSY;
    HOST_CHECK(AhciHwStartIo(&Adapter, &Srb) == TRUE);
    HOST_CHECK(Srb.SrbStatus == SRB_STATUS_ERROR);
    HOST_CHECK(CompleteCount == 1);
    HOST_CHECK(SerrWrites == 1 && IsWrites == 1 && CmdWrites == 0);
    HOST_CHECK(Port->DeviceType == AhciDeviceNone);

    return HOST_CHECK_DONE();
}
