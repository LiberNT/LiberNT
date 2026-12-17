/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The video port and the VBE miniport read a monitor's EDID over I2C and wait for a clock the monitor stretches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/ddc.c"
#include "subsystems/win/win32k/drivers/miniport/vbe/edid.c"
#include <hostrt.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(c) do { if (!(c)) { printf("FAIL %s: %s\n", Title, #c); fflush(stdout); _exit(1); } } while (0)
#define Released() (MasterClock && MasterData && Stopped)

VOID __cdecl VideoPortDebugPrint(VIDEO_DEBUG_LEVEL DebugPrintLevel, PSTR DebugMessage, ...)
{
}

VOID NTAPI VideoPortZeroMemory(PVOID Destination, ULONG Length)
{
    memset(Destination, 0, Length);
}

static const char *Title = "";
static int Cases, Failures, Micro, ClockChange, Shortest = 1000;

static void Wait(int Time);
VOID NTAPI KeStallExecutionProcessor(ULONG MicroSeconds) { Wait(MicroSeconds); }
NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    if (Interval->QuadPart < 0)
        Wait((int)(-Interval->QuadPart / 10));
    return STATUS_SUCCESS;
}

static UCHAR Edid[128];
static int Address = 0xA0, HoldAfter = -1, Clocks;
static int MasterClock = 1, MasterData = 1, DeviceData = 1;
/* The device can keep the clock low for a time after it fell the given time, or each time for StretchAt -1 */
static int StretchAt, StretchTime, Falls, HeldUntil, Level = 1;
static enum { Idle, Receive, AckOut, Send, AckIn } State;
static int Shift, Bits, First, Sending, Acked, Position, Stopped;

static int Held(void) { return Micro < HeldUntil; }
static int Data(void) { return MasterData && DeviceData; }
static int Clock(void) { return MasterClock && !Held(); }
static void Drive(void) { DeviceData = Edid[Position % 128] >> (7 - Bits) & 1; }
static void Rise(void)
{
    Clocks++;
    if (State == Receive)
    {
        Shift = Shift << 1 | Data();
        Bits++;
    }
    else if (State == AckIn)
        Acked = !Data();
}
static void Fall(void)
{
    if (State == Receive && Bits == 8)
    {
        if (First && (Shift & 0xFE) != Address)
        {
            State = Idle;
            return;
        }
        if (First)
            Sending = Shift & 1;
        else
            Position = Shift;
        First = 0;
        DeviceData = 0;
        State = AckOut;
    }
    else if (State == AckOut || (State == AckIn && Acked))
    {
        if (State == AckIn)
            Position++;
        DeviceData = 1;
        Bits = Shift = 0;
        State = Sending ? Send : Receive;
        if (Sending)
            Drive();
    }
    else if (State == AckIn)
        State = Idle;
    else if (State == Send)
    {
        if (++Bits == 8)
        {
            DeviceData = 1;
            State = AckIn;
        }
        else
            Drive();
    }
}
/* What the line does, not what the host asks for, moves the device on */
static void Follow(void)
{
    int When = HeldUntil > ClockChange && HeldUntil < Micro && Clock() ? HeldUntil : Micro;

    if (Clock() == Level)
        return;
    Level = !Level;
    if (When - ClockChange < Shortest)
        Shortest = When - ClockChange;
    ClockChange = When;
    if (Level)
    {
        Rise();
        return;
    }
    Falls++;
    if (HoldAfter >= 0 && Clocks >= HoldAfter)
        HeldUntil = 0x7fffffff;
    else if (StretchTime && (StretchAt == -1 || StretchAt == Falls))
        HeldUntil = Micro + StretchTime;
    Fall();
}
static void Wait(int Time)
{
    Micro += Time;
    Follow();
}
static VOID NTAPI SetClock(PVOID Context, UCHAR High)
{
    MasterClock = High;
    Follow();
}
static VOID NTAPI SetData(PVOID Context, UCHAR High)
{
    int Before = Data();
    MasterData = High;
    if (!Level || Data() == Before)
        return;
    if (Data())
    {
        State = Idle;
        Stopped++;
    }
    else
    {
        State = Receive;
        Bits = Shift = 0;
        First = 1;
    }
}
static BOOLEAN NTAPI GetClock(PVOID Context) { return Clock(); }
static BOOLEAN NTAPI GetData(PVOID Context) { return Data(); }
static DDC_CONTROL Control = { sizeof(DDC_CONTROL), { SetClock, SetData, GetClock, GetData } };
static UCHAR Buffer[256];
static BOOL Full(const UCHAR *Read) { return !memcmp(Read, Edid, 128); }

static void ReadBlock(void) { CHECK(VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 128) && Full(Buffer) && Buffer[128] == 0xEE && Released()); }
static void ReadLong(void) { CHECK(VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 256) && Full(Buffer) && !Buffer[128] && !Buffer[255]); }
static void ReadSpeed(void) { CHECK(VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 128) && Shortest >= 5); }
static void ShortBuffer(void) { CHECK(!VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 4) && Buffer[0] == 0xEE && !Clocks); }
static void WrongSize(void) { Control.Size = sizeof(PVOID); CHECK(!VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 128) && Buffer[0] == 0xEE && !Clocks); }
static void NoMonitor(void) { Address = 0x40; CHECK(!VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 128) && Clocks && Released()); }
static void BadHeader(void) { Edid[0] = 1; CHECK(!VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 128) && Buffer[0] == 1); }
static void HeldFrom(int Clock)
{
    HoldAfter = Clock;
    CHECK(!VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 128) && Clocks == Clock && Micro < 100000 && MasterClock && MasterData);
}
static void HeldAddress(void) { HeldFrom(8); }
static void HeldOffset(void) { HeldFrom(17); }
static void HeldBit(void) { HeldFrom(12); }
static void HeldRead(void) { HeldFrom(400); }

static void Reset(int At, int Time)
{
    Micro = ClockChange = Clocks = Falls = HeldUntil = Position = Stopped = Acked = 0;
    MasterClock = MasterData = DeviceData = Level = 1;
    State = Idle;
    Shortest = 1000;
    StretchAt = At;
    StretchTime = Time;
    memset(Buffer, 0xEE, sizeof(Buffer));
}
static int StretchedRead(int At, int Time)
{
    Reset(At, Time);
    return VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 128) && Full(Buffer) && Released() && Shortest >= 5;
}
/* The clock stays low at the last edge, the one of the stop condition */
static void HeldStop(void)
{
    int Total;

    CHECK(StretchedRead(0, 0));
    Total = Clocks;
    Reset(0, 0);
    HoldAfter = Total - 1;
    CHECK(!VideoPortDDCMonitorHelper(NULL, &Control, Buffer, 128) && Clocks == Total - 1 && Micro < 100000 && MasterClock && MasterData);
}
/* Each clock of a whole read once: the bits and acknowledgements in both directions, the second start and the stop */
static void StretchedOnce(int Time)
{
    int At, Last;

    CHECK(StretchedRead(0, 0));
    Last = Falls;
    for (At = 1; At <= Last; At++)
    {
        if (!StretchedRead(At, Time))
            printf("clock %d of %d\n", At, Last);
        CHECK(StretchedRead(At, Time));
    }
}
static void StretchedShort(void) { StretchedOnce(21); }
static void StretchedLong(void) { StretchedOnce(5000); }
static void StretchedAlways(void) { CHECK(StretchedRead(-1, 21)); CHECK(StretchedRead(-1, 100)); }

static int Enabled;
static VP_STATUS NTAPI Bios(PVOID Context, PINT10_BIOS_ARGUMENTS Registers)
{
    CHECK(Registers->Eax == 0x4F15);
    Registers->Eax = 0x4F;
    switch (Registers->Ebx)
    {
        case 0x10: Registers->Ebx = 0xF; break;
        case 0x11: Enabled++; break;
        case 0x12: Enabled--; break;
        case 0x13: SetClock(NULL, Registers->Edx); break;
        case 0x14: SetData(NULL, Registers->Edx); break;
        case 0x15: Registers->Edx = Clock(); break;
        case 0x16: Registers->Edx = Data(); break;
        default: Registers->Eax = 0x14F;
    }
    return NO_ERROR;
}
static VBE_DEVICE_EXTENSION Vbe;
static void BiosRead(void) { Vbe.Int10Interface.Int10CallBios = Bios; CHECK(VBEReadEdidUsingSCI(&Vbe, 0, Buffer) && Full(Buffer) && !Enabled); }
static void BiosNoMonitor(void) { Vbe.Int10Interface.Int10CallBios = Bios; Address = 0x40; CHECK(!VBEReadEdidUsingSCI(&Vbe, 0, Buffer) && Clocks && !Enabled); }

static void Run(const char *Name, void (*Case)(void))
{
    pid_t Child = fork();
    int Status;

    Cases++;
    if (!Child)
    {
        Title = Name;
        alarm(10);
        Case();
        _exit(0);
    }
    if (Child < 0 || waitpid(Child, &Status, 0) != Child)
    {
        printf("the case %s could not run\n", Name);
        exit(2);
    }
    if (!WIFEXITED(Status) || WEXITSTATUS(Status))
    {
        printf("FAIL %s\n", Name);
        Failures++;
    }
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(Buffer, 0xEE, sizeof(Buffer));
    for (int n = 0; n < 128; n++)
        Edid[n] = n * 37 + 5;
    memcpy(Edid, "\x00\xff\xff\xff\xff\xff\xff\x00", 8);
    Run("block", ReadBlock);
    Run("longer buffer", ReadLong);
    Run("clock speed", ReadSpeed);
    Run("short buffer", ShortBuffer);
    Run("wrong structure size", WrongSize);
    Run("no monitor", NoMonitor);
    Run("wrong header", BadHeader);
    Run("clock held after the address", HeldAddress);
    Run("clock held after the offset", HeldOffset);
    Run("clock held in a bit of the offset", HeldBit);
    Run("clock held while reading", HeldRead);
    Run("clock held at the stop", HeldStop);
    Run("one clock stretched by 21 microseconds", StretchedShort);
    Run("one clock stretched by 5 milliseconds", StretchedLong);
    Run("every clock stretched", StretchedAlways);
    Run("through the BIOS", BiosRead);
    Run("through the BIOS, no monitor", BiosNoMonitor);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
