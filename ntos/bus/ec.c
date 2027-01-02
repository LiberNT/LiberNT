/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI 6.6 chapter 12 embedded controller interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ec.h"
#ifdef _NTOSKRNL_
#include <ntifs.h>
#else
#include <assert.h>
#define ASSERT assert
#endif

#define EC_OUTPUT_FULL 0x01u
#define EC_INPUT_FULL 0x02u
#define EC_BURST 0x10u
#define EC_EVENT 0x20u

#define EC_COMMAND_READ 0x80u
#define EC_COMMAND_WRITE 0x81u
#define EC_COMMAND_BURST 0x82u
#define EC_COMMAND_NORMAL 0x83u
#define EC_COMMAND_QUERY 0x84u
#define EC_BURST_ACKNOWLEDGE 0x90u

static int
EcWait(const EC_CONTROLLER *Controller, uint8_t Mask, uint8_t Expected)
{
    uint8_t Status;
    unsigned Attempt;

    ASSERT(Mask != 0);
    ASSERT(!(Expected & ~Mask));
    for (Attempt = 0; Controller->Host->Read(Controller->Context, 1, &Status); ++Attempt)
    {
        if ((Status & Mask) == Expected)
            return 1;
        if (!Controller->Host->Pause(Controller->Context, Attempt))
            return 0;
    }
    return 0;
}

static int
EcSend(const EC_CONTROLLER *Controller, int Command, uint8_t Value)
{
    return EcWait(Controller, EC_INPUT_FULL, 0) && Controller->Host->Write(Controller->Context, Command, Value);
}

static int
EcReceive(const EC_CONTROLLER *Controller, uint8_t *Value)
{
    return EcWait(Controller, EC_OUTPUT_FULL, EC_OUTPUT_FULL) && Controller->Host->Read(Controller->Context, 0, Value);
}

static int
EcBegin(const EC_CONTROLLER *Controller, uint8_t Command)
{
    uint8_t Status, Stale;

    if (!EcWait(Controller, EC_INPUT_FULL, 0) || !Controller->Host->Read(Controller->Context, 1, &Status))
        return 0;
    if ((Status & EC_OUTPUT_FULL) && !Controller->Host->Read(Controller->Context, 0, &Stale))
        return 0;
    return Controller->Host->Write(Controller->Context, 1, Command);
}

static int
EcByte(const EC_CONTROLLER *Controller, uint8_t Address, int Write, uint8_t *Value)
{
    if (!EcBegin(Controller, Write ? EC_COMMAND_WRITE : EC_COMMAND_READ) || !EcSend(Controller, 0, Address))
        return 0;
    if (!Write)
        return EcReceive(Controller, Value);
    return EcSend(Controller, 0, *Value) && EcWait(Controller, EC_INPUT_FULL, 0);
}

int
EcTransfer(const EC_CONTROLLER *Controller, uint8_t Address, unsigned Length, int Write, uint8_t *Bytes)
{
    uint8_t Status, Acknowledge = 0;
    unsigned I;
    int Success = 1;

    ASSERT(Length != 0);
    ASSERT(Bytes != 0);
    if (Length > 256u - Address || Length > EC_BURST_BYTES)
        return 0;
    if (Length > 1 && (!EcBegin(Controller, EC_COMMAND_BURST) || !EcReceive(Controller, &Acknowledge)))
        return 0;
    for (I = 0; Success && I < Length; ++I)
        Success = EcByte(Controller, (uint8_t)(Address + I), Write, &Bytes[I]);
    if (Acknowledge == EC_BURST_ACKNOWLEDGE && Controller->Host->Read(Controller->Context, 1, &Status) && (Status & EC_BURST))
        Success = EcBegin(Controller, EC_COMMAND_NORMAL) && EcWait(Controller, EC_BURST | EC_INPUT_FULL, 0) && Success;
    return Success;
}

int
EcQuery(const EC_CONTROLLER *Controller, uint8_t *Query)
{
    uint8_t Status;

    *Query = 0;
    if (!Controller->Host->Read(Controller->Context, 1, &Status))
        return 0;
    if (!(Status & EC_EVENT))
        return 1;
    return EcBegin(Controller, EC_COMMAND_QUERY) && EcReceive(Controller, Query);
}
