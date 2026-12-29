/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Embedded controller protocol against a simulated ACPI 6.6 chapter 12 controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ec.c"
#include <stdio.h>
#include <string.h>

static unsigned Checks, Failures;
#define CHECK(test) do { ++Checks; if (!(test)) { ++Failures; fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #test); } } while (0)

static struct
{
    uint8_t Memory[256], Status, Output, Command, Address, Queries[4];
    unsigned Phase, Busy, Delay, Attempts, Limit, QueryCount, Writes, Bursts, Normals, Violations;
    int NoBurst, Dead, FailAt, Operations;
} Ec;

static void
Settle(void)
{
    if (Ec.Busy && !Ec.Dead && !--Ec.Busy)
    {
        Ec.Status &= ~0x02;
        if (Ec.Phase == 0x180)
        {
            Ec.Output = Ec.Memory[Ec.Address];
            Ec.Status |= 0x01;
            Ec.Phase = 0;
        }
        else if (Ec.Phase == 0x84)
        {
            Ec.Output = Ec.QueryCount ? Ec.Queries[--Ec.QueryCount] : 0;
            if (!Ec.QueryCount)
                Ec.Status &= ~0x20;
            Ec.Status |= 0x01;
            Ec.Phase = 0;
        }
        else if (Ec.Phase == 0x82)
        {
            Ec.Output = Ec.NoBurst ? 0 : 0x90;
            Ec.Status |= Ec.NoBurst ? 0x01 : 0x11;
            Ec.Phase = 0;
        }
        else if (Ec.Phase == 0x83)
        {
            Ec.Status &= ~0x10;
            Ec.Phase = 0;
        }
    }
}

static int
Read(void *Context, int Command, uint8_t *Value)
{
    CHECK(Context == &Ec);
    if (++Ec.Operations == Ec.FailAt)
        return 0;
    if (Command)
    {
        *Value = Ec.Status;
        return 1;
    }
    if (!(Ec.Status & 0x01))
        ++Ec.Violations;
    *Value = Ec.Output;
    Ec.Status &= ~0x01;
    return 1;
}

static int
Write(void *Context, int Command, uint8_t Value)
{
    CHECK(Context == &Ec);
    if (++Ec.Operations == Ec.FailAt)
        return 0;
    if (Ec.Status & 0x03)
        ++Ec.Violations;
    Ec.Status |= 0x02;
    Ec.Busy = Ec.Delay;
    if (Command)
    {
        Ec.Command = Value;
        Ec.Phase = Value == 0x80 || Value == 0x81 ? 1 : Value;
        Ec.Bursts += Value == 0x82;
        Ec.Normals += Value == 0x83;
    }
    else if (Ec.Phase == 1)
    {
        Ec.Address = Value;
        Ec.Phase = Ec.Command + 0x100u;
    }
    else if (Ec.Phase == 0x181)
    {
        Ec.Memory[Ec.Address] = Value;
        ++Ec.Writes;
        Ec.Phase = 0;
    }
    else
        ++Ec.Violations;
    return 1;
}

static int
Pause(void *Context, unsigned Attempt)
{
    CHECK(Context == &Ec);
    ++Ec.Attempts;
    Settle();
    return Attempt < Ec.Limit;
}

static const EC_HOST Host = {Read, Write, Pause};
static const EC_CONTROLLER Controller = {&Host, &Ec};

static void
Reset(unsigned Delay)
{
    unsigned I;

    memset(&Ec, 0, sizeof(Ec));
    for (I = 0; I < 256; ++I)
        Ec.Memory[I] = (uint8_t)(I ^ 0x5a);
    Ec.Delay = Delay;
    Ec.Limit = Delay + 2;
}

int
main(void)
{
    uint8_t Bytes[EC_BURST_BYTES + 1], Query;
    unsigned Delay, Total, I;

    for (Delay = 1; Delay < 4; ++Delay)
    {
        Reset(Delay);
        CHECK(EcTransfer(&Controller, 0x10, 1, 0, Bytes) && Bytes[0] == (0x10 ^ 0x5a));
        CHECK(!Ec.Bursts && !Ec.Violations && !Ec.Writes);
        Bytes[0] = 0xa7;
        CHECK(EcTransfer(&Controller, 0xff, 1, 1, Bytes) && Ec.Memory[0xff] == 0xa7 && Ec.Writes == 1);
        CHECK(EcTransfer(&Controller, 0x20, 4, 0, Bytes) && !memcmp(Bytes, Ec.Memory + 0x20, 4));
        CHECK(Ec.Bursts == 1 && Ec.Normals == 1 && !(Ec.Status & 0x10));
        memcpy(Bytes, "abcd", 4);
        CHECK(EcTransfer(&Controller, 0xfc, 4, 1, Bytes) && !memcmp(Ec.Memory + 0xfc, "abcd", 4) && Ec.Writes == 5);
        Ec.NoBurst = 1;
        CHECK(EcTransfer(&Controller, 0x30, 2, 0, Bytes) && !memcmp(Bytes, Ec.Memory + 0x30, 2));
        CHECK(Ec.Bursts == 3 && Ec.Normals == 2 && !Ec.Violations);
        Ec.Output = 0x77;
        Ec.Status |= 0x01;
        CHECK(EcTransfer(&Controller, 0x40, 1, 0, Bytes) && Bytes[0] == Ec.Memory[0x40] && !Ec.Violations);
    }

    Reset(1);
    CHECK(!EcTransfer(&Controller, 0xff, 2, 0, Bytes) && !Ec.Operations);
    CHECK(!EcTransfer(&Controller, 0, EC_BURST_BYTES + 1, 0, Bytes) && !Ec.Operations);
    CHECK(EcTransfer(&Controller, 0, EC_BURST_BYTES, 0, Bytes) && !memcmp(Bytes, Ec.Memory, EC_BURST_BYTES));

    Reset(1);
    CHECK(EcQuery(&Controller, &Query) && !Query && Ec.Operations == 1);
    Ec.Queries[0] = 0x66;
    Ec.Queries[1] = 0x1f;
    Ec.QueryCount = 2;
    Ec.Status = 0x20;
    CHECK(EcQuery(&Controller, &Query) && Query == 0x1f && (Ec.Status & 0x20));
    CHECK(EcQuery(&Controller, &Query) && Query == 0x66 && !(Ec.Status & 0x20));
    CHECK(EcQuery(&Controller, &Query) && !Query && !Ec.Violations);

    Reset(1);
    Ec.Dead = 1;
    CHECK(!EcTransfer(&Controller, 0, 1, 0, Bytes) && Ec.Attempts == Ec.Limit + 1);

    for (I = 0; I < 2; ++I)
    {
        Reset(1);
        CHECK(EcTransfer(&Controller, 0x50, 2, I, Bytes));
        Total = (unsigned)Ec.Operations;
        for (Delay = 1; Delay <= Total; ++Delay)
        {
            Reset(1);
            Ec.FailAt = (int)Delay;
            (void)EcTransfer(&Controller, 0x50, 2, I, Bytes);
            CHECK(!Ec.Violations);
            Ec.FailAt = 0;
            CHECK(EcTransfer(&Controller, 0x60, 1, 0, Bytes) || Ec.Phase);
        }
    }
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
