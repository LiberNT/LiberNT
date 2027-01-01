/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify SPI clock selection, FIFO handling and controller ownership
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include "drivers/bus/lsspi/lsspi.h"
#include <hostrt.h>

static UCHAR Registers[7], Sent[8];
static ULONG Writes, Bytes, Drained, Asserts, Releases, StallAt, FaultAt;
static LSSPI_CONTROLLER Controller;
static LSSPI_TARGET Target;
static UCHAR Connection[] = {0x8e, 20, 0, 2, 0, 2, 2, 0, 0, 1, 9, 0,
                             0, 0, 0, 0, 8, 1, 1, 2, 0, 'S', 0};

static UCHAR
ReadByte(PUCHAR Address)
{
    if (Address == Registers + 2)
    {
        HOST_CHECK(!(Registers[1] & 1));
        Registers[1] |= 1;
        Drained++;
    }
    return *Address;
}

static VOID
WriteByte(PUCHAR Address, UCHAR Value)
{
    Writes++;
    HOST_CHECK(Address != Registers + 4 && Address != Registers + 6);
    if (Address == Registers + 1)
    {
        *Address &= ~Value;
        return;
    }
    if (Address == Registers + 5)
    {
        if ((Value & 0x44) == 4)
            Asserts++;
        if ((*Address & 0x44) == 4 && (Value & 0x44) == 0x44)
            Releases++;
        HOST_CHECK((Value & ~0x44) == 0x11);
    }
    if (Address == Registers + 2)
    {
        HOST_CHECK(Registers[5] == 0x15);
        HOST_CHECK(Registers[0] == 0x5c && Registers[3] == 0x81);
        Sent[Bytes++] = Value;
        if (Bytes == FaultAt)
            Registers[1] |= 0x40;
        else if (Bytes != StallAt)
        {
            Registers[1] = 0x84;
            *Address = (UCHAR)(0xa0 + Bytes);
        }
        return;
    }
    *Address = Value;
}

#undef READ_REGISTER_UCHAR
#undef WRITE_REGISTER_UCHAR
#define READ_REGISTER_UCHAR(Address) ReadByte(Address)
#define WRITE_REGISTER_UCHAR(Address, Value) WriteByte(Address, Value)
#include "drivers/bus/lsspi/transfer.c"

static NTSTATUS
Configure(ULONG Rate)
{
    RtlCopyMemory(Connection + 12, &Rate, sizeof(Rate));
    return LsSpiConfigure(&Controller, Connection, sizeof(Connection), &Target);
}

static VOID
Reset(VOID)
{
    RtlZeroMemory(&Controller, sizeof(Controller));
    Controller.Base = Registers;
    Controller.InputClockHz = 81920000;
    Controller.ChipSelectMask = 4;
    Registers[0] = 0x53;
    Registers[1] = 5;
    Registers[3] = 0x82;
    Registers[4] = 0x20;
    Registers[5] = 0x11;
    Registers[6] = 3;
    Writes = Bytes = Drained = Asserts = Releases = StallAt = FaultAt = 0;
    HOST_CHECK(Configure(10240000) == STATUS_SUCCESS);
}

static VOID
CheckClock(VOID)
{
    static const ULONG Divisors[] = {2, 4, 16, 32, 8, 64, 128, 256, 512, 1024, 2048, 4096};
    ULONG Index;

    Reset();
    for (Index = 0; Index < RTL_NUMBER_OF(Divisors); Index++)
    {
        HOST_CHECK(Configure(Controller.InputClockHz / Divisors[Index]) == STATUS_SUCCESS);
        HOST_CHECK((Target.Control & 3) + (Target.Extension << 2) == Index);
    }
    HOST_CHECK(Configure(10239999) == STATUS_SUCCESS);
    HOST_CHECK(Target.Control == 0x0e && Target.Extension == 0);
    HOST_CHECK(Configure(19999) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(Configure(0) == STATUS_DEVICE_CONFIGURATION_ERROR);
    Controller.InputClockHz = 1;
    HOST_CHECK(Configure(1) == STATUS_NOT_SUPPORTED);
    Controller.InputClockHz = 0;
    HOST_CHECK(Configure(1000000) == STATUS_DEVICE_CONFIGURATION_ERROR);
    Controller.ChipSelectMask = 0;
    HOST_CHECK(Configure(1000000) == STATUS_ACCESS_DENIED);
    Reset();
    for (Index = 0; Index < sizeof(Connection); Index++)
        HOST_CHECK(LsSpiConfigure(&Controller, Connection, Index, &Target) == STATUS_INVALID_PARAMETER);
    Connection[19] = 4;
    HOST_CHECK(Configure(1000000) == STATUS_ACCESS_DENIED);
    Connection[19] = 2;
    Connection[7] = 1;
    HOST_CHECK(Configure(1000000) == STATUS_NOT_SUPPORTED);
    Connection[7] = 0;
    Connection[16] = 16;
    HOST_CHECK(Configure(1000000) == STATUS_NOT_SUPPORTED);
    Connection[16] = 8;
    HOST_CHECK(Writes == 0);
}

static VOID
CheckSequence(VOID)
{
    UCHAR Out[] = {0x55, 0xaa}, In[2] = {0};
    LSSPI_TRANSFER Parts[] = {{Out, 2, FALSE}, {In, 2, TRUE}};
    SIZE_T Completed;
    ULONG Previous;

    Reset();
    HOST_CHECK(LsSpiExecute(&Controller, &Target, Parts, 2, &Completed) == STATUS_SUCCESS);
    HOST_CHECK(Completed == 4 && Drained == 4 && Bytes == 4);
    HOST_CHECK(Sent[0] == 0x55 && Sent[1] == 0xaa && !Sent[2] && !Sent[3]);
    HOST_CHECK(In[0] == 0xa3 && In[1] == 0xa4);
    HOST_CHECK(Asserts == 1 && Releases == 1);
    HOST_CHECK(Registers[0] == 0x53 && Registers[1] == 5 && Registers[3] == 0x82 && Registers[5] == 0x11);
    Reset();
    Registers[4] |= 1;
    HOST_CHECK(LsSpiExecute(&Controller, &Target, Parts, 2, &Completed) == STATUS_DEVICE_BUSY);
    Registers[4] &= ~1;
    Registers[5] = 1;
    HOST_CHECK(LsSpiExecute(&Controller, &Target, Parts, 2, &Completed) == STATUS_DEVICE_BUSY);
    Registers[5] = 0x11;
    Registers[1] = 4;
    HOST_CHECK(LsSpiExecute(&Controller, &Target, Parts, 2, &Completed) == STATUS_DEVICE_BUSY);
    Registers[1] = 5;
    Parts[1].Length = 0;
    HOST_CHECK(LsSpiExecute(&Controller, &Target, Parts, 2, &Completed) == STATUS_INVALID_PARAMETER);
    Parts[1].Length = PAGE_SIZE;
    HOST_CHECK(LsSpiExecute(&Controller, &Target, Parts, 2, &Completed) == STATUS_INVALID_BUFFER_SIZE);
    HOST_CHECK(Writes == 0 && Completed == 0);
    Parts[1].Length = 2;
    Reset();
    StallAt = 3;
    HOST_CHECK(LsSpiExecute(&Controller, &Target, Parts, 2, &Completed) == STATUS_IO_TIMEOUT);
    HOST_CHECK(Drained == 2 && Completed == 2 && Asserts == 1 && Releases == 1);
    HOST_CHECK(Registers[0] == 0x53 && Registers[3] == 0x82 && Registers[5] == 0x11);
    Previous = Writes;
    HOST_CHECK(LsSpiExecute(&Controller, &Target, Parts, 2, &Completed) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(Previous == Writes && !Completed);
    Reset();
    FaultAt = 1;
    HOST_CHECK(LsSpiExecute(&Controller, &Target, Parts, 2, &Completed) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(Controller.Faulted && !Drained && !Completed && Releases == 1);
}

int
main(void)
{
    CheckClock();
    CheckSequence();
    return HOST_CHECK_DONE();
}
