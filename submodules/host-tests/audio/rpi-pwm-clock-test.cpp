/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise production Pi 4 PWM firmware clock ownership and rollback
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "drivers/platform/rpi3winsync/reactos-compat/pwm/pi4.cpp"
#include <hostrt.h>
#include <hostwdf.h>
#include <initializer_list>

static ULONG ClockRate, ClockState, FailTag, ClampTag, MalformedTag;
static unsigned Calls, Closed;

extern "C" NTSTATUS NTAPI RpiqFirmwareProperty(PVOID Context, PVOID Buffer, ULONG Bytes)
{
    auto Message = static_cast<PULONG>(Buffer);
    ULONG Tag = Message[2], Value = Message[6];
    HOST_CHECK(Context && Bytes == Message[0]);
    HOST_CHECK(Message[1] == 0 && Message[4] == 0 && Message[5] == 10);
    HOST_CHECK(Bytes == (Tag == 0x38002 ? 36 : 32));
    HOST_CHECK(Message[3] == (Tag == 0x38002 ? 12 : 8));
    HOST_CHECK(Message[Bytes / sizeof(ULONG) - 1] == 0);
    ++Calls;
    if (Tag == FailTag)
    {
        FailTag = 0;
        return STATUS_IO_TIMEOUT;
    }
    switch (Tag)
    {
        case 0x30002: Value = ClockRate; break;
        case 0x30001: Value = ClockState; break;
        case 0x38002:
            HOST_CHECK(Message[7] == 1);
            if (Tag == ClampTag)
            {
                Value /= 2;
                ClampTag = 0;
            }
            ClockRate = Value;
            break;
        case 0x38001: ClockState = Value; break;
        default: HOST_CHECK(false);
    }
    Message[1] = 0x80000000;
    Message[4] = Tag == MalformedTag ? 0 : 0x80000008;
    Message[6] = Value;
    return STATUS_SUCCESS;
}

extern "C" VOID NTAPI RpiqFirmwareClose(PVOID Context)
{
    HOST_CHECK(Context);
    ++Closed;
}

static DEVICE_CONTEXT Reset()
{
    ClockRate = 50000000;
    ClockState = 0;
    Calls = Closed = 0;
    FailTag = ClampTag = MalformedTag = 0;
    DEVICE_CONTEXT Context = {};
    Context.firmwareMailbox = &ClockRate;
    Context.dmaMaxPackets = 64;
    return Context;
}

int main()
{
    for (ULONG Range : {2268u, 2835u})
    {
        INT16 Input[] = {INT16_MIN, -1, 0, 1, INT16_MAX};
        UINT32 Output[5] = {};
        RpiAudioConvertPcmToPwm(Input, Output, 5, Range);
        HOST_CHECK(Output[0] < Output[2] && Output[2] < Output[4] && Output[4] < Range);
        HOST_CHECK(Output[1] == Range / 2 && Output[2] == Range / 2 && Output[3] == Range / 2);
        if (Range == 2268)
            HOST_CHECK(Output[0] == 5 && Output[4] == 2263);
        else
            HOST_CHECK(Output[0] == 52 && Output[4] == 2782);
    }

    auto Context = Reset();
    BCM_PWM_AUDIO_CONFIG Config = {65536, 2, 2268};
    ULONG PacketSize = 0;
    HOST_CHECK(RpiPwmValidateAudioConfig(&Context, &Config, &PacketSize) == STATUS_SUCCESS);
    HOST_CHECK(PacketSize == 32768 && Context.dmaNumPackets == 2);
    HOST_CHECK(Context.dmaPacketsToPrimePreset == 1);
    for (auto Invalid : {BCM_PWM_AUDIO_CONFIG{0, 2, 2268},
                         BCM_PWM_AUDIO_CONFIG{65536, 0, 2268},
                         BCM_PWM_AUDIO_CONFIG{65536, 3, 2268},
                         BCM_PWM_AUDIO_CONFIG{65544, 2, 2268},
                         BCM_PWM_AUDIO_CONFIG{72, 2, 2268},
                         BCM_PWM_AUDIO_CONFIG{64, 2, 2268},
                         BCM_PWM_AUDIO_CONFIG{65536, 2, 0},
                         BCM_PWM_AUDIO_CONFIG{65536, 1, 2268}})
    {
        HOST_CHECK(RpiPwmValidateAudioConfig(&Context, &Invalid, &PacketSize) == STATUS_INVALID_PARAMETER);
        HOST_CHECK(PacketSize == 32768 && Context.dmaNumPackets == 2);
        HOST_CHECK(Context.dmaPacketsToPrimePreset == 1);
    }
    Context.dmaMaxPackets = 1;
    HOST_CHECK(RpiPwmValidateAudioConfig(&Context, &Config, &PacketSize) == STATUS_INVALID_PARAMETER);
    Context = Reset();
    Config = {16384, 2, 2268};
    HOST_CHECK(RpiPwmValidateAudioConfig(&Context, &Config, &PacketSize) == STATUS_SUCCESS);
    HOST_CHECK(PacketSize == 8192 && Context.dmaNumPackets == 8);
    HOST_CHECK(Context.dmaPacketsToPrimePreset == 2);
    Config = {7056, 2, 2268};
    HOST_CHECK(RpiPwmValidateAudioConfig(&Context, &Config, &PacketSize) == STATUS_SUCCESS);
    HOST_CHECK(PacketSize == 3528 && Context.dmaNumPackets == 18);
    HOST_CHECK(Context.dmaPacketsToPrimePreset == 4);

    Context = Reset();
    HOST_CHECK(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_SUCCESS && Calls == 0);
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Context.audioClockOwned && Context.savedClockRate == 50000000);
    HOST_CHECK(ClockRate == 125000000 && ClockState == 1);
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Context.savedClockRate == 50000000 && Context.savedClockState == 0);
    HOST_CHECK(Rpi4PwmRelease(&Context) == STATUS_SUCCESS);
    HOST_CHECK(!Context.audioClockOwned && !Context.firmwareMailbox && Closed == 1);
    HOST_CHECK(ClockRate == 50000000 && ClockState == 0);
    HOST_CHECK(Rpi4PwmRelease(&Context) == STATUS_SUCCESS && Closed == 1);
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(!Context.audioClockOwned);

    Context = Reset();
    ClockState = 1;
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(ClockRate == 50000000 && ClockState == 1);

    for (ULONG Tag : {0x30002u, 0x30001u, 0x38002u, 0x38001u})
    {
        Context = Reset();
        FailTag = Tag;
        HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_IO_TIMEOUT);
        HOST_CHECK(!Context.audioClockOwned && ClockRate == 50000000 && ClockState == 0);
    }
    Context = Reset();
    ClampTag = 0x38002;
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(!Context.audioClockOwned && ClockRate == 50000000 && ClockState == 0);

    Context = Reset();
    MalformedTag = 0x30002;
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_DEVICE_PROTOCOL_ERROR);
    HOST_CHECK(!Context.audioClockOwned && ClockRate == 50000000 && ClockState == 0);

    Context = Reset();
    ClockState = 2;
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(!Context.audioClockOwned && Calls == 2);

    Context = Reset();
    ClockRate = 0;
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Context.audioClockOwned && Context.savedClockRate == 0 && ClockRate == 125000000);
    HOST_CHECK(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(!Context.audioClockOwned && ClockRate == 0 && ClockState == 0);

    Context = Reset();
    ClockRate = 0;
    ClockState = 1;
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!Context.audioClockOwned && ClockRate == 0 && ClockState == 1 && Calls == 2);

    Context = Reset();
    HOST_CHECK(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    FailTag = 0x38002;
    HOST_CHECK(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_IO_TIMEOUT);
    HOST_CHECK(Context.audioClockOwned);
    HOST_CHECK(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(!Context.audioClockOwned && ClockRate == 50000000 && ClockState == 0);
    return HOST_CHECK_DONE();
}
