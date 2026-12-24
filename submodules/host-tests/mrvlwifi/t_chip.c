/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell polled host command exchange and hardware specification parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "t_pre.h"

#define NTAPI
#define _Out_opt_
#define _Out_writes_bytes_to_opt_(x, y)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define NDEBUG
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3)
#define STATUS_NO_MORE_ENTRIES ((NTSTATUS)0x8000001A)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
typedef const char *PCSTR;
typedef unsigned char KIRQL;
typedef struct { int Held; } KMUTEX;
enum { Executive, KernelMode };

static KIRQL KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }
static NTSTATUS KeWaitForSingleObject(KMUTEX *M, int R, int Mode, BOOLEAN A, PVOID T)
{
    (void)R; (void)Mode; (void)A; (void)T;
    CHECK(M->Held == 0);
    M->Held = 1;
    return STATUS_SUCCESS;
}
static LONG KeReleaseMutex(KMUTEX *M, BOOLEAN Wait) { (void)Wait; CHECK(M->Held == 1); M->Held = 0; return 0; }

#include "fwdl.h"
#include "cmd.h"
#include "port.h"
#include "ps.h"
#include "mrvlwifi_chip_defs.h"

typedef struct _MRVL_ADAPTER
{
    int Sdio;
    MRVL_PORTS Ports;
    ULONG IoPort;
    KMUTEX CmdLock;
    USHORT CmdSequence;
    PUCHAR CmdBuffer;
    PUCHAR RespBuffer;
    UCHAR PermanentAddress[MRVL_ADDRESS_LENGTH];
    UCHAR CurrentAddress[MRVL_ADDRESS_LENGTH];
    ULONG FwRelease;
    USHORT MpEndPort;
    ULONG FwCapInfo;
    ULONG Dot11nDevCap;
    UCHAR DevMcsSupport;
    volatile LONG PsState;
} MRVL_ADAPTER, *PMRVL_ADAPTER;

/* Scripted card: the response to the last written command shows up on the given drain, built from that command. */
static MRVL_ADAPTER Adapter;
static UCHAR CmdBuffer[MRVL_CMD_WIRE_MAX];
static UCHAR RespBuffer[MRVL_FW_SCRATCH_SIZE];
static ULONG Writes, Drains, Delays, IndicateRxCalls;
static ULONG RespondOnDrain;
static NTSTATUS WriteStatus, DrainStatus;
static USHORT RespSeqDelta, RespResult;
static UCHAR RespBody[128];
static ULONG RespBodyLength;
static ULONG LastPort;

static USHORT Le16(const UCHAR *P) { return (USHORT)(P[0] | (P[1] << 8)); }

static NTSTATUS StubWritePort(PVOID Context, ULONG Port, const UCHAR *Buffer, ULONG Length)
{
    (void)Context; (void)Length;
    CHECK(Adapter.CmdLock.Held == 1);
    CHECK(Buffer == Adapter.CmdBuffer);
    Writes++;
    LastPort = Port;
    return WriteStatus;
}
static VOID StubDelay(PVOID Context, ULONG Microseconds) { (void)Context; (void)Microseconds; Delays++; }
static const MRVL_SDIO_OPS MrvlSdioOps = { NULL, NULL, StubWritePort, StubDelay };

static NTSTATUS MrvlIoDrain(PMRVL_ADAPTER A, PBOOLEAN Got)
{
    ULONG Size = MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN + RespBodyLength;
    USHORT Cmd = Le16(A->CmdBuffer + 4) | MRVL_CMD_RET_BIT;
    USHORT Seq = (USHORT)(Le16(A->CmdBuffer + 8) + RespSeqDelta);

    CHECK(A->CmdLock.Held == 1);
    *Got = FALSE;
    Drains++;
    if (!NT_SUCCESS(DrainStatus))
        return DrainStatus;
    if (Drains != RespondOnDrain)
        return STATUS_SUCCESS;
    memset(A->RespBuffer, 0, MRVL_FW_SCRATCH_SIZE);
    A->RespBuffer[0] = (UCHAR)Size; A->RespBuffer[1] = (UCHAR)(Size >> 8);
    A->RespBuffer[2] = MRVL_SDIO_TYPE_CMD;
    A->RespBuffer[4] = (UCHAR)Cmd; A->RespBuffer[5] = (UCHAR)(Cmd >> 8);
    A->RespBuffer[6] = (UCHAR)(Size - 4); A->RespBuffer[7] = (UCHAR)((Size - 4) >> 8);
    A->RespBuffer[8] = (UCHAR)Seq; A->RespBuffer[9] = (UCHAR)(Seq >> 8);
    A->RespBuffer[10] = (UCHAR)RespResult; A->RespBuffer[11] = (UCHAR)(RespResult >> 8);
    memcpy(A->RespBuffer + 12, RespBody, RespBodyLength);
    *Got = TRUE;
    return STATUS_SUCCESS;
}
static VOID MrvlIoIndicateRx(PMRVL_ADAPTER A) { CHECK(A->CmdLock.Held == 0); IndicateRxCalls++; }
static NTSTATUS MrvlPsWakeLocked(PMRVL_ADAPTER A, ULONG TimeoutMs) { (void)TimeoutMs; CHECK(A->CmdLock.Held == 1); return STATUS_SUCCESS; }
static VOID MrvlIoWake(PMRVL_ADAPTER A) { (void)A; CHECK(0); }

#include "mrvlwifi_chip_cmd.h"
#include "mrvlwifi_chip_port.h"
#include "mrvlwifi_chip_code.h"

static void Reset(void)
{
    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.CmdBuffer = CmdBuffer;
    Adapter.RespBuffer = RespBuffer;
    Adapter.IoPort = 0x10000;
    MrvlPortsInit(&Adapter.Ports, 1, 1, 0xFFFE);
    Writes = Drains = Delays = IndicateRxCalls = 0;
    RespondOnDrain = 1;
    WriteStatus = DrainStatus = STATUS_SUCCESS;
    RespSeqDelta = RespResult = 0;
    RespBodyLength = 0;
}

static void TestExchange(void)
{
    UCHAR Body[4] = { 1, 2, 3, 4 };
    UCHAR Out[8];
    ULONG OutLength;
    ULONG i;

    /* The response arrives on the third poll: success, body copied, polls bounded by the delay between them. */
    Reset();
    RespondOnDrain = 3;
    RespBodyLength = 6;
    for (i = 0; i < 6; i++)
        RespBody[i] = (UCHAR)(0xA0 + i);
    memset(Out, 0xEE, sizeof(Out));
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength) == STATUS_SUCCESS);
    CHECK(Writes == 1);
    CHECK(LastPort == Adapter.IoPort + MRVL_CTRL_PORT);
    CHECK(Drains == 3);
    CHECK(Delays == 2);
    CHECK(OutLength == 6);
    CHECK(memcmp(Out, RespBody, 6) == 0);
    CHECK(Out[6] == 0xEE);
    CHECK(Adapter.CmdSequence == 1);
    CHECK(Adapter.CmdLock.Held == 0);
    CHECK(IndicateRxCalls == 1);

    /* A longer response is cut to the caller's buffer. */
    Reset();
    RespBodyLength = 12;
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, 4, &OutLength) == STATUS_SUCCESS);
    CHECK(OutLength == 4);

    /* Each command takes the next sequence number. */
    Drains = 0;
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, NULL, 0, NULL) == STATUS_SUCCESS);
    CHECK(Adapter.CmdSequence == 2);
    CHECK(Le16(CmdBuffer + 8) == 2);

    /* No response: STATUS_IO_TIMEOUT after the poll budget of the timeout, lock released, no output. */
    Reset();
    RespondOnDrain = 0;
    OutLength = 99;
    CHECK(MrvlCmdExchangeTimeout(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength, 100) == STATUS_IO_TIMEOUT);
    CHECK(Drains == 100 / (MRVL_CMD_POLL_DELAY_US / 1000) + 1);
    CHECK(Delays == 100 / (MRVL_CMD_POLL_DELAY_US / 1000));
    CHECK(OutLength == 0);
    CHECK(Adapter.CmdLock.Held == 0);
    CHECK(IndicateRxCalls == 1);

    /* The command write fails: no poll. */
    Reset();
    WriteStatus = STATUS_DEVICE_NOT_READY;
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength) == STATUS_DEVICE_NOT_READY);
    CHECK(Drains == 0);
    CHECK(Adapter.CmdLock.Held == 0);

    /* A poll fails: its status comes back. */
    Reset();
    DrainStatus = STATUS_DEVICE_NOT_READY;
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, NULL, 0, NULL) == STATUS_DEVICE_NOT_READY);
    CHECK(Drains == 1);
    CHECK(Adapter.CmdLock.Held == 0);

    /* The firmware reports a failure: STATUS_UNSUCCESSFUL and nothing copied. */
    Reset();
    RespResult = 1;
    RespBodyLength = 6;
    OutLength = 99;
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength) == STATUS_UNSUCCESSFUL);
    CHECK(OutLength == 0);

    /* A response for another sequence number (a late answer to an earlier command) is not taken as this one's. */
    Reset();
    RespSeqDelta = 0xFFFF;
    RespBodyLength = 6;
    OutLength = 99;
    CHECK(!NT_SUCCESS(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, Out, sizeof(Out), &OutLength)));
    CHECK(OutLength == 0);
    CHECK(Adapter.CmdLock.Held == 0);
}

static void TestHardwareSpec(void)
{
    ULONG i;

    Reset();
    RespBodyLength = MRVL_HW_SPEC_BODY_LENGTH;
    memset(RespBody, 0, sizeof(RespBody));
    for (i = 0; i < 6; i++)
        RespBody[MRVL_HW_SPEC_ADDRESS_OFFSET + i] = (UCHAR)(0x10 + i);
    RespBody[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 0] = 0x3B;
    RespBody[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 1] = 0x1D;
    RespBody[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 2] = 0x44;
    RespBody[MRVL_HW_SPEC_FW_RELEASE_OFFSET + 3] = 0x0E;
    RespBody[MRVL_HW_SPEC_MP_END_PORT_OFFSET] = 16;
    CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_SUCCESS);
    for (i = 0; i < 6; i++)
    {
        CHECK(Adapter.PermanentAddress[i] == 0x10 + i);
        CHECK(Adapter.CurrentAddress[i] == 0x10 + i);
    }
    CHECK(Adapter.FwRelease == 0x0E441D3B);
    CHECK(Adapter.MpEndPort == 16);
    CHECK(Adapter.Ports.EndPort == 16);

    /* Too short to hold the end port: protocol error, the adapter keeps no address. */
    Reset();
    RespBodyLength = MRVL_HW_SPEC_MIN_LENGTH - 1;
    CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_DEVICE_PROTOCOL_ERROR);
    CHECK(Adapter.PermanentAddress[0] == 0);

    /* An end port the port scheme cannot use fails the bring-up. */
    Reset();
    RespBodyLength = MRVL_HW_SPEC_BODY_LENGTH;
    memset(RespBody, 0, sizeof(RespBody));
    RespBody[MRVL_HW_SPEC_MP_END_PORT_OFFSET] = MRVL_MAX_PORTS + 1;
    CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_INVALID_PARAMETER);
}

static void TestHardwareSpecHt(void)
{
    /* GET_HW_SPEC body the Surface RT 88W8797 returned (W14.68.29.p59), address zeroed. */
    static const UCHAR Surface[MRVL_HW_SPEC_BODY_LENGTH] = {
        0x02, 0x00, 0x10, 0x00, 0x00, 0x00, 0x40, 0x00, 0, 0, 0, 0, 0, 0, 0x30, 0x00,
        0x02, 0x00, 0x1d, 0x44, 0x0e, 0x3b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0xa3, 0x0f, 0x00, 0x00, 0x33, 0x00, 0x83, 0x25, 0x22, 0x10, 0x00, 0x0e, 0x00, 0x00,
    };

    Reset();
    RespBodyLength = MRVL_HW_SPEC_BODY_LENGTH;
    memset(RespBody, 0, sizeof(RespBody));
    memcpy(RespBody, Surface, sizeof(Surface));
    CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_SUCCESS);
    CHECK(Adapter.FwCapInfo == 0x00000FA3);
    CHECK(Adapter.Dot11nDevCap == 0x25830033);
    CHECK(Adapter.DevMcsSupport == 0x22);
    CHECK(Adapter.MpEndPort == 16);
    CHECK(Adapter.FwRelease == 0x3b0e441d);

    /* The shortest body still carries the 11n capabilities, which end before the end port. */
    Reset();
    RespBodyLength = MRVL_HW_SPEC_MIN_LENGTH;
    memcpy(RespBody, Surface, sizeof(Surface));
    CHECK(MrvlGetHardwareSpec(&Adapter) == STATUS_SUCCESS);
    CHECK(Adapter.FwCapInfo == 0x00000FA3 && Adapter.Dot11nDevCap == 0x25830033 && Adapter.DevMcsSupport == 0x22);
}

static void TestSequenceBss(void)
{
    UCHAR Body[4] = { 0 };
    ULONG i, Bad = 0, Failed = 0;
    USHORT Prev, Seq;

    /* Bits 8-15 of the sequence field select the firmware BSS (number, then type): every command addresses station BSS 0, past 255 and 4095 commands too. */
    Reset();
    Prev = 0;
    for (i = 0; i < 0x1100; i++)
    {
        Drains = 0;
        if (MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, 4, NULL, 0, NULL) != STATUS_SUCCESS)
            Failed++;
        Seq = Le16(CmdBuffer + 8);
        if ((Seq & 0xFF00) != 0 || Seq == Prev)
            Bad++;
        Prev = Seq;
    }
    CHECK(Failed == 0);
    CHECK(Bad == 0);
}

int main(void)
{
    TestExchange();
    TestSequenceBss();
    TestHardwareSpec();
    TestHardwareSpecHt();
    printf("mrvlwifi chip: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
