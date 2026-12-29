/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell scan command construction and scan response parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <string.h>

#define VOID void
#define _In_
#define _Out_
#define _Inout_
#define _In_reads_(x)
#define _In_reads_bytes_(x)
#define _In_reads_bytes_opt_(x)
#define _Out_writes_bytes_(x)
#define _Out_writes_to_(x, y)
#define FALSE 0
#define TRUE 1
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_DEVICE_PROTOCOL_ERROR ((NTSTATUS)0xC000038D)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(d, n) memset((d), 0, (n))
typedef unsigned char UCHAR, *PUCHAR;
typedef unsigned short USHORT, *PUSHORT;
typedef unsigned int ULONG, *PULONG;
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
typedef int LONG;
typedef int NTSTATUS;
typedef int BOOLEAN;
typedef void *PVOID;

static int Failures;
static int Checks;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define ASSERT(c) CHECK(c)

#define MRVL_ADDRESS_LENGTH 6
#define MRVL_CMD_MAX_BODY 2296
#include "scan.h"

static const UCHAR MrvlScanRates[] = MRVL_SCAN_RATES_INIT;
#include "mrvlwifi_scan_code.h"

static int InRange(UCHAR Ch, UCHAR First, UCHAR Last)
{
    return Ch >= First && Ch <= Last && (Ch - First) % 4 == 0;
}

/* The channel table: 2.4 GHz 1-11 active; every 5 GHz channel passive. The driver knows no country, so it follows
 * the world regulatory domain (wireless-regdb country 00: all of 5170-5835 MHz NO-IR), which also keeps it silent on
 * the DFS channels 52-64 and 100-140 until it has heard the AP (ETSI EN 301 893 4.2.6). */
static void TestChannelTable(void)
{
    ULONG i, Count24 = 0, Count5 = 0, Passive = 0;

    CHECK(MRVL_SCAN_CHANNEL_COUNT == 35);
    CHECK(sizeof(MrvlScanChannels) / sizeof(MrvlScanChannels[0]) == MRVL_SCAN_CHANNEL_COUNT);
    for (i = 0; i < MRVL_SCAN_CHANNEL_COUNT; i++)
    {
        const MRVL_SCAN_CHANNEL *C = &MrvlScanChannels[i];
        int Dfs = InRange(C->Number, 52, 64) || InRange(C->Number, 100, 140);

        if (C->Band == MRVL_SCAN_BAND_2GHZ)
        {
            Count24++;
            CHECK(C->Number == Count24);
            CHECK(!C->Passive);
        }
        else
        {
            CHECK(C->Band == MRVL_SCAN_BAND_5GHZ);
            CHECK(Dfs || InRange(C->Number, 36, 48) || InRange(C->Number, 149, 165));
            CHECK(C->Passive);
            CHECK(Count5 == 0 || C->Number > MrvlScanChannels[i - 1].Number);
            Count5++;
        }
        Passive += C->Passive != 0;
    }
    CHECK(Count24 == 11);
    CHECK(Count5 == 24);
    CHECK(Passive == 24);
}

/* A passive channel entry sets scan mode bit 0 and dwells 110 ms, a beacon interval of 100 TU plus margin (mwifiex
 * MWIFIEX_PASSIVE_SCAN_CHAN_TIME); an active one keeps 40 ms. */
static void TestPassiveEntry(void)
{
    UCHAR Buf[256];
    ULONG Len;
    MRVL_SCAN_CHANNEL Ch[3] = { { MRVL_SCAN_BAND_5GHZ, 52, TRUE }, { MRVL_SCAN_BAND_5GHZ, 36, FALSE }, { MRVL_SCAN_BAND_5GHZ, 140, TRUE } };

    CHECK(MrvlScanBuild(Buf, sizeof(Buf), NULL, 0, Ch, 3, &Len) == STATUS_SUCCESS);
    CHECK(Buf[11] == 1 && Buf[12] == 52 && Buf[13] == (MRVL_SCAN_MODE_PASSIVE | MRVL_SCAN_MODE_DISABLE_FILT));
    CHECK(Buf[14] == 0 && Buf[15] == 0 && Buf[16] == 110 && Buf[17] == 0);
    CHECK(Buf[18] == 1 && Buf[19] == 36 && Buf[20] == MRVL_SCAN_MODE_DISABLE_FILT);
    CHECK(Buf[23] == 40 && Buf[24] == 0);
    CHECK(Buf[25] == 1 && Buf[26] == 140 && Buf[27] == (MRVL_SCAN_MODE_PASSIVE | MRVL_SCAN_MODE_DISABLE_FILT));
    CHECK(Buf[30] == 110 && Buf[31] == 0);

    /* A directed scan does not make a passive channel active. */
    CHECK(MrvlScanBuild(Buf, sizeof(Buf), (const UCHAR *)"Net", 3, Ch, 1, &Len) == STATUS_SUCCESS);
    CHECK(Buf[19] == 1 && Buf[20] == 52 && Buf[21] == (MRVL_SCAN_MODE_PASSIVE | MRVL_SCAN_MODE_DISABLE_FILT));
    CHECK(Buf[24] == 110 && Buf[25] == 0);
}

static ULONG AddBss(UCHAR *B, ULONG Off, const UCHAR *Bssid, UCHAR Rssi, USHORT Beacon, USHORT Cap, const UCHAR *Ie, ULONG IeLen)
{
    ULONG Size = 19 + IeLen;
    B[Off] = (UCHAR)Size; B[Off + 1] = (UCHAR)(Size >> 8);
    memcpy(B + Off + 2, Bssid, 6);
    B[Off + 8] = Rssi;
    memset(B + Off + 9, 0, 8);
    B[Off + 9] = 0x11;
    B[Off + 17] = (UCHAR)Beacon; B[Off + 18] = (UCHAR)(Beacon >> 8);
    B[Off + 19] = (UCHAR)Cap; B[Off + 20] = (UCHAR)(Cap >> 8);
    memcpy(B + Off + 21, Ie, IeLen);
    return Off + 2 + Size;
}

int main(void)
{
    UCHAR Buf[2400];
    ULONG Len, Count, Total, i;
    MRVL_SCAN_CHANNEL Ch[4] = { {0, 1, FALSE}, {0, 6, FALSE}, {0, 11, FALSE}, {1, 36, FALSE} };
    NTSTATUS S;
    static MRVL_BSS_ENTRY E[4];
    UCHAR Ie1[] = { 0, 4, 'T', 'e', 's', 't', 1, 2, 0x82, 0x84, 3, 1, 6 };
    UCHAR Ie2[] = { 0, 0, 1, 1, 0x82 };
    UCHAR Bad[] = { 0, 9, 'x' };
    UCHAR Mac1[6] = {1, 2, 3, 4, 5, 6}, Mac2[6] = {6, 5, 4, 3, 2, 1};
    UCHAR Rsp[512];

    S = MrvlScanBuild(Buf, sizeof(Buf), NULL, 0, Ch, 4, &Len);
    CHECK(S == STATUS_SUCCESS);
    CHECK(Len == 7 + 4 + 28 + 4 + 12);
    CHECK(Buf[0] == 3);
    for (i = 1; i < 7; i++) CHECK(Buf[i] == 0);
    CHECK(Buf[7] == 0x01 && Buf[8] == 0x01 && Buf[9] == 28 && Buf[10] == 0);
    CHECK(Buf[11] == 0 && Buf[12] == 1 && Buf[13] == 2);
    CHECK(Buf[14] == 0 && Buf[15] == 0 && Buf[16] == 40 && Buf[17] == 0);
    CHECK(Buf[11 + 21] == 1 && Buf[11 + 22] == 36);
    CHECK(Buf[39] == 0x01 && Buf[40] == 0x00 && Buf[41] == 12 && Buf[42] == 0);
    CHECK(Buf[43] == 0x82 && Buf[54] == 0x6C);

    S = MrvlScanBuild(Buf, sizeof(Buf), (const UCHAR *)"Net", 3, Ch, 1, &Len);
    CHECK(S == STATUS_SUCCESS);
    CHECK(Buf[7] == 0x12 && Buf[8] == 0x01 && Buf[9] == 4 && Buf[10] == 0);
    CHECK(Buf[11] == 0 && memcmp(Buf + 12, "Net", 3) == 0);
    CHECK(Buf[15] == 0x01 && Buf[16] == 0x01 && Buf[17] == 7);
    CHECK(Len == 7 + 8 + 4 + 7 + 4 + 12);

    S = MrvlScanBuild(Buf, sizeof(Buf), NULL, 0, Ch, 0, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER && Len == 0);
    S = MrvlScanBuild(Buf, sizeof(Buf), NULL, 0, Ch, 15, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlScanBuild(Buf, sizeof(Buf), (const UCHAR *)"0123456789012345678901234567890123", 34, Ch, 1, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlScanBuild(Buf, 20, NULL, 0, Ch, 4, &Len);
    CHECK(S == STATUS_BUFFER_TOO_SMALL && Len == 0);
    Ch[0].Number = 0;
    S = MrvlScanBuild(Buf, sizeof(Buf), NULL, 0, Ch, 4, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);
    Ch[0].Number = 1; Ch[1].Band = 2;
    S = MrvlScanBuild(Buf, sizeof(Buf), NULL, 0, Ch, 4, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);

    memset(Rsp, 0, sizeof(Rsp));
    Total = 3;
    Total = AddBss(Rsp, Total, Mac1, 57, 100, 0x0431, Ie1, sizeof(Ie1));
    Total = AddBss(Rsp, Total, Mac2, 80, 102, 0x0001, Ie2, sizeof(Ie2));
    Rsp[0] = (UCHAR)(Total - 3); Rsp[1] = (UCHAR)((Total - 3) >> 8);
    Rsp[2] = 2;
    S = MrvlScanParse(Rsp, Total, 9, E, 4, &Count);
    CHECK(S == STATUS_SUCCESS && Count == 2);
    CHECK(memcmp(E[0].Bssid, Mac1, 6) == 0 && E[0].RssiDbm == -57);
    CHECK(E[0].BeaconPeriod == 100 && E[0].Capability == 0x0431 && E[0].Timestamp == 0x11);
    CHECK(E[0].Channel == 6 && E[0].SsidLength == 4 && memcmp(E[0].Ssid, "Test", 4) == 0);
    CHECK(E[0].IeLength == sizeof(Ie1) && memcmp(E[0].Ie, Ie1, sizeof(Ie1)) == 0);
    CHECK(E[1].Channel == 9 && E[1].SsidLength == 0 && E[1].RssiDbm == -80 && E[1].IeLength == sizeof(Ie2));

    S = MrvlScanParse(Rsp, Total, 9, E, 1, &Count);
    CHECK(S == STATUS_SUCCESS && Count == 1);

    S = MrvlScanParse(Rsp, Total - 1, 9, E, 4, &Count);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR && Count == 0);
    S = MrvlScanParse(Rsp, 2, 9, E, 4, &Count);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    Rsp[2] = 65;
    S = MrvlScanParse(Rsp, Total, 9, E, 4, &Count);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);
    Rsp[2] = 2;

    Rsp[3] = 18;
    S = MrvlScanParse(Rsp, Total, 9, E, 4, &Count);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    memset(Rsp, 0, sizeof(Rsp));
    Total = AddBss(Rsp, 3, Mac1, 40, 100, 1, Bad, sizeof(Bad));
    Rsp[0] = (UCHAR)(Total - 3); Rsp[2] = 1;
    S = MrvlScanParse(Rsp, Total, 1, E, 4, &Count);
    CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR);

    {
        static UCHAR Big[600];
        static UCHAR Long[700];
        ULONG Off = 0, n = 0;
        while (Off + 34 <= 580)
        {
            Big[Off] = 221; Big[Off + 1] = 32;
            memset(Big + Off + 2, 'a' + (n % 26), 32);
            Off += 34; n++;
        }
        memset(Long, 0, sizeof(Long));
        Total = AddBss(Long, 3, Mac1, 40, 100, 1, Big, Off);
        Long[0] = (UCHAR)(Total - 3); Long[1] = (UCHAR)((Total - 3) >> 8); Long[2] = 1;
        S = MrvlScanParse(Long, Total, 1, E, 4, &Count);
        CHECK(S == STATUS_SUCCESS && Count == 1);
        CHECK(E[0].IeLength == 15 * 34);
        CHECK(memcmp(E[0].Ie, Big, E[0].IeLength) == 0);
    }

    TestChannelTable();
    TestPassiveEntry();

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
