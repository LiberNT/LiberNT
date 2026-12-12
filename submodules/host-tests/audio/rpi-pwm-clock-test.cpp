/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Exercise production Pi 4 PWM firmware clock ownership and rollback
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#undef NDEBUG
#include <cassert>
#include <cstdint>
#include <cstring>
#include <initializer_list>

typedef std::uint32_t ULONG, *PULONG;
typedef std::int32_t NTSTATUS;
typedef std::int16_t INT16;
typedef std::int32_t INT32;
typedef std::uint32_t UINT32;
typedef bool BOOLEAN;
struct DEVICE_CONTEXT
{
    void *firmwareMailbox;
    ULONG savedClockRate, savedClockState;
    BOOLEAN audioClockOwned;
    ULONG dmaMaxPackets, dmaNumPackets, dmaPacketsToPrimePreset;
};
typedef DEVICE_CONTEXT *PDEVICE_CONTEXT;
struct BCM_PWM_AUDIO_CONFIG
{
    ULONG RequestedBufferSize, NotificationsPerBuffer, PwmRange;
};
typedef BCM_PWM_AUDIO_CONFIG *PBCM_PWM_AUDIO_CONFIG;

#define UNIT_TEST
#define DMA_BUFFER_SIZE 65536
#define AUDIO_PACKET_LAST_CHUNK_SIZE 32
#define TRUE true
#define FALSE false
#define NT_SUCCESS(Status) ((Status) >= 0)
#define NT_ASSERT assert
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() 0
#define PAGED_CODE() ((void)0)
#define DbgPrint(...) ((void)0)
#define DbgPrintEx(...) ((void)0)
#define STATUS_SUCCESS 0
#define STATUS_DEVICE_PROTOCOL_ERROR (-1)
#define STATUS_DEVICE_CONFIGURATION_ERROR (-2)
#define STATUS_NOT_SUPPORTED (-3)
#define STATUS_IO_TIMEOUT (-4)
#define STATUS_DEVICE_NOT_READY (-5)
#define STATUS_INVALID_PARAMETER (-6)

static ULONG ClockRate, ClockState, FailTag, ClampTag, MalformedTag;
static unsigned Calls, Closed;

static NTSTATUS RpiqFirmwareProperty(void *Context, void *Buffer, ULONG Bytes)
{
    auto Message = static_cast<PULONG>(Buffer);
    ULONG Tag = Message[2], Value = Message[6];
    assert(Context && Bytes == Message[0]);
    assert(Message[1] == 0 && Message[4] == 0 && Message[5] == 10);
    assert(Bytes == (Tag == 0x38002 ? 36 : 32));
    assert(Message[3] == (Tag == 0x38002 ? 12 : 8));
    assert(Message[Bytes / sizeof(ULONG) - 1] == 0);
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
            assert(Message[7] == 1);
            if (Tag == ClampTag)
            {
                Value /= 2;
                ClampTag = 0;
            }
            ClockRate = Value;
            break;
        case 0x38001: ClockState = Value; break;
        default: assert(false);
    }
    Message[1] = 0x80000000;
    Message[4] = Tag == MalformedTag ? 0 : 0x80000008;
    Message[6] = Value;
    return STATUS_SUCCESS;
}

static void RpiqFirmwareClose(void *Context)
{
    assert(Context);
    ++Closed;
}

#include "../../../drivers/platform/rpi3winsync/reactos-compat/pwm/pi4.cpp"
#include "../../../drivers/platform/rpi3winsync/reactos-compat/rpi_audio_platform.h"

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
        assert(Output[0] < Output[2] && Output[2] < Output[4] && Output[4] < Range);
        assert(Output[1] == Range / 2 && Output[2] == Range / 2 && Output[3] == Range / 2);
        if (Range == 2268)
            assert(Output[0] == 5 && Output[4] == 2263);
        else
            assert(Output[0] == 52 && Output[4] == 2782);
    }

    auto Context = Reset();
    BCM_PWM_AUDIO_CONFIG Config = {65536, 2, 2268};
    ULONG PacketSize = 0;
    assert(RpiPwmValidateAudioConfig(&Context, &Config, &PacketSize) == STATUS_SUCCESS);
    assert(PacketSize == 32768 && Context.dmaNumPackets == 2);
    assert(Context.dmaPacketsToPrimePreset == 1);
    for (auto Invalid : {BCM_PWM_AUDIO_CONFIG{0, 2, 2268},
                         BCM_PWM_AUDIO_CONFIG{65536, 0, 2268},
                         BCM_PWM_AUDIO_CONFIG{65536, 3, 2268},
                         BCM_PWM_AUDIO_CONFIG{65544, 2, 2268},
                         BCM_PWM_AUDIO_CONFIG{72, 2, 2268},
                         BCM_PWM_AUDIO_CONFIG{64, 2, 2268},
                         BCM_PWM_AUDIO_CONFIG{65536, 2, 0},
                         BCM_PWM_AUDIO_CONFIG{65536, 1, 2268}})
    {
        assert(RpiPwmValidateAudioConfig(&Context, &Invalid, &PacketSize) == STATUS_INVALID_PARAMETER);
        assert(PacketSize == 32768 && Context.dmaNumPackets == 2);
        assert(Context.dmaPacketsToPrimePreset == 1);
    }
    Context.dmaMaxPackets = 1;
    assert(RpiPwmValidateAudioConfig(&Context, &Config, &PacketSize) == STATUS_INVALID_PARAMETER);
    Context = Reset();
    Config = {16384, 2, 2268};
    assert(RpiPwmValidateAudioConfig(&Context, &Config, &PacketSize) == STATUS_SUCCESS);
    assert(PacketSize == 8192 && Context.dmaNumPackets == 8);
    assert(Context.dmaPacketsToPrimePreset == 2);
    Config = {7056, 2, 2268};
    assert(RpiPwmValidateAudioConfig(&Context, &Config, &PacketSize) == STATUS_SUCCESS);
    assert(PacketSize == 3528 && Context.dmaNumPackets == 18);
    assert(Context.dmaPacketsToPrimePreset == 4);

    Context = Reset();
    assert(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_SUCCESS && Calls == 0);
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    assert(Context.audioClockOwned && Context.savedClockRate == 50000000);
    assert(ClockRate == 125000000 && ClockState == 1);
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    assert(Context.savedClockRate == 50000000 && Context.savedClockState == 0);
    assert(Rpi4PwmRelease(&Context) == STATUS_SUCCESS);
    assert(!Context.audioClockOwned && !Context.firmwareMailbox && Closed == 1);
    assert(ClockRate == 50000000 && ClockState == 0);
    assert(Rpi4PwmRelease(&Context) == STATUS_SUCCESS && Closed == 1);
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_DEVICE_NOT_READY);
    assert(!Context.audioClockOwned);

    Context = Reset();
    ClockState = 1;
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    assert(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_SUCCESS);
    assert(ClockRate == 50000000 && ClockState == 1);

    for (ULONG Tag : {0x30002u, 0x30001u, 0x38002u, 0x38001u})
    {
        Context = Reset();
        FailTag = Tag;
        assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_IO_TIMEOUT);
        assert(!Context.audioClockOwned && ClockRate == 50000000 && ClockState == 0);
    }
    Context = Reset();
    ClampTag = 0x38002;
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_NOT_SUPPORTED);
    assert(!Context.audioClockOwned && ClockRate == 50000000 && ClockState == 0);

    Context = Reset();
    MalformedTag = 0x30002;
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_DEVICE_PROTOCOL_ERROR);
    assert(!Context.audioClockOwned && ClockRate == 50000000 && ClockState == 0);

    Context = Reset();
    ClockState = 2;
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_NOT_SUPPORTED);
    assert(!Context.audioClockOwned && Calls == 2);

    Context = Reset();
    ClockRate = 0;
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    assert(Context.audioClockOwned && Context.savedClockRate == 0 && ClockRate == 125000000);
    assert(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_SUCCESS);
    assert(!Context.audioClockOwned && ClockRate == 0 && ClockState == 0);

    Context = Reset();
    ClockRate = 0;
    ClockState = 1;
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_DEVICE_CONFIGURATION_ERROR);
    assert(!Context.audioClockOwned && ClockRate == 0 && ClockState == 1 && Calls == 2);

    Context = Reset();
    assert(Rpi4PwmAudioClock(&Context, TRUE) == STATUS_SUCCESS);
    FailTag = 0x38002;
    assert(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_IO_TIMEOUT);
    assert(Context.audioClockOwned);
    assert(Rpi4PwmAudioClock(&Context, FALSE) == STATUS_SUCCESS);
    assert(!Context.audioClockOwned && ClockRate == 50000000 && ClockState == 0);
}
