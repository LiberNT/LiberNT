/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell key material command construction
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "t_pre.h"

#define MRVL_TLV_HDR_LEN 4
#include "key.h"
#include "mrvlwifi_key_code.h"

static USHORT Le16(const UCHAR *P) { return (USHORT)(P[0] | (P[1] << 8)); }

int main(void)
{
    UCHAR Buf[64], Key[32];
    ULONG Len, i;
    NTSTATUS S;

    for (i = 0; i < sizeof(Key); i++) Key[i] = (UCHAR)(0xA0 + i);

    S = MrvlKeyBuild(Buf, sizeof(Buf), MRVL_KEY_TYPE_AES, TRUE, TRUE, Key, 16, &Len);
    CHECK(S == STATUS_SUCCESS && Len == 2 + 4 + 6 + 16);
    CHECK(Le16(Buf) == 1 && Le16(Buf + 2) == 0x0100 && Le16(Buf + 4) == 22);
    CHECK(Le16(Buf + 6) == 2 && Le16(Buf + 8) == (0x02 | 0x04) && Le16(Buf + 10) == 16);
    CHECK(memcmp(Buf + 12, Key, 16) == 0);

    S = MrvlKeyBuild(Buf, sizeof(Buf), MRVL_KEY_TYPE_AES, FALSE, TRUE, Key, 16, &Len);
    CHECK(S == STATUS_SUCCESS && Le16(Buf + 8) == (0x01 | 0x04));
    S = MrvlKeyBuild(Buf, sizeof(Buf), MRVL_KEY_TYPE_AES, FALSE, FALSE, Key, 16, &Len);
    CHECK(S == STATUS_SUCCESS && Le16(Buf + 8) == 0x01);
    S = MrvlKeyBuild(Buf, sizeof(Buf), MRVL_KEY_TYPE_TKIP, TRUE, TRUE, Key, 32, &Len);
    CHECK(S == STATUS_SUCCESS && Len == 2 + 4 + 6 + 32 && Le16(Buf + 4) == 38 && Le16(Buf + 6) == 1 && Le16(Buf + 10) == 32);
    CHECK(memcmp(Buf + 12, Key, 32) == 0);

    S = MrvlKeyBuild(Buf, sizeof(Buf), MRVL_KEY_TYPE_AES, TRUE, TRUE, Key, 32, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER && Len == 0);
    S = MrvlKeyBuild(Buf, sizeof(Buf), MRVL_KEY_TYPE_TKIP, TRUE, TRUE, Key, 16, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlKeyBuild(Buf, sizeof(Buf), 7, TRUE, TRUE, Key, 16, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlKeyBuild(Buf, sizeof(Buf), MRVL_KEY_TYPE_AES, TRUE, TRUE, NULL, 16, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlKeyBuild(Buf, 27, MRVL_KEY_TYPE_AES, TRUE, TRUE, Key, 16, &Len);
    CHECK(S == STATUS_BUFFER_TOO_SMALL && Len == 0);
    S = MrvlKeyBuild(Buf, 28, MRVL_KEY_TYPE_AES, TRUE, TRUE, Key, 16, &Len);
    CHECK(S == STATUS_SUCCESS);

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
