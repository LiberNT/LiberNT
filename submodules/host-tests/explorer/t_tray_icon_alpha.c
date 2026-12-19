/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify non-alpha tray icons receive opaque alpha from their mask and existing alpha is preserved
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef int BOOL;
typedef void VOID;
typedef uint32_t ULONG;
typedef size_t SIZE_T;
#define TRUE 1
#define FALSE 0
#define _In_
#define _In_reads_(x)
#define _Inout_updates_(x)

#include "base/shell/explorer/trayiconalpha.h"

static int Failures;

static void
Check(int Condition, const char *Message)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Message);
        Failures++;
    }
}

int main(void)
{
    ULONG NonAlphaColor[4] = { 0, 0x000071E0, 0x00FFFFFF, 0 };
    ULONG NonAlphaMask[4]  = { 0x00FFFFFF, 0x00000000, 0x00000000, 0x00FFFFFF };
    ULONG XorColor[2] = { 0x000071E0, 0x00FFFFFF };
    ULONG XorMask[2] = { 0, 0x00FFFFFF };

    Check(!TrayIconBufferHasAlpha(NonAlphaColor, 4), "non-alpha buffer should report no alpha");
    Check(TrayIconApplyMaskToAlpha(NonAlphaColor, NonAlphaMask, 4), "plain mask must be representable as alpha");
    Check(NonAlphaColor[0] == 0x00000000, "masked-out border pixel must become transparent 0x00000000");
    Check(NonAlphaColor[1] == 0xFF0071E0, "opaque blue pixel must receive 0xFF alpha");
    Check(NonAlphaColor[2] == 0xFFFFFFFF, "opaque white text pixel must receive 0xFF alpha");
    Check(NonAlphaColor[3] == 0x00000000, "masked-out corner pixel must become transparent 0x00000000");

    ULONG AlphaColor[2] = { 0x80123456, 0x00000000 };
    ULONG AlphaMask[2]  = { 0x00000000, 0x00000000 };

    Check(TrayIconBufferHasAlpha(AlphaColor, 2), "alpha buffer should report alpha");
    Check(TrayIconApplyMaskToAlpha(AlphaColor, AlphaMask, 2), "existing alpha must be accepted");
    Check(AlphaColor[0] == 0x80123456, "semi-transparent alpha pixel must be preserved");
    Check(AlphaColor[1] == 0x00000000, "transparent pixel in alpha icon must stay transparent");

    Check(!TrayIconApplyMaskToAlpha(XorColor, XorMask, 2), "inversion must use the original icon");
    Check(XorColor[0] == 0x000071E0, "an icon with XOR pixels must keep its full mask");
    Check(XorColor[1] == 0x00FFFFFF, "inverting pixel must keep its XOR color");

    return Failures ? 1 : 0;
}
