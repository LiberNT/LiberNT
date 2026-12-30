/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PATA command path starts the bus-master DMA engine once, before or after the command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/pciidex/chipset/pata_io.c"
#include <hostrt.h>
#include <string.h>

static CHANNEL_DATA_PATA Channel;
static ATA_IO_CONTEXT_COMMON Device;
static UCHAR CommandPort, DmaPort;
static char Events[16];
static int EventCount;
static UCHAR LastCommand, LastDmaValue;
static ULONG DmaStarts;

static VOID
ResetEvents(VOID)
{
    EventCount = 0;
    Events[0] = 0;
    LastCommand = LastDmaValue = 0;
    DmaStarts = 0;
}

static VOID
LogEvent(_In_ char Event)
{
    if (EventCount < (int)sizeof(Events) - 1)
    {
        Events[EventCount++] = Event;
        Events[EventCount] = 0;
    }
}

VOID
WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    if (Port == &DmaPort)
    {
        LastDmaValue = Value;
        DmaStarts++;
        LogEvent('S');
    }
    else if (Port == &CommandPort)
    {
        LastCommand = Value;
        LogEvent('C');
    }
    else
    {
        LogEvent('R');
    }
}

static VOID
LoadTaskFile(_In_ PCHANNEL_DATA_PATA ChanData, _In_ PATA_DEVICE_REQUEST Request)
{
    (void)ChanData;
    (void)Request;
    LogEvent('L');
}

static VOID
Setup(_In_ ULONG ChanInfo)
{
    RtlZeroMemory(&Channel, sizeof(Channel));
    Channel.ChanInfo = ChanInfo;
    Channel.Regs.Command = &CommandPort;
    Channel.Regs.Dma = &DmaPort;
    Channel.LoadTaskFile = LoadTaskFile;
    ResetEvents();
}

static VOID
PrepareDmaRequest(_In_ BOOLEAN Write, _Out_ PATA_DEVICE_REQUEST Request)
{
    RtlZeroMemory(Request, sizeof(*Request));
    Request->Flags = REQUEST_FLAG_DMA | REQUEST_FLAG_HAS_SG_LIST |
                     (Write ? REQUEST_FLAG_DATA_OUT : REQUEST_FLAG_DATA_IN);
    Request->TaskFile.Command = Write ? IDE_COMMAND_WRITE_DMA : IDE_COMMAND_READ_DMA;
}

int main(void)
{
    ATA_DEVICE_REQUEST Request;
    BOOLEAN Result;

    Device.SectorSize = 512;

    /* Flagged channel: DMA starts before the task file is loaded and is not started again after the command */
    Setup(CHANNEL_FLAG_DMA_BEFORE_CMD);
    PrepareDmaRequest(FALSE, &Request);
    Result = PataExecuteAtaCommand(&Channel, &Device, &Request);
    HOST_CHECK(Result == FALSE);
    HOST_CHECK_MSG(strcmp(Events, "SLC") == 0, "the flagged path logs '%s', expected 'SLC'", Events);
    HOST_CHECK_MSG(DmaStarts == 1, "the flagged path starts DMA %lu times, expected once", (unsigned long)DmaStarts);
    HOST_CHECK(Channel.CommandFlags == (CMD_FLAG_DATA_IN | CMD_FLAG_AWAIT_INTERRUPT | CMD_FLAG_DMA_TRANSFER));
    HOST_CHECK(LastCommand == IDE_COMMAND_READ_DMA);
    HOST_CHECK(LastDmaValue == (PCIIDE_DMA_COMMAND_WRITE_TO_SYSTEM_MEMORY | PCIIDE_DMA_COMMAND_START));

    /* Ordinary channel: the task file and command come first, then one DMA start */
    Setup(0);
    PrepareDmaRequest(FALSE, &Request);
    Result = PataExecuteAtaCommand(&Channel, &Device, &Request);
    HOST_CHECK(Result == FALSE);
    HOST_CHECK_MSG(strcmp(Events, "LCS") == 0, "the ordinary path logs '%s', expected 'LCS'", Events);
    HOST_CHECK_MSG(DmaStarts == 1, "the ordinary path starts DMA %lu times, expected once", (unsigned long)DmaStarts);
    HOST_CHECK(LastCommand == IDE_COMMAND_READ_DMA);
    HOST_CHECK(LastDmaValue == (PCIIDE_DMA_COMMAND_WRITE_TO_SYSTEM_MEMORY | PCIIDE_DMA_COMMAND_START));

    /* Write direction sets the read-from-memory bit in the DMA command */
    Setup(CHANNEL_FLAG_DMA_BEFORE_CMD);
    PrepareDmaRequest(TRUE, &Request);
    Result = PataExecuteAtaCommand(&Channel, &Device, &Request);
    HOST_CHECK(Result == FALSE);
    HOST_CHECK_MSG(strcmp(Events, "SLC") == 0, "the flagged write logs '%s', expected 'SLC'", Events);
    HOST_CHECK(LastCommand == IDE_COMMAND_WRITE_DMA);
    HOST_CHECK(LastDmaValue == (PCIIDE_DMA_COMMAND_READ_FROM_SYSTEM_MEMORY | PCIIDE_DMA_COMMAND_START));

    /* PIO on a flagged channel: no DMA start at all */
    Setup(CHANNEL_FLAG_DMA_BEFORE_CMD);
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Flags = REQUEST_FLAG_DATA_OUT;
    Request.TaskFile.Command = IDE_COMMAND_WRITE;
    Result = PataExecuteAtaCommand(&Channel, &Device, &Request);
    HOST_CHECK(Result == TRUE);
    HOST_CHECK_MSG(strcmp(Events, "LC") == 0, "a PIO write logs '%s', expected 'LC'", Events);
    HOST_CHECK(DmaStarts == 0);
    HOST_CHECK(Channel.CommandFlags == (CMD_FLAG_DATA_OUT | CMD_FLAG_AWAIT_INTERRUPT | CMD_FLAG_ATA_PIO_TRANSFER));
    HOST_CHECK(Channel.DrqByteCount == 512);

    return HOST_CHECK_DONE();
}
