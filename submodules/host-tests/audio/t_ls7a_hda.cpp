/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exercise HD Audio stream control and polled codec completion
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hda_registers.h"

typedef uint8_t UINT8, UCHAR;
typedef uint16_t UINT16;
typedef uint32_t UINT32, ULONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef int NTSTATUS;
struct LARGE_INTEGER { LONGLONG QuadPart; };
struct Transfer { struct { int IsValid; } Input; };
typedef Transfer *PHDAUDIO_CODEC_TRANSFER;
struct Controller {
    UINT16 venId, devId;
    int Interrupt;
    struct { int xferEvent[2], cmds[2], xfer[2]; } rirb;
};
typedef Controller *PFDO_CONTEXT;
struct Stream { PFDO_CONTEXT FdoContext; bool stripe, running; ULONG *posbuf; };
typedef Stream *PHDAC_STREAM;
static ULONG RegisterValue, Acknowledged, Bytes, Polls, Waits, Ready;
static ULONGLONG Now;
static Transfer Transfers[2];
#define _In_
#define _Inout_updates_(n)
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_TIMEOUT 1
#define STATUS_IO_TIMEOUT -1
#define SklHdAudBusPrint(...) ((void)0)
#define WdfInterruptAcquireLock(x) ((void)0)
#define WdfInterruptReleaseLock(x) ((void)0)
#define KeClearEvent(x) ((void)0)
#define KeStallExecutionProcessor(x) (Now += (x) * 10)
#define KeQueryInterruptTime() Now
#define mdelay(x) (Now += (x) * 10000)
#define InterlockedExchange(p,v) (*(p) = (v))
#define RtlZeroMemory(p,n) memset(p,0,n)
#define stream_read32(s,r) RegisterValue
#define stream_write32(s,r,v) Write(v)
#define stream_update32(s,r,m,v) Write((RegisterValue & ~(m)) | (v))
#define stream_read8(s,r) (++Bytes, (UINT8)(RegisterValue >> (8 * HDA_REG_##r)))
#define stream_write8(s,r,v) WriteByte(HDA_REG_##r, v)
#define stream_update8(s,r,m,v) stream_write8(s,r,(stream_read8(s,r) & ~(m)) | (v))
static void Write(ULONG Value) { Acknowledged |= Value >> 24; RegisterValue = (RegisterValue & 0xff000000) | (Value & 0xffffff); }
static void WriteByte(unsigned Offset, UINT8 Value)
{
    if (Offset == 3) return;
    ++Bytes;
    RegisterValue = (RegisterValue & ~(255u << (Offset * 8))) | ((ULONG)Value << (Offset * 8));
}
static void HDAFlushRIRB(PFDO_CONTEXT)
{
    ++Polls;
    if (Polls == Ready) Transfers[0].Input.IsValid = 1;
    if (Polls == Ready + 1) Transfers[1].Input.IsValid = 1;
}
static int Wait(void) { ++Waits; return STATUS_TIMEOUT; }
#define KeWaitForSingleObject(...) Wait()
#include "ls7a.h"
#include "ls7a_stream.h"
#include "ls7a_wait.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); ++Failures; } } while (0)
int main()
{
    int Failures = 0;
    Controller Device = {};
    Stream S = {&Device, true, true, nullptr};
    Device.venId = 0x14;
    for (unsigned Id = 0; Id < 2; ++Id) {
        Device.devId = Id ? 0x7a37 : 0x7a07;
        RegisterValue = 0x1c53001e;
        Bytes = Acknowledged = 0;
        hdac_stream_reset(&S);
        CHECK(Bytes == 0 && Acknowledged == 0 && RegisterValue == 0x1c500000);
        Polls = Waits = 0;
        Ready = 3;
        memset(Transfers, 0, sizeof(Transfers));
        CHECK(HDA_WaitForTransfer(&Device, 0, 2, Transfers) == STATUS_SUCCESS);
        CHECK(Polls == 4 && Waits == 0);
        Ready = 0xffffffffu;
        Device.rirb.cmds[0] = Device.rirb.xfer[0] = 1;
        Transfers[0].Input.IsValid = 0;
        CHECK(HDA_WaitForTransfer(&Device, 0, 1, Transfers) == STATUS_IO_TIMEOUT);
        CHECK(!Device.rirb.cmds[0] && !Device.rirb.xfer[0] && Polls < 2000);
    }
    Device.venId = 0x8086;
    Waits = Polls = 0;
    CHECK(HDA_WaitForTransfer(&Device, 0, 1, Transfers) == STATUS_IO_TIMEOUT);
    CHECK(Waits == 1 && !Polls);
    return Failures;
}
