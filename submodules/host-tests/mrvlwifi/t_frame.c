/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Native 802.11 data frame conversion and event parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "t_pre.h"

#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define MRVL_SDIO_TYPE_DATA 0
#define MRVL_SDIO_TYPE_CMD 1
#define MRVL_SDIO_TYPE_EVENT 3
#define MRVL_SDIO_HDR_LEN 4
#define MRVL_SDIO_BLOCK_SIZE 256
#include "frame.h"
#include "mrvlwifi_frame_code.h"

static USHORT Le16(const UCHAR *P) { return (USHORT)(P[0] | (P[1] << 8)); }

static ULONG MakeDot11(UCHAR *F, UCHAR Fc1, const UCHAR *Snap, ULONG Payload)
{
    memset(F, 0, 24);
    F[0] = 0x08; F[1] = Fc1;
    memcpy(F + 4, "\xAA\xAA\xAA\xAA\xAA\xAA", 6);
    memcpy(F + 10, "\x11\x22\x33\x44\x55\x66", 6);
    memcpy(F + 16, "\xDD\xDD\xDD\xDD\xDD\xDD", 6);
    memcpy(F + 24, Snap, 8);
    memset(F + 32, 0x5A, Payload);
    return 32 + Payload;
}

static ULONG MakeRx(UCHAR *P, USHORT Offset, const UCHAR *Eth, ULONG EthLen)
{
    ULONG Total = 4 + Offset + EthLen;
    memset(P, 0, Total + 8);
    P[0] = (UCHAR)Total; P[1] = (UCHAR)(Total >> 8);
    P[2] = MRVL_SDIO_TYPE_DATA;
    P[4 + 2] = (UCHAR)EthLen; P[4 + 3] = (UCHAR)(EthLen >> 8);
    P[4 + 4] = (UCHAR)Offset; P[4 + 5] = (UCHAR)(Offset >> 8);
    P[4 + 11] = 0x6C;
    memcpy(P + 4 + Offset, Eth, EthLen);
    return Total;
}

int main(void)
{
    static UCHAR Frame[1600], Wire[3000], Out[1700], Rx[3000], Eth[1600];
    const UCHAR Bssid[6] = { 9, 8, 7, 6, 5, 4 };
    const UCHAR SnapIp[8] = { 0xAA, 0xAA, 0x03, 0, 0, 0, 0x08, 0x00 };
    const UCHAR SnapEapol[8] = { 0xAA, 0xAA, 0x03, 0, 0, 0, 0x88, 0x8E };
    const UCHAR SnapBridge[8] = { 0xAA, 0xAA, 0x03, 0, 0, 0xF8, 0x80, 0xF3 };
    MRVL_RX_INFO Info;
    ULONG Len, Wlen, Flen, Id;
    USHORT Type;
    NTSTATUS S;

    Len = MakeDot11(Frame, 0x01, SnapIp, 100);
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_SUCCESS && Wlen == 256 && Type == 0x0800);
    CHECK(Le16(Wire) == 4 + 20 + 14 + 100 && Le16(Wire + 2) == 0);
    CHECK(Le16(Wire + 4 + 2) == 114 && Le16(Wire + 4 + 4) == 20);
    CHECK(Wire[4] == 0 && Wire[5] == 0 && Le16(Wire + 4 + 6) == 0);
    CHECK(memcmp(Wire + 24, "\xDD\xDD\xDD\xDD\xDD\xDD", 6) == 0);
    CHECK(memcmp(Wire + 30, "\x11\x22\x33\x44\x55\x66", 6) == 0);
    CHECK(Wire[36] == 0x08 && Wire[37] == 0x00 && Wire[38] == 0x5A && Wire[137] == 0x5A && Wire[138] == 0);

    Len = MakeDot11(Frame, 0x01, SnapEapol, 95);
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_SUCCESS && Type == 0x888E && Wlen == 256 && Wire[36] == 0x88 && Wire[37] == 0x8E);

    Len = MakeDot11(Frame, 0x01, SnapIp, 1500);
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_SUCCESS && Wlen == 1792 && Le16(Wire) == 1538);
    S = MrvlFrameBuildTx(Wire, 1791, Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_BUFFER_TOO_SMALL && Wlen == 0);
    Len = MakeDot11(Frame, 0x01, SnapIp, 1501);
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_INVALID_PARAMETER);

    Len = MakeDot11(Frame, 0x01, SnapBridge, 10);
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_SUCCESS && Type == 0x80F3);

    Len = MakeDot11(Frame, 0x41, SnapIp, 10);
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_INVALID_PARAMETER);
    Len = MakeDot11(Frame, 0x02, SnapIp, 10);
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_INVALID_PARAMETER);
    Len = MakeDot11(Frame, 0x01, SnapIp, 10);
    Frame[0] = 0x88;
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_INVALID_PARAMETER);
    Frame[0] = 0x08; Frame[24] = 0xAB;
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, Len, &Wlen, &Type);
    CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlFrameBuildTx(Wire, sizeof(Wire), Frame, 31, &Wlen, &Type);
    CHECK(S == STATUS_INVALID_PARAMETER);

    memcpy(Eth, "\x66\x55\x44\x33\x22\x11\xAA\xAA\xAA\xAA\xAA\xAA", 12);
    Eth[12] = 0; Eth[13] = 50;
    memcpy(Eth + 14, SnapIp, 8);
    memset(Eth + 22, 0x77, 42);
    Len = MakeRx(Rx, 20, Eth, 64);
    S = MrvlFrameParseRx(Rx, Len, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_SUCCESS && Flen == 24 + 8 + 42 && Info.Rate == 0x6C);
    CHECK(Out[0] == 0x08 && Out[1] == 0x02 && memcmp(Out + 4, Eth, 6) == 0);
    CHECK(memcmp(Out + 10, Bssid, 6) == 0 && memcmp(Out + 16, Eth + 6, 6) == 0);
    CHECK(memcmp(Out + 24, SnapIp, 8) == 0 && Out[32] == 0x77 && Out[73] == 0x77);

    memcpy(Eth + 14, SnapBridge, 8);
    Len = MakeRx(Rx, 20, Eth, 64);
    S = MrvlFrameParseRx(Rx, Len, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_SUCCESS && memcmp(Out + 24, SnapBridge, 8) == 0);

    Eth[12] = 0x08; Eth[13] = 0x06;
    memset(Eth + 14, 0x33, 30);
    Len = MakeRx(Rx, 24, Eth, 44);
    S = MrvlFrameParseRx(Rx, Len, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_SUCCESS && Flen == 24 + 8 + 30);
    CHECK(memcmp(Out + 24, "\xAA\xAA\x03\x00\x00\x00\x08\x06", 8) == 0 && Out[32] == 0x33);

    S = MrvlFrameParseRx(Rx, Len, Bssid, Out, 40, &Flen, &Info);
    CHECK(S == STATUS_BUFFER_TOO_SMALL && Flen == 0);
    S = MrvlFrameParseRx(Rx, 22, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
    S = MrvlFrameParseRx(Rx, Len - 1, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
    Rx[2] = 1;
    S = MrvlFrameParseRx(Rx, Len, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
    Rx[2] = 0;
    Rx[4 + 4] = 18;
    S = MrvlFrameParseRx(Rx, Len, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
    Rx[4 + 4] = 24;
    Rx[4 + 2] = 200;
    S = MrvlFrameParseRx(Rx, Len, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
    Rx[4 + 2] = 13;
    S = MrvlFrameParseRx(Rx, Len, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    memset(Eth, 0, sizeof(Eth));
    Eth[12] = 0x08; Eth[13] = 0x00;
    Len = MakeRx(Rx, 20, Eth, 14 + 1501);
    S = MrvlFrameParseRx(Rx, Len, Bssid, Out, sizeof(Out), &Flen, &Info);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    {
        UCHAR Ev[] = { 12, 0, 3, 0, 8, 0, 0, 0, 1, 0, 0, 0 };

        S = MrvlEventParse(Ev, sizeof(Ev), &Id);
        CHECK(S == STATUS_SUCCESS && Id == 8);
        Ev[4] = 0x2B; Ev[5] = 0x01; Ev[6] = 0x02; Ev[7] = 0x03;
        S = MrvlEventParse(Ev, sizeof(Ev), &Id);
        CHECK(S == STATUS_SUCCESS && Id == 0x0302012B);
        S = MrvlEventParse(Ev, 7, &Id);
        CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR && Id == 0);
        Ev[2] = 1;
        S = MrvlEventParse(Ev, sizeof(Ev), &Id);
        CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
        Ev[2] = 3; Ev[0] = 13;
        S = MrvlEventParse(Ev, sizeof(Ev), &Id);
        CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
        Ev[0] = 7;
        S = MrvlEventParse(Ev, sizeof(Ev), &Id);
        CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
    }

    {
        UCHAR P[64];
        MRVL_RX_PD Pd;
        ULONG Total;

        /* rxpd packet type, sequence number and priority (TID) of a reordered data packet. */
        Total = MakeRx(P, 20, (const UCHAR *)"\x00\x11\x22\x33\x44\x55\x66\x77\x88\x99\xaa\xbb\x08\x00", 14);
        P[4 + 6] = 0x00; P[4 + 7] = 0x00;
        P[4 + 8] = 0x23; P[4 + 9] = 0x0A;
        P[4 + 10] = 5;
        memset(&Pd, 0xCC, sizeof(Pd));
        CHECK(MrvlFrameRxPd(P, Total, &Pd) == STATUS_SUCCESS);
        CHECK(Pd.PktType == 0 && Pd.Seq == 0x0A23 && Pd.Priority == 5);

        /* A BAR carries no Ethernet frame: only its SSN and TID. */
        P[4 + 6] = 0xE7; P[4 + 2] = 0; P[4 + 3] = 0;
        CHECK(MrvlFrameRxPd(P, Total, &Pd) == STATUS_SUCCESS);
        CHECK(Pd.PktType == MRVL_RX_PKT_TYPE_BAR && Pd.Seq == 0x0A23 && Pd.Priority == 5);

        /* Sequence numbers are 12 bits. */
        P[4 + 9] = 0xFA;
        CHECK(MrvlFrameRxPd(P, Total, &Pd) == STATUS_SUCCESS && Pd.Seq == 0x0A23);

        /* Too short for an rxpd, a length past the buffer, or not a data packet. */
        CHECK(MrvlFrameRxPd(P, 4 + MRVL_RXPD_LEN - 1, &Pd) == STATUS_DEVICE_PROTOCOL_ERROR);
        CHECK(Pd.PktType == 0 && Pd.Seq == 0 && Pd.Priority == 0);
        CHECK(MrvlFrameRxPd(P, Total - 1, &Pd) == STATUS_DEVICE_PROTOCOL_ERROR);
        P[2] = MRVL_SDIO_TYPE_EVENT;
        CHECK(MrvlFrameRxPd(P, Total, &Pd) == STATUS_DEVICE_PROTOCOL_ERROR);
        P[2] = MRVL_SDIO_TYPE_DATA;
        P[0] = 4 + MRVL_RXPD_LEN - 1; P[1] = 0;
        CHECK(MrvlFrameRxPd(P, Total, &Pd) == STATUS_DEVICE_PROTOCOL_ERROR);
    }

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
