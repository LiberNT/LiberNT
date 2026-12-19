/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A PS/2 read takes only a byte from the device it was asked for
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/readwrite.c"
#include <hostrt.h>
#include <stdio.h>

static UCHAR ControlPort, DataPort, StatusByte, DataByte;
static int DataReads;

UCHAR READ_PORT_UCHAR(PUCHAR Port)
{
    if (Port == &ControlPort)
        return StatusByte;
    HOST_CHECK(Port == &DataPort);
    DataReads++;
    return DataByte;
}

int main(void)
{
    PORT_DEVICE_EXTENSION Port = { .ControlPort = &ControlPort, .DataPort = &DataPort };
    UCHAR Data = 0x55, Observed = 0;

    StatusByte = KBD_OBF | MOU_OBF;
    DataByte = 0x08;
    DataReads = 0;
    HOST_CHECK_MSG(i8042ReadDeviceData(&Port, FALSE, &Data, &Observed) == STATUS_NOT_FOUND && !DataReads && Data == 0x55,
                   "keyboard read consumed a mouse byte");
    HOST_CHECK(NT_SUCCESS(i8042ReadDeviceData(&Port, TRUE, &Data, &Observed)) && Data == 0x08 && DataReads == 1);
    HOST_CHECK(Observed == StatusByte);

    StatusByte = KBD_OBF;
    DataByte = 0x1e;
    DataReads = 0;
    Data = 0x55;
    HOST_CHECK(i8042ReadDeviceData(&Port, TRUE, &Data, &Observed) == STATUS_NOT_FOUND && !DataReads && Data == 0x55);
    HOST_CHECK(NT_SUCCESS(i8042ReadDeviceData(&Port, FALSE, &Data, &Observed)) && Data == 0x1e && DataReads == 1);

    StatusByte = MOU_OBF;
    DataReads = 0;
    HOST_CHECK(!NT_SUCCESS(i8042ReadDeviceData(&Port, TRUE, &Data, &Observed)) && !DataReads);

    StatusByte = KBD_OBF | KBD_PERR;
    DataReads = 0;
    HOST_CHECK(!NT_SUCCESS(i8042ReadDeviceData(&Port, FALSE, &Data, &Observed)) && DataReads == 1);

    /* A command reply is read whichever device it came from */
    StatusByte = KBD_OBF | MOU_OBF;
    DataByte = 0xfa;
    DataReads = 0;
    HOST_CHECK(NT_SUCCESS(i8042ReadData(&Port, KBD_OBF, &Data)) && Data == 0xfa && DataReads == 1);
    return HOST_CHECK_DONE();
}
