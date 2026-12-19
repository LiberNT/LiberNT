/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Keyboard input handed to the class driver stays within the queue, however the callback reports and interleaves
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/input/i8042prt/keyboard.c"
#include "i8042test.h"

static void (*BeforeReleaseHook)(void), (*AfterReleaseHook)(void);

/* The DPC state is released by the exchange of 1 for 0; a hook runs another DPC just before or just after it */
LONG InterlockedCompareExchange(LONG volatile *Destination, LONG Exchange, LONG Comperand)
{
    LONG Old;
    if (Exchange == 0 && Comperand == 1 && BeforeReleaseHook)
    {
        void (*Hook)(void) = BeforeReleaseHook;
        BeforeReleaseHook = NULL;
        Hook();
    }
    Old = *Destination;
    if (Old == Comperand)
        *Destination = Exchange;
    if (Old == Comperand && Exchange == 0 && Comperand == 1 && AfterReleaseHook)
    {
        void (*Hook)(void) = AfterReleaseHook;
        AfterReleaseHook = NULL;
        Hook();
    }
    return Old;
}

static int Depth, Overreport, Calls;

static VOID NTAPI Callback(PDEVICE_OBJECT Object, PKEYBOARD_INPUT_DATA Start, PKEYBOARD_INPUT_DATA End, PULONG Count)
{
    PI8042_KEYBOARD_EXTENSION Device = (PI8042_KEYBOARD_EXTENSION)Object;
    HOST_CHECK(!Locked);
    if (Overreport)
    {
        if (Overreport == 2)
            Device->KeyboardBuffer[Device->KeysInBuffer++].MakeCode = 2;
        *Count = (ULONG)(End - Start) + 1;
        return;
    }
    if (Depth)
        HostFail("keyboard callbacks overlap and can deliver the same prefix twice");
    ++Calls;
    HOST_CHECK(End - Start == 1);
    if (Calls == 1)
    {
        HOST_CHECK(Start[0].MakeCode == 1);
        Depth = 1;
        Device->KeyboardBuffer[Device->KeysInBuffer++].MakeCode = 2;
        Device->KeyComplete = TRUE;
        i8042KbdDpcRoutine(NULL, Device, NULL, NULL);
        Depth = 0;
    }
    else
    {
        HOST_CHECK(Calls == 2 && Start[0].MakeCode == 2);
    }
    *Count = 1;
}

static void Run(int Over)
{
    PORT_DEVICE_EXTENSION Port = { .HighestDIRQLInterrupt = (PKINTERRUPT)1 };
    KEYBOARD_INPUT_DATA Data[3] = { { .MakeCode = 1 }, { 0 }, { .MakeCode = 0xabcd } };
    I8042_KEYBOARD_EXTENSION Device = { 0 };
    Device.Common.PortDeviceExtension = &Port;
    Device.KeyComplete = TRUE;
    Device.KeysInBuffer = 1;
    Device.KeyboardBuffer = Data;
    Device.KeyboardData.ClassService = (PVOID)Callback;
    Device.KeyboardData.ClassDeviceObject = (PDEVICE_OBJECT)&Device;
    Overreport = Over;
    Calls = 0;
    i8042KbdDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK_MSG(Device.KeyboardDpcState == 0 && (Over || Calls == 2) &&
                   Device.KeysInBuffer == (Over == 2 ? 2u : Over ? 1u : 0u) && Data[2].MakeCode == 0xabcd,
                   "overreport=%d count=%u guard=%x", Over, Device.KeysInBuffer, Data[2].MakeCode);
}

static int PartialCalls;

static VOID NTAPI PartialCallback(PDEVICE_OBJECT Object, PKEYBOARD_INPUT_DATA Start, PKEYBOARD_INPUT_DATA End, PULONG Count)
{
    (void)Object;
    HOST_CHECK(!Locked);
    HOST_CHECK(End - Start == 2);
    if (PartialCalls++ == 0)
    {
        HOST_CHECK(Start[0].MakeCode == 1 && Start[1].MakeCode == 2);
        *Count = 1;
    }
    else
    {
        HOST_CHECK(Start[0].MakeCode == 2 && Start[1].MakeCode == 3);
        *Count = 2;
    }
}

static void PartialTransfer(void)
{
    PORT_DEVICE_EXTENSION Port = { .HighestDIRQLInterrupt = (PKINTERRUPT)1 };
    KEYBOARD_INPUT_DATA Data[4] = { { .MakeCode = 1 }, { .MakeCode = 2 }, { 0 }, { .MakeCode = 0xabcd } };
    I8042_KEYBOARD_EXTENSION Device = { 0 };
    Device.Common.PortDeviceExtension = &Port;
    Device.KeyComplete = TRUE;
    Device.KeysInBuffer = 2;
    Device.KeyboardBuffer = Data;
    Device.KeyboardData.ClassService = (PVOID)PartialCallback;
    i8042KbdDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(Device.KeysInBuffer == 1 && Data[0].MakeCode == 2);
    Data[Device.KeysInBuffer++].MakeCode = 3;
    Device.KeyComplete = TRUE;
    i8042KbdDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(Device.KeysInBuffer == 0 && Device.KeyboardDpcState == 0 && PartialCalls == 2);
    HOST_CHECK(Data[3].MakeCode == 0xabcd);
}

static PI8042_KEYBOARD_EXTENSION HandoffDevice;
static int HandoffCalls;

static VOID NTAPI HandoffCallback(PDEVICE_OBJECT Object, PKEYBOARD_INPUT_DATA Start, PKEYBOARD_INPUT_DATA End, PULONG Transferred)
{
    (void)Object;
    ++HandoffCalls;
    HOST_CHECK(End - Start == 1 && Start[0].MakeCode == (USHORT)HandoffCalls);
    *Transferred = 1;
}

static void InjectHandoff(void)
{
    HandoffDevice->KeyboardBuffer[HandoffDevice->KeysInBuffer++].MakeCode = 2;
    HandoffDevice->KeyComplete = TRUE;
    i8042KbdDpcRoutine(NULL, HandoffDevice, NULL, NULL);
}

/* A DPC that arrives while the running one lets go is not lost */
static void Handoff(int Before)
{
    PORT_DEVICE_EXTENSION Port = { .HighestDIRQLInterrupt = (PKINTERRUPT)1 };
    KEYBOARD_INPUT_DATA Data[4] = { { .MakeCode = 1 }, { 0 }, { 0 }, { .MakeCode = 0xabcd } };
    I8042_KEYBOARD_EXTENSION Device = { 0 };
    Device.Common.PortDeviceExtension = &Port;
    Device.KeyboardBuffer = Data;
    Device.KeysInBuffer = 1;
    Device.KeyComplete = TRUE;
    Device.KeyboardData.ClassService = (PVOID)HandoffCallback;
    HandoffDevice = &Device;
    HandoffCalls = 0;
    if (Before)
        BeforeReleaseHook = InjectHandoff;
    else
        AfterReleaseHook = InjectHandoff;
    i8042KbdDpcRoutine(NULL, &Device, NULL, NULL);
    HOST_CHECK(HandoffCalls == 2 && Device.KeysInBuffer == 0 && Device.KeyboardDpcState == 0);
    HOST_CHECK(!BeforeReleaseHook && !AfterReleaseHook);
    HOST_CHECK(Data[3].MakeCode == 0xabcd);
}

int main(void)
{
    HostIrql = DISPATCH_LEVEL;
    Handoff(1);
    Handoff(0);
    PartialTransfer();
    Run(0);
    Run(1);
    Run(2);
    return HOST_CHECK_DONE();
}
