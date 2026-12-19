/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks that a program reads back the volume it gave a USB audio device that rounds it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostrt.h>

#include "sdk/lib/drivers/usbaudio/control.c"

#define FEATURE_UNIT 5
#define CHANNELS 2
#define POSITIONS 255
#define DEVICE_MINIMUM (-0x7FFF)
#define DEVICE_MAXIMUM 0x0800
#define DEVICE_STEP 0x0088
#define DEVICE_SPAN (DEVICE_MAXIMUM - DEVICE_MINIMUM)

/* The device keeps 256 positions between its ends and reports the value of the position it took */
static LONG Position[CHANNELS + 1];
static BOOLEAN FailNextRead;
static ULONG Reads;
static ULONG Writes;
static UA_DEVICE Device;
static UA_ENTITY Entity;

static LONG ValueOfPosition(LONG Index)
{
    return DEVICE_MINIMUM + (Index * DEVICE_SPAN + POSITIONS / 2) / POSITIONS;
}

NTSTATUS UaGetControl(PUA_DEVICE Usb, UCHAR Id, UCHAR Selector, UCHAR Channel, ULONG Size, PLONG Value)
{
    HOST_CHECK(Usb == &Device);
    HOST_CHECK(Id == FEATURE_UNIT);
    HOST_CHECK(Selector == UA_FEATURE_VOLUME);
    HOST_CHECK(Size == 2);
    HOST_CHECK(Channel >= 1 && Channel <= CHANNELS);
    Reads++;
    *Value = 0;
    if (FailNextRead)
    {
        FailNextRead = FALSE;
        return STATUS_IO_DEVICE_ERROR;
    }
    *Value = ValueOfPosition(Position[Channel]);
    return STATUS_SUCCESS;
}

NTSTATUS UaSetControl(PUA_DEVICE Usb, UCHAR Id, UCHAR Selector, UCHAR Channel, ULONG Size, LONG Value)
{
    HOST_CHECK(Usb == &Device);
    HOST_CHECK(Id == FEATURE_UNIT);
    HOST_CHECK(Selector == UA_FEATURE_VOLUME);
    HOST_CHECK(Size == 2);
    HOST_CHECK(Channel >= 1 && Channel <= CHANNELS);
    HOST_CHECK(Value >= DEVICE_MINIMUM && Value <= DEVICE_MAXIMUM);
    Writes++;
    Position[Channel] = ((Value - DEVICE_MINIMUM) * POSITIONS + DEVICE_SPAN / 2) / DEVICE_SPAN;
    return STATUS_SUCCESS;
}

NTSTATUS UaGetControlRange(PUA_DEVICE Usb, UCHAR Id, UCHAR Selector, UCHAR Channel, ULONG Size, PUA_RANGE Range)
{
    HOST_CHECK(Usb == &Device);
    HOST_CHECK(Id == FEATURE_UNIT);
    HOST_CHECK(Selector == UA_FEATURE_VOLUME);
    HOST_CHECK(Size == 2);
    Range->Minimum = DEVICE_MINIMUM;
    Range->Maximum = DEVICE_MAXIMUM;
    Range->Step = DEVICE_STEP;
    return STATUS_SUCCESS;
}

static LONG Get(LONG Channel)
{
    NTSTATUS Status;
    LONG Level = 0x7FFFFFFF;

    Status = UaGetLevel(&Device, &Entity, UA_FEATURE_VOLUME, Channel, &Level);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(KeReadStateMutex(&Device.Mutex) == 1);
    return Level;
}

static VOID Set(LONG Channel, LONG Level)
{
    NTSTATUS Status;

    Status = UaSetLevel(&Device, &Entity, UA_FEATURE_VOLUME, Channel, Level);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(KeReadStateMutex(&Device.Mutex) == 1);
}

int main(void)
{
    UA_RANGE Range;
    LONG Level, Other, Writes0, i;

    KeInitializeMutex(&Device.Mutex, 0);
    Entity.Type = UaFeatureUnit;
    Entity.Id = FEATURE_UNIT;
    Entity.Channels = CHANNELS;
    for (i = 1; i <= CHANNELS; i++)
        Entity.Controls[i] = CONTROL(UA_FEATURE_VOLUME);

    HOST_CHECK(UaGetLevelRange(&Device, &Entity, UA_FEATURE_VOLUME, &Range) == STATUS_SUCCESS);
    HOST_CHECK(Range.Minimum == DEVICE_MINIMUM * 0x100);
    HOST_CHECK(Range.Maximum == DEVICE_MAXIMUM * 0x100);
    HOST_CHECK(Range.Step == DEVICE_STEP * 0x100);

    Level = Range.Minimum + 5 * Range.Step + Range.Step / 3;
    Set(0, Level);
    HOST_CHECK(ValueOfPosition(Position[1]) * 0x100 != Level);
    HOST_CHECK(Get(0) == Level);
    HOST_CHECK(Get(0) == Level);
    Other = Range.Minimum + 3 * Range.Step;
    Set(1, Other);
    HOST_CHECK(ValueOfPosition(Position[2]) * 0x100 != Other);
    HOST_CHECK(Get(1) == Other);
    HOST_CHECK(Get(0) == Level);
    HOST_CHECK(Get(UA_ALL_CHANNELS) == Level);

    Level = Range.Minimum + 40 * Range.Step + Range.Step / 5;
    Writes0 = Writes;
    Set(UA_ALL_CHANNELS, Level);
    HOST_CHECK(Writes == Writes0 + CHANNELS);
    HOST_CHECK(Get(0) == Level);
    HOST_CHECK(Get(1) == Level);

    Set(0, Range.Maximum + 0x10000);
    HOST_CHECK(Position[1] == POSITIONS);
    HOST_CHECK(Get(0) == Range.Maximum);
    Set(0, MINLONG);
    HOST_CHECK(Position[1] == 0);
    HOST_CHECK(Get(0) == Range.Minimum);
    HOST_CHECK(Get(1) == Level);

    Set(0, Level);
    Position[1] = 100;
    HOST_CHECK(Get(0) == ValueOfPosition(100) * 0x100);
    HOST_CHECK(Get(1) == Level);

    Level = Range.Minimum + 60 * Range.Step + Range.Step / 2;
    FailNextRead = TRUE;
    Set(0, Level);
    HOST_CHECK(!FailNextRead);
    HOST_CHECK(Get(0) == ValueOfPosition(Position[1]) * 0x100);
    Set(0, Level);
    HOST_CHECK(Get(0) == Level);

    HOST_CHECK(UaSetLevel(&Device, &Entity, UA_FEATURE_VOLUME, CHANNELS, Range.Minimum) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(UaSetLevel(&Device, &Entity, UA_FEATURE_VOLUME, -2, Range.Minimum) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(KeReadStateMutex(&Device.Mutex) == 1);
    HOST_CHECK(Get(0) == Level);
    HOST_CHECK(Reads != 0);
    return HOST_CHECK_DONE();
}
