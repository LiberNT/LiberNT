/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exercise the QA612N0 LM75 connection and LS7A I2C transaction state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/lsi2c/lsi2c.h"
#include <hostrt.h>

static UCHAR Connection[] = {0x8e, 25, 0, 2, 0, 1, 2, 0, 0, 1, 6, 0, 0x80, 0x1a, 6, 0,
                             0x48, 0, '\\', '_', 'S', 'B', '.', 'I', '2', 'C', '1', 0};
static UCHAR Registers[5], Commands[16], Transmit[16];
static ULONG Writes, Count, Nack, Lost, Stall, Stops;
static ULONGLONG Time;
static LSI2C_CONTROLLER Controller;
static LSI2C_TARGET Target;

static VOID
WriteByte(PUCHAR Address, UCHAR Value)
{
    Writes++;
    if (Address != Registers + 4)
    {
        if (Address == Registers || Address == Registers + 1)
            HOST_CHECK(!(Registers[2] & 0x80));
        *Address = Value;
        return;
    }
    if (Value == 1)
    {
        Registers[4] &= ~1;
        return;
    }
    HOST_CHECK(Registers[0] == 24 && Registers[1] == 0 && Registers[2] == 0xa4);
    HOST_CHECK(!(Registers[4] & 1));
    HOST_CHECK(Count < RTL_NUMBER_OF(Commands));
    Commands[Count] = Value;
    Transmit[Count++] = Registers[3];
    if (Value == 0x40)
        Stops++;
    if (Count == Stall)
        Registers[4] = 0x42;
    else if (Count == Lost)
        Registers[4] = 0x61;
    else if (Count == Nack)
        Registers[4] = 0xc1;
    else
    {
        Registers[4] = Value == 0x40 ? 0 : 0x41;
        if (Value & 0x20)
            Registers[3] = (UCHAR)(0x10 + Count);
    }
}

#undef READ_REGISTER_UCHAR
#undef WRITE_REGISTER_UCHAR
#undef KeQueryInterruptTime
#define READ_REGISTER_UCHAR(Address) (*(Address))
#define WRITE_REGISTER_UCHAR(Address, Value) WriteByte(Address, Value)
#define KeQueryInterruptTime() Time
#define KeStallExecutionProcessor(Us) (Time += 10 * (Us))
#define KeDelayExecutionThread(Mode, Alert, Interval) (Time -= (Interval)->QuadPart)
#include "drivers/bus/lsi2c/transfer.c"

static VOID
Reset(VOID)
{
    Registers[0] = 0xab;
    Registers[1] = 0xcd;
    Registers[2] = 0x84;
    Registers[4] = 1;
    Controller.Base = Registers;
    Controller.Faulted = FALSE;
    Writes = Count = Nack = Lost = Stall = Stops = 0;
    Time = 0;
    HOST_CHECK(LsI2cConfigure(Connection, sizeof(Connection), &Target) == STATUS_SUCCESS);
    HOST_CHECK(Target.Address == 0x48 && Target.Prescaler == 24);
}

static NTSTATUS
ReadTemperature(SIZE_T Expected)
{
    UCHAR Pointer = 0, Data[2] = {0};
    LSI2C_TRANSFER Parts[] = {{&Pointer, 1, FALSE}, {Data, 2, TRUE}};
    SIZE_T Done;
    NTSTATUS Status = LsI2cExecute(&Controller, &Target, Parts, 2, &Done);

    HOST_CHECK(Done == Expected);
    HOST_CHECK(Registers[0] == 0xab && Registers[1] == 0xcd && Registers[2] == 0x84);
    if (Done == 3)
        HOST_CHECK(Data[0] == 0x14 && Data[1] == 0x15);
    return Status;
}

int main(void)
{
    UCHAR Bad[sizeof(Connection)];
    ULONG Rate, Index;
    SIZE_T Done;
    LSI2C_TRANSFER Parts[] = {{Bad, 1, FALSE}, {Bad, PAGE_SIZE, TRUE}};

    Reset();
    HOST_CHECK(ReadTemperature(3) == STATUS_SUCCESS);
    HOST_CHECK(Count == 6 && Stops == 1);
    HOST_CHECK(Commands[0] == 0x90 && Transmit[0] == 0x90);
    HOST_CHECK(Commands[1] == 0x10 && Transmit[1] == 0);
    HOST_CHECK(Commands[2] == 0x90 && Transmit[2] == 0x91);
    HOST_CHECK(Commands[3] == 0x20 && Commands[4] == 0x28 && Commands[5] == 0x40);
    for (Index = 0; Index < sizeof(Connection); Index++)
        HOST_CHECK(LsI2cConfigure(Connection, Index, &Target) == STATUS_INVALID_PARAMETER);
    RtlCopyMemory(Bad, Connection, sizeof(Bad));
    Bad[7] = 1;
    HOST_CHECK(LsI2cConfigure(Bad, sizeof(Bad), &Target) == STATUS_NOT_SUPPORTED);
    Bad[7] = 0;
    Bad[16] = 0x78;
    HOST_CHECK(LsI2cConfigure(Bad, sizeof(Bad), &Target) == STATUS_NOT_SUPPORTED);
    Bad[16] = 0x48;
    Rate = 33000;
    RtlCopyMemory(Bad + 12, &Rate, 4);
    HOST_CHECK(LsI2cConfigure(Bad, sizeof(Bad), &Target) == STATUS_SUCCESS && Target.Prescaler == 303);
    Rate = 400001;
    RtlCopyMemory(Bad + 12, &Rate, 4);
    HOST_CHECK(LsI2cConfigure(Bad, sizeof(Bad), &Target) == STATUS_NOT_SUPPORTED);
    Reset();
    HOST_CHECK(LsI2cExecute(&Controller, &Target, Parts, 2, &Done) == STATUS_INVALID_PARAMETER && !Writes);
    Registers[4] = 0x40;
    HOST_CHECK(ReadTemperature(0) == STATUS_DEVICE_BUSY && !Writes);
    Registers[4] = 0;
    Registers[2] |= 0x40;
    HOST_CHECK(LsI2cExecute(&Controller, &Target, Parts, 1, &Done) == STATUS_DEVICE_BUSY && !Writes);
    Reset();
    Nack = 1;
    HOST_CHECK(ReadTemperature(0) == STATUS_NO_SUCH_DEVICE && Stops == 1);
    Reset();
    Nack = 2;
    HOST_CHECK(ReadTemperature(0) == STATUS_IO_DEVICE_ERROR && Stops == 1);
    Reset();
    Lost = 3;
    HOST_CHECK(ReadTemperature(1) == STATUS_DEVICE_BUSY && !Stops);
    Reset();
    Stall = 5;
    HOST_CHECK(ReadTemperature(2) == STATUS_IO_TIMEOUT && Controller.Faulted && !Stops);
    Writes = 0;
    HOST_CHECK(ReadTemperature(0) == STATUS_DEVICE_NOT_READY && !Writes);
    Reset();
    Stall = 6;
    HOST_CHECK(ReadTemperature(3) == STATUS_IO_TIMEOUT && Controller.Faulted && Stops == 1);
    return HOST_CHECK_DONE();
}
