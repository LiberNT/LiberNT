/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Marvell firmware download against a model of the 88W8797 SDIO function 1 register interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VOID void
#define _In_
#define _Out_
#define _Inout_
#define _In_reads_bytes_(x)
#define _Inout_updates_bytes_(x)
#define FALSE 0
#define TRUE 1
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_DEVICE_DATA_ERROR ((NTSTATUS)0xC000009C)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(d, n) memset((d), 0, (n))
typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, *PULONG;
typedef int NTSTATUS;
typedef int BOOLEAN, *PBOOLEAN;
typedef void *PVOID;

static int Failures;
static int Checks;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define ASSERT(c) CHECK(c)

#include "fwdl.h"
#include "mrvlwifi_fwdl_code.h"

#define MODEL_MAX_ASKS 64
#define MODEL_IMAGE_MAX 20000

typedef struct
{
    ULONG Asks[MODEL_MAX_ASKS];
    ULONG AskCount;
    ULONG AskIndex;
    int CrcAfterAsk;
    int CrcTimes;
    int CrcPending;
    int NeverReady;
    int ZeroAsk;
    int FailWriteAt;
    int WriteCount;
    ULONG Received;
    UCHAR Data[MODEL_IMAGE_MAX];
    ULONG ExpectedLen;
    int StatusReadsToReady;
    int StatusReads;
    int Running;
    int ConfigReset;
    ULONG Port;
    int BadPort;
    ULONG PollReads;
    ULONG LastWriteLength;
    int PadDirty;
} CARD;

static CARD Card;

static ULONG CurrentAsk(void)
{
    if (Card.ZeroAsk)
        return 0;
    if (Card.CrcPending)
        return Card.Asks[Card.AskIndex % Card.AskCount] | 1;
    return Card.Asks[Card.AskIndex % Card.AskCount];
}

static NTSTATUS RdReg(PVOID Ctx, ULONG Reg, PUCHAR Value)
{
    (void)Ctx;
    switch (Reg)
    {
        case 0x30: Card.PollReads++; *Value = Card.NeverReady ? 0 : 0x0D; return STATUS_SUCCESS;
        case 0x40: *Value = (UCHAR)(CurrentAsk() & 0xFF); return STATUS_SUCCESS;
        case 0x41: *Value = (UCHAR)(CurrentAsk() >> 8); return STATUS_SUCCESS;
        case 0x60:
            Card.StatusReads++;
            if (Card.Running || (Card.Received >= Card.ExpectedLen && Card.StatusReads > Card.StatusReadsToReady))
                *Value = 0xDC;
            else
                *Value = 0;
            return STATUS_SUCCESS;
        case 0x61:
            if (Card.Running || (Card.Received >= Card.ExpectedLen && Card.StatusReads > Card.StatusReadsToReady))
                *Value = 0xFE;
            else
                *Value = 0;
            return STATUS_SUCCESS;
        case 0x78: *Value = (UCHAR)(Card.Port & 0xFF); return STATUS_SUCCESS;
        case 0x79: *Value = (UCHAR)((Card.Port >> 8) & 0xFF); return STATUS_SUCCESS;
        case 0x7A: *Value = (UCHAR)((Card.Port >> 16) & 0xFF); return STATUS_SUCCESS;
    }
    *Value = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS WrReg(PVOID Ctx, ULONG Reg, UCHAR Value)
{
    (void)Ctx;
    if (Reg == 0x00 && Value == 0x04)
        Card.ConfigReset = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS WrPort(PVOID Ctx, ULONG Port, const UCHAR *Buf, ULONG Len)
{
    ULONG Ask;

    (void)Ctx;
    Card.WriteCount++;
    Card.LastWriteLength = Len;
    if (Port != Card.Port)
        Card.BadPort = 1;
    if (Len % MRVL_SDIO_BLOCK_SIZE)
        Card.BadPort = 1;
    if (Card.FailWriteAt && Card.WriteCount == Card.FailWriteAt)
        return STATUS_UNSUCCESSFUL;

    Ask = Card.Asks[Card.AskIndex % Card.AskCount];

    if (Card.CrcPending)
    {
        Card.CrcTimes--;
        if (Card.CrcTimes > 0)
            return STATUS_SUCCESS;
        Card.CrcPending = 0;
    }
    else if (Card.CrcAfterAsk == (int)Card.AskIndex && Card.CrcTimes > 0)
    {
        Card.CrcAfterAsk = -1;
        Card.CrcPending = 1;
        return STATUS_SUCCESS;
    }

    if (Card.Received + Ask > MODEL_IMAGE_MAX)
        return STATUS_UNSUCCESSFUL;
    if (Card.ExpectedLen - Card.Received < Ask || Card.Received >= Card.ExpectedLen)
    {
        ULONG Used = Card.Received >= Card.ExpectedLen ? 0 : Card.ExpectedLen - Card.Received;
        ULONG k;

        for (k = Used; k < Len; k++)
            if (Buf[k] != 0)
                Card.PadDirty = 1;
    }
    memcpy(Card.Data + Card.Received, Buf, Ask > Len ? Len : Ask);
    Card.Received += Ask;
    Card.AskIndex++;
    return STATUS_SUCCESS;
}

static void Dly(PVOID Ctx, ULONG Us)
{
    (void)Ctx;
    (void)Us;
}

static const MRVL_SDIO_REGS Regs = MRVL_SDIO_REGS_87XX;
static const MRVL_SDIO_OPS Ops = { RdReg, WrReg, WrPort, Dly };
static UCHAR Scratch[MRVL_FW_SCRATCH_SIZE];
static UCHAR Image[MODEL_IMAGE_MAX];

static void Setup(ULONG ImageLen, const ULONG *Asks, ULONG AskCount)
{
    ULONG i;

    memset(&Card, 0, sizeof(Card));
    memcpy(Card.Asks, Asks, AskCount * sizeof(ULONG));
    Card.AskCount = AskCount;
    Card.CrcAfterAsk = -1;
    Card.Port = 0x010000;
    Card.ExpectedLen = ImageLen;
    Card.StatusReadsToReady = 3;
    for (i = 0; i < ImageLen; i++)
        Image[i] = (UCHAR)(i * 7 + 3);
}

static int ContentMatches(ULONG ImageLen)
{
    return Card.Received >= ImageLen && memcmp(Card.Data, Image, ImageLen) == 0;
}

int main(void)
{
    BOOLEAN Already;
    NTSTATUS S;
    ULONG Port;
    static const ULONG Even[] = { 512, 768, 1024, 2304 };
    static const ULONG Odd[] = { 600, 1000, 2312 };
    static const ULONG Huge[] = { 2314 };
    static const ULONG Small[] = { 256 };

    Setup(5000, Even, 4);
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 5000, Scratch, &Already);
    CHECK(S == STATUS_SUCCESS);
    CHECK(!Already);
    CHECK(ContentMatches(5000));
    CHECK(!Card.BadPort);
    CHECK(!Card.PadDirty);

    Setup(7001, Odd, 3);
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 7001, Scratch, &Already);
    CHECK(S == STATUS_SUCCESS);
    CHECK(ContentMatches(7001));
    CHECK(!Card.BadPort);

    Setup(100, Small, 1);
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 100, Scratch, &Already);
    CHECK(S == STATUS_SUCCESS);
    CHECK(Card.WriteCount == 1);
    CHECK(Card.LastWriteLength == 256);

    Setup(5000, Even, 4);
    Card.Running = 1;
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 5000, Scratch, &Already);
    CHECK(S == STATUS_SUCCESS);
    CHECK(Already);
    CHECK(Card.WriteCount == 0);

    Setup(5000, Even, 4);
    Card.CrcAfterAsk = 1;
    Card.CrcTimes = 2;
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 5000, Scratch, &Already);
    CHECK(S == STATUS_SUCCESS);
    CHECK(ContentMatches(5000));
    CHECK(Card.WriteCount == 5 + 2);

    Setup(5000, Even, 4);
    Card.CrcAfterAsk = 1;
    Card.CrcTimes = 3;
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 5000, Scratch, &Already);
    CHECK(S == STATUS_DEVICE_DATA_ERROR);

    Setup(5000, Huge, 1);
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 5000, Scratch, &Already);
    CHECK(S == STATUS_DEVICE_DATA_ERROR);
    CHECK(Card.WriteCount == 0);

    Setup(5000, Even, 4);
    Card.NeverReady = 1;
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 5000, Scratch, &Already);
    CHECK(S == STATUS_IO_TIMEOUT);
    CHECK(Card.PollReads == MRVL_FW_MAX_POLL_TRIES);

    Setup(5000, Even, 4);
    Card.ZeroAsk = 1;
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 5000, Scratch, &Already);
    CHECK(S == STATUS_IO_TIMEOUT);
    CHECK(Card.WriteCount == 0);

    Setup(5000, Even, 4);
    Card.StatusReadsToReady = 1000;
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 5000, Scratch, &Already);
    CHECK(S == STATUS_IO_TIMEOUT);
    CHECK(ContentMatches(5000));

    Setup(5000, Even, 4);
    Card.FailWriteAt = 2;
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 5000, Scratch, &Already);
    CHECK(S == STATUS_UNSUCCESSFUL);
    CHECK(Card.ConfigReset);

    Setup(5000, Even, 4);
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, Image, 0, Scratch, &Already);
    CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlFwDownload(&Regs, &Ops, NULL, Card.Port, NULL, 10, Scratch, &Already);
    CHECK(S == STATUS_INVALID_PARAMETER);
    CHECK(Card.WriteCount == 0);

    Setup(100, Small, 1);
    S = MrvlSdioReadIoPort(&Regs, &Ops, NULL, &Port);
    CHECK(S == STATUS_SUCCESS);
    CHECK(Port == 0x010000);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
